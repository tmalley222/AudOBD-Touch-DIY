#pragma once
#include <stdint.h>
#include "signals.inc"

#ifndef SLOT_EMPTY
#define SLOT_EMPTY 0xFF
#endif

// What the knob walks: one flat list of readings, in the driver's order.
//
// It replaced a walk through the capture presets in pages, where page 2 of a
// six-reading preset on a four-slot view wrapped round to show readings 5, 6,
// 1 and 2, followed by a hidden "Other" group. Nobody could say where they
// were. Now a page is `slots` consecutive readings starting on a multiple of
// `slots`, so the list, laid out in fours, reads the same on every view, and
// the last page shows blanks rather than wrapping.
//
// The order and which readings are hidden are the driver's (set from the
// phone); the default is KNOB_ORDER, generated from signals/views.toml.
struct DataOrder {
  uint8_t count;
  uint8_t ids[SIG_COUNT];
};

inline DataOrder defaultDataOrder() {
  DataOrder o = {};
  for (uint8_t i = 0; i < KNOB_ORDER_COUNT; i++) o.ids[o.count++] = KNOB_ORDER[i];
  return o;
}

// At least one reading, each gauge-eligible, none twice.
inline bool dataOrderValid(const DataOrder &o) {
  if (!o.count || o.count > SIG_COUNT) return false;
  for (uint8_t i = 0; i < o.count; i++) {
    if (o.ids[i] >= SIG_COUNT || !SIGNALS[o.ids[i]].gaugeOk) return false;
    for (uint8_t j = 0; j < i; j++) if (o.ids[j] == o.ids[i]) return false;
  }
  return true;
}

// Where `id` sits in the list, or -1 when it is hidden.
inline int navIndex(const DataOrder &o, uint8_t id) {
  for (uint8_t i = 0; i < o.count; i++) if (o.ids[i] == id) return i;
  return -1;
}

inline uint8_t navPages(const DataOrder &o, uint8_t slots) {
  return slots ? (uint8_t)((o.count + slots - 1) / slots) : 0;
}

// The page holding the screen's first reading. A screen the phone filled by
// hand still has a place: the page its first reading belongs to. A hidden
// first reading starts from the top.
inline uint8_t navPageOf(const DataOrder &o, const uint8_t *ids, uint8_t slots) {
  const int at = navIndex(o, ids[0]);
  return at < 0 || !slots ? 0 : (uint8_t)(at / slots);
}

inline void navFill(const DataOrder &o, uint8_t page, uint8_t slots, uint8_t *ids) {
  for (uint8_t i = 0; i < slots; i++) {
    const unsigned at = (unsigned)page * slots + i;
    ids[i] = at < o.count ? o.ids[at] : SLOT_EMPTY;
  }
}

// True when the screen shows exactly that page.
inline bool navIsPage(const DataOrder &o, const uint8_t *ids, uint8_t slots, uint8_t page) {
  uint8_t want[4];
  if (slots > 4) return false;
  navFill(o, page, slots, want);
  for (uint8_t i = 0; i < slots; i++) if (want[i] != ids[i]) return false;
  return true;
}

// One knob detent. From a page, the next or previous page, wrapping at the
// ends. From a hand-made screen, forward goes to the page after the one its
// first reading is on and back goes to that page itself, so one turn back
// always returns to the list.
inline uint8_t navStep(const DataOrder &o, const uint8_t *ids, uint8_t slots, bool forward) {
  const uint8_t pages = navPages(o, slots), page = navPageOf(o, ids, slots);
  if (!pages) return 0;
  if (forward) return (uint8_t)((page + 1) % pages);
  if (navIndex(o, ids[0]) >= 0 && !navIsPage(o, ids, slots, page)) return page;
  return (uint8_t)((page + pages - 1) % pages);
}
