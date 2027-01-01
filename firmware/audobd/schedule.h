// The request scheduler.
//
// The allocation itself is NOT computed here. tools/budget.py works it out and
// tools/gen.py emits it as BATCHES/SCHEDULES, with each batch's exact wire text
// and CAN frame count baked in. So the gauge cannot drift from what the phone
// app shows, and it cannot compute a wrong R: value -- which fails silently on
// this adapter, returning the length header plus frame 0 and nothing else.
//
// What is left here is only: which batch is furthest past its deadline.
//
// There is deliberately NO focus mode. The old firmware shifted budget during
// pulls and starved calculated load 0x04 for 6-17 s per pull, 53-137 s per
// drive, with 79-100% of real throttle time inside those gaps -- which blinded
// the driving verdict on every drive it ran on, unnoticed, for weeks. A fixed
// published schedule is worth more than a clever one.
#pragma once

#include <stdint.h>
#include <atomic>

#include "signals.inc"

class Schedule {
 public:
  void begin(uint8_t presetIndex, uint32_t nowMs) {
    setPreset(presetIndex, nowMs);
    for (uint8_t i = 0; i < BATCH_COUNT; i++) served_[i] = 0;
  }

  void setPreset(uint8_t presetIndex, uint32_t nowMs) {
    if (presetIndex >= PRESET_COUNT) presetIndex = 0;
    preset_ = presetIndex;
    const ScheduleDef &s = SCHEDULES[preset_];
    // Stagger the first due times across the slowest period so a preset change
    // does not fire every batch at once and burst the link.
    for (uint8_t i = 0; i < s.count; i++) {
      due_[i] = nowMs + (uint32_t)i * 7;
    }
  }

  uint8_t preset() const { return preset_; }
  uint8_t batchCount() const { return SCHEDULES[preset_].count; }

  const BatchDef &batch(uint8_t i) const {
    return BATCHES[SCHEDULES[preset_].first + i];
  }

  // Whichever batch is furthest past its own deadline, or -1 if none is due.
  //
  // "Furthest past due" rather than round-robin from a moving cursor: with a
  // cursor, a fast batch that is always ready starves a slow one that is
  // merely overdue.
  int8_t nextDue(uint32_t nowMs) const {
    int8_t best = -1;
    int32_t worst = 0;
    const uint8_t n = batchCount();
    for (uint8_t i = 0; i < n; i++) {
      const int32_t late = (int32_t)(nowMs - due_[i]);
      if (late >= 0 && (best < 0 || late > worst)) {
        best = (int8_t)i;
        worst = late;
      }
    }
    return best;
  }

  // Called when a batch has actually been sent.
  void markSent(uint8_t i, uint32_t nowMs) {
    const uint16_t period = batch(i).periodMs;
    // Advance from the DEADLINE, not from now, so a late reply does not make
    // the whole schedule drift slower and slower. If we have fallen more than
    // a whole period behind, give up on catching up and resync -- otherwise a
    // stall leaves a batch permanently "due" and it monopolises the link.
    due_[i] += period;
    if ((int32_t)(nowMs - due_[i]) > (int32_t)period) due_[i] = nowMs + period;
    served_[SCHEDULES[preset_].first + i]++;
  }

  uint32_t servedCount(uint8_t i) const {
    return served_[SCHEDULES[preset_].first + i];
  }

  // What this schedule intends to spend, from the generated tables. The phone
  // shows it as the budget meter; the gauge reports it so a measured rate can
  // be compared against the intended one.
  float plannedValuesPerS() const {
    return SCHEDULES[preset_].milliValuesPerS / 1000.0f;
  }

  float plannedReqPerS() const {
    float total = 0.0f;
    const uint8_t n = batchCount();
    for (uint8_t i = 0; i < n; i++) total += 1000.0f / batch(i).periodMs;
    return total;
  }

 private:
  std::atomic<uint8_t> preset_{0};
  uint32_t due_[BATCH_COUNT] = {0}; // generated schedules can exceed eight slots
  uint32_t served_[BATCH_COUNT] = {0};
};
