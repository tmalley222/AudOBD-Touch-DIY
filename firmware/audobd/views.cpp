#include "hardware.h"
#if !AUDOBD_TOUCH
#include "views.h"

#include <Arduino.h>
#include <math.h>
#include <stdlib.h>

#include "disp.h"
#include "obd.h"
#include "signals.inc"
#include "store.h"
#include "display_rules.h"
#include "boost_trace.h"
#include "trace_store.h"
#include "config.h"

#include "preview.h"
// The screens' store: the car's, or preview data before the car answers.

namespace {

// Raw acquisition channels do not need display history. Allocate the 64-point
// traces only for eligible gauge signals as the capture catalogue grows.
const uint8_t HIST = 64;
constexpr uint8_t EXTRA_CHANNELS=4;
constexpr uint8_t ownChannels(){uint8_t n=0;for(uint16_t i=0;i<SIG_COUNT;i++)if(SIGNALS[i].gaugeOk&&!SIG_EXTRA[i])n++;return n;}
constexpr uint16_t historyCapacity(){return ownChannels()+EXTRA_CHANNELS+(AUDOBD_TRI?1:0);}
constexpr uint16_t HISTORY_CHANNELS=historyCapacity();
static_assert(HISTORY_CHANNELS>0 && HISTORY_CHANNELS<255,"history slot IDs");
// ESP32 has more heap than its static DRAM linker segment. Allocate once at
// startup, never in the render/poll loops; current numeric readings still work
// if trace allocation fails.
TraceRing<HIST> *hist=nullptr;
uint8_t historySlot[SIG_COUNT];
ExtraPool<EXTRA_CHANNELS> extraPool;float extraPeak[SIG_EXTRAS];
uint32_t lastSeq[HISTORY_CHANNELS];
#if AUDOBD_TRI
uint32_t fanSeqA=0,fanSeqB=0;uint8_t fanMask=0;
#endif
uint8_t historyIndex(uint8_t id){
 if(AUDOBD_TRI&&id==SLOT_FAN_AVERAGE)return HISTORY_CHANNELS-1;
 return id<SIG_COUNT?historySlot[id]:255;
}
float peak[HISTORY_CHANNELS];
bool havePeak[HISTORY_CHANNELS];
// Session extremes of the history values (display-base units), for the
// range and peak styles. Reset with the peaks.
float lowest[HISTORY_CHANNELS],highest[HISTORY_CHANNELS];
bool haveExtremes[HISTORY_CHANNELS];

// Drawing the trace of an extra is what keeps it going.
void keepExtra(uint8_t id){
 if(id>=SIG_COUNT||!SIG_EXTRA[id])return;
 bool fresh;const uint8_t at=ownChannels()+extraPool.claim(id,millis(),fresh);if(!fresh)return;
 for(uint8_t &slot:historySlot)if(slot==at)slot=255;
 historySlot[id]=at;if(hist)hist[at].clear();lastSeq[at]=0;havePeak[at]=haveExtremes[at]=false;
}
uint32_t baroAgeLimit(){return 8000;} // Adaptive context polling is nominally 1.8 s.

}  // namespace

void viewsBegin() {
#if AUDOBD_TRI
 fanSeqA=fanSeqB=0;fanMask=0;
#endif
  if(!hist)hist=static_cast<TraceRing<HIST>*>(calloc(HISTORY_CHANNELS,sizeof(*hist)));
  for(uint16_t slot=0;slot<HISTORY_CHANNELS;slot++){
    if(hist)hist[slot].clear();
    lastSeq[slot]=0;
    havePeak[slot]=haveExtremes[slot]=false;peak[slot]=0;
  }
  uint8_t slot=0;
  for (uint16_t i = 0; i < SIG_COUNT; i++) {
    if(!SIGNALS[i].gaugeOk||SIG_EXTRA[i]){historySlot[i]=255;continue;}
    historySlot[i]=slot;
    slot++;
  }
  extraPool.clear();for(float &p:extraPeak)p=NAN;
}

void viewsResetPeaks() {
  for (uint16_t slot = 0; slot < HISTORY_CHANNELS; slot++)
    havePeak[slot] = haveExtremes[slot] = false;
  for(float &p:extraPeak)p=NAN;
}

void viewsTick(uint32_t nowMs) {
  (void)nowMs;
  auto record=[&](uint16_t i){
    if (!SIGNALS[i].gaugeOk) return;
    const uint8_t slot=historySlot[i];
    Sample s;
    if (!displayStore().get((uint8_t)i, s)) return;
    if(SIG_EXTRA[i]){float &p=extraPeak[SIG_EXTRA[i]-1];if(s.validity==VALID&&!(p>=s.value))p=s.value;}
    if(slot==255)return;
    // Only record genuinely NEW samples. Re-recording the same reading every
    // frame would draw a flat trace that says "nothing changed" when the truth
    // is "nothing arrived".
    if (s.seq == lastSeq[slot]) return;
    lastSeq[slot] = s.seq;
    // History is kept in display-base units (span as %, boost as gauge
    // pressure) so gauge styles can draw it on the signal's fixed scale.
    float trace=s.validity==VALID?s.value:NAN;
    if(isfinite(trace)&&SIG_DISPLAY[i].kind==DK_SPAN){
      const auto &d=SIG_DISPLAY[i];
      trace=(trace-d.zero)/(d.full-d.zero)*100.f;trace=trace<0?0:trace>100?100:trace;
    }
    if(!hist)return;
    if(SIG_DISPLAY[i].kind==DK_GAUGE_PRESSURE&&s.validity==VALID){
      // Unpacked only when a boost sample arrives; the loop task has room.
      float baro[HIST];uint32_t baroAt[HIST];
      const uint8_t n=hist[historySlot[SIG_BARO_PRESSURE]].copy(baro,baroAt,HIST);
      if(!pairedBoost(s.value,s.atMs,baro,baroAt,n,baroAgeLimit(),trace))trace=NAN;
    }
    hist[slot].push(trace,s.atMs);
    if (s.validity==VALID&&!decodeCeiling((uint8_t)i,s.value)&&(!havePeak[slot] || s.value > peak[slot])) { peak[slot] = s.value; havePeak[slot] = true; }
    if (isfinite(trace)) {
      if (!haveExtremes[slot]) { lowest[slot] = highest[slot] = trace; haveExtremes[slot] = true; }
      else { if (trace < lowest[slot]) lowest[slot] = trace; if (trace > highest[slot]) highest[slot] = trace; }
    }
  };
  // Process barometric samples first if both values arrived between frames.
  record(SIG_BARO_PRESSURE);
  for (uint16_t i = 0; i < SIG_COUNT; i++) if(i!=SIG_BARO_PRESSURE)record(i);
#if AUDOBD_TRI
  FanAverageReading fan;const bool valid=fanAverageReading(displayStore(),nowMs,fan);
  const uint8_t slot=HISTORY_CHANNELS-1;
  if(hist&&(fan.seqA!=fanSeqA||fan.seqB!=fanSeqB||fan.mask!=fanMask)){
   fanSeqA=fan.seqA;fanSeqB=fan.seqB;fanMask=fan.mask;
   const float v=valid?fan.value:NAN;
   hist[slot].push(v,valid?fan.at:nowMs);
   if(valid){
    if(!havePeak[slot]||v>peak[slot]){peak[slot]=v;havePeak[slot]=true;}
    if(!haveExtremes[slot]){lowest[slot]=highest[slot]=v;haveExtremes[slot]=true;}
    else{lowest[slot]=fminf(lowest[slot],v);highest[slot]=fmaxf(highest[slot],v);}
   }
  }
#endif
}

uint8_t viewHistory(uint8_t id,float *values,uint32_t *at,uint8_t max){
 keepExtra(id);
 if(!hist||historyIndex(id)>=HISTORY_CHANNELS)return 0;
 return hist[historyIndex(id)].copy(values,at,max);
}
bool viewExtremes(uint8_t id,float &lo,float &hi){
 if(historyIndex(id)>=HISTORY_CHANNELS)return false;
 const uint8_t slot=historyIndex(id);
 if(!haveExtremes[slot])return false;lo=lowest[slot];hi=highest[slot];return true;
}
bool viewPeak(uint8_t id,float &value){
 if(id<SIG_COUNT&&SIG_EXTRA[id]){value=extraPeak[SIG_EXTRA[id]-1];return isfinite(value);}
 if(historyIndex(id)>=HISTORY_CHANNELS)return false;
 const uint8_t slot=historyIndex(id);
 if(!havePeak[slot])return false;value=peak[slot];return true;
}
void viewTrace(uint8_t id,uint32_t now,uint32_t maxGap){
 keepExtra(id);
 if(!hist||historyIndex(id)>=HISTORY_CHANNELS)return;
 float v[HIST];uint32_t at[HIST];const uint8_t n=hist[historyIndex(id)].copy(v,at,HIST);float lo=INFINITY,hi=-INFINITY;
 for(uint8_t k=0;k<n;k++)if(sampleAge(now,at[k])<=30000&&isfinite(v[k])){lo=fminf(lo,v[k]);hi=fmaxf(hi,v[k]);}
 if(!isfinite(lo)||!isfinite(hi))return;
 if(hi-lo<.01f){lo-=.5f;hi+=.5f;}
 bool connected=false;int px=0,py=0;uint32_t previous=0;
 for(uint8_t i=0;i<n;i++){
  const uint32_t age=sampleAge(now,at[i]);
  if(age>30000||!isfinite(v[i])){connected=false;continue;}
  const int w=dispW()-1,h=dispH()-2;
  const int x=w-(int)(age*w/30000),y=h-(int)((v[i]-lo)/(hi-lo)*(h-35));
  if(connected&&at[i]-previous<=maxGap)dispLine((int16_t)px,(int16_t)py,(int16_t)x,(int16_t)y);
  connected=true;px=x;py=y;previous=at[i];
 }
}
#endif
