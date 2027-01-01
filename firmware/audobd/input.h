// The rotary encoder.
//
// Pin constraints on this board, learned the hard way:
//   * GPIO 34/35/36/39 are input-only with NO internal pullups, so an encoder
//     on them floats and reads as noise.
//   * GPIO 12/15/2 are strapping pins and change how the chip boots.
//   * T0-T8 collide with pins_arduino.h touch-pin constants, and the resulting
//     errors blame the wrong file entirely.
// Hence 25/26/27, which are ordinary GPIOs with working pullups.
//
// The firmware this replaces deliberately swallowed "the first input after an
// idle spell" as a wake-up. It made the gauge feel broken and it made an
// acceptance check fail for reasons nobody could see. Every input here acts.
#pragma once

#include <stdint.h>

#define ENC_A_PIN 25
#define ENC_B_PIN 26
#define ENC_SW_PIN 27

// The navigation this gauge uses, carried over from the firmware it replaces
// because it works one-handed without looking:
//
//   rotate       moves screen A through the presets
//   hold         pins whatever A is showing onto screen B
//   double click opens settings
//
// A single click therefore has to wait out the double-click window before it
// can fire, which is why INPUT_PRESS arrives about a quarter second late. That
// is the cost of having a double click at all.
enum InputEvent : uint8_t {
  INPUT_NONE = 0,
  INPUT_NEXT,
  INPUT_PREV,
  INPUT_PRESS,
  INPUT_DOUBLE,
  INPUT_LONG_PRESS,
};

void inputBegin();

// Returns one event per call, or INPUT_NONE. Called from the render loop on
// core 1; the quadrature decode itself happens in an ISR.
InputEvent inputPoll();

// Diagnostics: raw edge count, so "the encoder does nothing" can be split into
// "no electrical signal" from "signal but the decode is wrong". The wiring on
// this build is jumpers and has failed six times in one session.
uint32_t inputEdgeCount();
// Gesture counters. switchEdges counts raw electrical transitions, so a button
// that is wired but mis-decoded looks different from one that is not wired.
uint32_t inputSwitchEdges();
uint32_t inputPressCount();
uint32_t inputDoubleCount();
uint32_t inputLongCount();
uint32_t inputDetentCount();
bool inputSwitchDown();

// Wiring diagnostic.
//
// "The encoder does nothing" has two very different causes: nothing is
// arriving at the pins, or something is arriving and the decode is wrong.
// edgeCount() splits those. If it stays at zero while the knob is turned,
// this scans every safe GPIO and reports which ones actually move -- the
// wiring on this build is jumpers and has failed six times in one session,
// so "it is on the pins we think" is not an assumption worth making.
//
// Returns a bitmask of candidate pins that changed during the window.
void inputScanPins(uint32_t windowMs);
