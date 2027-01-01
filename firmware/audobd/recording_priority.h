#pragma once
#include "store.h"

// RECORDING_REQUESTS is generated from signals/recording.toml for both the gauge and the phone.
// Use newly received raw percentage points. A stale value, a failed read
// or a reconnect cannot manufacture a pedal/load change. Hold briefly after
// the last rise or sustained demand to capture the return to steady driving.
enum RecordingPhase : uint8_t { RECORD_CRUISE, RECORD_PULL, RECORD_IDLE, RECORD_WARMUP };
class RecordingDemand {
 public:
  bool update(const Store &st,uint32_t now) {
    const bool pedal=pedal_.observe(st,now,SIG_PEDAL_D,10,50);
    const bool load=load_.observe(st,now,SIG_LOAD_CALCULATED,15,70);
    if(pedal||load){active_=true;last_=now;}
    if(active_&&sampleAge(now,last_)>=2000)active_=false;
    if(!active_)since_=now;
    return active_;
  }
  // A long climb is not a pull: after this the rest gets a turn again.
  bool longHaul(uint32_t now) const {return active_&&sampleAge(now,since_)>=20000;}
 private:
  struct Input {
    uint32_t seq=0,at=0;
    float value=0;
    bool known=false;
    bool observe(const Store &st,uint32_t now,uint8_t id,float step,float sustained) {
      Sample s={};
      if(!st.get(id,s)||s.seq==seq)return false;
      seq=s.seq;
      if(s.validity!=VALID||sampleAge(now,s.atMs)>750){known=false;return false;}
      const bool rise=known&&sampleAge(s.atMs,at)<=750&&s.value-value>=step;
      known=true;at=s.atMs;value=s.value;
      return rise||s.value>=sustained;
    }
  } pedal_,load_;
  bool active_=false;
  uint32_t last_=0,since_=0;
};
