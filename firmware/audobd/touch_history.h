// What the touch gauge remembers about each reading for its graphs: the last
// 60 seconds, sampled as shown (display-base units, half floats), and the true
// lowest and highest sample of the same minute.
//
// Quick readings keep four points a second, the rest one. Nothing here is a
// recording: the phone has every sample.
//
// Pure and host-testable: no Arduino.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "trace_store.h"

struct MinuteRange{                          // 13 blocks of 5 s cover 60-65 s
 uint16_t lo[13],hi[13];
 void clear(){for(auto &v:lo)v=halfPack(NAN);for(auto &v:hi)v=halfPack(NAN);}
 void add(uint32_t block,float v){
  const uint8_t i=uint8_t(block%13);const float a=halfUnpack(lo[i]),b=halfUnpack(hi[i]);
  if(!(a<=v))lo[i]=halfPack(v);if(!(b>=v))hi[i]=halfPack(v);
 }
 void open(uint32_t block){lo[block%13]=hi[block%13]=halfPack(NAN);}
 bool get(float &a,float &b)const{
  a=INFINITY;b=-INFINITY;
  for(uint8_t i=0;i<13;i++){const float l=halfUnpack(lo[i]),h=halfUnpack(hi[i]);if(l<a)a=l;if(h>b)b=h;}
  return a<=b;
 }
};
// A ring of evenly spaced points in caller-owned memory.
struct EvenTrace{
 uint16_t *at=nullptr;uint16_t size=0,head=0;
 void begin(uint16_t *memory,uint16_t n){at=memory;size=n;head=0;for(uint16_t i=0;i<n;i++)at[i]=halfPack(NAN);}
 void push(float v){if(!size)return;at[head]=halfPack(v);head=uint16_t((head+1)%size);}
 // 0 is the newest point.
 float back(uint16_t i)const{return i<size?halfUnpack(at[(head+2*size-1-i)%size]):NAN;}
};
// Change per minute over the last 45 s of one-second points, from the mean of
// five points at each end, so one-degree steps do not swing it.
inline float tracePerMinute(const EvenTrace &t,uint16_t perSecond=1){
 float a=0,b=0;uint8_t na=0,nb=0;
 for(uint8_t i=0;i<5;i++){
  const float x=t.back(uint16_t(i*perSecond)),y=t.back(uint16_t((40+i)*perSecond));
  if(isfinite(x)){a+=x;na++;}if(isfinite(y)){b+=y;nb++;}
 }
 return na<3||nb<3?0:(a/na-b/nb)/40.f*60.f;
}
// A smooth curve through even points; `get(i)` is point i, NAN when missing.
// Whole-number steps are rounded off, peaks and dips keep their true height,
// and the curve never swings past its points (Fritsch-Carlson slopes).
template<typename Get>float traceSmooth(Get get,float at){
 const int i=int(at);const float f=at-i;
 auto soft=[&](int k)->float{
  const float v=k<0?NAN:get(k);if(k<=0||!isfinite(v))return v;
  const float a=get(k-1),b=get(k+1);if(!isfinite(a)||!isfinite(b))return v;
  return (v>a&&v>b)||(v<a&&v<b)?v:(a+2*v+b)/4;
 };
 const float p1=soft(i);if(f<.001f||!isfinite(p1))return p1;
 const float p2=soft(i+1);if(!isfinite(p2))return NAN;
 const float p0=soft(i-1),p3=soft(i+2),d1=p2-p1,d0=isfinite(p0)?p1-p0:d1,d2=isfinite(p3)?p3-p2:d1;
 auto slope=[](float a,float b){return a*b<=0?0.f:2*a*b/(a+b);};
 const float m1=slope(d0,d1),m2=slope(d1,d2),f2=f*f,f3=f2*f;
 return (2*f3-3*f2+1)*p1+(f3-2*f2+f)*m1+(3*f2-2*f3)*p2+(f3-f2)*m2;
}
