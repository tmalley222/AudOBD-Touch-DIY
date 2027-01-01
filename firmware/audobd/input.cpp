#include "hardware.h"
#if !AUDOBD_TOUCH
#include "hardware.h"
#include "input.h"

#include <Arduino.h>

namespace {

// Full-quadrature state machine. A cheap "read B on A's rising edge" decoder
// double-counts and reverses on a dirty detent, which reads as an encoder that
// skips or jumps backwards -- easy to mistake for bad wiring.
//
// Table indexed by (previous state << 2) | current state. Non-zero entries are
// the valid transitions; 0 means no movement or an illegal jump (bounce).
const int8_t QUAD[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0,
};

volatile uint8_t lastState = 0;
volatile int32_t subCount = 0;      // quarter-steps
volatile uint32_t edges = 0;
// Counters behind every gesture. "The encoder does nothing" was unanswerable
// until edges existed; a button with no counter is the same mistake.
volatile uint32_t pressCount = 0, doubleCount = 0, longCount = 0, switchEdges = 0;
volatile int32_t detents = 0;       // full detents, signed
volatile uint32_t detentTotal = 0;

// Most detented encoders produce four quarter-steps per click.
const int8_t STEPS_PER_DETENT = 4;

void IRAM_ATTR onEdge() {
  const uint8_t state = (uint8_t)((digitalRead(ENC_A_PIN) << 1) |
                                  digitalRead(ENC_B_PIN));
  const int8_t step = QUAD[(lastState << 2) | state];
  lastState = state;
  edges++;
  if (step == 0) return;
  subCount += step;
  if (subCount >= STEPS_PER_DETENT) {
    subCount -= STEPS_PER_DETENT;
    detents++;
    detentTotal++;
  } else if (subCount <= -STEPS_PER_DETENT) {
    subCount += STEPS_PER_DETENT;
    detents--;
    detentTotal++;
  }
}

// Switch debounce, in the poll rather than an ISR: a button is slow and an ISR
// buys nothing.
bool swStable = true;          // true = released (pullup)
bool swRaw = true;
uint32_t swChangedAt = 0;
uint32_t swDownAt = 0;
bool longFired = false;
uint8_t clicks = 0;
uint32_t lastReleaseAt = 0;
const uint32_t DEBOUNCE_MS = 12;
const uint32_t LONG_MS = 600;
// A thumb on a detented encoder shaft is slower than a finger on a mouse.
// 280 ms was too tight to open settings reliably -- the two presses landed
// outside the window and arrived as two separate single clicks, which just
// cycled the view twice and looked like the button doing nothing.
const uint32_t DOUBLE_MS = 420;

}  // namespace

void inputBegin() {
  pinMode(ENC_A_PIN, INPUT_PULLUP);
  pinMode(ENC_B_PIN, INPUT_PULLUP);
  pinMode(ENC_SW_PIN, INPUT_PULLUP);
  lastState = (uint8_t)((digitalRead(ENC_A_PIN) << 1) | digitalRead(ENC_B_PIN));
  attachInterrupt(digitalPinToInterrupt(ENC_A_PIN), onEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_B_PIN), onEdge, CHANGE);
  Serial.printf("input: encoder on %d/%d, switch on %d, initial state %u\n",
                ENC_A_PIN, ENC_B_PIN, ENC_SW_PIN, (unsigned)lastState);
}

InputEvent inputPoll() {
  // Rotation first: it is what the user is most likely doing.
  noInterrupts();
  const int32_t d = detents;
  if (d != 0) detents = (d > 0) ? d - 1 : d + 1;
  interrupts();
  if (d > 0) return INPUT_NEXT;
  if (d < 0) return INPUT_PREV;

  const bool raw = digitalRead(ENC_SW_PIN);
  const uint32_t now = millis();
  if (raw != swRaw) { swRaw = raw; swChangedAt = now; switchEdges++; }

  if (raw != swStable && (uint32_t)(now - swChangedAt) >= DEBOUNCE_MS) {
    swStable = raw;
    if (!swStable) {                       // pressed (active low)
      swDownAt = now;
      longFired = false;
    } else if (!longFired) {               // a clean release
      clicks++;
      lastReleaseAt = now;
      if (clicks >= 2) {                   // second release: fire immediately
        clicks = 0;
        doubleCount++;
        return INPUT_DOUBLE;
      }
    }
  }

  // A hold beats both clicks, and it fires while the button is still down so
  // it feels immediate.
  if (!swStable && !longFired && (uint32_t)(now - swDownAt) >= LONG_MS) {
    longFired = true;
    clicks = 0;
    longCount++;
    return INPUT_LONG_PRESS;
  }

  // One click only becomes a single click once the double-click window closes.
  if (clicks == 1 && swStable && (uint32_t)(now - lastReleaseAt) >= DOUBLE_MS) {
    clicks = 0;
    pressCount++;
    return INPUT_PRESS;
  }
  return INPUT_NONE;
}

uint32_t inputEdgeCount() { return edges; }
uint32_t inputSwitchEdges() { return switchEdges; }
uint32_t inputPressCount() { return pressCount; }
uint32_t inputDoubleCount() { return doubleCount; }
uint32_t inputLongCount() { return longCount; }
uint32_t inputDetentCount() { return detentTotal; }
bool inputSwitchDown() { return !swStable; }

// Every GPIO that is safe to pull up and watch on this board. Excluded:
// 21/22 (panel A I2C), 32/33 (panel B I2C), 6-11 (SPI flash), 34-39
// (input-only, no pullups, so they float), 0/2/12/15 (strapping).
#if AUDOBD_TRI
// GPIO18/19 belong to panel C, including during diagnostics.
static const uint8_t SCAN_PINS[] = {4,5,13,14,16,17,23,25,26,27};
#else
static const uint8_t SCAN_PINS[] = {4,5,13,14,16,17,18,19,23,25,26,27};
#endif

void inputScanPins(uint32_t windowMs) {
  const uint8_t n = sizeof(SCAN_PINS) / sizeof(SCAN_PINS[0]);
  uint8_t first[n];
  uint16_t changes[n];
  for (uint8_t i = 0; i < n; i++) {
    // 25/26/27 are already configured; re-arming the pullup is harmless.
    pinMode(SCAN_PINS[i], INPUT_PULLUP);
    changes[i] = 0;
  }
  delay(2);
  for (uint8_t i = 0; i < n; i++) first[i] = digitalRead(SCAN_PINS[i]);

  uint8_t last[n];
  memcpy(last, first, n);
  const uint32_t end = millis() + windowMs;
  while ((int32_t)(millis() - end) < 0) {
    for (uint8_t i = 0; i < n; i++) {
      const uint8_t v = digitalRead(SCAN_PINS[i]);
      if (v != last[i]) { last[i] = v; if (changes[i] < 0xFFFF) changes[i]++; }
    }
    delayMicroseconds(200);
  }

  Serial.printf("scan: %lu ms window --", (unsigned long)windowMs);
  bool any = false;
  for (uint8_t i = 0; i < n; i++) {
    if (changes[i]) {
      any = true;
      Serial.printf(" GPIO%u=%u", (unsigned)SCAN_PINS[i], (unsigned)changes[i]);
    }
  }
  if (!any) Serial.print(" NOTHING MOVED on any candidate pin");
  Serial.println();
  Serial.print("scan: resting levels");
  for (uint8_t i = 0; i < n; i++)
    Serial.printf(" %u:%u", (unsigned)SCAN_PINS[i], (unsigned)first[i]);
  Serial.println();
}
#endif
