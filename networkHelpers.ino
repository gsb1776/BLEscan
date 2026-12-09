// Include I2C protocol packages
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
// Necessary scanning packages
#include <ArduinoBLE.h>
#include <WiFiS3.h>
#include "BLEscan.h"
#include "WDT.h"

// Shut down BLE processes
void stopBLE() {
  BLE.stopScan(); // stop any running scan first
  BLE.end();  // shut down the HCI link to the ESP32
  delay(200);
}

// To store scan outputs
String deviceList[MAX_DEVICES];
int deviceRSSI[MAX_DEVICES];
unsigned long deviceLastSeen[MAX_DEVICES];
// This will grow up to our max of 32 (defined in BLEscan.h)
int deviceCount = 0;

// Helper to return index id or -1
static int findDevice(const String& id) {
  for (int i = 0; i < deviceCount; i++) {
    if (deviceList[i] == id) return i;
  }
  return -1;
}

// Helper to update our device list and associated RSSI/last seen lists
void updateList(String id, int rssi, unsigned long t) {
  if (id.length() == 0) return;

  int idx = findDevice(id);
  if (idx >= 0) {
    if (rssi != 0) {
      deviceRSSI[idx] = rssi;
      deviceLastSeen[idx] = t;
    }
    return;
  }

  if (deviceCount >= MAX_DEVICES) return;   // full: drop new entries only

  deviceList[deviceCount] = id;
  deviceRSSI[deviceCount]  = rssi;
  deviceLastSeen[deviceCount] = t;
  deviceCount++;
}

// Helper to wipe our lists for when we switch modes and rediscover
void clearDeviceLists() {
    deviceCount = 0;

    // Since max devices is fixed this is quite simple
    for (int i = 0; i < MAX_DEVICES; i++) {
        deviceList[i] = "";
        deviceRSSI[i] = 0;
        deviceLastSeen[i] = 0;
    }

    selected = 0;
}

// Core BLE function
// If target is "", it builds new list
// Otherwise it catches latest advertised packet and returns RSSI if it matches target
int updateBLE(String target) {
  // Determine if we are in list population or target mode
  bool listMode = (target.length() == 0);

  if (listMode) {
    clearDeviceLists();
    // How long we do our discovery for
    const unsigned long SCAN_WINDOW_MS = 5000;

    Serial.println("[BLE] Starting discovery...");
    // Previously stopScan was done here, this can introduce latency though
    // BLE.stopScan();
    // BLE.scan(true); is broken on our Arduinos so we need to use false as a workaround
    BLE.scan(false);

    unsigned long start = millis();
    while (millis() - start < SCAN_WINDOW_MS) {
      // Pet watchdog every loop since otherwise this 5 second process almost exceeds it
      WDT.refresh();
      // Update any button twists and encoder turns that occured inside loop
      updateTarget();

      // Try to catch available devices
      BLEDevice d = BLE.available();
      if (!d) continue;

      // Grab mac address and update our list
      String mac = String(d.address());
      mac.toLowerCase();
      updateList(mac, d.rssi(), millis());
    }

    Serial.print("[BLE] Discovery complete. Devices: ");
    Serial.println(deviceCount);

    // Scan is deliberately left running for target mode
    return (deviceCount > 0) ? deviceRSSI[0] : 0;
  }

  // ---- Target mode: scan is already running from list mode ----
  target.toLowerCase();

  // Need to limit packet draining, otherwise we get overflows
  const int MAX_PACKETS_PER_CALL = 8;
  const unsigned long DRAIN_BUDGET_MS = 50;
  unsigned long drainStart = millis();

  // Drain queued packets. Only update devices already in the list, so the
  // list (and the knob's wraparound range) never grows mid-tracking.
  for (int n = 0; n < MAX_PACKETS_PER_CALL && millis() - drainStart < DRAIN_BUDGET_MS; n++) {
    // Refresh before and after BLE available scan since this can take a bit
    WDT.refresh();
    // Catch packets at this instant
    // This is why scanning can take a while, in populated area odds of getting packet we need are low
    BLEDevice d = BLE.available();
    if (!d) break;
    WDT.refresh();

    String mac = String(d.address());
    mac.toLowerCase();

    // Update our values if we found device
    int idx = findDevice(mac);
    if (idx >= 0) {
      deviceRSSI[idx] = d.rssi();
      deviceLastSeen[idx] = millis();
    }
  }

  int idx = findDevice(target);
  if (idx < 0) return 0;

  // Return RSSI we pull from the list
  // Notably, even if we didn't find the target we still pull last value
  // That way we can show when that value was seen and it doesn't just go blank
  return deviceRSSI[idx];
}

// -1 if not in the list
long lastUpdateTime(String target) {
  int i = findDevice(target);
  return (i >= 0) ? (long)deviceLastSeen[i] : -1;
}

// 0 if not in the list
int lastUpdateRSSI(String target) {
  int i = findDevice(target);
  return (i >= 0) ? deviceRSSI[i] : 0;
}

// Core wifi update functionality
// Same deal as BLE, if target is "" we populate list
// Otherwise we scan networks and try to find our device
int updateWifi(String target) {
  bool listMode = (target.length() == 0);
  

  // Target mode: scan at most once per WIFI_GAP_MS, hold the last reading in between
  static unsigned long lastScanEnd = 0;
  const unsigned long WIFI_GAP_MS = 1000;

  // Cut any ongoing BLE scan since that occupies ESP32 board
  BLE.stopScan();

  // We want to limit how much we scan for wifi due to crashing
  // If we scanned too recently just use stored values
  if (!listMode && lastScanEnd != 0 && millis() - lastScanEnd < WIFI_GAP_MS) {
    int i = findDevice(target);
    return (i >= 0) ? deviceRSSI[i] : 0;
  }

  // Wipe our list before repopulating (BLE to Wifi change case)
  if (listMode) clearDeviceLists();

  Serial.println("[WiFi] scanning...");
  // Refresh WDT before scan since it takes 2 seconds on average but can be longer
  WDT.refresh();
  unsigned long t0 = millis();
  int n = WiFi.scanNetworks();  // blocking function
  lastScanEnd = millis();
  Serial.print("[WiFi] scan took "); Serial.print(millis() - t0); Serial.println(" ms");
  WDT.refresh();
  Serial.print("[WiFi] scan done, n=");
  Serial.println(n);

  if (n < 0) n = 0;
  unsigned long now = millis();

  // Knob moved during the blocking scan: result is stale, caller will rescan
  if (!listMode && rotaryChanged) return 0;

  // Several routers can share an SSID: keep the strongest from this scan.
  // List mode adds new networks; target mode only refreshes ones already listed.
  for (int i = 0; i < n; i++) {
    String ssid = String(WiFi.SSID(i));
    if (ssid.length() == 0) continue; // hidden network, no ID
    int rssi = WiFi.RSSI(i);
    int idx = findDevice(ssid);
    // Add each new router to our list
    if (idx < 0) {
      if (listMode) updateList(ssid, rssi, now);
    } else if (deviceLastSeen[idx] != now || rssi > deviceRSSI[idx]) {
      // Or if seen update the values for it
      deviceRSSI[idx] = rssi;
      deviceLastSeen[idx] = now;
    }
  }

  if (listMode) return (deviceCount > 0) ? deviceRSSI[0] : 0;

  int idx = findDevice(target);
  return (idx >= 0) ? deviceRSSI[idx] : 0;  // missed scan: hold the last reading
}

// Smooth found RSSI vals
// This whole function is just math to smooth jitter and constrain to a 0-100 scale
int updateRssi(int rssi) {
  static float smooth = 0;  // running smoothed dBm, 0 = no history
  static unsigned long lastT = 0;
  static int lastSelected = -1;

  if (rssi == 0) {  // 0 = not found: drop history so we restart cleanly
    smooth = 0;
    return 0;
  }

  unsigned long now = millis();

  if (smooth == 0 || selected != lastSelected) {
    smooth = rssi;  // first reading or new target: start from the raw value
  } else {
    // This section normalizes the RSSI
    float err = rssi - smooth;
    float absErr = fabsf(err);

    // Time constants in ms: small errors are mostly jitter, so smooth them heavily;
    // big errors mean the target (or you) actually moved, so follow quickly.
    const float tauSlow = mode ? 2000.0f : 1000.0f;   // used when |err| <= JITTER_DB
    const float tauFast = mode ? 400.0f  : 150.0f;    // used when |err| >= MOVE_DB
    const float JITTER_DB = 2.0f;
    const float MOVE_DB   = 10.0f;

    float t = constrain((absErr - JITTER_DB) / (MOVE_DB - JITTER_DB), 0.0f, 1.0f);
    float tau = tauSlow + (tauFast - tauSlow) * t;    // blend between slow and fast

    float dt = (float)(now - lastT);
    smooth += err * dt / (tau + dt);
  }
  lastSelected = selected;
  lastT = now;

  // Scale dBm to 0-100. A less negative RSSI = stronger signal.
  const float weak   = -80.0f;  // at or below this = 0
  const float strong = -20.0f;  // at or above this = 100
  const float CURVE  = 2.0f;  // 1.0 = linear; higher pushes mid-range scores lower

  float x = constrain((smooth - weak) / (strong - weak), 0.0f, 1.0f); // 0.0 to 1.0, linear
  return (int)lroundf(powf(x, CURVE) * 100.0f);
}

// Wrapper to direct to either wifi or BLE scan
#ifndef TESTING
int scanForTarget(String target, bool wifi) {
  if (wifi) {
    return updateWifi(target);
  } else {
    return updateBLE(target);
  }
}
#else
// test double for testing
int testScanCalls = 0;
String testScanTarget = "";
bool testScanWifi = false;
int scanForTarget(String target, bool wifi) {
  testScanCalls++;
  testScanTarget = target;
  testScanWifi = wifi;
  if (target.length() == 0) {
    clearDeviceLists();
    updateList(wifi ? "FAKE_WIFI_1" : "aa:00:00:00:00:01", -50, 1000);
    updateList(wifi ? "FAKE_WIFI_2" : "aa:00:00:00:00:02", -65, 1000);
    updateList(wifi ? "FAKE_WIFI_3" : "aa:00:00:00:00:03", -80, 1000);
    return deviceRSSI[0];
  }
  return lastUpdateRSSI(target);
}
#endif