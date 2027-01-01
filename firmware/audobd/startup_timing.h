#pragma once
#include <stdint.h>

// One timer for all displays. The loop keeps servicing the radio, recorder and
// controls while the start card is visible. Elapsed times also work at wrap.
class StartupTiming {
 public:
  static constexpr uint32_t logoMs = 3600, readMs = 1000;

  void replay(uint32_t now) {
    began_ = now;
    reading_ = skipped_ = false;
  }
  uint32_t elapsed(uint32_t now) const { return now - began_; }
  bool logo(uint32_t now) const { return !skipped_ && elapsed(now) < logoMs; }
  bool canSkip(uint32_t now) const {
    return logo(now) || (!skipped_ && reading_ && now - readyAt_ < readMs);
  }
  void skip() { skipped_ = true; }
  bool handoff(uint32_t now, bool ready) {
    if (logo(now) || !ready) { reading_ = false; return false; }
    if (skipped_) return true;
    if (!reading_) { readyAt_ = now; reading_ = true; }
    return now - readyAt_ >= readMs;
  }

 private:
  uint32_t began_ = 0, readyAt_ = 0;
  bool reading_ = false, skipped_ = false;
};
