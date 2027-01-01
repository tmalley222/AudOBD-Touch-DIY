#pragma once
#include <stdint.h>

// Keep a fixed display clock despite variable drawing/phone work. Missed
// slots are skipped; never draw queued old frames to catch up.
class DisplayCadence {
 public:
  static constexpr uint32_t periodMs=25;
  bool due(uint32_t now){
    const uint32_t elapsed=now-last_;
    if(elapsed<periodMs)return false;
    const uint32_t slots=elapsed/periodMs;
    skipped_+=slots-1;last_+=slots*periodMs;return true;
  }
  uint32_t skipped()const{return skipped_;}
 private:
  uint32_t last_=0,skipped_=0;
};
