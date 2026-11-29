#include "Sensor.h"
constexpr float MIN_VALID_PA = 30000.0f;
constexpr float MAX_VALID_PA = 110000.0f;

Sensor::Sensor(TwoWire &bus, uint8_t id) : bmp_(&bus), id_(id), ready_(false){}

bool Sensor::begin(uint8_t address){ ready_ = bmp_.begin(address); return ready_; }

Reading Sensor::read(){
  if(!ready_){
      return Reading{NAN, millis(), id_, false}; 
    }
    float p = bmp_.readPressure(); 
    bool v = false;
    if(!isnan(p) && MIN_VALID_PA <= p && p <= MAX_VALID_PA){
      v = true;
    }
  return Reading{p, millis(), id_, v};
}

uint8_t Sensor::id() const{return id_;}

