#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>

struct Reading{
  float pressure;
  uint32_t timestampMS;
  uint8_t sensorId;
  bool valid;
};

class Sensor {
public:
  Sensor(TwoWire &bus, uint8_t id);
  bool begin(uint8_t address);
  Reading read();
  uint8_t id() const;
private:
  Adafruit_BMP280 bmp_;
  uint8_t id_;
  bool ready_;
};