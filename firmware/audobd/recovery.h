#pragma once
#include "reply.h"
#include <stdio.h>

// One request per original schedule slot, including recovery. Never run a
// blocking sweep that steals every other batch's turn. Repeated bad batches
// fall back to one PID at a time; periodically try the full batch again.
class BatchRecovery {
 public:
  void reset(){failures_=cursor_=singles_=0;split_=false;}
  bool split()const{return split_;}
  BatchDef request(const BatchDef &batch,char *wire,size_t cap){
    if(!split_||singles_>=30){probing_=true;return batch;}
    probing_=false;
    const auto &def=SIGNALS[batch.signals[cursor_]];
    BatchDef one=batch;one.count=0;
    // A shared PID remains one transaction with all of its decoded signals.
    for(uint8_t i=0;i<batch.count;i++)
      if(SIGNALS[batch.signals[i]].key==def.key)one.signals[one.count++]=batch.signals[i];
    const unsigned bytes=1+(def.type==MT_UDS22?2:1)+def.width;
    one.frames=(uint8_t)(bytes<=7?1:1+(bytes-6+6)/7);
    if(def.type==MT_UDS22)snprintf(wire,cap,"STPX H:%03X, D:22%04X, R:%u",(unsigned)def.tx,(unsigned)def.key,(unsigned)one.frames);
    else snprintf(wire,cap,"01%02X%u",(unsigned)def.key,(unsigned)one.frames);
    one.request=wire;
    do{cursor_=(uint8_t)((cursor_+1)%batch.count);}while(cursor_&&SIGNALS[batch.signals[cursor_]].key==def.key);
    singles_++;
    return one;
  }
  void result(bool usable){
    if(!probing_)return;
    if(usable){reset();return;}
    if(failures_<2)failures_++;
    if(failures_>=2){split_=true;singles_=0;}
  }
 private:
  uint8_t failures_=0,cursor_=0,singles_=0;
  bool split_=false,probing_=true;
};

inline bool batchUsable(const BatchDef &b,const Store &st){
  bool decoded=false;
  for(uint8_t i=0;i<b.count;i++){
    Sample s;
    if(!st.get(b.signals[i],s))return false;
    // An ECU can omit an unsupported PID. Do not slow every good member
    // down by splitting a structurally valid partial response forever.
    if(s.validity==ABSENT)continue;
    if(s.validity!=VALID&&s.validity!=OUT_OF_RANGE&&s.validity!=NOT_AVAILABLE)return false;
    decoded=true;
  }
  return decoded;
}
