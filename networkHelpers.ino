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
    BLE.stopScan();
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

  // Drain queued packets. Only update devices already in the list, so the
  // list (and the knob's wraparound range) never grows mid-tracking.
  while (true) {
    BLEDevice d = BLE.available();
    if (!d) break;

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

// Helper to get the last update timestamp
unsigned long lastUpdateTime(String target) {
  for (int i = 0; i < deviceCount; i++) {
      // check if mac address seen
      String storedID = deviceList[i];
      storedID.toLowerCase();

      if (storedID == target) {
          // If match return latest val and timestamp
          return (deviceLastSeen[i]);
      }
  }
  return -1;
}

// Helper to get the last rssi when we caught it
unsigned long lastUpdateRSSI(String target) {
  for (int i = 0; i < deviceCount; i++) {
      // check if mac address seen
      String storedID = deviceList[i];
      storedID.toLowerCase();

      if (storedID == target) {
          // If match return latest val and timestamp
          return (deviceRSSI[i]);
      }
  }
  return -1;
}

int updateWifi(String target) {
  // end any active BLE process
  BLE.end();
  bool listMode = (target.length() == 0);

  if (listMode) {
    clearDeviceLists();
  }

  Serial.println("[WiFi] scanning...");
  WDT.refresh();
  unsigned long t0 = millis();
  int n = WiFi.scanNetworks(); // blocking
  Serial.print("[WiFi] scan took "); Serial.print(millis() - t0); Serial.println(" ms");
  WDT.refresh();
  Serial.print("[WiFi] scan done, n=");
  Serial.println(n);

  if (n < 0) n = 0;
  unsigned long now = millis();

  // Knob moved during the blocking scan: result is stale, caller will rescan.
  if (!listMode && rotaryChanged) {
    return 0;
  }

  if (listMode) {
    for (int i = 0; i < n; i++) {
      String ssid = String(WiFi.SSID(i));
      int rssi = WiFi.RSSI(i);
      if (ssid.length() == 0) continue;   // hidden network

      // Several APs can share an SSID: keep the strongest from this scan
      int idx = findDevice(ssid);
      if (idx >= 0 && deviceLastSeen[idx] == now && deviceRSSI[idx] >= rssi) continue;

      updateList(ssid, rssi, now);
    }
    return (deviceCount > 0) ? deviceRSSI[0] : 0;
  }

  // ---- Target mode: strongest AP matching the target SSID ----
  int best = 0;
  for (int i = 0; i < n; i++) {
    if (String(WiFi.SSID(i)) != target) continue;
    int rssi = WiFi.RSSI(i);
    if (best == 0 || rssi > best) best = rssi;
  }

  if (best != 0) {
    updateList(target, best, now);
    return best;
  }

  // Missed this scan: hold the last reading until it goes stale
  int idx = findDevice(target);
  if (idx < 0) return 0;
  // if (now - deviceLastSeen[idx] > STALE_MS) {
  //   deviceRSSI[idx] = 0;
  // }
  return deviceRSSI[idx];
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
    // Time constant in ms: larger = smoother but slower to react (mode: true = WiFi)
    const float tau = mode ? 1500.0f : 500.0f;
    float dt = (float)(now - lastT);
    smooth += (rssi - smooth) * dt / (tau + dt);
  }
  lastSelected = selected;
  lastT = now;

  // General scale in dBm (mode: true = WiFi, false = BLE)
  const int weak   = mode ? -90 : -100;   // maps to 0
  const int strong = mode ? -30 : -40;    // maps to 100

  return constrain(map((int)lroundf(smooth), weak, strong, 0, 100), 0, 100);
}

// Wrapper to direct to either wifi or BLE scan
int scanForTarget(String target, bool wifi) {
  if (wifi) {
    return updateWifi(target);
  } else {
    return updateBLE(target);
  }
}