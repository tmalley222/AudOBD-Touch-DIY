#pragma once
#include "config.h"
struct Cell {int x,y,w,h;};
inline Cell screenCell(int width,int height,uint8_t count,uint8_t slot){
 const int cols=width>height&&count>1?2:1,rows=(count+cols-1)/cols;
 const int w=width/cols,h=height/rows;return {(slot%cols)*w,(slot/cols)*h,w,h};
}
inline uint8_t thresholdLevel(float v,int warn,int alarm){return v>=alarm?2:v>=warn?1:0;}
inline bool highVoltage(float v,const GaugeOptions &o){return v*10>=o.voltsHigh;}
inline uint8_t voltageLevel(float v,const GaugeOptions &o){return v*10<=o.voltsLow||highVoltage(v,o)?2:v*10<=o.voltsWarn?1:0;}

// What a gauge tile shows for one signal. The newest sample wins when it is a
// fresh, valid reading. A lost request (timeout, adapter garble, no prompt)
// says nothing about the value, so the last good reading stays up until it is
// as old as the signal's age limit. A reply in which the car itself says there
// is no value (absent, unsupported, out of range, refused) shows why at once.
#include "store.h"
inline bool transportFailure(uint8_t q){
 return q==TIMEOUT||q==COMM_FAIL||q==NO_DATA||q==ADAPTER_ERROR||q==TRUNCATED||q==PARSE_ERROR;
}
inline const char *reasonCode(uint8_t q){
 switch(q){
  case NEVER_SAMPLED:return "wait";
  case VALID:return "no data";
  case OUT_OF_RANGE:return "rng";
  case NOT_AVAILABLE:case ABSENT:return "n/a";
  case NRC:return "nrc";
  case TIMEOUT:return "t/o";
  case NO_DATA:return "none";
  case COMM_FAIL:return "link";
  default:return "err";
 }
}
inline bool shownValue(const Store &st,uint8_t id,uint32_t now,uint32_t limit,float &value,const char *&why){
 Sample s;why="wait";
 if(!st.get(id,s))return false;
 if(s.validity==VALID&&sampleAge(now,s.atMs)<=limit){value=s.value;return true;}
 uint32_t at=0;float good=0;
 if(transportFailure(s.validity)&&st.lastGood(id,good,at)&&sampleAge(now,at)<=limit){value=good;return true;}
 why=reasonCode(s.validity);return false;
}

// Two air readings stop at the top of their 16 bits. The car's answer is then not
// a value but "more than this", which no older value may stand in for.
inline bool overRange(const Store &st,uint8_t id,uint32_t now,uint32_t limit){
 Sample s;return (id==SIG_DID_29D1||id==SIG_DID_4190)&&st.get(id,s)&&s.validity==OUT_OF_RANGE&&sampleAge(now,s.atMs)<=limit;
}

// OLED presentation has its own short dropout tolerance. Missing a reply,
// an omitted PID, or one invalid sensor sample must not blink the number off.
// Keep timestamps/quality untouched for recording, alerts and shift lights.
// Sustained channel loss still expires; link loss is a whole-screen message.
inline bool gaugeValue(const Store &st,uint8_t id,uint32_t now,uint32_t limit,float &value,const char *&why){
 const uint32_t hold=limit<5000?5000:limit;
 uint32_t at=0;why="wait";
 if(overRange(st,id,now,hold)){why="rng";return false;}
 if(st.lastGood(id,value,at)&&sampleAge(now,at)<=hold)return true;
 Sample s;if(st.get(id,s))why=reasonCode(s.validity);
 return false;
}

// Valid replies that are decode ceilings, not measurements: the wideband's
// 0xFFFF in fuel cut (both banks) and PID 0D's 0xFF speed saturation. Shown
// live as decoded, but never a session peak. Mirrors ARTIFACTS in the app.
inline bool decodeCeiling(uint8_t id,float v){
 return ((id==SIG_LAMBDA_B1S1||id==SIG_LAMBDA_B2S1)&&v>=1.9999f)||(id==SIG_VEHICLE_SPEED&&v>=254.5f);
}

// Session peaks are accumulated from raw ECU samples. The maximum absolute
// PID 70 sample is not a measured peak boost unless each sample was paired
// with its own barometric reading. Label and format that peak as absolute.
inline uint8_t peakDisplayId(uint8_t id){
 return id==SIG_BOOST_ACTUAL_A?SIG_BARO_PRESSURE:id;
}
inline const char *peakShortLabel(uint8_t id){
 return id==SIG_BOOST_ACTUAL_A?"MAP ABS":SIGNALS[id].shortLabel;
}

// Turns a decoded value into the text a tile shows, applying the signal's
// [signal.display] rule and the gauge's unit settings. False when the value
// cannot be shown yet -- boost before the first barometric reading -- with
// why saying so. The ECU value itself is never altered in the store.
#include <math.h>
#include <stdio.h>
#include <string.h>
// The value a gauge style scales against: the display transform applied
// (span -> %, gauge_pressure -> gauge kPa) but no metric/US conversion. False
// when a reference is missing -- boost before the first barometric reading.
inline bool displayBase(const Store &st,uint8_t id,float raw,float &v,const char *&why,
                        uint32_t now=0,uint32_t referenceAgeLimit=UINT32_MAX){
 const auto &d=SIG_DISPLAY[id];v=raw;
 if(d.kind==DK_SPAN){v=(raw-d.zero)/(d.full-d.zero)*100.f;v=v<0?0:v>100?100:v;}
 else if(d.kind==DK_GAUGE_PRESSURE){
  // Barometric pressure moves slowly, but an old reference cannot make a
  // current absolute pressure into a trustworthy gauge-pressure reading.
  float ref=0;uint32_t at=0;
  if(!st.lastGood(d.ref,ref,at)||sampleAge(now,at)>referenceAgeLimit){why="wait";return false;}
  v=raw-ref;
 }
 return true;
}
// Text and unit for a display-base value, with the gauge's unit settings.
inline void formatBase(uint8_t id,float v,const GaugeOptions &o,char *text,size_t n,const char *&unit){
 const auto &d=SIG_DISPLAY[id];
 unit=SIGNALS[id].unit;
 switch(d.kind){
  case DK_ENUM:{const char *t=sigStateText(id,v);snprintf(text,n,"%s",t?t:"?");unit="";return;}
  case DK_DURATION:{
   const long sec=v>0?(long)v:0;
   if(sec>=3600){snprintf(text,n,"%ld:%02ld",sec/3600,(sec%3600)/60);unit="h:min";}
   else{snprintf(text,n,"%ld:%02ld",sec/60,sec%60);unit="min:s";}
   return;}
  case DK_SPAN:snprintf(text,n,"%.0f",(double)v);unit="%";return;
  default:break;
 }
 int dec=0;
 if(!strcmp(unit,"degC")){if(o.tempUnit)v=v*1.8f+32;unit=o.tempUnit?"F":"C";}
 else if(!strcmp(unit,"km/h")){if(o.speedUnit){v*=.621371f;unit="mph";}}
 else if(!strcmp(unit,"kPa")){
  if(o.pressureUnit==1){v*=.1450377f;unit="psi";dec=d.highPressure?0:1;}
  else if(o.pressureUnit==2||d.highPressure){v*=.01f;unit="bar";dec=d.highPressure?0:2;}
 }
 else if(!strcmp(unit,"lambda")){unit="lam";dec=3;}
 else if(!strcmp(unit,"V"))dec=1;
 if(d.decimals>=0)dec=d.decimals;
 // A reading that rounds to zero prints as 0, never -0.
 if(fabsf(v)<0.5f*powf(10.f,(float)-dec))v=0;
 snprintf(text,n,"%.*f",dec,(double)v);
}
inline bool formatReading(const Store &st,uint8_t id,float raw,const GaugeOptions &o,
                          char *text,size_t n,const char *&unit,const char *&why,
                          uint32_t now=0,uint32_t referenceAgeLimit=UINT32_MAX){
 float v=raw;
 if(!displayBase(st,id,raw,v,why,now,referenceAgeLimit)){unit=SIGNALS[id].unit;return false;}
 formatBase(id,v,o,text,n,unit);
 return true;
}
// Where a display-base value sits on the signal's fixed gauge scale, 0..1.
inline float scaleFraction(uint8_t id,float base){
 const auto &s=SIG_SCALE[id];if(!s.have)return 0;
 const float f=(base-s.lo)/(s.hi-s.lo);return f<0?0:f>1?1:f;
}
inline float scaleCentre(uint8_t id){
 const auto &s=SIG_SCALE[id];return s.have&&s.centred?(s.centre-s.lo)/(s.hi-s.lo):0;
}
