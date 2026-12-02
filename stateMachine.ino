#include "BLEscan.h"
#include <stdio.h>

/*
 * Four-state controller for the revised diagram.
 *    1 s_IDLE
 *    2 s_BROWSE
 *    3 s_UPDATE
 *    4 s_SCAN_CALC
 *
 * Caller contract:
 * - Initialize full_state as {"", false, 0, 0, millis(), s_IDLE}.
 * - Initialize hardware and clearDeviceLists() in setup, outside this FSM.
 * - button is one debounced press event, not the held button level.
 * - rotaryPos is a position in detents, not raw quadrature counts.
 * - Snapshot/consume rotaryChanged before calling; preserve new ISR events.
 * - Call updateSM regularly and keep its returned full_state.
 * - mode == true means WiFi; false means BLE, matching scanForTarget().
 *
 * Scan refreshes raw RSSI while still and updates feedback while
 * moving. foundTarget is derived from rssi != 0; it does not select a state.
 * The existing scanning helpers can block, so a 10 ms loop delay does not
 * guarantee a 10 ms update period. setup() and loop() are not defined here.
 */


String deviceAt(int i);
const char* deviceListScreen(int pos);
const char* searchingScreen(const String& target);

static const unsigned long SM_WAIT_MS = 3000UL;

// Empty target requests discovery from the existing network module.
static void smUpdateDeviceList(bool wifi)
{
  // WiFi scanning ends BLE. Restart it before a fresh BLE discovery,
  // including when returning from WiFi mode.
  if (!wifi) {
    stopBLE();
    initBLE();
  }
  scanForTarget("", wifi);
}

static void smSelectTarget(full_state& next, int rotaryPos)
{
  String target = deviceAt(rotaryPos); // Existing helper wraps negative indices.
  if (target != next.target) {
    next.rssi = 0;
    next.smoothedRssi = 0;
  }
  next.target = target;
}

static void smChangeMode(full_state& next, unsigned long clock)
{
  next.mode = !next.mode;
  next.state = s_UPDATE;
  next.savedClock = clock;
  next.rssi = 0;
  next.smoothedRssi = 0;
  updateBuzzer(0);

  // modeScreen() currently labels its bool the opposite way to the scanner.
  updateDisplay(next.mode ? "Scan mode:\nWiFi" : "Scan mode:\nBLE");
}

// Return a smoothed 0..100 signal level. Zero raw RSSI means not found.
// Keep this local: the existing updateRssi() reverses weak/strong endpoints
// and only rescales the sample, without smoothing it over time.
static int smSmoothRssi(int rssi, int previous)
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

static void smUpdateFeedback(const full_state& next)
{
  if (next.target.length() == 0) {
    updateBuzzer(0);
    updateDisplay("No target selected\nTurn dial to browse");
    return;
  }
  if (next.rssi == 0) {
    updateBuzzer(0);
    updateDisplay("Target not found\nHold still to scan");
    return;
  }

  char text[85];
  snprintf(text, sizeof(text), "> %.18s\nRSSI: %d dBm\nSignal: %d/100",
           next.target.c_str(), next.rssi, next.smoothedRssi);
  updateDisplay(text);

  // Existing buzzer API takes a frequency, not an RSSI value.
  // Stronger signal -> higher pitch (200..4200 Hz).
  updateBuzzer(200U + 40U * (unsigned int)next.smoothedRssi);
}

full_state updateSM(full_state currState, bool button, bool moved,
                    bool rotaryChanged, int rotaryPos, unsigned long clock)
{
  full_state next = currState;
  const unsigned long elapsed = clock - currState.savedClock;

  switch (currState.state) {
    case s_IDLE:
      // 1 -> 2: Idle only responds to the rotary encoder, as drawn.
      if (rotaryChanged) {
        smUpdateDeviceList(next.mode);
        smSelectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = clock;
        next.state = s_BROWSE;
      }
      break;

    case s_BROWSE:
      // Button takes priority over simultaneous rotary or timeout inputs.
      if (button) {
        // 2 -> 3
        smChangeMode(next, clock);
      } else if (rotaryChanged) {
        // 2 -> 2: Browse the existing list without rediscovering it.
        smSelectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = clock;
      } else if (elapsed >= SM_WAIT_MS) {
        // 2 -> 4: Select after three seconds without input.
        // Do not pass an empty target: that would trigger list discovery.
        next.rssi = next.target.length() > 0
                      ? scanForTarget(next.target, next.mode) : 0;
        next.smoothedRssi = 0;
        next.savedClock = clock;
        next.state = s_SCAN_CALC;
        updateDisplay(next.target.length() > 0
                        ? searchingScreen(next.target)
                        : "No target selected\nTurn dial to browse");
      }
      break;

    case s_UPDATE:
      if (button) {
        // 3 -> 3: Each press changes mode and restarts the timer.
        smChangeMode(next, clock);
      } else if (elapsed >= SM_WAIT_MS || rotaryChanged) {
        // 3 -> 2: Discover devices in the newly selected mode.
        smUpdateDeviceList(next.mode);
        smSelectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = clock;
        next.state = s_BROWSE;
      }
      break;

    case s_SCAN_CALC:
      if (button) {
        // 4 -> 3
        smChangeMode(next, clock);
      } else if (rotaryChanged) {
        // 4 -> 2: Silence feedback before the potentially blocking scan.
        updateBuzzer(0);
        smUpdateDeviceList(next.mode);
        smSelectTarget(next, rotaryPos);
        updateDisplay(deviceListScreen(rotaryPos));
        next.savedClock = clock;
        next.state = s_BROWSE;
      } else if (!moved) {
        // 4 -> 4: Still -> refresh raw RSSI, preserving the saved timer.
        next.rssi = next.target.length() > 0
                      ? scanForTarget(next.target, next.mode) : 0;
      } else {
        // 4 -> 4: Moving -> smooth the stored RSSI and update feedback.
        // Calculate first so the display and buzzer use the updated value.
        next.smoothedRssi = smSmoothRssi(next.rssi, next.smoothedRssi);
        smUpdateFeedback(next);
      }
      break;

    default:
      // Recover from an invalid state or either retired state.
      updateBuzzer(0);
      next.target = "";
      next.rssi = 0;
      next.smoothedRssi = 0;
      next.savedClock = clock;
      next.state = s_IDLE;
      Serial.println("Invalid state: returning to Idle");
      break;
  }

  return next;
}
