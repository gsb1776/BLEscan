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
  BLE.stopScan();   // stop any running scan first
  BLE.end();        // shut down the HCI link to the ESP32
  delay(200);
}

// To store scan outputs
String deviceList[MAX_DEVICES];
int deviceRSSI[MAX_DEVICES];
unsigned long deviceLastSeen[MAX_DEVICES];
// Default is 32 devices, determines wraparound range
int deviceCount = 0;

// Legacy function for timeout
// const unsigned long STALE_MS = 8000;   // reading older than this counts as lost

// Helper to return index id or -1
static int findDevice(const String& id) {
  for (int i = 0; i < deviceCount; i++) {
    if (deviceList[i] == id) return i;
  }
  return -1;
}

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

  deviceList[deviceCount]     = id;
  deviceRSSI[deviceCount]     = rssi;
  deviceLastSeen[deviceCount] = t;
  deviceCount++;
}


void clearDeviceLists() {
    deviceCount = 0;

    for (int i = 0; i < MAX_DEVICES; i++) {
        deviceList[i] = "";
        deviceRSSI[i] = 0;
        deviceLastSeen[i] = 0;
    }

    selected = 0;
}

int updateBLE(String target) {
  bool listMode = (target.length() == 0);

  if (listMode) {
    clearDeviceLists();
    const unsigned long SCAN_WINDOW_MS = 5000;

    Serial.println("[BLE] Starting discovery...");
    //BLE.stopScan();
    BLE.scan(false);   // true = report duplicates, so RSSI keeps refreshing

    unsigned long start = millis();
    while (millis() - start < SCAN_WINDOW_MS) {
      WDT.refresh();
      updateTarget();

      BLEDevice d = BLE.available();
      if (!d) continue;

      String mac = String(d.address());
      mac.toLowerCase();
      updateList(mac, d.rssi(), millis());
    }

    Serial.print("[BLE] Discovery complete. Devices: ");
    Serial.println(deviceCount);

    // Scan is deliberately left running for target mode.
    return (deviceCount > 0) ? deviceRSSI[0] : 0;
  }

  // ---- Target mode: scan is already running from list mode ----
  target.toLowerCase();

  // Need to limit packet draining, shown in testing
  const int MAX_PACKETS_PER_CALL = 8;
  const unsigned long DRAIN_BUDGET_MS = 50;
  unsigned long drainStart = millis();

  // Drain queued packets. Only update devices already in the list, so the
  // list (and the knob's wraparound range) never grows mid-tracking.
  for (int n = 0; n < MAX_PACKETS_PER_CALL && millis() - drainStart < DRAIN_BUDGET_MS; n++) {
    //Serial.println("c1");
    // Refresh before and after BLE available scan since this can take a bit
    WDT.refresh();
    BLEDevice d = BLE.available();
    if (!d) break;
    //Serial.println("c12");
    WDT.refresh();

    String mac = String(d.address());
    mac.toLowerCase();

    int idx = findDevice(mac);
    if (idx >= 0) {
      deviceRSSI[idx] = d.rssi();
      deviceLastSeen[idx] = millis();
    }
  }

  int idx = findDevice(target);
  if (idx < 0) return 0;

  // if (millis() - deviceLastSeen[idx] > STALE_MS) {
  //   deviceRSSI[idx] = 0;   // silent too long: lost
  // }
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

int updateWifi(String target) {
  bool listMode = (target.length() == 0);
  

  // Target mode: scan at most once per WIFI_GAP_MS, hold the last reading in between
  static unsigned long lastScanEnd = 0;
  const unsigned long WIFI_GAP_MS = 1000;

  BLE.stopScan();

  if (!listMode && lastScanEnd != 0 && millis() - lastScanEnd < WIFI_GAP_MS) {
    int i = findDevice(target);
    return (i >= 0) ? deviceRSSI[i] : 0;
  }

  if (listMode) clearDeviceLists();

  Serial.println("[WiFi] scanning...");
  WDT.refresh();
  unsigned long t0 = millis();
  int n = WiFi.scanNetworks();                 // blocking
  lastScanEnd = millis();
  Serial.print("[WiFi] scan took "); Serial.print(millis() - t0); Serial.println(" ms");
  WDT.refresh();
  Serial.print("[WiFi] scan done, n=");
  Serial.println(n);

  if (n < 0) n = 0;
  unsigned long now = millis();

  // Knob moved during the blocking scan: result is stale, caller will rescan
  if (!listMode && rotaryChanged) return 0;

  // Several APs can share an SSID: keep the strongest from this scan.
  // List mode adds new networks; target mode only refreshes ones already listed.
  for (int i = 0; i < n; i++) {
    String ssid = String(WiFi.SSID(i));
    if (ssid.length() == 0) continue;          // hidden network
    int rssi = WiFi.RSSI(i);

    int idx = findDevice(ssid);
    if (idx < 0) {
      if (listMode) updateList(ssid, rssi, now);
    } else if (deviceLastSeen[idx] != now || rssi > deviceRSSI[idx]) {
      deviceRSSI[idx] = rssi;
      deviceLastSeen[idx] = now;
    }
  }

  if (listMode) return (deviceCount > 0) ? deviceRSSI[0] : 0;

  int idx = findDevice(target);
  return (idx >= 0) ? deviceRSSI[idx] : 0;     // missed scan: hold the last reading
}

// Smooth found RSSI vals
int updateRssi(int rssi) {
  static float smooth = 0;              // running smoothed dBm, 0 = no history
  static unsigned long lastT = 0;
  static int lastSelected = -1;

  if (rssi == 0) {                      // 0 = not found: drop history so we restart cleanly
    smooth = 0;
    return 0;
  }

  unsigned long now = millis();

  if (smooth == 0 || selected != lastSelected) {
    smooth = rssi;                      // first reading or new target: start from the raw value
  } else {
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
  const float weak   = -80.0f;          // at or below this = 0
  const float strong = -20.0f;          // at or above this = 100
  const float CURVE  = 2.0f;            // 1.0 = linear; higher pushes mid-range scores lower

  float x = constrain((smooth - weak) / (strong - weak), 0.0f, 1.0f);   // 0.0 to 1.0, linear
  return (int)lroundf(powf(x, CURVE) * 100.0f);
}

// Wrapper to direct to either wifi or BLE scan
int scanForTarget(String target, bool wifi) {
  if (wifi) {
    return updateWifi(target);
  } else {
    return updateBLE(target);
  }
}