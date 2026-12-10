// Prevents double definition of .h which was an error in development
#pragma once
#include <Arduino.h>

// Uncomment for unit testing mode, comment out for integration test or real run
// #define TESTING

// State struct def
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

// Define variables our helpers all need access to
extern volatile int rotaryCounter;
extern volatile bool rotaryChanged;
extern volatile bool buttonPending;
extern volatile unsigned long buttonEdgeTime;
extern uint8_t encoderState;

extern int selected;
extern bool buttonDown;
extern bool mode;

// Definitions for scanning, used in networkTest
#define MAX_DEVICES 32
extern String deviceList[MAX_DEVICES];
extern int deviceRSSI[MAX_DEVICES];
extern unsigned long deviceLastSeen[MAX_DEVICES];
extern int deviceCount;

/*
 * Utilities
 */
// Init BLE functionality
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
// Hit piezo buzzer with frequency for RSSI dist
void updateBuzzer(int strength);
// BELOW THESE ARE NETWORK HELPERS
// Update our list based on scan results
// Takes in ID, RSSI, and last seen time which are saved in 3 diff lists that can be cycled through
void updateList(String id, int rssi, unsigned long t);
// Clear list for mode change
void clearDeviceLists();
// Update BLE if target, if blank new list
int updateBLE(String target);
// Update wifi with target, if blank populates new list
int updateWifi(String target);
// Smooth found RSSI vals to a 1-100 scale
int updateRssi(int rssi, int id);
// Shut off BLE processes
void stopBLE();
// Take in ID and 
int scanForTarget(String target, bool wifi);
// Get last RSSI
int lastUpdateRSSI(String target);
