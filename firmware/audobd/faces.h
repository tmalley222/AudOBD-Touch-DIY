// Gauge faces: how a whole panel is drawn for each of the eight views.
//
//   Big          one reading, as large as the panel allows
//   Big + graph  the reading over its own recent trace
//   Dial         an arc gauge with the session high marked
//   Bar          the reading over a bar on its fixed scale
//   Two          two readings side by side
//   Two + graphs two readings, each beside its own trace
//   Four         four numbers. Numbers only: a 64x32 cell has no honest
//                room for a graphic
//   Peaks        four session highs
//
// Rules every face follows, because breaking them is what made the old
// screens confusing: a reading's name is never cut short, its unit appears
// once (and not at all when the name already says it: RPM, LAMBDA), and a
// number's size is chosen from the widest value its scale can produce, so it
// does not jump sizes as the reading changes.
//
// Faces are presentation only. They read the values handed to them and the
// display history, never the store or the link. Runs on core 1.
#pragma once

#include <stdint.h>
#include "settings.inc"

// A slot that shows nothing: the last page of a list that does not divide
// evenly into the view's slots.
#ifndef SLOT_EMPTY
#define SLOT_EMPTY 0xFF
#endif

struct FaceSlot {
  uint8_t id;            // SLOT_EMPTY for a blank slot
  const char *label;
  const char *unit;      // as formatted (units applied), may be ""
  const char *text;      // formatted reading when valid, else the reason
  bool valid;
  bool numeric;          // not a state like "CL"
  float base;            // display-base value, meaningful when valid && numeric
  uint8_t warning;       // 0 normal, 1 warn, 2 alarm
};

struct FaceContext {
  const GaugeOptions *options;
  uint32_t now;
  uint32_t maxGap[4];    // history samples further apart than this are a gap
};

// The views the knob steps through, in order.
extern const uint8_t FACE_VIEWS[];
extern const uint8_t FACE_VIEW_COUNT;
bool faceSelectable(uint8_t view);
uint8_t faceSlots(uint8_t view);
const char *faceName(uint8_t view);

// Draws the whole panel (dispW x dispH) for `view`.
void drawFace(uint8_t view, const FaceSlot *slots, uint8_t count, const FaceContext &ctx);
