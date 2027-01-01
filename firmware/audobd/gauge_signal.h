#pragma once
#include "hardware.h"
#include "store.h"
#include <math.h>

// Display-only slot. Never sent to the ECU or inserted into the raw stream.
constexpr uint8_t SLOT_FAN_AVERAGE = 254;
static_assert(SIG_COUNT < SLOT_FAN_AVERAGE, "Reserve display-only slot IDs");
// Touch only: worked out on the gauge from other readings, or from the drive.
enum CalcSlot:uint8_t{SLOT_OVER=240,SLOT_TRIM_1,SLOT_TRIM_2,SLOT_MIXTURE,SLOT_RAIL_GAP,SLOT_DRIVE_TIME,SLOT_DISTANCE,SLOT_AVERAGE_SPEED,SLOT_CLOCK,SLOT_CALC_END};
static_assert(int(SIG_COUNT) <= int(SLOT_OVER), "Reserve display-only slot IDs");
constexpr bool calcSlot(uint16_t id){return id==SLOT_FAN_AVERAGE||(id>=SLOT_OVER&&id<SLOT_CALC_END);}
inline bool gaugeSlotEligible(uint16_t id) {
 return (AUDOBD_TRI && id==SLOT_FAN_AVERAGE) || (AUDOBD_TOUCH && calcSlot(id)) ||
        (id<SIG_COUNT && SIGNALS[id].gaugeOk);
}
// Extras have no trace of their own: the few on a screen share these places,
// and the one unused for longest gives its place up. Peaks are kept for all.
template<uint8_t N>struct ExtraPool{
 uint8_t id[N];uint32_t used[N];
 void clear(){for(uint8_t i=0;i<N;i++){id[i]=255;used[i]=0;}}
 int find(uint8_t want)const{for(uint8_t i=0;i<N;i++)if(id[i]==want)return i;return -1;}
 // The place for `want`; `fresh` when it held something else until now.
 uint8_t claim(uint8_t want,uint32_t now,bool &fresh){
  int at=find(want);fresh=at<0;
  if(fresh){at=0;for(uint8_t i=0;i<N;i++){if(id[i]==255){at=i;break;}if(sampleAge(now,used[i])>sampleAge(now,used[at]))at=i;}id[at]=want;}
  used[at]=now;return uint8_t(at);
 }
};
inline uint8_t gaugeScaleId(uint8_t id) {
 return AUDOBD_TRI && id==SLOT_FAN_AVERAGE ? SIG_FAN_1_ACTIVATION : id;
}
struct FanAverageReading {
 float value=0;uint32_t at=0,seqA=0,seqB=0;uint8_t mask=0;
};
inline bool fanAverageReading(const Store &st,uint32_t now,FanAverageReading &out) {
 Sample a={},b={};const bool haveA=st.get(SIG_FAN_1_ACTIVATION,a),haveB=st.get(SIG_FAN_2_ACTIVATION,b);
 out={};out.seqA=a.seq;out.seqB=b.seq;
 const bool validA=haveA&&a.validity==VALID&&isfinite(a.value)&&sampleAge(now,a.atMs)<=12000;
 const bool validB=haveB&&b.validity==VALID&&isfinite(b.value)&&sampleAge(now,b.atMs)<=12000;
 out.mask=(validA?1:0)|(validB?2:0);
 if(!out.mask)return false;
 out.value=validA&&validB?(a.value+b.value)*0.5f:validA?a.value:b.value;
 out.at=validA&&validB?(sampleAge(now,a.atMs)<sampleAge(now,b.atMs)?a.atMs:b.atMs):validA?a.atMs:b.atMs;
 return true;
}
