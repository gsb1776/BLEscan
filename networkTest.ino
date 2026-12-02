#include "BLEscan.h"
#include <Wire.h>
#include <WDT.h>

const unsigned long SCAN_INTERVAL_MS = 500;   // pause between target scans

void loop() {
  // Watchdog refresh
  WDT.refresh();
  static int lastSelected = -1;
  static unsigned long lastScan = 0;
  static int rssi = 0;
  char buf[64];

  updateTarget();                               // encoder + button, every pass

  // No list yet: build it (retries until something is found)
  if (deviceCount == 0) {
    updateDisplay("Scanning for\ndevices...");
    // True wifi false BLE
    scanForTarget("", mode);
    selected = 0;
    lastSelected = -1;
    return;
  }
  if (selected >= deviceCount) selected = 0;

  bool changed = (selected != lastSelected);

  if (changed || millis() - lastScan >= SCAN_INTERVAL_MS) {
    Serial.println("still alive");

    lastSelected = selected;
    int scannedFor = selected;

    // Show the new name immediately; the scan below can take a moment
    if (changed) {
      snprintf(buf, sizeof(buf), "> %.18s\nScanning...", deviceList[selected].c_str());
      updateDisplay(buf);
    }

    // True wifi false BLE
    rssi = scanForTarget(deviceList[selected], mode);   // also sets target_strength
    lastScan = millis();

    // If the knob moved mid-scan, the result is stale: skip it, next pass handles the new target
    if (scannedFor == selected) {
      if (rssi == 0) {
        snprintf(buf, sizeof(buf), "> %.18s\nNot found\nStrength: 0", deviceList[selected].c_str());
      } else {
        snprintf(buf, sizeof(buf), "> %.18s\nRSSI: %d dBm\nStrength: %d",
                 deviceList[selected].c_str(), rssi, target_strength);
      }
      updateDisplay(buf);
    }
  }
}
