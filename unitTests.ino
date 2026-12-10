#include "tests.h"

#if RUN_TESTS

#ifdef TESTING

static const char* LONG_NAME = "UT_LONG_NAME_ABCDEFGHIJKLMNOP";

static void loadFive() {
  clearDeviceLists();
  updateList(NET_A, -60, 1);
  updateList(NET_B, -60, 1);
  updateList(NET_C, -60, 1);
  updateList(NET_D, -60, 1);
  updateList(NET_E, -60, 1);
}

static String numbered(int i) {
  char buf[12];
  snprintf(buf, sizeof(buf), "DEV_%02d", i);
  return String(buf);
}

static void turnKnobTo(int counts) {
  rotaryCounter = counts;
  rotaryChanged = true;
  buttonPending = false;
  updateTarget();
}

static void printCase(const char* id, fsm_state st, bool b, bool m, bool k, unsigned long wait) {
  Serial.print("        ");
  Serial.print(id);
  Serial.print(" broke in ");
  Serial.print(stateName(st));
  Serial.print(" button=");
  Serial.print(b);
  Serial.print(" moved=");
  Serial.print(m);
  Serial.print(" knob=");
  Serial.print(k);
  Serial.print(" wait=");
  Serial.println(wait);
}

// checks that picking a device by knob position wraps around at both ends of the list
static void testA1() {
  loadThree();
  checkStr("A1", "position 0 is A", deviceAt(0), NET_A);
  checkStr("A1", "position 2 is C", deviceAt(2), NET_C);
  checkStr("A1", "position 3 wraps to A", deviceAt(3), NET_A);
  checkStr("A1", "position -1 wraps to C", deviceAt(-1), NET_C);
  checkStr("A1", "position -4 wraps to C", deviceAt(-4), NET_C);
  clearDeviceLists();
  checkStr("A1", "empty list gives a blank name", deviceAt(5), "");
}

// checks that a scan adds new devices to the list and updates ones already in it
static void testA2() {
  clearDeviceLists();
  updateList(NET_A, -60, 100);
  checkInt("A2", "new device is added", deviceCount, 1);
  updateList(NET_A, -50, 200);
  checkInt("A2", "same device is not added twice", deviceCount, 1);
  checkInt("A2", "same device gets its RSSI refreshed", lastUpdateRSSI(NET_A), -50);
  checkInt("A2", "same device gets its time refreshed", lastUpdateTime(NET_A), 200);
  updateList(NET_A, 0, 300);
  checkInt("A2", "a 0 reading keeps the old RSSI", lastUpdateRSSI(NET_A), -50);
  checkInt("A2", "a 0 reading keeps the old time", lastUpdateTime(NET_A), 200);
  updateList("", -40, 400);
  checkInt("A2", "blank name is ignored", deviceCount, 1);
  updateList(NET_B, -70, 500);
  checkStr("A2", "second device goes in slot 1", deviceList[1], NET_B);
}

// checks that the device list stops at 32 devices without overwriting any
static void testA3() {
  clearDeviceLists();
  for (int i = 0; i < MAX_DEVICES; i++) updateList(numbered(i), -50 - i, 1000);
  checkInt("A3", "32 devices fill the list", deviceCount, MAX_DEVICES);
  updateList(numbered(32), -40, 2000);
  checkInt("A3", "33rd device is dropped", deviceCount, MAX_DEVICES);
  checkInt("A3", "33rd device is not stored", lastUpdateTime(numbered(32)), -1);
  checkStr("A3", "last slot still holds device 31", deviceList[MAX_DEVICES - 1], numbered(31));
  updateList(numbered(5), -42, 3000);
  checkInt("A3", "listed device still refreshes when full", lastUpdateRSSI(numbered(5)), -42);
  for (int i = 33; i < 100; i++) updateList(numbered(i), -45, 4000);
  checkInt("A3", "100 devices still gives 32", deviceCount, MAX_DEVICES);
}

// checks that clearing the device list empties it and resets the selection
static void testA4() {
  loadThree();
  selected = 2;
  clearDeviceLists();
  checkInt("A4", "count is 0", deviceCount, 0);
  checkStr("A4", "slot 0 name is blank", deviceList[0], "");
  checkStr("A4", "slot 2 name is blank", deviceList[2], "");
  checkInt("A4", "slot 0 RSSI is 0", deviceRSSI[0], 0);
  checkInt("A4", "slot 0 time is 0", (long)deviceLastSeen[0], 0);
  checkInt("A4", "selected is 0", selected, 0);
}

// checks the last seen signal and time for devices in the list and not in it
static void testA5() {
  loadThree();
  checkInt("A5", "RSSI of B is -70", lastUpdateRSSI(NET_B), -70);
  checkInt("A5", "time of B is 1000", lastUpdateTime(NET_B), 1000);
  checkInt("A5", "RSSI of a missing device is 0", lastUpdateRSSI("UT_MISSING"), 0);
  checkInt("A5", "time of a missing device is -1", lastUpdateTime("UT_MISSING"), -1);
  checkInt("A5", "names are case sensitive", lastUpdateRSSI("ut_net_b"), 0);
}

// checks that one knob click moves the selection by exactly one device
static void testB1() {
  loadThree();
  turnKnobTo(4);
  checkInt("B1", "4 counts selects device 1", selected, 1);
  checkInt("B1", "knob flag is cleared", rotaryChanged, 0);
  turnKnobTo(8);
  checkInt("B1", "8 counts selects device 2", selected, 2);
  turnKnobTo(12);
  checkInt("B1", "12 counts wraps to device 0", selected, 0);
  turnKnobTo(-4);
  checkInt("B1", "-4 counts wraps to device 2", selected, 2);
  turnKnobTo(2);
  checkInt("B1", "half a click (2 counts) still selects device 0", selected, 0);
  clearDeviceLists();
  turnKnobTo(4);
  checkInt("B1", "empty list keeps selection at 0", selected, 0);
  rotaryCounter = 0;
  rotaryChanged = false;
  selected = 0;
}

// checks that the button ignores 10 ms of switch bounce
static void testB2() {
  bool savedMode = mode;
  rotaryChanged = false;
  buttonPending = true;
  buttonEdgeTime = millis();
  updateTarget();
  checkInt("B2", "flag still up right after the press", buttonPending, 1);
  delay(15);
  updateTarget();
  checkInt("B2", "flag cleared 15 ms later", buttonPending, 0);
  mode = savedMode;
  buttonDown = false;
}

// checks that signal strength is converted to a 0 to 100 level and capped at both ends
static void testC1() {
  checkInt("C1", "0 (not found) gives 0", smoothRssi(0, 0), 0);
  checkInt("C1", "-70 gives 0", smoothRssi(-70, 0), 0);
  checkInt("C1", "-90 clamps to 0", smoothRssi(-90, 0), 0);
  checkInt("C1", "-60 gives 50", smoothRssi(-60, 0), 50);
  checkInt("C1", "-50 gives 100", smoothRssi(-50, 0), 100);
  checkInt("C1", "-30 clamps to 100", smoothRssi(-30, 0), 100);
}

// checks that the smoothed signal moves a quarter of the way toward each new reading
static void testC2() {
  checkInt("C2", "50 then -50 gives 63", smoothRssi(-50, 50), 63);
  checkInt("C2", "50 then -70 gives 38", smoothRssi(-70, 50), 38);
  checkInt("C2", "50 then -60 stays 50", smoothRssi(-60, 50), 50);
  checkInt("C2", "80 then 0 drops to 0", smoothRssi(0, 80), 0);
}

// checks that the light and tone level follows a curve from -80 to -20 dBm
static void testC3() {
  selected = 0;
  checkInt("C3", "0 gives 0", updateRssi(0), 0);
  checkInt("C3", "-80 gives 0", updateRssi(-80), 0);
  updateRssi(0);
  checkInt("C3", "-50 gives 25", updateRssi(-50), 25);
  updateRssi(0);
  checkInt("C3", "-20 gives 100", updateRssi(-20), 100);
  updateRssi(0);
  checkInt("C3", "-100 clamps to 0", updateRssi(-100), 0);
  updateRssi(0);
  checkInt("C3", "-10 clamps to 100", updateRssi(-10), 100);
  updateRssi(0);
}

// checks that a steady signal keeps a steady level and a lost signal drops it to 0
static void testC4() {
  selected = 0;
  updateRssi(0);
  bool steady = true;
  for (int i = 0; i < 5; i++) {
    if (updateRssi(-60) != 11) steady = false;
  }
  report(steady, "C4", "steady -60 gives 11 every time");
  checkInt("C4", "0 gives 0", updateRssi(0), 0);
  checkInt("C4", "after 0, -20 starts fresh at 100", updateRssi(-20), 100);
  updateRssi(0);
}

// checks that picking a new target starts the signal level over
static void testC5() {
  selected = 0;
  updateRssi(0);
  updateRssi(-60);
  selected = 1;
  checkInt("C5", "new target at -20 gives 100 right away", updateRssi(-20), 100);
  selected = 0;
  updateRssi(0);
}

// checks that the level catches up to a big signal change after 2 seconds
static void testC6() {
  selected = 0;
  mode = false;
  updateRssi(0);
  updateRssi(-60);
  delay(2000);
  checkRange("C6", "-60 then -20 two seconds later gives about 91", updateRssi(-20), 85, 95);
  updateRssi(0);
}

// checks that the device list screen shows 4 rows with an arrow on the selected one
static void testD1() {
  loadFive();
  checkStr("D1", "position 0 shows A to D", deviceListScreen(0),
           String(">") + NET_A + "\n " + NET_B + "\n " + NET_C + "\n " + NET_D + "\n");
  checkStr("D1", "position 4 shows E, A, B, C", deviceListScreen(4),
           String(">") + NET_E + "\n " + NET_A + "\n " + NET_B + "\n " + NET_C + "\n");
}

// checks that the device list screen wraps when scrolling backward past the top
static void testD2() {
  loadFive();
  checkStr("D2", "position -1 shows E, A, B, C", deviceListScreen(-1),
           String(">") + NET_E + "\n " + NET_A + "\n " + NET_B + "\n " + NET_C + "\n");
}

// checks that the device list screen only shows as many rows as there are devices
static void testD3() {
  clearDeviceLists();
  updateList(NET_A, -60, 1);
  updateList(NET_B, -60, 1);
  checkStr("D3", "2 devices show 2 rows", deviceListScreen(0),
           String(">") + NET_A + "\n " + NET_B + "\n");
}

// checks that long device names are cut to fit on the device list screen
static void testD4() {
  clearDeviceLists();
  updateList(LONG_NAME, -60, 1);
  checkStr("D4", "long name cut to 19", deviceListScreen(0),
           String(">") + String(LONG_NAME).substring(0, 19) + "\n");
}

// checks that an empty list shows No devices found
static void testD5() {
  clearDeviceLists();
  checkStr("D5", "empty list message", deviceListScreen(0), "No devices found");
}

// checks that the searching screen shows the target name on the second line
static void testD6() {
  checkStr("D6", "short name", searchingScreen(NET_A), String("Searching for: \n") + NET_A);
  checkStr("D6", "long name cut to 20", searchingScreen(LONG_NAME),
           String("Searching for: \n") + String(LONG_NAME).substring(0, 20));
  checkStr("D6", "blank name", searchingScreen(""), "Searching for: \n");
}

static const char* FAKE_W1 = "FAKE_WIFI_1";
static const char* FAKE_W2 = "FAKE_WIFI_2";
static const char* FAKE_W3 = "FAKE_WIFI_3";
static const char* FAKE_B1 = "aa:00:00:00:00:01";
static const char* FAKE_B2 = "aa:00:00:00:00:02";
static const char* FAKE_B3 = "aa:00:00:00:00:03";

static const char* WIFI_SCREEN = "Scan mode:\nWiFi";
static const char* BLE_SCREEN = "Scan mode:\nBLE";

static String listScreen(const char* a, const char* b, const char* c) {
  return String(">") + a + "\n " + b + "\n " + c + "\n";
}

static void checkModeOutputs(const char* id, bool wifi) {
  checkNoScan(id);
  checkLightAndTone(id, 0);
  checkScreen(id, wifi ? WIFI_SCREEN : BLE_SCREEN);
}

// checks that Idle stays in Idle when nothing happens
static void testE1() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
  checkNothingChanged("E1", runStep(s, false, false, false, 0, t), s);
  checkNoOutputs("E1");
}

// checks that pressing the button in Idle does nothing
static void testE2() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
  checkNothingChanged("E2", runStep(s, true, false, false, 0, t), s);
  checkNoOutputs("E2");
}

// checks that moving the device in Idle does nothing
static void testE3() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
  checkNothingChanged("E3", runStep(s, false, true, false, 0, t), s);
  checkNoOutputs("E3");
}

// checks that Idle has no timer and stays in Idle after 5 seconds
static void testE4() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 5000);
  checkNothingChanged("E4", runStep(s, false, false, false, 0, t), s);
  checkNoOutputs("E4");
}

// checks that turning the knob in Idle scans for devices and opens the device list
static void testE5() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
  full_state r = runStep(s, false, false, true, 1, t);
  checkVars("E5", r, makeState(s_BROWSE, FAKE_W2, true, 0, 0, 0), true);
  checkListScan("E5", true);
  checkScreen("E5", listScreen(FAKE_W2, FAKE_W3, FAKE_W1));
  checkNoLightOrTone("E5");
}

// checks that turning the knob and pressing the button together in Idle still opens the device list
static void testE6() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
  full_state r = runStep(s, true, false, true, 0, t);
  checkVars("E6", r, makeState(s_BROWSE, FAKE_W1, true, 0, 0, 0), true);
  checkListScan("E6", true);
  checkScreen("E6", listScreen(FAKE_W1, FAKE_W2, FAKE_W3));
  checkNoLightOrTone("E6");
}

// checks that turning the knob in Browse picks a new target and updates the screen within 500 ms
static void testE7() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, false, true, 1, t);
  checkVars("E7", r, makeState(s_BROWSE, NET_B, true, 0, 0, 0), true);
  checkNoScan("E7");
  checkScreen("E7", listScreen(NET_B, NET_C, NET_A));
  checkNoLightOrTone("E7");
  report(stepAfter - stepBefore < 500, "E7", "finishes within 500 ms");
}

// checks that turning back to the same target in Browse keeps its signal readings
static void testE8() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, false, true, 3, t);
  checkVars("E8", r, makeState(s_BROWSE, NET_A, true, -60, 50, 0), true);
  checkNoScan("E8");
  checkScreen("E8", listScreen(NET_A, NET_B, NET_C));
  checkNoLightOrTone("E8");
}

// checks that a knob turn in Browse restarts the 3 second timer instead of starting a scan
static void testE9() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 5000);
  full_state r = runStep(s, false, false, true, 1, t);
  checkVars("E9", r, makeState(s_BROWSE, NET_B, true, 0, 0, 0), true);
  checkNoScan("E9");
  checkScreen("E9", listScreen(NET_B, NET_C, NET_A));
  checkNoLightOrTone("E9");
}

// checks that Browse does not start scanning at 2999 ms
static void testE10() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, 0, 0, t - 2999);
  checkNothingChanged("E10", runStep(s, false, false, false, 0, t), s);
  checkNoOutputs("E10");
}

// checks that moving the device in Browse does nothing
static void testE11() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, 0, 0, t - 2999);
  checkNothingChanged("E11", runStep(s, false, true, false, 0, t), s);
  checkNoOutputs("E11");
}

// checks that Browse starts scanning for the target after 3 seconds
static void testE12() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, 0, 0, t - 3000);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E12", r, makeState(s_SCAN_CALC, NET_A, true, -60, 0, 0), true);
  checkTargetScan("E12", NET_A, true);
  checkScreen("E12", String("Searching for: \n") + NET_A);
  checkNoLightOrTone("E12");
}

// checks that Browse starts scanning after 3 seconds even if the device is moving
static void testE13() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, 0, 0, t - 3000);
  full_state r = runStep(s, false, true, false, 0, t);
  checkVars("E13", r, makeState(s_SCAN_CALC, NET_A, true, -60, 0, 0), true);
  checkTargetScan("E13", NET_A, true);
  checkScreen("E13", String("Searching for: \n") + NET_A);
  checkNoLightOrTone("E13");
}

// checks that pressing the button in Browse switches WiFi to BLE and opens the mode screen
static void testE14() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, true, false, false, 0, t);
  checkVars("E14", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E14", false);
}

// checks that the button wins over a knob turn in Browse
static void testE15() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, true, false, true, 2, t);
  checkVars("E15", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E15", false);
}

// checks that the button wins over the 3 second timer in Browse
static void testE16() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - 5000);
  full_state r = runStep(s, true, false, false, 0, t);
  checkVars("E16", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E16", false);
}

// checks that pressing the button again on the mode screen switches the mode back
static full_state testE17() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, false, 0, 0, t - 500);
  full_state r = runStep(s, true, false, false, 0, t);
  checkVars("E17", r, makeState(s_UPDATE, NET_A, true, 0, 0, 0), true);
  checkModeOutputs("E17", true);
  return r;
}

// checks that a second button press within 200 ms is ignored
static void testE18(const full_state& afterE17) {
  full_state r = runStep(afterE17, true, false, false, 0, testClock + 100);
  checkNothingChanged("E18", r, afterE17);
  checkNoOutputs("E18");
}

// checks that the button wins over a knob turn on the mode screen
static void testE19() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, true, 0, 0, t - 500);
  full_state r = runStep(s, true, false, true, 1, t);
  checkVars("E19", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E19", false);
}

// checks that the mode screen does not leave at 2999 ms
static void testE20() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, true, 0, 0, t - 2999);
  checkNothingChanged("E20", runStep(s, false, false, false, 0, t), s);
  checkNoOutputs("E20");
}

// checks that moving the device on the mode screen does nothing
static void testE21() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, true, 0, 0, t - 2999);
  checkNothingChanged("E21", runStep(s, false, true, false, 0, t), s);
  checkNoOutputs("E21");
}

// checks that the mode screen scans for WiFi networks and opens the list after 3 seconds
static void testE22() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, true, 0, 0, t - 3000);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E22", r, makeState(s_BROWSE, FAKE_W1, true, 0, 0, 0), true);
  checkListScan("E22", true);
  checkScreen("E22", listScreen(FAKE_W1, FAKE_W2, FAKE_W3));
  checkNoLightOrTone("E22");
}

// checks that a knob turn on the mode screen skips the wait and opens the BLE list
static void testE23() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_UPDATE, NET_A, false, 0, 0, t - 500);
  full_state r = runStep(s, false, false, true, 1, t);
  checkVars("E23", r, makeState(s_BROWSE, FAKE_B2, false, 0, 0, 0), true);
  checkListScan("E23", false);
  checkScreen("E23", listScreen(FAKE_B2, FAKE_B3, FAKE_B1));
  checkNoLightOrTone("E23");
}

// checks that holding still while tracking scans again and smooths the reading
static void testE24() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, 0, 0, t - 500);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E24", r, makeState(s_SCAN_CALC, NET_A, true, -60, 50, 0), true);
  checkTargetScan("E24", NET_A, true);
  checkNoScreen("E24");
  checkNoLightOrTone("E24");
}

// checks that a steady signal while tracking keeps the smoothed reading steady
static void testE25() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E25", r, makeState(s_SCAN_CALC, NET_A, true, -60, 50, 0), true);
  checkTargetScan("E25", NET_A, true);
  checkNoScreen("E25");
  checkNoLightOrTone("E25");
}

// checks that losing the target while tracking drops its readings to 0
static void testE26() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, "UT_MISSING", true, -60, 50, t - 500);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E26", r, makeState(s_SCAN_CALC, "UT_MISSING", true, 0, 0, 0), true);
  checkTargetScan("E26", "UT_MISSING", true);
  checkNoScreen("E26");
  checkNoLightOrTone("E26");
}

// checks that tracking has no timer and keeps scanning in BLE mode after 10 seconds
static void testE27() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, false, -60, 50, t - 10000);
  full_state r = runStep(s, false, false, false, 0, t);
  checkVars("E27", r, makeState(s_SCAN_CALC, NET_A, false, -60, 50, 0), true);
  checkTargetScan("E27", NET_A, false);
  checkNoScreen("E27");
  checkNoLightOrTone("E27");
}

// checks that moving while tracking updates the screen, light and tone without scanning
static void testE28() {
  loadThree(); unsigned long t = nextClock();
  selected = 0;
  updateRssi(0);
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, true, false, 0, t);
  checkNothingChanged("E28", r, s);
  checkNoScan("E28");
  String start = String("> ") + NET_A + "\nRSSI: -60 dBm\nLast Seen: ";
  String early = start + String((stepBefore - 1000) / 1000) + " s ago";
  String late = start + String((stepAfter - 1000) / 1000) + " s ago";
  checkScreen("E28", testDisplayText == late ? late : early);
  checkLightAndTone("E28", 11);
  updateRssi(0);
}

// checks that a knob turn while tracking turns off the light and tone and opens the device list within 500 ms
static void testE29() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, false, true, 2, t);
  checkVars("E29", r, makeState(s_BROWSE, NET_C, true, 0, 0, 0), true);
  checkNoScan("E29");
  checkLightAndTone("E29", 0);
  checkScreen("E29", listScreen(NET_C, NET_A, NET_B));
  report(stepAfter - stepBefore < 500, "E29", "finishes within 500 ms");
}

// checks that a knob turn wins over movement while tracking
static void testE30() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, false, true, true, 1, t);
  checkVars("E30", r, makeState(s_BROWSE, NET_B, true, 0, 0, 0), true);
  checkNoScan("E30");
  checkLightAndTone("E30", 0);
  checkScreen("E30", listScreen(NET_B, NET_C, NET_A));
}

// checks that pressing the button while tracking switches the mode and opens the mode screen
static void testE31() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, true, false, false, 0, t);
  checkVars("E31", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E31", false);
}

// checks that the button wins over a knob turn while tracking
static void testE32() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, true, false, true, 2, t);
  checkVars("E32", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E32", false);
}

// checks that the button wins over movement while tracking
static void testE33() {
  loadThree(); unsigned long t = nextClock();
  full_state s = makeState(s_SCAN_CALC, NET_A, true, -60, 50, t - 500);
  full_state r = runStep(s, true, true, false, 0, t);
  checkVars("E33", r, makeState(s_UPDATE, NET_A, false, 0, 0, 0), true);
  checkModeOutputs("E33", false);
}

// checks safety 1, Browse never starts scanning before 3 seconds for any combination of inputs
static void testF1() {
  const unsigned long waits[3] = {0, 1500, 2999};
  int bad = 0;
  for (int w = 0; w < 3; w++)
    for (int b = 0; b < 2; b++)
      for (int m = 0; m < 2; m++)
        for (int k = 0; k < 2; k++) {
          loadThree(); unsigned long t = nextClock();
          full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - waits[w]);
          if (runStep(s, b, m, k, 1, t).state == s_SCAN_CALC) {
            bad++;
            printCase("F1", s_BROWSE, b, m, k, waits[w]);
          }
        }
  checkInt("F1", "24 cases, none go to Scan", bad, 0);
}

// checks safety 2, only a button press can open the mode screen
static void testF2() {
  const fsm_state starts[3] = {s_IDLE, s_BROWSE, s_SCAN_CALC};
  const unsigned long waits[2] = {500, 5000};
  int bad = 0;
  for (int st = 0; st < 3; st++)
    for (int w = 0; w < 2; w++)
      for (int m = 0; m < 2; m++)
        for (int k = 0; k < 2; k++) {
          loadThree(); unsigned long t = nextClock();
          full_state s = makeState(starts[st], st == 0 ? "" : NET_A, true, -60, 50, t - waits[w]);
          if (runStep(s, false, m, k, 1, t).state == s_UPDATE) {
            bad++;
            printCase("F2", starts[st], false, m, k, waits[w]);
          }
        }
  checkInt("F2", "24 cases without the button, none go to Update mode", bad, 0);
}

// checks liveness 1, a knob turn in Idle always opens the device list
static void testF3() {
  int bad = 0;
  for (int b = 0; b < 2; b++)
    for (int m = 0; m < 2; m++) {
      loadThree(); unsigned long t = nextClock();
      full_state s = makeState(s_IDLE, "", true, 0, 0, t - 500);
      if (runStep(s, b, m, true, 0, t).state != s_BROWSE) {
        bad++;
        printCase("F3", s_IDLE, b, m, true, 500);
      }
    }
  checkInt("F3", "4 cases, all go to Browse", bad, 0);
}

// checks liveness 2, a target left alone for 3 seconds in Browse always gets scanned
static void testF4() {
  const unsigned long waits[2] = {3000, 10000};
  int bad = 0;
  for (int w = 0; w < 2; w++)
    for (int m = 0; m < 2; m++) {
      loadThree(); unsigned long t = nextClock();
      full_state s = makeState(s_BROWSE, NET_A, true, 0, 0, t - waits[w]);
      if (runStep(s, false, m, false, 0, t).state != s_SCAN_CALC) {
        bad++;
        printCase("F4", s_BROWSE, false, m, false, waits[w]);
      }
    }
  checkInt("F4", "4 cases, all go to Scan", bad, 0);
}

// checks liveness 3, a button press in Browse always opens the mode screen
static void testF5() {
  const unsigned long waits[2] = {500, 5000};
  int bad = 0;
  for (int w = 0; w < 2; w++)
    for (int m = 0; m < 2; m++)
      for (int k = 0; k < 2; k++) {
        loadThree(); unsigned long t = nextClock();
        full_state s = makeState(s_BROWSE, NET_A, true, -60, 50, t - waits[w]);
        if (runStep(s, true, m, k, 1, t).state != s_UPDATE) {
          bad++;
          printCase("F5", s_BROWSE, true, m, k, waits[w]);
        }
      }
  checkInt("F5", "8 cases, all go to Update mode", bad, 0);
}

#endif

static void printResult() {
  Serial.print("RESULT: ");
  Serial.print(checksRun - checksFailed);
  Serial.print(" of ");
  Serial.print(checksRun);
  Serial.print(" checks passed. ");
  if (checksFailed == 0) {
    Serial.println("ALL TESTS PASSED");
  } else {
    Serial.print("FAILED: ");
    Serial.println(failedIds);
  }
}

static void runAllTests() {
  Serial.begin(9600);
#ifndef TESTING
  initBLE();
#endif
  for (int i = 10; i > 0; i--) {
    Serial.print("Tests start in ");
    Serial.println(i);
    delay(1000);
  }

#ifdef TESTING
  Serial.println("\nUNIT TESTS (TESTING is on, so the state machine uses the test doubles)");
  Serial.println("\nA: device list");
  testA1(); testA2(); testA3(); testA4(); testA5();

  Serial.println("\nB: knob and button");
  testB1(); testB2();

  Serial.println("\nC: signal strength");
  testC1(); testC2(); testC3(); testC4(); testC5(); testC6();

  Serial.println("\nD: LCD screen text");
  testD1(); testD2(); testD3(); testD4(); testD5(); testD6();

  Serial.println("\nE: state machine");
  testE1(); testE2(); testE3(); testE4(); testE5(); testE6();
  testE7(); testE8(); testE9(); testE10(); testE11(); testE12(); testE13();
  testE14(); testE15(); testE16();
  full_state afterE17 = testE17();
  testE18(afterE17);
  testE19(); testE20(); testE21(); testE22(); testE23();
  testE24(); testE25(); testE26(); testE27(); testE28();
  testE29(); testE30(); testE31(); testE32(); testE33();

  Serial.println("\nF: safety and liveness rules");
  testF1(); testF2(); testF3(); testF4(); testF5();

#else
  Serial.println("\nINTEGRATION TESTS (TESTING is off, so everything is real)");
  Serial.println("\nW: watchdog (runs first because it restarts the board)");
  testW1();

  Serial.println("\nG: WiFi and Bluetooth scanners with real scans");
  testG1(); testG2(); testG3(); testG4(); testG5(); testG6(); testG7(); testG8();

  Serial.println("\nH: use cases from the sequence diagrams");
  testH1(); testH2(); testH3();
#endif

  updateBuzzer(0);
  updateLed(0);
  Serial.println();
  printResult();
}

extern "C" void early_start_freertos_on_header_inclusion();
extern "C" void early_start_freertos_on_header_inclusion() {
  runAllTests();
  while (true) {
    delay(10000);
    printResult();
  }
}

#endif
