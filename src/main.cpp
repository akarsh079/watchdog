// headers
#include <Arduino.h>
#include <Wire.h>
#include "Sensor.h"
#include "Stats.h"

// constants
constexpr uint8_t STATUS_LED_PIN = 25;
constexpr uint8_t BUS_A_SDA_PIN = 21;
constexpr uint8_t BUS_A_SCL_PIN = 22;
constexpr uint8_t BUS_B_SDA_PIN = 32;
constexpr uint8_t BUS_B_SCL_PIN = 33;
constexpr uint8_t SENSOR_ADDRESS = 0x77;
constexpr size_t CAL_SAMPLES = 60;
constexpr size_t WARMUP_PAIRS = 20;
constexpr float K_SIGMA = 5.0f;
constexpr float SIGMA_FLOOR_PA = 2.0f;
constexpr float DRIFT_MARGIN_PA = 10.0f;
constexpr float MAX_BASELINE_PA = 200.0f;
constexpr float MAX_CAL_STD_PA = 10.0f;
constexpr float TEST_OFFSET_PA = 0.0f;   

// calibration sample arrays 
float pA[CAL_SAMPLES];
float pB[CAL_SAMPLES];
float dP[CAL_SAMPLES];

// queues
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

// prints one calibration summary line in the required format
void printStats(const char *label, const Stats &s){
  Serial.printf("CAL %s: n=%u mean=%.2f std=%.2f min=%.2f max=%.2f\n",
                label, (unsigned)s.count, s.mean, s.stdDev, s.minV, s.maxV);
}

void comparatorTask(void *param){
  // warm-up: discard the first readings so power-on effects stay out of the baseline
  Serial.println("CAL: warming up...");
  for(size_t i = 0; i < WARMUP_PAIRS; ++i){
    Reading tmpA;
    xQueueReceive(queueA, &tmpA, portMAX_DELAY);
    Reading tmpB;
    xQueueReceive(queueB, &tmpB, portMAX_DELAY);
  }

  // begin
  Serial.printf("CAL: collecting %u samples...\n", (unsigned)CAL_SAMPLES);

  // collect samples
  size_t c = 0;
  for(size_t i = 0; i < 2 * CAL_SAMPLES; ++i){
    if(c >= CAL_SAMPLES){
      break;
    }

    // receive Reading A
    Reading rA;
    if (xQueueReceive(queueA, &rA, portMAX_DELAY) != pdTRUE) {continue;}

    // receive Reading B
    Reading rB;
    if (xQueueReceive(queueB, &rB, portMAX_DELAY) != pdTRUE) {continue;}

    // checks
    if(!rA.valid || !rB.valid){
      digitalWrite(STATUS_LED_PIN, HIGH);
      if (!rA.valid){ Serial.println("FAULT: sensor A invalid");}
      if (!rB.valid){ Serial.println("FAULT: sensor B invalid");}
      continue;
    }
    //dp calculation
    pA[c] = rA.pressure;
    pB[c] = rB.pressure;
    dP[c] = rB.pressure - rA.pressure;
    ++c;
  }

  // declared before the if/else so the main loop can see them
  float baseline = 0.0f;
  float tolerance = 0.0f;
  bool calibrated = true;

  //verify samples match number of expected samples
  if(c < CAL_SAMPLES){
    Serial.printf("CAL FAILED: only %u valid pairs\n", (unsigned)c);
    calibrated = false;
  }
  else{
    // compute stats
    Stats a = computeStats(pA, c);
    Stats b = computeStats(pB, c);
    Stats d = computeStats(dP, c);
    baseline = d.mean;

    // print results (always, so a failed calibration can still be debugged)
    printStats("pA", a);
    printStats("pB", b);
    printStats("dp", d);
    Serial.printf("BASELINE dp = %.2f Pa\n", baseline);

    // sanity checks: two healthy sensors are at most ~200 Pa apart, and noise should be small
    if(fabsf(d.mean) > MAX_BASELINE_PA){
      Serial.printf("CAL FAILED: baseline %.2f Pa out of range\n", d.mean);
      calibrated = false;
    }
    if(d.stdDev > MAX_CAL_STD_PA){
      Serial.printf("CAL FAILED: dp std %.2f Pa too noisy\n", d.stdDev);
      calibrated = false;
    }

    // tolerance = noise allowance + drift allowance
    tolerance = K_SIGMA * fmaxf(d.stdDev, SIGMA_FLOOR_PA) + DRIFT_MARGIN_PA;
  }

  if(!calibrated){
    baseline = 0.0f;
    digitalWrite(STATUS_LED_PIN, HIGH);
  }
  Serial.printf("TOLERANCE = %.2f Pa\n", tolerance);

  // main loop (a task must never return)
  for(;;){
    Reading rA;
    if (xQueueReceive(queueA, &rA, portMAX_DELAY) != pdTRUE) {continue;}
    Reading rB;
    if (xQueueReceive(queueB, &rB, portMAX_DELAY) != pdTRUE) {continue;}

    // check validity BEFORE doing any math with the pressures
    if(!rA.valid || !rB.valid){
      digitalWrite(STATUS_LED_PIN, HIGH);
      if (!rA.valid){ Serial.println("FAULT: sensor A invalid"); }
      if (!rB.valid){ Serial.println("FAULT: sensor B invalid"); }
      continue;
    }

    int32_t dt = static_cast<int32_t>(rB.timestampMS - rA.timestampMS);
    float dp = (rB.pressure + TEST_OFFSET_PA) - rA.pressure;   // test hook: main loop only
    float dpc = dp - baseline;                                 // baseline-corrected difference

    bool fault = !calibrated || fabsf(dpc) > tolerance;
    digitalWrite(STATUS_LED_PIN, fault ? HIGH : LOW);

    Serial.printf("tA=%lu tB=%lu dt=%ld pA=%.2f pB=%.2f dp=%.2f dpc=%.2f fault=%d\n",
                  (unsigned long)rA.timestampMS, (unsigned long)rB.timestampMS, (long)dt,
                  rA.pressure, rB.pressure, dp, dpc, fault ? 1 : 0);
  }
}

void scanI2C(TwoWire &bus, const char *busName){
  uint8_t count = 0;
  for (uint8_t address = 1; address < 127; ++address){
    bus.beginTransmission(address);
    uint8_t result = bus.endTransmission();
    if(result == 0){
      Serial.printf("%s: 0x%02X\n", busName, address);
      ++count;
    }
  }
  if(count == 0){
    Serial.printf("%s: No I2C devices found - check wiring\n", busName);
  }
  else{
    Serial.printf("%s: Found %u device(s)\n", busName, (unsigned)count);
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