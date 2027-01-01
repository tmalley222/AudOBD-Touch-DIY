// One signal's recent samples in 4 bytes each instead of 8.
//
// Values are IEEE half floats: 11 significant bits, so an RPM near 7000 is
// kept to 4, rail pressure near 25000 kPa to 16, lambda to 0.0005. Traces are
// a few dozen pixels tall; live numbers, peaks and recordings never come from
// here. Times are stored as the gap since the previous sample. A gap of 65 s
// or more is kept as 65.535 s, so an old sample can look somewhat newer than
// it is, but never newer than 65 s before its successor.
//
// Pure and host-testable: no Arduino.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

inline uint16_t halfPack(float f){
 if(isnan(f))return 0x7E00;
 const uint16_t sign=signbit(f)?0x8000:0;f=fabsf(f);
 if(f>=65520.f)return sign|0x7C00;
 if(f<6.103515625e-5f)return sign|uint16_t(lrintf(f*16777216.f));  // subnormal
 int e;const float m=frexpf(f,&e);                                  // m in [.5,1)
 return uint16_t(sign|(((e+14)<<10)+(lrintf(m*2048.f)-1024)));       // carry rolls into e
}
inline float halfUnpack(uint16_t h){
 const int e=(h>>10)&31;const int m=h&1023;
 const float v=e==31?(m?NAN:INFINITY):e?ldexpf(float(m+1024),e-25):ldexpf(float(m),-24);
 return h&0x8000?-v:v;
}

template<uint8_t N> struct TraceRing{
 uint16_t value[N],gap[N];uint32_t newest;uint8_t head,fill;
 void clear(){head=fill=0;newest=0;}
 void push(float v,uint32_t at){
  const uint32_t d=fill?at-newest:0;
  value[head]=halfPack(v);gap[head]=uint16_t(d>65535u?65535u:d);newest=at;
  head=uint8_t((head+1)%N);if(fill<N)fill++;
 }
 // Newest `max` samples, oldest first.
 uint8_t copy(float *v,uint32_t *at,uint8_t max)const{
  const uint8_t n=fill<max?fill:max;uint32_t t=newest;
  for(uint8_t i=n;i-->0;){
   const uint8_t k=uint8_t((head+2*N-n+i)%N);v[i]=halfUnpack(value[k]);at[i]=t;t-=gap[k];
  }
  return n;
 }
};
