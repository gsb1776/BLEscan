#pragma once

// Set to 1 for testing mode
#define RUN_TESTS 0

#if RUN_TESTS

#include "BLEscan.h"

full_state updateSM(full_state currState, bool button, bool moved,
                    bool rotaryChanged, int rotaryPos, unsigned long clock);
String deviceAt(int i);
long lastUpdateTime(String target);
const char* deviceListScreen(int pos);
const char* searchingScreen(const String& t);
void updateTarget();
static int smoothRssi(int rssi, int previous);

#ifdef TESTING
extern int testScanCalls;
extern String testScanTarget;
extern bool testScanWifi;
extern int testDisplayCalls;
extern String testDisplayText;
extern int testLedCalls;
extern int testLedLevel;
extern int testBuzzerCalls;
extern int testBuzzerLevel;

// Clear all testing double vals
static void resetDoubles() {
  testScanCalls = 0;
  testScanTarget = "";
  testScanWifi = false;
  testDisplayCalls = 0;
  testDisplayText = "";
  testLedCalls = 0;
  testLedLevel = -1;
  testBuzzerCalls = 0;
  testBuzzerLevel = -1;
}
#endif

static int checksRun = 0;
static int checksFailed = 0;
static String failedIds = "";

static void report(bool ok, const char* id, const char* what) {
  checksRun++;
  if (!ok) {
    checksFailed++;
    if ((String(" ") + failedIds + " ").indexOf(String(" ") + id + " ") < 0) {
      if (failedIds.length() > 0) failedIds += " ";
      failedIds += id;
    }
  }
  Serial.print(ok ? "PASS  " : "FAIL  ");
  Serial.print(id);
  Serial.print("  ");
  Serial.println(what);
}

static void checkInt(const char* id, const char* what, long actual, long expected) {
  report(actual == expected, id, what);
  if (actual != expected) {
    Serial.print("        expected ");
    Serial.print(expected);
    Serial.print(", got ");
    Serial.println(actual);
  }
}

static void checkRange(const char* id, const char* what, long actual, long lo, long hi) {
  bool ok = actual >= lo && actual <= hi;
  report(ok, id, what);
  if (!ok) {
    Serial.print("        got ");
    Serial.println(actual);
  }
}

static void checkStr(const char* id, const char* what, const String& actual, const String& expected) {
  bool ok = (actual == expected);
  report(ok, id, what);
  if (!ok) {
    String a = actual, e = expected;
    a.replace("\n", " | ");
    e.replace("\n", " | ");
    Serial.print("        expected \"");
    Serial.print(e);
    Serial.print("\", got \"");
    Serial.print(a);
    Serial.println("\"");
  }
}

static const char* NET_A = "UT_NET_A";
static const char* NET_B = "UT_NET_B";
static const char* NET_C = "UT_NET_C";
static const char* NET_D = "UT_NET_D";
static const char* NET_E = "UT_NET_E";

static void loadThree() {
  clearDeviceLists();
  updateList(NET_A, -60, 1000);
  updateList(NET_B, -70, 1000);
  updateList(NET_C, -80, 1000);
}

static const char* stateName(fsm_state s) {
  switch (s) {
    case s_IDLE:      return "1 Idle";
    case s_BROWSE:    return "2 Browse";
    case s_UPDATE:    return "3 Update mode";
    case s_SCAN_CALC: return "4 Scan";
    default:          return "a state not on the diagram";
  }
}

// Phony state generator for tests
static full_state makeState(fsm_state s, const String& target, bool wifi,
                            int rssi, int smoothed, unsigned long savedClock) {
  full_state fs;
  fs.target = target;
  fs.mode = wifi;
  fs.rssi = rssi;
  fs.smoothedRssi = smoothed;
  fs.savedClock = savedClock;
  fs.state = s;
  return fs;
}

static unsigned long stepBefore = 0;
static unsigned long stepAfter = 0;

static full_state runStep(const full_state& start, bool button, bool moved,
                          bool turned, int knobPos, unsigned long clock) {
#ifdef TESTING
  resetDoubles();
#endif
  stepBefore = millis();
  full_state result = updateSM(start, button, moved, turned, knobPos, clock);
  stepAfter = millis();
  return result;
}

static void checkState(const char* id, const full_state& r, fsm_state expected) {
  bool ok = (r.state == expected);
  report(ok, id, (String("ends in ") + stateName(expected)).c_str());
  if (!ok) {
    Serial.print("        got ");
    Serial.println(stateName(r.state));
  }
}

static void checkClockRestarted(const char* id, const full_state& r) {
  report(r.savedClock >= stepBefore && r.savedClock <= stepAfter, id, "timer restarted");
}

static void checkNothingChanged(const char* id, const full_state& r, const full_state& start) {
  checkState(id, r, start.state);
  checkStr(id, "target unchanged", r.target, start.target);
  checkInt(id, "mode unchanged", r.mode, start.mode);
  checkInt(id, "rssi unchanged", r.rssi, start.rssi);
  checkInt(id, "smoothedRssi unchanged", r.smoothedRssi, start.smoothedRssi);
  checkInt(id, "timer unchanged", (long)r.savedClock, (long)start.savedClock);
}

static unsigned long testClock = 10000;

static unsigned long nextClock() {
  testClock += 1000;
  return testClock;
}

// If we are in unit test mode do these checks
#ifdef TESTING
static void checkVars(const char* id, const full_state& r, const full_state& e, bool timerRestarts) {
  checkState(id, r, e.state);
  checkStr(id, (String("target is ") + (e.target.length() ? e.target : "blank")).c_str(), r.target, e.target);
  checkInt(id, e.mode ? "mode is WiFi" : "mode is BLE", r.mode, e.mode);
  checkInt(id, (String("rssi is ") + e.rssi).c_str(), r.rssi, e.rssi);
  checkInt(id, (String("smoothedRssi is ") + e.smoothedRssi).c_str(), r.smoothedRssi, e.smoothedRssi);
  if (timerRestarts) {
    checkClockRestarted(id, r);
  } else {
    checkInt(id, "timer unchanged", (long)r.savedClock, (long)e.savedClock);
  }
}

static void checkNoScan(const char* id) {
  checkInt(id, "no scan asked for", testScanCalls, 0);
}

static void checkListScan(const char* id, bool wifi) {
  checkInt(id, "one scan asked for", testScanCalls, 1);
  checkStr(id, "scan builds a new list", testScanTarget, "");
  checkInt(id, wifi ? "scan is WiFi" : "scan is BLE", testScanWifi, wifi);
}

static void checkTargetScan(const char* id, const String& target, bool wifi) {
  checkInt(id, "one scan asked for", testScanCalls, 1);
  checkStr(id, "scan is for the target", testScanTarget, target);
  checkInt(id, wifi ? "scan is WiFi" : "scan is BLE", testScanWifi, wifi);
}

static void checkScreen(const char* id, const String& text) {
  checkStr(id, "screen text", testDisplayText, text);
}

static void checkNoScreen(const char* id) {
  checkInt(id, "screen not changed", testDisplayCalls, 0);
}

static void checkLightAndTone(const char* id, int level) {
  checkInt(id, (String("light set to ") + level).c_str(), testLedLevel, level);
  checkInt(id, (String("tone set to ") + level).c_str(), testBuzzerLevel, level);
}

static void checkNoLightOrTone(const char* id) {
  checkInt(id, "light not changed", testLedCalls, 0);
  checkInt(id, "tone not changed", testBuzzerCalls, 0);
}

static void checkNoOutputs(const char* id) {
  checkNoScan(id);
  checkNoScreen(id);
  checkNoLightOrTone(id);
}
#endif

#endif
