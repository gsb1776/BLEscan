#include "BLEscan.h"
#include <Wire.h>
#include <WDT.h>

#define BUTTON D2;

// // update device list
// int updateDeviceList(int mode) {
//   return scanForTarget("", mode);
// }

// get device given idx
String deviceAt(int i) {
  if (deviceCount == 0) return "";
  return deviceList[((i % deviceCount) + deviceCount) % deviceCount];
}

/* 
 * Helpers for the screen 
 */
const char* deviceListScreen(int pos) {
  if (deviceCount == 0) return "No devices found";
  static char buf[85]; 
  int offset = 0;
  
  for (int row = 0; row < 4 && row < deviceCount; row++) {
    String dev = deviceAt(pos + row);
    offset += snprintf(buf + offset, sizeof(buf) - offset, "%c%.19s\n",
                       (row == 0) ? '>' : ' ', dev.c_str());
  }
  return buf;
}

const char* modeScreen(bool m) {
  return m ? "Scan mode:\nBLE" : "Scan mode:\nWiFi";
}

const char* searchingScreen(const String& t) {
  static char buf[40];
  snprintf(buf, sizeof(buf), "Searching for: \n%.20s", t.c_str());
  return buf;
}

const char* lostScreen() {
  return "Signal lost! Move to rescan"; 
}
// TODO need some kind of screen that displays RSSI for target
// TODO need to add LED stuff 

/* --------------------------------- */

void setup()
{
  // IMPORTANT: Make sure to unplug and replug if you get missing MCU messages
  // There are problems with it running something before, plugging in wire, and then trying to reupload
  // Leads to issues with nothing over wire
  Serial.begin(9600);
  while (!Serial) ;

  Wire.begin();
  stopBLE();
  initBLE();
  initPins();
  Serial.println("initPins done");

  calibrateGyroscope();
  Serial.println("calibration done");

  if (!WDT.begin(5000)) {
    Serial.println("Error initializing watchdog");
    while (1) {}
  }
  Serial.println("watchdog initialized");
}

void loop()
{
  static full_state fs = {
    "", // target device
    true, // mode TODO double-check init value
    0,
    0,
    millis(),                   // savedClock
    s_IDLE                      // state
  };

  // pet WDT 
  WDT.refresh();

  fs = updateSM(fs, buttonPending, getMoveReading(), rotaryChanged, rotaryCounter, millis());

  delay(10);
}
