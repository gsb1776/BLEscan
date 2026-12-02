// Prevents double definition of .h which was an error in development
#pragma once
#include <Arduino.h>

#define TESTING
// #include <BLEDevice.h>
// #include <BLEScan.h>
// #include <BLEAdvertisedDevice.h>

typedef enum {
  s_IDLE = 1,
  s_SCAN_CALC = 2,
  s_TRACK= 3,
  s_SIG_LOST = 4,
  s_BROWSE = 5,
  s_UPDATE = 6,
} fsm_state;

typedef struct {
  String target;
  bool mode;
  int rssi;
  int smoothedRssi;
  unsigned long savedClock;
  fsm_state state;
} full_state;

extern volatile int rotaryCounter;
extern volatile bool rotaryChanged;
extern volatile bool buttonPending;
extern volatile unsigned long buttonEdgeTime;
extern uint8_t encoderState;

extern int selected;
extern bool buttonDown;
extern bool mode;

// Definitions for scanning
#define MAX_DEVICES 32
extern String deviceList[MAX_DEVICES];
extern int deviceRSSI[MAX_DEVICES];
extern unsigned long deviceLastSeen[MAX_DEVICES];
extern int deviceCount;

/*
 * Utilities
 */
// Init BLE
void initBLE();
// Set up pins for LED, encoder, button, turn on screen and start I2C
void initPins();
// Handle rotary interrupt
void rotaryISR();
// Handle button interrupt
void buttonISR();
// Push to LED diode using prewritten colors
void updateLed();
// Initial gyroscope calibration to be called on init
void calibrateGyroscope();
// Push to display with text chars
void updateDisplay(const char* text);
// Get a move reading as a T for moving or F for still
// Uses I2C for accelerometer, daisy-chained
bool getMoveReading();
// Update our list based on scan results
void updateTarget();
// Scan for target on either BLE or wifi
// If target is empty, updates device list, otherwise returns RSSI
// Returns 0 for not found
int scanForTarget(String target, bool wifi);
// Smooth found RSSI vals to a 1-100 scale
void updateRssi(int rssi);
// Hit piezo buzzer with frequency for RSSI dist
void updateBuzzer(unsigned int frequency);
