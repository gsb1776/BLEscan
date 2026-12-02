#include "BLEscan.h"
#include <Wire.h>

/*
 * Takes in a struct representing the current SM state and state variables, as well as the three inputs
 * and returns the updated SM state and state variables
 */
full_state updateSM(full_state currState, bool button, bool moved, bool rotaryChanged, int rotaryPos, unsigned long clock)
{
  String target = currState.target; 
  bool mode = currState.mode; 
  int smoothedRssi = currState.smoothedRssi;
  unsigned long savedClock = currState.savedClock;
  fsm_state state = currState.state;
  bool foundTarget = currState.rssi != 0;

  full_state ret = currState; // FSM state and state variables to return. Default is to keep unchanged.
  switch (state)
  {
  case s_IDLE:
    // t 1-5
    if (rotaryChanged) {
      //updateDeviceList(mode);
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos);
      ret.savedClock = clock;
    }
    break; // s_IDLE

  case s_SCAN_CALC:
    // t 2-2
    if (!foundTarget && clock-savedClock < 3000 && !button && !rotaryChanged) {
      // ret.rssi = scanForTarget(ret.target, ret.mode); 
    }
    // t 2-3
    else if (foundTarget && !button && !rotaryChanged){
      // updateDisplay() // TODO: add Rssi screen
      // updateBuzzer() // TODO: come up with frequency for buzzer
      // ret.smoothedRssi = ?
    }
    // t 2-4
    else if (!foundTarget && (clock-savedClock) >= 3000 && !button && !rotaryChanged){
      updateDisplay(lostScreen()); 
      ret.smoothedRssi = 0;
      // updateBuzzer() TODO 
    }
    // t 2-5
    else if (rotaryChanged && !button){
      // updateBuzzer() todo 
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos); 
      ret.savedClock = clock;
    }
    break; // s_SCAN_CALC

  case s_TRACK:
    // t 3-2

    // t 3-3
  

    // t 3-5
    if (rotaryChanged && !button){
      // updateBuzzer() todo 
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos); 
      ret.savedClock = clock;
    }

    // t 3-6
    break; // s_TRACK

  case s_SIG_LOST:
    // t 4-2

    // t 4-3

    // t 4-4

    // t 4-5
    if (rotaryChanged && !button){
      // updateBuzzer() todo 
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos); 
      ret.savedClock = clock;
    }
    // t 4-6

    break; // s_SIG_LOST

  case s_BROWSE:
    // t 5-2
    if (clock-savedClock >= 3000 && !button && !rotaryChanged && target != "") {
      updateDisplay(searchingScreen(ret.target));
      ret.smoothedRssi = 0; 
      ret.savedClock = clock;
      // ret.rssi = scanForTarget(ret.target, ret.mode); 
    }
    // t 5-5
    else if (rotaryChanged && !button) {
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos); 
      ret.savedClock = clock;
    }
    // t 5-6
    else if (button) {
      updateDisplay(modeScreen(!mode)); 
      ret.mode = !mode;
      ret.savedClock = clock;
    }
    break; // s_BROWSE

  case s_UPDATE:
    // t 6-5
    if ((clock-savedClock >= 3000 || rotaryChanged) && !button) {
      // updateDeviceList(mode); 
      updateDisplay(deviceListScreen(rotaryPos));
      ret.target = deviceAt(rotaryPos); 
      ret.savedClock = clock; 
    }
    // t 6-6
    else if (button) {
      updateDisplay(modeScreen(!mode)); 
      ret.mode = !mode; 
      ret.savedClock = clock;
    }
    break; // s_UPDATE

  default:
    Serial.println("Invalid state");
  }
  return ret;
}
