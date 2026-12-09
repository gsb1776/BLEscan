// #include "BLEscan.h"
// #include <Wire.h>
// #include <WDT.h>

// int strength;   // smoothed and scaled 0-100, drives LED + buzzer

// const bool TEST_WIFI_MODE = false;
// const unsigned long SCAN_INTERVAL_MS = 100;

// void setup()
// {
//   // IMPORTANT: Make sure to unplug and replug if you get missing MCU messages
//   // There are problems with it running something before, plugging in wire, and then trying to reupload
//   // Leads to issues with nothing over wire
//   Serial.begin(9600);
//   while (!Serial) ;

//   Wire.begin();
//   stopBLE();
//   if (!TEST_WIFI_MODE) initBLE();   // BLE.begin() switches the shared modem into HCI mode, so skip it for WiFi
//   initPins();
//   Serial.println("initPins done");

//   calibrateGyroscope();
//   Serial.println("calibration done");
// }

// // Helper to route between WiFi (true) and BLE (false)
// int runScan(String target, bool isWifiMode) {
//   return isWifiMode ? updateWifi(target) : updateBLE(target);
// }

// void loop() {
//   // Watchdog refresh
//   WDT.refresh();
//   static int lastSelected = -1;
//   static unsigned long lastScan = 0;
//   static bool lastMode = TEST_WIFI_MODE;
//   static int rssi = 0;
//   char buf[85]; // Sized for 4 lines x 20 chars on your LCD

//   updateTarget();         // encoder + button, every pass
//   mode = TEST_WIFI_MODE;  // Lock mode to test constant

//   // If mode changed, wipe the list to trigger a fresh scan
//   if (mode != lastMode) {
//     lastMode = mode;
//     if (!mode) BLE.stopScan();
//     clearDeviceLists();
//   }

//   // No list yet: build it (retries until something is found)
//   if (deviceCount == 0) {
//     strength = 0;
//     updateLed(0);
//     updateBuzzer(0);
//     updateDisplay(mode ? "Scanning WiFi\ndevices..." : "Scanning BLE\ndevices...");
//     runScan("", mode);
//     selected = 0;
//     lastSelected = -1;
//     lastScan = millis();
//     return;
//   }

//   if (selected >= deviceCount) selected = 0;

//   // BLE: drain incoming packets every pass, smooth right away so LED/buzzer stay responsive
//   if (!mode) {
//     rssi = updateBLE(deviceList[selected]);
//     strength = updateRssi(rssi);
//   }

//   bool changed = (selected != lastSelected);

//   if (changed || millis() - lastScan >= SCAN_INTERVAL_MS) {
//     Serial.println("still alive");

//     lastSelected = selected;
//     int scannedFor = selected;

//     // Show the new name immediately; WiFi scans can take a moment
//     if (changed) {
//       snprintf(buf, sizeof(buf), "> %.18s\nScanning...", deviceList[selected].c_str());
//       updateDisplay(buf);
//     }

//     if (mode) {
//       // WiFi: this was commented out, so target mode never rescanned.
//       updateBuzzer(0);                         // silence during the blocking scan
//       rssi = runScan(deviceList[selected], mode);
//       updateTarget();                          // pick up any knob turn made during the scan
//       if (scannedFor == selected) {
//         strength = updateRssi(rssi);           // only smooth results still for this target
//       }
//     }
//     lastScan = millis();

//     // If the knob moved mid-scan, the result is stale: skip it, next pass handles the new target
//     if (scannedFor == selected) {
//       unsigned long ageSec = (deviceLastSeen[selected] > 0)
//                                ? (millis() - deviceLastSeen[selected]) / 1000
//                                : 0;

//       if (rssi == 0) {
//         snprintf(buf, sizeof(buf), "> %.18s\nNot found\nLast seen: %lus ago",
//                  deviceList[selected].c_str(), ageSec);
//       } else {
//         snprintf(buf, sizeof(buf), "> %.18s\nRSSI: %d dBm\nSeen: %lus ago",
//                  deviceList[selected].c_str(), rssi, ageSec);
//       }
//       updateDisplay(buf);
//     }
//   }

//   // Feedback every pass from the smoothed 0-100 value
//   updateLed(strength);
//   updateBuzzer(strength);
// }
