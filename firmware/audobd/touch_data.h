// What the touch screens read: current values as shown, the last minute of
// each reading, full-throttle pulls, the drive's speed trace and marks.
//
// On this model touch_data.cpp also provides views.h (peaks and lows), so the
// phone's requests work unchanged. Core 1 only.
#pragma once
#include <stdint.h>
#include "touch_heat.h"
#include "touch_pull.h"
#include "trace_store.h"

// The reading as a tile would show it, in display-base units.
bool touchValue(uint8_t id,float &base);
// Its value this many seconds ago (0-60), between points; NAN when unknown.
float touchBack(uint8_t id,float seconds);
bool touchRange(uint8_t id,float &lo,float &hi);   // last minute, every sample
float touchAverage(uint8_t id);
float touchSlope(uint8_t id);                      // change per minute
void touchKeep(uint8_t id);                        // keeps the graph of a reading that is on Drive
const PullMeter &touchPulls();
// The last `seconds` only: lowest, highest and mean of the graph's points.
bool touchSpan(uint8_t id,float seconds,float &lo,float &hi,float &mean);
#if AUDOBD_MONITOR
// Location of the highest individual boost reading within this time window.
bool touchBoostPeak(float seconds,float &value,float &age);
#endif
// The pull kept for comparison until it is cleared; .have says whether there is one.
const PullResult &touchPinned();
void touchPin(bool on);                            // on: the last pull
// Charge air above outside air now, both readings fresh; NAN otherwise.
float touchOver();
const HeatMap &touchHeat();
const Recovery &touchRecovery();
// How a reading is arriving: age of the newest good one, how many a second in
// the last full 5 s, and what the newest answer was.
// The two readings a calculated one is made of; false for any other reading.
bool touchParts(uint8_t id,uint8_t &a,uint8_t &b);
struct TouchFlow{bool have;float age,perSecond;uint8_t state;};   // state: Validity of the newest answer
TouchFlow touchFlow(uint8_t id);

#if AUDOBD_MONITOR
// Up to 60 s at 4 Hz. Points go newest to oldest, with gaps left as NaN.
struct TouchSeries{
 float value[241];
 int last;
 void read(uint8_t id,float seconds);
 float at(float index)const;
};
#endif

// Fifteen seconds of readings, held still to be looked at.
struct TouchMoment{
#if AUDOBD_MONITOR
 static constexpr uint8_t MAX=11;  // three trace channels plus eight dashboard fields
#else
 static constexpr uint8_t MAX=9;
#endif
 static constexpr uint8_t N=61;static constexpr float SPAN=15;
 uint8_t ids[MAX],count=0;uint16_t v[MAX][N];      // newest first, a quarter second apart
 bool have=false;uint32_t atMs=0,tripSecond=0;
 int row(uint8_t id)const{for(uint8_t i=0;i<count;i++)if(ids[i]==id)return i;return -1;}
 float back(uint8_t id,float seconds)const;
};
void touchCapture(TouchMoment &m,const uint8_t *ids,uint8_t count,uint32_t now);

// Speed over the whole drive, thinned as it grows.
struct TripTrace{
 static constexpr uint8_t N=100;
 uint8_t kmh[N];uint8_t count=0;uint16_t step=1;uint32_t last=0;   // 255: no reading
 void clear(){count=0;step=1;last=0;}
 void add(uint32_t second,float v){
  if(second<last)clear();
  if(count&&second<last+step)return;
  if(count==N){for(uint8_t i=0;i<N/2;i++)kmh[i]=kmh[i*2];count=N/2;step*=2;if(second<last+step)return;}
  last=second;kmh[count++]=v>=0&&v<255?uint8_t(v):255;
 }
};
const TripTrace &touchTrip();

// Marks wait here until the phone says it stored them with its recording.
enum MarkState:uint8_t{MARK_WAITING,MARK_SAVED,MARK_LOST};
struct TouchMark{uint16_t id;uint32_t atMs,tripSecond;MarkState state;};
constexpr uint8_t TOUCH_MARKS=12;
enum MarkResult:uint8_t{MR_ADDED,MR_NO_DATA,MR_NO_PHONE,MR_FULL};
MarkResult touchMark(uint32_t now);
bool touchUnmark();                                // the newest, while still unsent
uint8_t touchMarks(const TouchMark *&list);
// Marks old enough to send (the undo time has passed) and not answered yet.
bool touchMarkDue(const TouchMark &m,uint32_t now);
void touchMarkAnswer(uint16_t id,bool saved);
