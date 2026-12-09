#include "tests.h"

#if RUN_TESTS

#ifndef TESTING

#include <WDT.h>

static bool looksLikeMac(const String& s) {
  if (s.length() != 17) return false;
  for (int i = 0; i < 17; i++) {
    char c = s[i];
    if (i % 3 == 2) {
      if (c != ':') return false;
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

// test to check the watchdog restarts the board when the program stops petting it
static void testW1() {
  if (R_SYSTEM->RSTSR1_b.WDTRF) {
    R_SYSTEM->RSTSR1_b.WDTRF = 0;
    report(true, "W1", "board was restarted by the watchdog");
    return;
  }
  Serial.println("W1  watchdog set to 5.5 s and not petted, the board should restart now");
  WDT.begin(5500);
  for (int i = 0; i < 80; i++) delay(100);
  report(false, "W1", "board was restarted by the watchdog");
}

// test to check a WiFi list scan replaces the list with real, named, unique networks
static void testG1() {
  loadThree();
  int first = updateWifi("");
  report(deviceCount > 0, "G1", "at least one network found");
  report(deviceCount <= MAX_DEVICES, "G1", "at most 32 networks");
  checkInt("G1", "old entries are gone", lastUpdateTime(NET_A), -1);
  bool named = true, unique = true;
  for (int i = 0; i < deviceCount; i++) {
    if (deviceList[i].length() == 0) named = false;
    for (int j = i + 1; j < deviceCount; j++) {
      if (deviceList[i] == deviceList[j]) unique = false;
    }
  }
  report(named, "G1", "no blank (hidden) names");
  report(unique, "G1", "each name listed once");
  checkInt("G1", "returns the first network's RSSI", first, deviceCount > 0 ? deviceRSSI[0] : 0);
}

// test to check a WiFi target scan holds the last reading and adds no networks
static void testG2() {
  loadThree();
  delay(1100);
  checkInt("G2", "unheard target holds -60", updateWifi(NET_A), -60);
  checkInt("G2", "no new networks added", deviceCount, 3);
}

// test to check a second WiFi scan within 1 second reuses the last reading
static void testG3() {
  loadThree();
  unsigned long start = millis();
  int r = updateWifi(NET_B);
  unsigned long took = millis() - start;
  checkInt("G3", "returns B's stored -70", r, -70);
  report(took < 500, "G3", "returns right away with no new scan");
}

// test to check a knob turn during a WiFi scan throws that reading away
static void testG4() {
  loadThree();
  delay(1100);
  rotaryChanged = true;
  int r = updateWifi(NET_A);
  rotaryChanged = false;
  checkInt("G4", "reading is 0 when the knob turned", r, 0);
}

// test to check a WiFi target scan gives 0 for a network not in the list
static void testG5() {
  loadThree();
  checkInt("G5", "missing network gives 0", updateWifi("UT_MISSING"), 0);
}

// test to check a Bluetooth target scan holds a listed reading and ignores case
static void testG6() {
  clearDeviceLists();
  updateList("ut:ble:aa", -65, 1000);
  checkInt("G6", "unheard listed device holds -65", updateBLE("ut:ble:aa"), -65);
  checkInt("G6", "uppercase address still finds it", updateBLE("UT:BLE:AA"), -65);
  checkInt("G6", "device not in the list gives 0", updateBLE("ut:ble:bb"), 0);
  checkInt("G6", "no new devices added", deviceCount, 1);
}

// test to check a Bluetooth list scan replaces the list with real lowercase addresses
static void testG7() {
  loadThree();
  updateBLE("");
  report(deviceCount > 0, "G7", "at least one device found");
  report(deviceCount <= MAX_DEVICES, "G7", "at most 32 devices");
  checkInt("G7", "old entries are gone", lastUpdateTime(NET_A), -1);
  bool macs = true;
  for (int i = 0; i < deviceCount; i++) {
    if (!looksLikeMac(deviceList[i])) macs = false;
  }
  report(macs, "G7", "every entry is a lowercase address like 1a:2b:3c:4d:5e:6f");
}

// test to check scanForTarget sends WiFi mode to the WiFi scanner and BLE mode to the Bluetooth scanner
static void testG8() {
  clearDeviceLists();
  updateList("ut:ble:aa", -65, 1000);
  checkInt("G8", "BLE mode finds an uppercase address", scanForTarget("UT:BLE:AA", false), -65);
  checkInt("G8", "WiFi mode treats names as case sensitive", scanForTarget("UT:BLE:AA", true), 0);
  checkInt("G8", "WiFi mode finds the exact name", scanForTarget("ut:ble:aa", true), -65);
}

// test to check use case 1, tracking a Bluetooth device picked from a real scan
static void testH1() {
  clearDeviceLists();
  full_state s = makeState(s_IDLE, "", false, 0, 0, millis());
  full_state r = runStep(s, false, false, true, 0, millis());
  checkState("H1", r, s_BROWSE);
  report(deviceCount > 0, "H1", "at least one Bluetooth device found");
  report(looksLikeMac(r.target), "H1", "target is a Bluetooth address");
  s = r;
  checkNothingChanged("H1", runStep(s, false, false, false, 0, s.savedClock + 2999), s);
  r = runStep(s, false, false, false, 0, s.savedClock + 3000);
  checkState("H1", r, s_SCAN_CALC);
  checkStr("H1", "target kept", r.target, s.target);
  checkInt("H1", "rssi is the device's latest reading", r.rssi, lastUpdateRSSI(r.target));
  report(r.rssi < 0, "H1", "rssi is a real reading (below 0 dBm)");
  s = r;
  r = runStep(s, false, false, false, 0, millis());
  checkState("H1", r, s_SCAN_CALC);
  checkInt("H1", "smoothedRssi comes from the new reading", r.smoothedRssi, smoothRssi(r.rssi, s.smoothedRssi));
  s = r;
  checkNothingChanged("H1", runStep(s, false, true, false, 0, millis()), s);
}

// test to check use case 2, finding and tracking a WiFi network from a real scan
static void testH2() {
  clearDeviceLists();
  full_state s = makeState(s_IDLE, "", true, 0, 0, millis());
  full_state r = runStep(s, false, false, true, 0, millis());
  checkState("H2", r, s_BROWSE);
  report(deviceCount > 0, "H2", "at least one network found");
  checkStr("H2", "target is the first network", r.target, deviceAt(0));
  s = r;
  r = runStep(s, false, false, false, 0, s.savedClock + 3000);
  checkState("H2", r, s_SCAN_CALC);
  checkInt("H2", "rssi is the network's latest reading", r.rssi, lastUpdateRSSI(r.target));
  report(r.rssi < 0, "H2", "rssi is a real reading (below 0 dBm)");
  s = r;
  r = runStep(s, false, false, false, 0, millis());
  checkState("H2", r, s_SCAN_CALC);
  checkInt("H2", "smoothedRssi comes from the new reading", r.smoothedRssi, smoothRssi(r.rssi, s.smoothedRssi));
  s = r;
  checkNothingChanged("H2", runStep(s, false, true, false, 0, millis()), s);
}

// test to check use case 3, switching from the WiFi list to the Bluetooth list
static void testH3() {
  updateWifi("");
  report(deviceCount > 0, "H3", "WiFi list has networks");
  String wifiName = deviceAt(0);
  full_state s = makeState(s_BROWSE, wifiName, true, 0, 0, millis());
  full_state r = runStep(s, true, false, false, 0, nextClock());
  checkState("H3", r, s_UPDATE);
  checkInt("H3", "mode becomes Bluetooth (0)", r.mode, 0);
  s = r;
  checkNothingChanged("H3", runStep(s, false, false, false, 0, s.savedClock + 2999), s);
  r = runStep(s, false, false, false, 0, s.savedClock + 3000);
  checkState("H3", r, s_BROWSE);
  report(deviceCount > 0, "H3", "at least one Bluetooth device found");
  checkInt("H3", "WiFi network is gone from the list", lastUpdateTime(wifiName), -1);
  bool macs = true;
  for (int i = 0; i < deviceCount; i++) {
    if (!looksLikeMac(deviceList[i])) macs = false;
  }
  report(macs, "H3", "every entry is a Bluetooth address");
  checkStr("H3", "target is the first device", r.target, deviceAt(0));
}

#endif

#endif
