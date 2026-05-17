# home-air-quality

ESP32-based air quality sensor node that reads particulate matter and CO₂/temperature/humidity data and publishes it over MQTT. The data is intended to be ingested by Ignition to create a home air quality monitoring system. I then have Prometheus scrape tag data and use Grafana to display it nicely.

<img width="1906" height="762" alt="image" src="https://github.com/user-attachments/assets/998007ff-dbfc-4b38-aa08-f2b9950a0dae" />


## Hardware

| Component | Description |
|-----------|-------------|
| ESP32 | Microcontroller (I2C on SDA=21, SCL=22) |
| Sensirion SPS30 | Particulate matter sensor (PM1.0, PM2.5, PM4.0, PM10) |
| Sensirion SCD41 | CO₂, temperature, and humidity sensor |

## Dependencies

Install via Arduino Library Manager:

- [SensirionI2cSps30](https://github.com/Sensirion/arduino-i2c-sps30)
- [SensirionI2cScd4x](https://github.com/Sensirion/arduino-i2c-scd4x)
- [PubSubClient](https://github.com/knolleary/pubsubclient)
- [ArduinoJson](https://arduinojson.org/)

## Configuration

Edit the constants at the top of `home-air-quality.ino`:

```cpp
const char* WIFI_SSID     = "YOUR_WIFI";
const char* WIFI_PASSWORD = "YOUR_PASSWORD";

const char* MQTT_BROKER   = "";        // your broker IP/hostname
const uint16_t MQTT_PORT  = 1883;
const char* MQTT_CLIENT_ID = "esp32-env-node-1";
const char* MQTT_TOPIC    = "home/environment/bedroom";

const char* MQTT_USERNAME = "";        // leave empty if no auth
const char* MQTT_PASSWORD = "";
```

## MQTT Payload

Published to `MQTT_TOPIC` every 5 seconds as JSON:

```json
{
  "device": "bedroom-env-node",
  "rssi": -65,
  "uptimeMs": 120000,
  "spsValid": true,
  "scdValid": true,
  "mc1p0": 3,
  "mc2p5": 5,
  "mc4p0": 5,
  "mc10p0": 5,
  "nc0p5": 120,
  "nc1p0": 140,
  "nc2p5": 142,
  "nc4p0": 142,
  "nc10p0": 142,
  "typicalParticleSize": 450,
  "co2": 612,
  "temperatureC": 22.4,
  "humidityRH": 48.1
}
```

`spsValid` and `scdValid` indicate whether each sensor has produced a fresh reading recently. SPS fields are omitted if `spsValid` is false; SCD fields are omitted if `scdValid` is false.

## Read Intervals

| Sensor | Poll interval |
|--------|--------------|
| SPS30  | 1 s          |
| SCD41  | 5 s          |
| Publish | 5 s         |
