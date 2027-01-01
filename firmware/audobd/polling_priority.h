#pragma once
#include <stdint.h>

// How the car link is shared. Stored with the gauge settings by older software.
enum PollMode : uint8_t { POLL_GAUGES_FIRST, POLL_BALANCED, POLL_HEALTH_FIRST,
                          POLL_GAUGES_ONLY, POLL_CUSTOM };
enum PollPhone : uint8_t { PHONE_SAME, PHONE_LOWER, PHONE_EXISTING };
enum PollBackground : uint8_t { BACKGROUND_LIGHT, BACKGROUND_NORMAL,
                                BACKGROUND_THOROUGH, BACKGROUND_OFF };
struct PollingPriority {
  uint8_t mode=0, gauges=0, phone=PHONE_LOWER, background=BACKGROUND_LIGHT;
  uint8_t checks=0x1f, health=0, faults=0;
  uint8_t version=1;
};
inline PollingPriority defaultPollingPriority(){return PollingPriority{};}
inline bool pollingPriorityValid(const PollingPriority &p){
  return p.version==1 && p.mode<=POLL_CUSTOM && p.gauges<=2 &&
    p.phone<=PHONE_EXISTING && p.background<=BACKGROUND_OFF &&
    p.checks<=0x1f && p.health<=1 && p.faults<=1;
}
// All logging plans share this baseline. Older apps' dormant mode fields
// remain round-trippable and never activate a new selection.
inline PollingPriority automaticPolling(){
  PollingPriority p;
  p.mode=POLL_GAUGES_FIRST;p.gauges=0;p.phone=PHONE_LOWER;p.background=BACKGROUND_LIGHT;
  p.checks=0x1f;p.health=0;p.faults=0;
  return p;
}
inline uint32_t backgroundIntervalMs(const PollingPriority &p){
  if(p.background==BACKGROUND_OFF)return UINT32_MAX;
  uint32_t interval=p.background==BACKGROUND_LIGHT?350:
    p.background==BACKGROUND_NORMAL?200:120;
  if(p.health)interval=interval*3/4;
  return interval;
}
inline uint32_t screenGapBudgetMs(const PollingPriority &p){
  return p.gauges==0?180:p.gauges==1?350:600;
}
inline bool automaticFaultsEnabled(const PollingPriority &p){
  return p.background!=BACKGROUND_OFF&&p.faults==0;
}
