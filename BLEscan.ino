#include "BLEscan.h"
#include <Wire.h>
#include <WDT.h>

#define BUTTON D2

void setup() {
  // IMPORTANT: Make sure to unplug and replug if you get missing MCU messages
  // There are problems with it running something before, plugging in wire, and then trying to reupload
  // Leads to issues with nothing over wire
  Serial.begin(9600);
  //while (!Serial)

  // pinMode(34, OUTPUT);
  // digitalWrite(34, LOW);
  // delay(100);
  // digitalWrite(34, HIGH);
  // delay(800);

  Wire.begin();
  //stopBLE();
  initBLE();
  initPins();
  Serial.println("initPins done");

  calibrateGyroscope();
  Serial.println("calibration done");

  // Might interrupt long scans sometimes but technically intended behavior
  // if (!WDT.begin(5500)) {
  //   Serial.println("Error initializing watchdog");
  //   while (1) {}
  // }
  Serial.println("watchdog initialized");
}

void loop() {
  static full_state fs = {
    "",    // target device
    true,  // mode TODO double-check init value
    0,
    0,
    millis(),  // savedClock
    s_IDLE     // state
  };

  // pet WDT
  WDT.refresh();

  fs = updateSM(fs, buttonPending, getMoveReading(), rotaryChanged, rotaryCounter, millis());

  delay(10);
}
