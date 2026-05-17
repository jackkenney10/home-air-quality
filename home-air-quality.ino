#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>

#include <SensirionI2cSps30.h>
#include <SensirionI2cScd4x.h>

#ifdef NO_ERROR
#undef NO_ERROR
#endif
#define NO_ERROR 0

const char* WIFI_SSID = "YOUR_WIFI";
const char* WIFI_PASSWORD = "YOUR_PASSWORD";

const char* MQTT_BROKER = "";
const uint16_t MQTT_PORT = 1883;
const char* MQTT_CLIENT_ID = "esp32-env-node-1";
const char* MQTT_TOPIC = "home/environment/bedroom";

const char* MQTT_USERNAME = "";
const char* MQTT_PASSWORD = "";

constexpr int I2C_SDA = 21;
constexpr int I2C_SCL = 22;

SensirionI2cSps30 sps30;
SensirionI2cScd4x scd41;

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

static char errorMessage[64];
static int16_t error;

char spsSerialNumber[32] = {0};
char spsProductType[8] = {0};

unsigned long lastSpsReadMs = 0;
unsigned long lastScdReadMs = 0;
unsigned long lastPublishMs = 0;
unsigned long lastGoodSpsMs = 0;
unsigned long lastGoodScdMs = 0;

const unsigned long spsReadIntervalMs = 1000;
const unsigned long scdReadIntervalMs = 5000;
const unsigned long publishIntervalMs = 5000;

struct SensorData {
    bool spsValid = false;
    bool scdValid = false;

    uint16_t mc1p0 = 0;
    uint16_t mc2p5 = 0;
    uint16_t mc4p0 = 0;
    uint16_t mc10p0 = 0;
    uint16_t nc0p5 = 0;
    uint16_t nc1p0 = 0;
    uint16_t nc2p5 = 0;
    uint16_t nc4p0 = 0;
    uint16_t nc10p0 = 0;
    uint16_t typicalParticleSize = 0;

    uint16_t co2 = 0;
    float temperatureC = 0.0f;
    float humidityRH = 0.0f;
} data;

void connectWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    Serial.print("Connecting to WiFi");
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();
    Serial.print("WiFi connected. IP: ");
    Serial.println(WiFi.localIP());
}

void connectMqtt() {
    while (!mqttClient.connected()) {
        Serial.print("Connecting to MQTT... ");

        bool connected = false;
        if (strlen(MQTT_USERNAME) > 0) {
            connected = mqttClient.connect(
                MQTT_CLIENT_ID,
                MQTT_USERNAME,
                MQTT_PASSWORD
            );
        } else {
            connected = mqttClient.connect(MQTT_CLIENT_ID);
        }

        if (connected) {
            Serial.println("connected");
        } else {
            Serial.print("failed, rc=");
            Serial.println(mqttClient.state());
            delay(2000);
        }
    }
}

void ensureConnections() {
    if (WiFi.status() != WL_CONNECTED) {
        connectWifi();
    }
    if (!mqttClient.connected()) {
        connectMqtt();
    }
    mqttClient.loop();
}

bool initSps30() {
    sps30.begin(Wire, SPS30_I2C_ADDR_69);

    error = sps30.stopMeasurement();
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 stopMeasurement warning: ");
        Serial.println(errorMessage);
    }

    memset(spsSerialNumber, 0, sizeof(spsSerialNumber));
    memset(spsProductType, 0, sizeof(spsProductType));

    error = sps30.readSerialNumber((int8_t*)spsSerialNumber, sizeof(spsSerialNumber));
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 readSerialNumber failed: ");
        Serial.println(errorMessage);
        return false;
    }

    error = sps30.readProductType((int8_t*)spsProductType, sizeof(spsProductType));
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 readProductType failed: ");
        Serial.println(errorMessage);
        return false;
    }

    error = sps30.startMeasurement(SPS30_OUTPUT_FORMAT_OUTPUT_FORMAT_UINT16);
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 startMeasurement failed: ");
        Serial.println(errorMessage);
        return false;
    }

    Serial.print("SPS30 serial: ");
    Serial.println(spsSerialNumber);
    Serial.print("SPS30 product: ");
    Serial.println(spsProductType);

    delay(100);
    return true;
}

bool initScd41() {
    scd41.begin(Wire, SCD41_I2C_ADDR_62);

    uint64_t serialNumber = 0;

    delay(30);

    error = scd41.wakeUp();
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 wakeUp warning: ");
        Serial.println(errorMessage);
    }

    error = scd41.stopPeriodicMeasurement();
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 stopPeriodicMeasurement warning: ");
        Serial.println(errorMessage);
    }

    error = scd41.reinit();
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 reinit failed: ");
        Serial.println(errorMessage);
        return false;
    }

    error = scd41.getSerialNumber(serialNumber);
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 getSerialNumber failed: ");
        Serial.println(errorMessage);
        return false;
    }

    Serial.print("SCD41 serial: 0x");
    Serial.print((uint32_t)(serialNumber >> 32), HEX);
    Serial.println((uint32_t)(serialNumber & 0xFFFFFFFF), HEX);

    error = scd41.startPeriodicMeasurement();
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 startPeriodicMeasurement failed: ");
        Serial.println(errorMessage);
        return false;
    }

    return true;
}

void readSps30() {
    uint16_t dataReadyFlag = 0;

    error = sps30.readDataReadyFlag(dataReadyFlag);
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 readDataReadyFlag failed: ");
        Serial.println(errorMessage);
        return;
    }

    if (dataReadyFlag == 0) {
        return;
    }

    error = sps30.readMeasurementValuesUint16(
        data.mc1p0,
        data.mc2p5,
        data.mc4p0,
        data.mc10p0,
        data.nc0p5,
        data.nc1p0,
        data.nc2p5,
        data.nc4p0,
        data.nc10p0,
        data.typicalParticleSize
    );

    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SPS30 readMeasurementValuesUint16 failed: ");
        Serial.println(errorMessage);
        return;
    }

    lastGoodSpsMs = millis();
}

void readScd41() {
    bool dataReady = false;

    error = scd41.getDataReadyStatus(dataReady);
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 getDataReadyStatus failed: ");
        Serial.println(errorMessage);
        return;
    }

    if (!dataReady) {
        return;
    }

    error = scd41.readMeasurement(data.co2, data.temperatureC, data.humidityRH);
    if (error != NO_ERROR) {
        errorToString(error, errorMessage, sizeof(errorMessage));
        Serial.print("SCD41 readMeasurement failed: ");
        Serial.println(errorMessage);
        return;
    }

    lastGoodScdMs = millis();
}

void publishCombined() {
    unsigned long now = millis();

    data.spsValid = (now - lastGoodSpsMs) < 5000;
    data.scdValid = (now - lastGoodScdMs) < 15000;

    StaticJsonDocument<768> doc;
    doc["device"] = "bedroom-env-node";
    doc["rssi"] = WiFi.RSSI();
    doc["uptimeMs"] = now;
    doc["spsValid"] = data.spsValid;
    doc["scdValid"] = data.scdValid;

    if (data.spsValid) {
        doc["mc1p0"] = data.mc1p0;
        doc["mc2p5"] = data.mc2p5;
        doc["mc4p0"] = data.mc4p0;
        doc["mc10p0"] = data.mc10p0;
        doc["nc0p5"] = data.nc0p5;
        doc["nc1p0"] = data.nc1p0;
        doc["nc2p5"] = data.nc2p5;
        doc["nc4p0"] = data.nc4p0;
        doc["nc10p0"] = data.nc10p0;
        doc["typicalParticleSize"] = data.typicalParticleSize;
    }

    if (data.scdValid) {
        doc["co2"] = data.co2;
        doc["temperatureC"] = data.temperatureC;
        doc["humidityRH"] = data.humidityRH;
    }

    char payload[768];
    size_t len = serializeJson(doc, payload);

    bool ok = mqttClient.publish(MQTT_TOPIC, (const uint8_t*)payload, len, false);

    if (ok) {
        Serial.print("Published: ");
        Serial.println(payload);
    } else {
        Serial.print("MQTT publish failed, state=");
        Serial.println(mqttClient.state());
    }
}

void setup() {
    Serial.begin(115200);
    while (!Serial) {
        delay(100);
    }

    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(100000);

    connectWifi();

    mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
    mqttClient.setBufferSize(1024);
    connectMqtt();

    bool spsOk = initSps30();
    bool scdOk = initScd41();

    Serial.print("SPS30 init: ");
    Serial.println(spsOk ? "OK" : "FAIL");
    Serial.print("SCD41 init: ");
    Serial.println(scdOk ? "OK" : "FAIL");
}

void loop() {
    ensureConnections();

    unsigned long now = millis();

    if (now - lastSpsReadMs >= spsReadIntervalMs) {
        lastSpsReadMs = now;
        readSps30();
    }

    if (now - lastScdReadMs >= scdReadIntervalMs) {
        lastScdReadMs = now;
        readScd41();
    }

    if (now - lastPublishMs >= publishIntervalMs) {
        lastPublishMs = now;
        publishCombined();
    }

    delay(50);
}