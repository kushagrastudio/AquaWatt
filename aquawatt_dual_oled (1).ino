/*
  AquaWatt: dual HC-SR04 level sensors + 0.96" OLED (SSD1306, I2C) + optional INA219 (DC pump power)
  ESP32 DevKit (30-pin). Works with any part missing: no INA219 -> V,I,P = nan; no OLED -> serial only.

  WIRING (G = GND, V = supply, S = signal pin on the expansion board; use the S pin for signals)
    HC-SR04 #1 and #2 : VCC -> 5V (VIN)   GND -> GND
                        TRIG #1 and TRIG #2 (tied together) -> GPIO5   (SHARED_TRIG 1)
                        ECHO #1 -> 1k -> node -> GPIO16, node -> 2k to GND   (divider 5 V -> 3.3 V)
                        ECHO #2 -> 1k -> node -> GPIO18, node -> 2k to GND   (2k = two 1k in series)
    OLED (4-pin I2C)  : VCC -> 3V3   GND -> GND   SDA -> GPIO21   SCL -> GPIO22
    INA219 (I2C)      : VCC -> 3V3   GND -> GND   SDA -> GPIO21   SCL -> GPIO22 (same two wires as the OLED)
                        VIN+ <- 12 V supply (+) via fuse and switch,  VIN- -> pump (+)
    Pump (-) -> supply (-), supply (-) also to ESP32 GND. Flyback diode across the pump.
    Do NOT connect anything else to GPIO16 (remove the PZEM TX / divider B from GPIO16).

  If your two TRIG pins are on separate pins instead, set SHARED_TRIG 0 and wire TRIG #2 to GPIO19.

  Libraries (Arduino Library Manager): "Adafruit SSD1306", "Adafruit GFX Library", "Adafruit INA219" (and "Adafruit BusIO").
  Serial 115200 baud. One line per SAMPLE_MS:
      ms,V,I,P,PF,E_Wh,dist_cm,dist1_cm,dist2_cm
  dist_cm is the fused level distance: the mean of both sensors when they agree within AGREE_CM,
  the single valid sensor if only one answers, and nan if they disagree or both fail.
*/
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_INA219.h>

#define TRIG1_PIN   5
#define TRIG2_PIN   19      // only used when SHARED_TRIG is 0
#define ECHO1_PIN   16
#define ECHO2_PIN   18
#define SHARED_TRIG 1       // 1 = both TRIG pins tied to GPIO5
#define SDA_PIN     21
#define SCL_PIN     22
#define OLED_ADDR   0x3C    // some modules use 0x3D
#define SAMPLE_MS   500
#define PINGS       3       // pings per sample; the median is used
#define AGREE_CM    2.0f    // the two sensors must agree within this many cm
#define PUMP_ON_W   1.0f    // OLED shows "ON" above this power

Adafruit_SSD1306 display(128, 64, &Wire, -1);
Adafruit_INA219 ina219;
bool oledOk = false, inaOk = false;
double energyWh = 0.0;
unsigned long lastMs = 0, nextSample = 0;

volatile uint32_t rise[2] = {0, 0}, fall[2] = {0, 0};
volatile bool done[2] = {false, false};

void IRAM_ATTR echo1ISR() {
  if (digitalRead(ECHO1_PIN)) rise[0] = micros();
  else if (rise[0] != 0 && !done[0]) { fall[0] = micros(); done[0] = true; }
}
void IRAM_ATTR echo2ISR() {
  if (digitalRead(ECHO2_PIN)) rise[1] = micros();
  else if (rise[1] != 0 && !done[1]) { fall[1] = micros(); done[1] = true; }
}

void armEchoes() { rise[0] = rise[1] = 0; done[0] = done[1] = false; }

void fireTrig(int pin) {
  digitalWrite(pin, LOW);  delayMicroseconds(5);
  digitalWrite(pin, HIGH); delayMicroseconds(10);
  digitalWrite(pin, LOW);
}

void waitEchoes(bool need0, bool need1) {
  uint32_t start = micros();
  while ((micros() - start) < 30000UL) {
    if ((!need0 || done[0]) && (!need1 || done[1])) break;
    delayMicroseconds(20);
  }
}

float echoCm(int i) {
  if (!done[i]) return NAN;
  uint32_t dur = fall[i] - rise[i];
  if (dur < 100 || dur > 25000) return NAN;     // outside roughly 2 cm to 4 m
  return dur * 0.0343f / 2.0f;
}

float medianOf(float *v, int n) {
  if (n == 0) return NAN;
  for (int i = 1; i < n; i++) {
    float key = v[i]; int j = i - 1;
    while (j >= 0 && v[j] > key) { v[j + 1] = v[j]; j--; }
    v[j + 1] = key;
  }
  return v[n / 2];
}

void readSensors(float &m1, float &m2) {
  float v1[PINGS], v2[PINGS]; int n1 = 0, n2 = 0;
  for (int k = 0; k < PINGS; k++) {
#if SHARED_TRIG
    armEchoes(); fireTrig(TRIG1_PIN); waitEchoes(true, true);
    float c1 = echoCm(0), c2 = echoCm(1);
#else
    armEchoes(); fireTrig(TRIG1_PIN); waitEchoes(true, false);
    float c1 = echoCm(0);
    delay(40);
    armEchoes(); fireTrig(TRIG2_PIN); waitEchoes(false, true);
    float c2 = echoCm(1);
#endif
    if (!isnan(c1)) v1[n1++] = c1;
    if (!isnan(c2)) v2[n2++] = c2;
    delay(50);                                   // let echoes die out
  }
  m1 = medianOf(v1, n1);
  m2 = medianOf(v2, n2);
}

// status: 0 = no echo, 1 = one sensor, 2 = both agree, 3 = mismatch
float fuse(float a, float b, uint8_t &status) {
  bool va = !isnan(a), vb = !isnan(b);
  if (va && vb) {
    if (fabsf(a - b) <= AGREE_CM) { status = 2; return (a + b) / 2.0f; }
    status = 3; return NAN;
  }
  if (va) { status = 1; return a; }
  if (vb) { status = 1; return b; }
  status = 0; return NAN;
}

void printVal(float v, int dec) {
  if (isnan(v)) display.print("--"); else display.print(v, dec);
}

void drawOled(float fused, float m1, float m2, uint8_t status, float v, float i, float p, double eWh) {
  if (!oledOk) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);  display.print("AquaWatt | Bahaav");
  display.setCursor(104, 0);
  if (inaOk) display.print(p > PUMP_ON_W ? "ON" : "OFF");
  display.setTextSize(2);
  display.setCursor(0, 12); printVal(fused, 1);
  display.setTextSize(1);
  display.setCursor(56, 19); display.print("cm");
  display.setCursor(78, 19);
  const char *st[] = {"NO ECHO", "1 SENSOR", "OK", "MISMATCH"};
  display.print(st[status]);
  display.setCursor(0, 33); display.print("S1:"); printVal(m1, 1); display.print("  S2:"); printVal(m2, 1);
  display.setCursor(0, 43);
  if (inaOk) { display.print("V:"); printVal(v, 2); display.print(" I:"); printVal(i, 3); }
  else display.print("Power sensor: n/c");
  display.setCursor(0, 53);
  if (inaOk) { display.print("P:"); printVal(p, 2); display.print("W E:"); display.print((float)eWh, 3); display.print("Wh"); }
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG1_PIN, OUTPUT); digitalWrite(TRIG1_PIN, LOW);
#if !SHARED_TRIG
  pinMode(TRIG2_PIN, OUTPUT); digitalWrite(TRIG2_PIN, LOW);
#endif
  pinMode(ECHO1_PIN, INPUT); pinMode(ECHO2_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(ECHO1_PIN), echo1ISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ECHO2_PIN), echo2ISR, CHANGE);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR, true, false);
  if (oledOk) {
    display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(2);
    display.setCursor(0, 8);  display.print("AquaWatt");
    display.setTextSize(1);
    display.setCursor(0, 34); display.print("Team Bahaav");
    display.setCursor(0, 48); display.print("starting...");
    display.display();
  } else {
    Serial.println("# OLED not found (check SDA/SCL/VCC/GND and OLED_ADDR 0x3C or 0x3D)");
  }
  inaOk = ina219.begin();
  if (inaOk) ina219.setCalibration_32V_2A();
  else Serial.println("# INA219 not found - V, I, P = nan");
  delay(800);
  Serial.println("ms,V,I,P,PF,E_Wh,dist_cm,dist1_cm,dist2_cm");
  lastMs = millis();
}

void loop() {
  unsigned long now = millis();
  if (now < nextSample) return;
  nextSample = now + SAMPLE_MS;

  float m1, m2; uint8_t status;
  readSensors(m1, m2);
  float fused = fuse(m1, m2, status);

  float busV = NAN, iA = NAN, p = NAN;
  unsigned long t = millis();
  if (inaOk) {
    busV = ina219.getBusVoltage_V();
    iA = ina219.getCurrent_mA() / 1000.0f;
    if (iA < 0) iA = 0;
    p = busV * iA;
    energyWh += (double)p * (t - lastMs) / 3600000.0;
  }
  lastMs = t;

  Serial.print(now);            Serial.print(',');
  Serial.print(busV, 2);        Serial.print(',');
  Serial.print(iA, 3);          Serial.print(',');
  Serial.print(p, 3);           Serial.print(',');
  Serial.print(inaOk ? "1.00" : "nan"); Serial.print(',');
  if (inaOk) Serial.print(energyWh, 4); else Serial.print("nan");
  Serial.print(',');
  Serial.print(fused, 1);       Serial.print(',');
  Serial.print(m1, 1);          Serial.print(',');
  Serial.println(m2, 1);

  drawOled(fused, m1, m2, status, busV, iA, p, energyWh);
}
