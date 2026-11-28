#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>
// constants
constexpr uint8_t STATUS_LED_PIN = 25;
constexpr float FAULT_THRESHOLD_PA = 35.0f;
constexpr uint8_t BUS_A_SDA_PIN = 21; 
constexpr uint8_t BUS_A_SCL_PIN = 22;
constexpr uint8_t BUS_B_SDA_PIN = 32; 
constexpr uint8_t BUS_B_SCL_PIN = 33;  
constexpr uint8_t SENSOR_ADDRESS = 0x77; 
constexpr float MIN_VALID_PA = 30000.0f;
constexpr float MAX_VALID_PA = 110000.0f;

QueueHandle_t queueA;
QueueHandle_t queueB;

// classes
struct Reading{
  float pressure;
  uint32_t timestampMS;
  uint8_t sensorId;
  bool valid;
};

class Sensor {
public:
  Sensor(TwoWire &bus, uint8_t id) : bmp_(&bus), id_(id), ready_(false) {}
  bool begin(uint8_t address){ ready_ = bmp_.begin(address); return ready_; }
  Reading read(){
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
  uint8_t id() const {return id_;}
private:
  Adafruit_BMP280 bmp_;
  uint8_t id_;
  bool ready_;
};

// sensors in use
Sensor sensorA(Wire, 0);
Sensor sensorB(Wire1, 1);

// tasks
void myTaskA(void *param) {
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) { 
    Reading result = sensorA.read();
    if(xQueueSend(queueA, &result, 0) != pdTRUE){
      Serial.print("A full at: ");
      Serial.print(result.timestampMS);
      Serial.print(" # of items: ");
      Serial.println(uxQueueMessagesWaiting(queueA));
    }
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(500));
  }
}

void myTaskB(void *param) {
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    Reading result = sensorB.read();
    if(xQueueSend(queueB, &result, 0) != pdTRUE){
      Serial.print("B full at: ");
      Serial.print(result.timestampMS);
      Serial.print(" # of items: ");
      Serial.println(uxQueueMessagesWaiting(queueB));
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
  xTaskCreate(myTaskA, "A", 4096, NULL, 1, NULL);
  xTaskCreate(myTaskB, "B", 4096, NULL, 1, NULL);
  xTaskCreate(comparatorTask, "C", 4096, NULL, 1, NULL);
}

void loop(){
  vTaskDelay(portMAX_DELAY);
}