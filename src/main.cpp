// headers
#include <Arduino.h>
#include <Wire.h>
#include "Sensor.h"
#include "Stats.h"

//globals
enum class FaultType { NONE, OFFSET, NOISE, DROPOUT };
struct FaultConfig { FaultType type; char sensor; float value; };
FaultConfig defaultFaultConfig = {FaultType::NONE, 'B', 0.0f};
SemaphoreHandle_t globalMutex; 
 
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
constexpr size_t MAX_WORDS = 5;
 
// debouncing: a fault must persist before it is set, and stay gone before it is cleared
constexpr size_t N_SET = 3;      // 3 bad readings in a row (1.5 s) -> FAULT
constexpr size_t N_CLEAR = 6;    // 6 good readings in a row (3 s)  -> OK
 
// test hooks (applied only inside the test window, main loop only)
// Run A: TEST_OFFSET_PA = 30.0f, TEST_INVALID_B = false
// Run B: TEST_OFFSET_PA = 0.0f,  TEST_INVALID_B = true
// Final: TEST_OFFSET_PA = 0.0f,  TEST_INVALID_B = false
constexpr float TEST_OFFSET_PA = 0.0f;
constexpr bool TEST_INVALID_B = false;
constexpr uint32_t TEST_START_MS = 60000;
constexpr uint32_t TEST_END_MS = 70000;
 
// state
enum class SystemState {OK, FAULT, CAL_FAILED};
SystemState STATE = SystemState::OK;
 
// stateName() function
const char *stateName(SystemState s){
  switch(s){
    case SystemState::OK:         return "OK";
    case SystemState::FAULT:      return "FAULT";
    case SystemState::CAL_FAILED: return "CAL_FAILED";
  }
  return "?";
}
 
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
 
// tasks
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

void handleCommand(char* line){
  char *words[MAX_WORDS];
  size_t count = 0;

  char *tok = strtok(line, " ");
  while (tok != NULL && count < MAX_WORDS) {
    words[count] = tok;
    count++;
    tok = strtok(NULL, " ");
  }
  if(count == 0){
    return;
  }
  if(strcmp(words[0], "CLEAR") == 0){
    if(count != 1){
      Serial.println("ERR wrong word count");
    }
    else{
      xSemaphoreTake(globalMutex, portMAX_DELAY);
      defaultFaultConfig.type = FaultType::NONE;
      xSemaphoreGive(globalMutex); 
      Serial.println("PARSED CLEAR");
    }
  }
  else if(strcmp(words[0], "PING") == 0){
    if(count != 1){
      Serial.println("ERR wrong word count");
    }
    else{
      Serial.println("PARSED PING");
    }
  }
  else if(strcmp(words[0], "INJECT") == 0){
    if(count < 3){
      Serial.println("ERR wrong word count");
      return;
    }
    if(!(strcmp(words[1], "A") == 0 || strcmp(words[1], "B") == 0)){
      Serial.println("ERR bad sensor");
      return;
    }
    if(!(strcmp(words[2], "OFFSET") == 0 || strcmp(words[2], "NOISE") == 0 || strcmp(words[2], "DROPOUT") == 0)){
      Serial.println("ERR bad type");
      return;
    }

    if(strcmp(words[2], "DROPOUT") == 0){
      if(count != 3){
        Serial.println("ERR wrong word count");
      }
      else{
        FaultConfig localFaultConfig = {FaultType::DROPOUT, words[1][0], 0.0f};
        xSemaphoreTake(globalMutex, portMAX_DELAY);
        defaultFaultConfig = localFaultConfig;
        xSemaphoreGive(globalMutex);
        Serial.printf("PARSED INJECT sensor=%s type=DROPOUT\n", words[1]);
      }
      return;
    }
    else if(strcmp(words[2], "NOISE") == 0 || strcmp(words[2], "OFFSET") == 0){
      if(count != 4){
        Serial.println("ERR wrong word count");
      }
      else{
        char *end; 
        float v = strtof(words[3], &end);
        if((end == words[3] || *end != '\0') || (strcmp(words[2], "NOISE") == 0 && v <= 0)){
          Serial.println("ERR bad number");
          return;
        }
        FaultConfig localFaultConfig = {FaultType::OFFSET, words[1][0], v};
        if(strcmp(words[2], "NOISE") == 0){
          localFaultConfig.type = FaultType::NOISE;
        }
        xSemaphoreTake(globalMutex, portMAX_DELAY);
        defaultFaultConfig = localFaultConfig;
        xSemaphoreGive(globalMutex);

        Serial.printf("PARSED INJECT sensor=%s type=%s value=%.2f\n", words[1], words[2], v);
      }
      return;
    }
  }
  else{
    Serial.println("ERR unknown command");
  }
}

void commandTask(void *param){
  char buf[64];
  size_t len = 0;
  bool overflow = false;
  for(;;){
    while (Serial.available() > 0){
      char c = (char)Serial.read();
      if (c == '\r'){
        continue;
      }
      else if (c == '\n'){
        if(overflow == false && len > 0){
          buf[len] = '\0';
          handleCommand(buf);
        }
        else if(overflow == true){
          Serial.println("ERR line too long");
        }
        len = 0;
        overflow = false;
      }
      else{
        if(len < sizeof(buf) - 1){
          buf[len++] = c;
        }
        else{
          overflow = true;
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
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
    STATE = SystemState::CAL_FAILED;
    Serial.printf("EVENT t=%lu CAL_FAILED\n", (unsigned long)millis());
    digitalWrite(STATUS_LED_PIN, HIGH);
  }
  Serial.printf("TOLERANCE = %.2f Pa\n", tolerance);
 
  size_t badCount = 0;
  size_t goodCount = 0;
 
  // main loop (a task must never return)
  for(;;){
    Reading rA;
    if (xQueueReceive(queueA, &rA, portMAX_DELAY) != pdTRUE) {continue;}
    Reading rB;
    if (xQueueReceive(queueB, &rB, portMAX_DELAY) != pdTRUE) {continue;}

    xSemaphoreTake(globalMutex, portMAX_DELAY);
    FaultConfig localFaultConfig = defaultFaultConfig;
    xSemaphoreGive(globalMutex);

    Reading *target = (localFaultConfig.sensor == 'A') ? &rA : &rB;
    switch(localFaultConfig.type){
      case (FaultType::OFFSET):
        target->pressure += localFaultConfig.value;
        break;
      case (FaultType::NOISE):
        target->pressure += random(-1000, 1001) / 1000.0f * localFaultConfig.value;
        break;
      case (FaultType::DROPOUT):
        target->valid = false;
        break;
      case (FaultType::NONE): break;
    }
 
    int32_t dt = static_cast<int32_t>(rB.timestampMS - rA.timestampMS);
 
    // test window: simulate a fault on sensor B for 10 seconds
    bool inTest = (rB.timestampMS >= TEST_START_MS && rB.timestampMS < TEST_END_MS);
    if(inTest){
      rB.pressure += TEST_OFFSET_PA;
      if(TEST_INVALID_B){rB.valid = false;}
    }
 
    // check validity BEFORE doing any math with the pressures
    float dp = NAN;
    float dpc = NAN;
    if(rA.valid && rB.valid){
      dp = rB.pressure - rA.pressure;
      dpc = dp - baseline;
    }
    bool bad = !rA.valid || !rB.valid || fabsf(dpc) > tolerance;
 
    // streak counters: "N in a row", so each reading resets the other streak
    if(bad){
      badCount++;
      goodCount = 0;
    }
    else{
      goodCount++;
      badCount = 0;
    }
 
    // state transitions (CAL_FAILED matches neither, so it never leaves)
    if(STATE == SystemState::OK && badCount >= N_SET){
      STATE = SystemState::FAULT;
      Serial.print("EVENT t=");
      Serial.print(rA.timestampMS);
      Serial.print(" FAULT_SET reason=");
      if(!rA.valid){
        Serial.print("INVALID_A");
      }
      else if(!rB.valid){
        Serial.print("INVALID_B");
      }
      else{
        Serial.print("DISAGREE");
      }
      Serial.print(" dpc=");
      Serial.print(dpc);
      Serial.print(" tol=");
      Serial.println(tolerance);
    }
 
    if(STATE == SystemState::FAULT && goodCount >= N_CLEAR){
      STATE = SystemState::OK;
      Serial.print("EVENT t=");
      Serial.print(rA.timestampMS);
      Serial.println(" FAULT_CLEAR");
    }
 
    // LED follows the state, not the single reading
    digitalWrite(STATUS_LED_PIN, (STATE != SystemState::OK) ? HIGH : LOW);
 
    Serial.printf("DATA t=%lu dt=%ld pA=%.2f pB=%.2f dp=%.2f dpc=%.2f tol=%.2f bad=%u state=%s\n",
                  (unsigned long)rA.timestampMS, (long)dt,
                  rA.pressure, rB.pressure, dp, dpc, tolerance,
                  (unsigned)badCount, stateName(STATE));
  }   // closes for(;;)
}     // closes comparatorTask
 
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

  globalMutex = xSemaphoreCreateMutex();
 
  queueA = xQueueCreate(10, sizeof(Reading));
  queueB = xQueueCreate(10, sizeof(Reading));
 
  configA.queue = queueA;
  configB.queue = queueB;
  xTaskCreate(sensorTask, "A", 4096, &configA, 1, NULL);
  xTaskCreate(sensorTask, "B", 4096, &configB, 1, NULL);
  xTaskCreate(commandTask, "Command", 4096, NULL, 1, NULL);
  xTaskCreate(comparatorTask, "C", 4096, NULL, 1, NULL);
}
 
void loop(){
  vTaskDelay(portMAX_DELAY);
}