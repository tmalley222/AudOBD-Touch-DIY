#pragma once
#include "signals.inc"

// Wire format [version, mode, target milliseconds, ...catalogue IDs]. The
// presence of this field advertises support. Legacy polling bytes never opt in.
enum LogMode : uint8_t { LOG_AUTO, LOG_VISIBLE, LOG_SELECTED, LOG_SELECTED_ONLY };
constexpr uint8_t LOG_PICKS=6;
struct LoggingPlan {
  uint16_t targetMs=250;
  uint8_t mode=LOG_AUTO,count=0,ids[LOG_PICKS]={};
  bool valid() const {
    if(mode>LOG_SELECTED_ONLY||count>LOG_PICKS||(mode>=LOG_SELECTED&&!count))return false;
    if(targetMs!=100&&targetMs!=250&&targetMs!=500&&targetMs!=1000)return false;
    for(uint8_t i=0;i<count;i++){
      const uint8_t id=ids[i];
      if(id>=SIG_COUNT||!SIGNALS[id].capture||!SIGNALS[id].supported)return false;
      for(uint8_t k=0;k<i;k++)if(ids[k]==id)return false;
    }
    return true;
  }
};
