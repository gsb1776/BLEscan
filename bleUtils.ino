#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
// Necessary scanning packages
#include <ArduinoBLE.h>
#include <WiFiS3.h>
#include "BLEscan.h"

// LCD definition
LiquidCrystal_I2C lcd(0x27, 20, 4);  

// Define input pins
#define ROT_A D3     // encoder A (moved from D3, which is now the red LED)
#define ROT_B A3    // encoder B
#define BUTTON D2     // color button (wired to GND, uses INPUT_PULLUP)
#define LED_RED D4
#define LED_GREEN D5
#define LED_BLUE D6
#define PIEZO D7

// NEEDS MODIFICATION later to match the specs of scanner
// MAX redefines each time we scan
const int COUNTS_PER_STEP = 4;    // raw encoder pulses per click

volatile int rotaryCounter = 0;
volatile bool rotaryChanged = false;
volatile bool buttonPending = false; // if button has been dealt with yet
volatile unsigned long buttonEdgeTime = 0;
uint8_t encoderState = 0;

// Input vars
int  selected = 0;       // number shown at the top of the list, used to choose target. Resets on new full scan
bool buttonDown = false;   // true while the button is held
bool mode = false;       // true is wifi, false is BLE


// Accelerometer definitions
#define MPU_ADDR 0x68
const int CALIBRATION_SAMPLES = 1000;
float gyroBiasX = 0;
float gyroBiasY = 0;
float gyroBiasZ = 0;

// To prevent LCD issues we were having with SPI
static bool lcdReady = false;

// Movement sensitivity
// Can tune further for testing

const float ACC_THRESHOLD = 0.8;  // g
const float GYRO_THRESHOLD = 10.0;  // degrees/second

// To store scan outputs
String deviceList[MAX_DEVICES];
int deviceRSSI[MAX_DEVICES];
unsigned long deviceLastSeen[MAX_DEVICES];
// Default is 32 devices, determines wraparound range
int deviceCount = 32;
// 
int target_strength = 0;

// Are we scanning BLE or not?

bool mpuAlive(const char* label) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x75);
  uint8_t err = Wire.endTransmission(false);
  uint8_t got = Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)1);
  uint8_t id = got ? Wire.read() : 0;
  Serial.print(label);
  Serial.print(": err=");  Serial.print(err);
  Serial.print(" got=");   Serial.print(got);
  Serial.print(" id=0x");  Serial.println(id, HEX);
  return err == 0 && got == 1;
}

// Needed to get BLE working
void resetEsp() {
  Serial2.begin(115200);                    // UART to the ESP32; 115200 is my assumption, see notes
  delay(50);
  static const char RESET[] = "AT+RESET\n";
  Serial2.write(RESET, sizeof(RESET) - 1);
  Serial2.flush();
  delay(2000);                              // give the ESP time to reboot before touching BLE
}

void initBLE() {
  // First try without a reset, since a healthy radio starts right away
  if (BLE.begin()) {
    Serial.println("[BLE] ready");
    return;
  }

  // Otherwise reset the radio chip and retry
  for (int attempt = 1; attempt <= 5; attempt++) {
    Serial.print("[BLE] init failed, resetting ESP (attempt ");
    Serial.print(attempt);
    Serial.println(")");

    resetEsp();
    if (BLE.begin()) {
      Serial.println("[BLE] ready");
      delay(500);                           // let the radio settle
      return;
    }
  }

  Serial.println("[BLE] giving up: unplug the board for 30 seconds");
  while (true) delay(1000);
}

void initPins() {
  pinMode(ROT_A, INPUT_PULLUP);
  pinMode(ROT_B, INPUT_PULLUP);
  pinMode(BUTTON, INPUT_PULLUP);

  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  // Define piezo speaker
  pinMode(PIEZO, OUTPUT);

  updateLed(); // start on red

  encoderState = (digitalRead(ROT_A) << 1) | digitalRead(ROT_B);

  attachInterrupt(digitalPinToInterrupt(ROT_A), rotaryISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ROT_B), rotaryISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(BUTTON), buttonISR, CHANGE);

  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcdReady = true;
}

void rotaryISR()
{
  static const int8_t encoderTable[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
  };

  uint8_t newState = (digitalRead(ROT_A) << 1) | digitalRead(ROT_B);
  int8_t move = encoderTable[(encoderState << 2) | newState];

  if (move != 0) {
    rotaryCounter += move;
    rotaryChanged = true;
  }

  encoderState = newState;
}

void buttonISR()
{
  buttonEdgeTime = millis();
  buttonPending  = true;
}

// Update variables for readings of button/encoder seen in ISR
void updateTarget()
{
  noInterrupts();
  bool changed = rotaryChanged;
  int  counts  = rotaryCounter;
  rotaryChanged = false;
  interrupts();

  // Update local encoder value
  if (changed) {
    // Try using device count, which updates dynamically, for the limit to encoder
    int range = deviceCount;                          // n devices -> selected is 0..n-1
    if (range > 0) {
      int steps = counts / COUNTS_PER_STEP;
      selected  = ((steps % range) + range) % range;  // wrap in both directions
    } else {
      selected = 0;                                   // nothing to select yet
    }
  }

  // if button pressed, change color
  // No interrupts due to changes messing i t up
  noInterrupts();
  bool pending = buttonPending;
  unsigned long edgeTime = buttonEdgeTime;
  interrupts();

  // if the button has changed + 10ms have passed since most recent change
  if (pending && (millis() - edgeTime >= 10)) {
    noInterrupts();
    buttonPending = false;
    interrupts();

    bool pressedNow = (digitalRead(BUTTON) == LOW); 

    if (pressedNow && !buttonDown) {
      buttonDown = true;
      mode = !mode;
      updateLed();
      Serial.print("Mode: ");
      Serial.println(mode);
    }
    else if (!pressedNow) {
      buttonDown = false;
    }
  }
}

void updateLed()
{
  // COMMENTED OUT - NEEDS TO BE REVISED WITH RSSI SMOOTHING
  // analogWrite(LED_RED,   colorMode == 0 ? 255 : 0);
  // analogWrite(LED_GREEN, colorMode == 1 ? 255 : 0);
  // analogWrite(LED_BLUE,  colorMode == 2 ? 255 : 0);
}

// Write to LCD
void updateDisplay(const char* text)
{
  if (!lcdReady) return;
  const char* ptr = text;

  for (int row = 0; row < 4; row++) {
    char line[21];
    int col = 0;

    // Copy characters for this row until '\n', end of string, or 20 columns
    while (*ptr != '\0' && *ptr != '\n' && col < 20) {
      line[col++] = *ptr++;
    }

    // Pad remaining columns with spaces to erase leftover characters
    while (col < 20) {
      line[col++] = ' ';
    }
    line[20] = '\0'; // Null-terminate the string

    // Print the 20-character row to the LCD
    lcd.setCursor(0, row);
    lcd.print(line);

    // If the line was longer than 20 chars, skip past the rest until '\n'
    while (*ptr != '\0' && *ptr != '\n') {
      ptr++;
    }

    // Advance past the '\n' for the next row
    if (*ptr == '\n') {
      ptr++;
    }
  }
}

// Initial calibration of our gyroscope biases
void calibrateGyroscope() {
  // Initial gyroscope setup and start it

  // Wake up sensor, beginning transmission and checking that it works
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);
  Wire.endTransmission();

  delay(100);

  // Check connection
  Wire.beginTransmission(MPU_ADDR);
  if (Wire.endTransmission() != 0) {
    Serial.println("ERROR: MPU6050 not detected!");
    while (1);
  }

  Serial.println("MPU6050 connected.");

  long sumX = 0;
  long sumY = 0;
  long sumZ = 0;

  Serial.println("Keep sensor completely stationary...");
  Serial.println("Calibrating gyroscope.");

  int validSamples = 0;

  for (int i = 0; i < CALIBRATION_SAMPLES; i++) {

    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x43);
    Wire.endTransmission(false);

    if (Wire.requestFrom(MPU_ADDR, 6, true) == 6) {

      int16_t rawX = (int16_t)(Wire.read() << 8 | Wire.read());
      int16_t rawY = (int16_t)(Wire.read() << 8 | Wire.read());
      int16_t rawZ = (int16_t)(Wire.read() << 8 | Wire.read());

      sumX += rawX;
      sumY += rawY;
      sumZ += rawZ;

      validSamples++;
    }

    delay(3);
  }

  if (validSamples == 0) {
    Serial.println("Calibration failed!");
    while (1);
  }

  gyroBiasX = sumX / (float)validSamples / 131.0;
  gyroBiasY = sumY / (float)validSamples / 131.0;
  gyroBiasZ = sumZ / (float)validSamples / 131.0;
}

bool getMoveReading() {
  // Read accelerometer and gyroscope
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  uint8_t err = Wire.endTransmission(false);

  uint8_t got = Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)14, (uint8_t)true);
  if (err != 0 || got != 14) {
    Serial.print("I2C err=");
    Serial.print(err);
    Serial.print(" got=");
    Serial.println(got);
    return false;
  }

  // if (Wire.requestFrom(MPU_ADDR, 14, true) != 14) {
  //   Serial.println("Sensor read error!");
  //   delay(50);
  //   return false;
  // }

  int16_t rawAX = (int16_t)(Wire.read() << 8 | Wire.read());
  int16_t rawAY = (int16_t)(Wire.read() << 8 | Wire.read());
  int16_t rawAZ = (int16_t)(Wire.read() << 8 | Wire.read());

  // Skip temperature
  Wire.read();
  Wire.read();

  int16_t rawGX = (int16_t)(Wire.read() << 8 | Wire.read());
  int16_t rawGY = (int16_t)(Wire.read() << 8 | Wire.read());
  int16_t rawGZ = (int16_t)(Wire.read() << 8 | Wire.read());

  // Convert acceleration to g
  float ax = rawAX / 16384.0;
  float ay = rawAY / 16384.0;
  float az = rawAZ / 16384.0;

  // Convert gyro to degrees/second
  float gx = rawGX / 131.0 - gyroBiasX;
  float gy = rawGY / 131.0 - gyroBiasY;
  float gz = rawGZ / 131.0 - gyroBiasZ;

  // Calculate acceleration magnitude
  float accMagnitude = sqrt(
    ax * ax + ay * ay + az * az
  );

  // Estimate acceleration excluding gravity
  float linearAcceleration = fabs(accMagnitude - 1.0);

  // Detect acceleration movement
  bool accelerationMovement =
    linearAcceleration > ACC_THRESHOLD;

  // Detect rotational movement
  bool rotationMovement =
    fabs(gx) > GYRO_THRESHOLD ||
    fabs(gy) > GYRO_THRESHOLD ||
    fabs(gz) > GYRO_THRESHOLD;

  // Overall movement detection
  bool moving = accelerationMovement || rotationMovement;

  // Output
  Serial.print("ACC magnitude: ");
  Serial.print(accMagnitude, 3);

  Serial.print(" | Linear ACC: ");
  Serial.print(linearAcceleration, 3);

  Serial.print(" g | GYRO: ");

  Serial.print(gx, 2);
  Serial.print(", ");
  Serial.print(gy, 2);
  Serial.print(", ");
  Serial.print(gz, 2);
  Serial.println();

  return moving;
}

static void addToList(String id, String name) {
  if (id.length() == 0 || deviceCount >= MAX_DEVICES) return;
  for (int i = 0; i < deviceCount; i++) {
    if (deviceList[i] == id) {                       // already stored; fill in the name if we only have it now
      if (deviceNames[i].length() == 0 && name.length() > 0) deviceNames[i] = name;
      return;
    }
  }
  deviceList[deviceCount]  = id;
  deviceNames[deviceCount] = name;
  deviceCount++;
}

int scanForTarget(String target, bool wifi) {
  bool listMode = (target.length() == 0);
  int rssi = 0;
  bool aborted = false;

  if (listMode) deviceCount = 0;                       // start a fresh list

  if (wifi) {
    // ---------- WiFi (blocking) ----------
    Serial.println("[WiFi] scanning...");
    int n = WiFi.scanNetworks();
    for (int i = 0; i < n; i++) {
      String ssid = String(WiFi.SSID(i));
      if (listMode) {
        addToList(ssid, ssid);
      } else if (ssid == target) {
        rssi = WiFi.RSSI(i);
      }
    }
  } else {
    // ---------- BLE: a full stop/start/drain cycle on every call ----------
    const unsigned long LIST_WINDOW_MS   = 3000;
    const unsigned long TARGET_WINDOW_MS = 2000;       // one fresh sample per call
    const unsigned long HOLD_MS          = 8000;       // keep the last reading this long after the last hit

    static int lastRssi = 0;
    static unsigned long lastSeen = 0;
    static String lastTarget = "";

    BLE.stopScan();                                    // harmless if nothing is running
    BLE.scan(false);                                   // fresh scan: every device reports again

    if (listMode) {
      unsigned long start = millis();
      while (millis() - start < LIST_WINDOW_MS) {
        BLEDevice d = BLE.available();
        if (!d) continue;
        addToList(String(d.address()), d.localName()); // MAC for scanning, name for display
      }
    } else {
      if (target != lastTarget) {                      // new target: forget the old reading
        lastTarget = target;
        lastRssi = 0;
      }

      String mac = target;
      mac.toLowerCase();                               // ArduinoBLE reports lowercase aa:bb:cc:dd:ee:ff

      int startSelected = selected;
      unsigned long start = millis();

      while (millis() - start < TARGET_WINDOW_MS) {
        updateTarget();                                // keep servicing the knob
        if (selected != startSelected) {               // knob moved: drop this cycle
          aborted = true;
          break;
        }

        BLEDevice d = BLE.available();
        if (!d) continue;

        if (String(d.address()) == mac) {
          lastRssi = d.rssi();
          lastSeen = millis();
          break;                                       // got a sample, no need to wait out the window
        }
      }

      if (lastRssi != 0 && millis() - lastSeen > HOLD_MS) lastRssi = 0;   // silent too long: lost
      rssi = lastRssi;
    }

    BLE.stopScan();                                    // ends the cycle; the next call starts a clean one
  }

  if (aborted) return 0;                               // stale: don't touch target_strength

  if (listMode) {
    Serial.print("[scan] ");
    Serial.print(deviceCount);
    Serial.println(" devices stored");
    for (int i = 0; i < deviceCount; i++) {
      Serial.print("  ");
      Serial.print(i);
      Serial.print(": ");
      Serial.print(deviceList[i]);
      Serial.print("  ");
      Serial.println(deviceNames[i]);
    }
    return deviceCount;
  }

  // Print only when the value changes, since this runs on every pass of loop()
  static int lastPrinted = 1;                          // 1 is impossible for RSSI, so the first call prints
  // It is only printing on change so need to modify
  if (rssi != lastPrinted || rssi == lastPrinted) {
    lastPrinted = rssi;
    if (rssi == 0) {
      Serial.println("[scan] target not seen");
    } else {
      Serial.print("[scan] ");
      Serial.print(target);
      Serial.print("  RSSI=");
      Serial.println(rssi);
    }
  }

  updateRssi(rssi);
  return rssi;
}

// Smooth found RSSI vals
void updateRssi(int rssi) {
  // Needs to be modified for BLE or have a separate scale there
  const int RSSI_WEAK   = -50;   // dBm that maps to 0
  const int RSSI_STRONG = -70;    // dBm that maps to 100

  if (rssi == 0) {                // 0 means "not found" from scanForTarget
    target_strength = 0;
    return;
  } else {
    return constrain(map(rssi, RSSI_WEAK, RSSI_STRONG, 0, 100), 0, 100);
  }
}

// Hit piezo buzzer with frequency for RSSI dist
void updateBuzzer(unsigned int frequency) {
  if (frequency > 0) {
    tone(PIEZO, frequency);   // no duration given, so it plays until changed or stopped
  } else {
    noTone(PIEZO);
  }
}



#include "BLEscan.h"
#include <Wire.h>
#include <WDT.h>

const unsigned long SCAN_INTERVAL_MS = 500;   // pause between target scans

void loop() {
  // Watchdog refresh
  WDT.refresh();
  static int lastSelected = -1;
  static unsigned long lastScan = 0;
  static int rssi = 0;
  char buf[64];

  updateTarget();                               // encoder + button, every pass

  // No list yet: build it (retries until something is found)
  if (deviceCount == 0) {
    updateDisplay("Scanning for\ndevices...");
    // True wifi false BLE
    scanForTarget("", mode);
    selected = 0;
    lastSelected = -1;
    return;
  }
  if (selected >= deviceCount) selected = 0;

  bool changed = (selected != lastSelected);

  if (changed || millis() - lastScan >= SCAN_INTERVAL_MS) {
    Serial.println("still alive");

    lastSelected = selected;
    int scannedFor = selected;

    // Show the new name immediately; the scan below can take a moment
    if (changed) {
      snprintf(buf, sizeof(buf), "> %.18s\nScanning...", deviceList[selected].c_str());
      updateDisplay(buf);
    }

    // True wifi false BLE
    rssi = scanForTarget(deviceList[selected], mode);   // also sets target_strength
    lastScan = millis();

    // If the knob moved mid-scan, the result is stale: skip it, next pass handles the new target
    if (scannedFor == selected) {
      if (rssi == 0) {
        snprintf(buf, sizeof(buf), "> %.18s\nNot found\nStrength: 0", deviceList[selected].c_str());
      } else {
        snprintf(buf, sizeof(buf), "> %.18s\nRSSI: %d dBm\nStrength: %d",
                 deviceList[selected].c_str(), rssi, target_strength);
      }
      updateDisplay(buf);
    }
  }
}