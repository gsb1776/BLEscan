#include "BLEscan.h"
#include <stdio.h>

static const unsigned long WAIT_MS = 3000UL;

/* Screen helpers ----------------------- */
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

const char* searchingScreen(const String& t) {
  static char buf[40];
  snprintf(buf, sizeof(buf), "Searching for: \n%.20s", t.c_str());
  return buf;
}

/* Output functions --------------------- */

// get device given idx
String deviceAt(int i) {
  if (deviceCount == 0) return "";
  return deviceList[((i % deviceCount) + deviceCount) % deviceCount];
}

static void updateDeviceList(bool wifi)
{
  scanForTarget("", wifi);
}

static void selectTarget(full_state& next, int rotaryPos)
{
  String target = deviceAt(rotaryPos);
  if (target != next.target) {
    next.rssi = 0;
    next.smoothedRssi = 0;
  }
  next.target = target;
}

static void changeMode(full_state& next, unsigned long clock)
{
  static unsigned long lastButtonTime = 0;
  if (clock - lastButtonTime < 200) return; // Ignore mechanical switch bounce
  lastButtonTime = clock;

  next.mode = !next.mode;
  next.state = s_UPDATE;
  next.savedClock = millis();
  next.rssi = 0;
  next.smoothedRssi = 0;
  updateBuzzer(0);
  updateLed(0);

  updateDisplay(next.mode ? "Scan mode:\nWiFi" : "Scan mode:\nBLE");
}

static int smoothRssi(int rssi, int previous)
{
  if (rssi == 0) return 0;

  const int weakRssi = -70;
  const int strongRssi = -50;
  int level = (rssi - weakRssi) * 100 / (strongRssi - weakRssi);
  if (level < 0) level = 0;
  if (level > 100) level = 100;

  // Seed the filter after a reset; otherwise use 25% of the new sample.
  if (previous <= 0) return level;
  return (3 * previous + level + 2) / 4;
}

static void updateFeedback(const full_state& next)
{
  // if (next.rssi == 0) {
  //   updateBuzzer(0);
  //   updateLed(0);
  //   updateDisplay("Target not found\nMove to update");
  //   return;
  // }

  char text[110];
  int RSSI_saved = lastUpdateRSSI(next.target.c_str());
  snprintf(text, sizeof(text), "> %.18s\nRSSI: %d dBm\nLast Seen: %d s ago",
           next.target.c_str(), RSSI_saved, (millis() - lastUpdateTime(next.target.c_str()))/1000);
  updateDisplay(text);

  updateBuzzer(updateRssi(RSSI_saved));
  updateLed(updateRssi(RSSI_saved));
}

/* ------------------------------------------------ */


full_state updateSM(full_state currState, bool button, bool moved,
                    bool rotaryChanged, int rotaryPos, unsigned long clock)
{
  full_state next = currState;
  const unsigned long elapsed = clock - currState.savedClock;
  // Serial.println(elapsed);
  // Serial.println(clock);
  // Serial.println(currState.savedClock);
  // Serial.println(button);
  // Serial.println(rotaryChanged);
  // Serial.println(elapsed >= WAIT_MS && !button && !rotaryChanged);

  switch (currState.state) {
    case s_IDLE:
      // 1 -> 2 idle -> browse
      if (rotaryChanged) {
        updateDeviceList(next.mode);
        selectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = millis();
        next.state = s_BROWSE;
      }
      break;

    case s_BROWSE:
      if (button) {
        // 2 -> 3 browse -> update mode
        changeMode(next, clock);
      } else if (rotaryChanged && !button) {
        // Serial.println(next.target);
        // 2 -> 2: browse -> browse
        selectTarget(next, rotaryPos);
        // Serial.println(next.target);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = millis();
      } else if (elapsed >= WAIT_MS && !button && !rotaryChanged) {   
        // 2 -> 4: browse -> scan
        // Serial.println("elapsed");
        next.rssi = scanForTarget(next.target, next.mode);
        next.smoothedRssi = 0;
        next.savedClock = millis();
        next.state = s_SCAN_CALC;
        updateDisplay(searchingScreen(next.target));
      }
      break;

    case s_UPDATE:
      if (button) {
        // 3 -> 3: update mode -> update mode
        changeMode(next, clock);
      } else if ((elapsed >= WAIT_MS || rotaryChanged) && !button) {
        // 3 -> 2: update mode -> browse
        updateDeviceList(next.mode);
        selectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = millis(); // bc ble takes so long
        next.state = s_BROWSE;
      }
      break;

    case s_SCAN_CALC:
      if (button) {
        // 4 -> 3: scan -> update mode
        changeMode(next, clock);
      } else if (rotaryChanged && !button) {
        // 4 -> 2: scan -> browse
        updateBuzzer(0);
        updateLed(0);
        // This will repopulate the list when we move back from rowing
        // updateDeviceList(next.mode);
        selectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = millis();
        next.state = s_BROWSE;
      } else if (!moved && !button && !rotaryChanged) {
        // 4 -> 4 (A): scan -> scan
        // scan continuously while not moving
        next.rssi = scanForTarget(next.target, next.mode);
        next.smoothedRssi = smoothRssi(next.rssi, next.smoothedRssi);
        next.savedClock = millis();
      } else if (moved && !button && !rotaryChanged) {
        // 4 -> 4 (B): scan -> scan
        // display information when moving
        updateFeedback(next);
      }
      break;

    default:
      Serial.println("Invalid state");
      abort();
      break;
  }

  if (button || rotaryChanged){
    updateTarget();
  }

  return next;
}