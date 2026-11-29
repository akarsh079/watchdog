#include <Arduino.h>
#include <Wire.h>
#include "Sensor.h"
// constants
constexpr uint8_t STATUS_LED_PIN = 25;
constexpr float FAULT_THRESHOLD_PA = 35.0f;
constexpr uint8_t BUS_A_SDA_PIN = 21; 
constexpr uint8_t BUS_A_SCL_PIN = 22;
constexpr uint8_t BUS_B_SDA_PIN = 32; 
constexpr uint8_t BUS_B_SCL_PIN = 33;  
constexpr uint8_t SENSOR_ADDRESS = 0x77; 


QueueHandle_t queueA;
QueueHandle_t queueB;

// sensors in use
Sensor sensorA(Wire, 0);
Sensor sensorB(Wire1, 1);

struct SensorTaskConfig{
  Sensor *sensor;
  QueueHandle_t queue;
  const char *name; 
};

SensorTaskConfig configA = {&sensorA, nullptr, "A"};
SensorTaskConfig configB = {&sensorB, nullptr, "B"};

void sensorTask(void *param){
  TickType_t lastWake = xTaskGetTickCount();
  SensorTaskConfig *cfg = static_cast<SensorTaskConfig*>(param);
  for(;;){
    Reading result = cfg->sensor->read();
    if(xQueueSend(cfg->queue, &result, 0) != pdTRUE){
      Serial.print(cfg->name);
      Serial.print(" full at: ");
      Serial.print(result.timestampMS);
      Serial.print(" # of items: ");
      Serial.println(uxQueueMessagesWaiting(cfg->queue));
    }
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(500));
  }
}

void comparatorTask(void *param){
  for(;;){
    // receive Reading A
    Reading rA;
    if (xQueueReceive(queueA, &rA, portMAX_DELAY) != pdTRUE) {continue;}

    // receive Reading B
    Reading rB;
    if (xQueueReceive(queueB, &rB, portMAX_DELAY) != pdTRUE) {continue;}

    // checks
    if(!rA.valid || !rB.valid){
      digitalWrite(STATUS_LED_PIN, HIGH);
      if (!rA.valid){ Serial.println("FAULT: sensor A invalid"); }
      if (!rB.valid){ Serial.println("FAULT: sensor B invalid"); }
      continue;
    }

    //dp calculation

    int32_t dt = static_cast<int32_t>(rB.timestampMS - rA.timestampMS);
    float dp = rB.pressure - rA.pressure;
    if(fabsf(dp) > FAULT_THRESHOLD_PA){
      digitalWrite(STATUS_LED_PIN, HIGH);
    }
    else{
      digitalWrite(STATUS_LED_PIN, LOW);
    }

    //print statement
    Serial.print("tA=");
    Serial.print(rA.timestampMS);
    Serial.print(" tB=");
    Serial.print(rB.timestampMS);
    Serial.print(" dt=");
    Serial.print(dt);
    Serial.print(" pA=");
    Serial.print(rA.pressure);
    Serial.print(" pB=");
    Serial.print(rB.pressure);
    Serial.print(" dp=");
    Serial.println(dp);
  }
}

void scanI2C(TwoWire &bus, const char *busName){
  uint8_t count = 0;
  for (uint8_t address = 1; address < 127; ++address){
    bus.beginTransmission(address);
    uint8_t result = bus.endTransmission();
    if(result == 0){
      Serial.print(busName);
      Serial.print(": 0x");
      Serial.println(address, HEX);
      ++count;
    }
  }
  if(count == 0){
    Serial.print(busName);
    Serial.println(": No I2C devices found - check wiring");
  }
  else{
    Serial.print(busName);
    Serial.print(": Found ");
    Serial.print(count);
    Serial.println(" device(s)");
  }
}

void setup(){
  Serial.begin(115200);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);

  Wire.begin(BUS_A_SDA_PIN, BUS_A_SCL_PIN);
  Wire1.begin(BUS_B_SDA_PIN, BUS_B_SCL_PIN);

  scanI2C(Wire, "A");
  scanI2C(Wire1, "B");

  bool okA = sensorA.begin(SENSOR_ADDRESS);
  if(!okA){
    Serial.println("SENSOR A NOT FOUND");
  }
  else{
    Serial.println("SENSOR A OK");
  }

  bool okB = sensorB.begin(SENSOR_ADDRESS);
  if(!okB){
    Serial.println("SENSOR B NOT FOUND");
  }
  else{
    Serial.println("SENSOR B OK");
  }

  queueA = xQueueCreate(10, sizeof(Reading));
  queueB = xQueueCreate(10, sizeof(Reading));

  configA.queue = queueA;
  configB.queue = queueB;
  xTaskCreate(sensorTask, "A", 4096, &configA, 1, NULL);
  xTaskCreate(sensorTask, "B", 4096, &configB, 1, NULL);
  xTaskCreate(comparatorTask, "C", 4096, NULL, 1, NULL);
}

void loop(){
  vTaskDelay(portMAX_DELAY);
}