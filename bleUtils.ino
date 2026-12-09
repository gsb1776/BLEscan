// LCD package
#include <LiquidCrystal_I2C.h>
#include <math.h>
// Necessary scanning packages
#include <ArduinoBLE.h>
#include <WiFiS3.h>
#include "BLEscan.h"

// LCD I2C definition
LiquidCrystal_I2C lcd(0x27, 20, 4);  

// Define input pins
#define ROT_A D3     // encoder A 
#define ROT_B A3    // encoder B
#define BUTTON D2     // button
#define LED_RED D4   // R
#define LED_GREEN D5    // B
#define LED_BLUE D6   // B
#define PIEZO D7    // Buzzer

// Sets encoder sensitivity, 4 seems to work best
const int COUNTS_PER_STEP = 4;    // raw encoder pulses per click

// Trackers for the encoder status
volatile int rotaryCounter = 0;
// ISR flags
volatile bool rotaryChanged = false;
volatile bool buttonPending = false;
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

// To prevent LCD issues we were having with I2C
static bool lcdReady = false;

// Movement sensitivity
// Can tune further for testing
const float ACC_THRESHOLD = 0.2;  // g, responds to walking and shaking
const float GYRO_THRESHOLD = 20.0;  // degrees/second, responds to turning

// Code to map a 0-100 strength to a color
#ifndef TESTING
void updateLed(int strength)   // 0 = red, 50 = yellow, 100 = green
{
  strength = constrain(strength, 0, 100);
  int red   = (strength < 50) ? 255 : map(strength, 50, 100, 255, 0);
  int green = (strength < 50) ? map(strength, 0, 50, 0, 255) : 255;
  analogWrite(LED_RED, red);
  analogWrite(LED_GREEN, green);
  analogWrite(LED_BLUE, 0);
}
#else
// test double for testing
int testLedCalls = 0;
int testLedLevel = -1;
void updateLed(int strength)
{
  testLedCalls++;
  testLedLevel = strength;
}
#endif

// Helper to check that our accelerometer is working
bool mpuAlive(const char* label) {
  Wire.beginTransmission(MPU_ADDR);
  // Uses Wire, I2C comms protocol
  Wire.write(0x75);
  uint8_t err = Wire.endTransmission(false);
  uint8_t got = Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)1);
  uint8_t id = got ? Wire.read() : 0;
  Serial.print(label);
  Serial.print(": err="); Serial.print(err);
  Serial.print(" got="); Serial.print(got);
  Serial.print(" id=0x"); Serial.println(id, HEX);
  return err == 0 && got == 1;
}

// Hardware-reset the onboard ESP32-S3 via its dedicated EN pin on UNO R4 WiFi
void resetEsp() {
  #ifdef PIN_ESP_RESET
    const uint8_t espResetPin = PIN_ESP_RESET;
  #else
    const uint8_t espResetPin = 34; // Dedicated ESP32-S3 EN pin on Arduino UNO R4 WiFi
  #endif

  pinMode(espResetPin, OUTPUT);
  digitalWrite(espResetPin, LOW);
  delay(150);
  digitalWrite(espResetPin, HIGH);
  delay(1000); // Wait for ESP32-S3 bootloader + bridge firmware to finish starting
}

// Function to start the BLE process
void initBLE() {
  // Always hardware-reset the ESP32-S3 on boot so pressing RESET or re-uploading
  // clears any stale Wi-Fi/BLE state left from the previous run
  resetEsp();

  // Try 3 times to start BLE
  for (int attempt = 1; attempt <= 3; attempt++) {
    if (BLE.begin()) {
      Serial.println("[BLE] ready");
      delay(150);
      return;
    }

    Serial.print("[BLE] init failed, retrying ESP32 reset (attempt ");
    Serial.print(attempt);
    Serial.println(")");
    resetEsp();
  }

  Serial.println("[BLE] giving up: unplug USB/battery for 5 seconds");
  while (true) delay(1000);
}

// Wrapper for setting up all the pins, done in setup()
void initPins() {
  // Encoder and button inputs
  pinMode(ROT_A, INPUT_PULLUP);
  pinMode(ROT_B, INPUT_PULLUP);
  pinMode(BUTTON, INPUT_PULLUP);

  // RGB outputs
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  // Define piezo speaker
  pinMode(PIEZO, OUTPUT);

  // Initialize the encoder status
  encoderState = (digitalRead(ROT_A) << 1) | digitalRead(ROT_B);

  // Set up our ISRs for the encoder and button
  // This lets us catch twists/presses even inside a blocking wifi/BLE scan
  attachInterrupt(digitalPinToInterrupt(ROT_A), rotaryISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ROT_B), rotaryISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(BUTTON), buttonISR, CHANGE);

  // Start our screen and wipe it, demonstrating device is on
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcdReady = true;
}

// Catch the ISR for rotary encoder twist
void rotaryISR()
{
  // Table to map twists to increment/decrement of values
  static const int8_t encoderTable[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
  };

  // Update our encoder based on the table
  uint8_t newState = (digitalRead(ROT_A) << 1) | digitalRead(ROT_B);
  int8_t move = encoderTable[(encoderState << 2) | newState];

  // Update our counter, and raise the rotaryChanged flag that can be seen elsewhere
  if (move != 0) {
    rotaryCounter += move;
    rotaryChanged = true;
  }

  encoderState = newState;
}

// Simple button ISR handler, incorporating edge time to prevent bouncing
void buttonISR()
{
  buttonEdgeTime = millis();
  buttonPending  = true;
}

// Update variables for readings of button/encoder seen in ISR
// This must be called in order to lower the ISR flag and see another interrupt
void updateTarget()
{
  // Grab our values without interrupts
  noInterrupts();
  bool changed = rotaryChanged;
  int  counts  = rotaryCounter;
  rotaryChanged = false;
  interrupts();

  // Update local encoder value
  if (changed) {
    // Try using device count, which updates dynamically, for the limit to encoder
    int range = deviceCount;   // n devices -> selected is 0..n-1
    if (range > 0) {
      int steps = counts / COUNTS_PER_STEP;
      selected  = ((steps % range) + range) % range;  // wrap in both directions with mod
    } else {
      selected = 0;   // nothing to select yet
    }
  }

  // No interrupts for button as well
  noInterrupts();
  bool pending = buttonPending;
  unsigned long edgeTime = buttonEdgeTime;
  interrupts();

  // if the button has changed + 10ms have passed since most recent change lower flag and process
  if (pending && (millis() - edgeTime >= 10)) {
    noInterrupts();
    buttonPending = false;
    interrupts();

    // See if we it is pressed currently
    bool pressedNow = (digitalRead(BUTTON) == LOW); 

    // Check if we are pressed and no longer held down
    if (pressedNow && !buttonDown) {
      buttonDown = true;
      // Flip mode, core of the function for button handling
      mode = !mode;
      Serial.print("Mode: ");
      Serial.println(mode);
    }
    else if (!pressedNow) {
      buttonDown = false;
    }
  }
}

// Helper to write to LCD
#ifndef TESTING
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
#else
// test double for testing
int testDisplayCalls = 0;
String testDisplayText = "";
void updateDisplay(const char* text)
{
  testDisplayCalls++;
  testDisplayText = text;
}
#endif

// Initial calibration of our gyroscope biases
void calibrateGyroscope() {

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

  // This section tracks 
  long sumX = 0;
  long sumY = 0;
  long sumZ = 0;

  Serial.println("Keep sensor completely stationary...");
  Serial.println("Calibrating gyroscope.");

  int validSamples = 0;

  // Do a bunch of samples to collect total error
  for (int i = 0; i < CALIBRATION_SAMPLES; i++) {

    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x43);
    Wire.endTransmission(false);

    if (Wire.requestFrom(MPU_ADDR, 6, true) == 6) {

      int16_t rawX = (int16_t)(Wire.read() << 8 | Wire.read());
      int16_t rawY = (int16_t)(Wire.read() << 8 | Wire.read());
      int16_t rawZ = (int16_t)(Wire.read() << 8 | Wire.read());

      // Add our total stationary biases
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

  // Then our bias is the movement over samples
  gyroBiasX = sumX / (float)validSamples / 131.0;
  gyroBiasY = sumY / (float)validSamples / 131.0;
  gyroBiasZ = sumZ / (float)validSamples / 131.0;
}

// This helper tells us if we are moving at a given time
bool getMoveReading() {
  // Read accelerometer and gyroscope
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  uint8_t err = Wire.endTransmission(false);

  // Try to pull from wire and print error if I2C is broken
  uint8_t got = Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)14, (uint8_t)true);
  if (err != 0 || got != 14) {
    Serial.print("I2C err=");
    Serial.print(err);
    Serial.print(" got=");
    Serial.println(got);
    return false;
  }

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

  // Output, can comment out or keep in for testing
  // Serial.print("ACC magnitude: ");
  // Serial.print(accMagnitude, 3);

  // Serial.print(" | Linear ACC: ");
  // Serial.print(linearAcceleration, 3);

  // Serial.print(" g | GYRO: ");

  // Serial.print(gx, 2);
  // Serial.print(", ");
  // Serial.print(gy, 2);
  // Serial.print(", ");
  // Serial.print(gz, 2);
  // Serial.println();

  // Return a single bool for if we are moving using our thresholds
  return moving;
}

// Pitch follows signal strength: weak = low pitch, strong = high pitch, 0 = silent
// Takes in a single 0-100
#ifndef TESTING
void updateBuzzer(int strength) {
  static unsigned int lastFreq = 0;

  if (strength <= 0) {
    if (lastFreq != 0) noTone(PIEZO);
    lastFreq = 0;
    return;
  }

  // Map to frequencies
  unsigned int freq = map(constrain(strength, 1, 100), 1, 100, 500, 2500);  // Hz
  if (freq != lastFreq) { // only retune when the pitch actually changes
    tone(PIEZO, freq);  // no duration: plays until changed or stopped
    lastFreq = freq;
  }
}
#else
// test double for testing
int testBuzzerCalls = 0;
int testBuzzerLevel = -1;
void updateBuzzer(int strength) {
  testBuzzerCalls++;
  testBuzzerLevel = strength;
}
#endif