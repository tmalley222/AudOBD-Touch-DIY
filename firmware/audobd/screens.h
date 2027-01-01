// What the two panels are showing.
//
// This exists so there is exactly ONE copy of that state. It used to live in
// audobd.ino while the phone app kept its own in local storage and pushed
// changes to an /api/panels handler that did nothing -- so the app showed a
// layout the gauge was not using and changing it had no effect. An app that
// displays a guess about the device it is attached to is worse than one that
// shows nothing.
//
// The encoder writes here. The phone reads and writes here. The renderer only
// reads.
//
// The knob drives screen A only, and never B. B shows whatever was last
// pinned from A (or set from the phone):
//
//   turn          A's next or previous page of readings
//   click         view mode: turning changes A's view instead, through the
//                 eight views; click again (or leave it) to go back
//   hold          pin A onto B
//   double click  settings
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "signals.inc"
#include "navigation.h"
struct PanelConfig;

void screensBegin();
// How old a reading may be and still show, by how often the car is asked.
uint32_t screenAgeLimit(uint8_t id);
// Saves knob navigation once the knob has been still for two seconds.
// Called every loop pass.
void screensService(uint32_t nowMs);

// The knob's list: order and hidden readings. Persisted.
const DataOrder &screenDataOrder();
bool screenSetDataOrder(const DataOrder &order);

// One detent on screen A: the next (+1) or previous (-1) page of the list.
void screenStep(int8_t direction);
// View mode. While it is on, a detent changes A's view.
void screenCycleView(int8_t direction);
bool screenViewMode(uint32_t nowMs);
void screenSetViewMode(bool on, uint32_t nowMs);

// Hold: pin what A is showing onto B.
void screenPin();

// True for a moment after pinning, so the panel can confirm it.
bool screenPinFlashing(uint32_t nowMs);

bool screenSettingsOpen();
void screenSetSettings(bool open);
uint8_t screenSettingsRow();
void screenSetSettingsRow(uint8_t row);

// "3/8" (page of the list), or "custom" for a screen the phone filled by hand.
const char *screenPageLabel(uint8_t panel);

// Local time of day in seconds, from the phone. Until set, the clock shows --:--.
void screenSetClock(uint32_t secondOfDay);
// The phone's local date: days since 1970 and a short name ("SAT 28").
void screenSetDate(int32_t day, const char *name);
int32_t screenDay();             // -1 until the phone has said
const char *screenDayName();     // "" when unknown
bool screenClockText(char *out, size_t n);  // "7:42"; false until set
// Publish only physical live-reading slots to the OBD planner.
void screenPublishVisible();

// Lite only: the phone relays samples already measured by the Pro. Age is
// measured at the phone, so an old value never becomes fresh on arrival.
bool screenRelaySample(uint8_t id, float value, uint8_t quality, uint32_t ageMs);
bool screenRelaySetPanel(const PanelConfig &panel);
bool screenRelayActive(uint32_t nowMs);
void screenRelayReset();
