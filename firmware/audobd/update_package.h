// What the phone sends to the gauge: 192 bytes that say what follows, signed,
// and then the bytes themselves. tools/make_update.py writes it.
//
//   0 "AOUP"   4 format (1)   5 kind   6 clip number   7 zero   8 size (LE)
//  12 SHA-256 of what follows   44 model   60 version   84 zeros
// 128 ECDSA P-256 signature of the first 128 bytes, r then s
//
// Pure and host-testable: no Arduino.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum UpdateKind:uint8_t{UP_NONE,UP_SOFTWARE,UP_CLIP};
constexpr size_t UP_HEADER=192,UP_SIGNED=128;
constexpr uint8_t UP_CLIPS=11;               // clip numbers, as clipMs() counts them
struct UpdateInfo{UpdateKind kind;uint8_t clip;uint32_t size;uint8_t sha[32];char model[17],version[25];};

inline bool updateParse(const uint8_t *h,size_t n,UpdateInfo &u){
 u={};if(n!=UP_HEADER||memcmp(h,"AOUP",4)||h[4]!=1||h[7])return false;
 if(h[5]!=UP_SOFTWARE&&h[5]!=UP_CLIP)return false;
 for(size_t i=84;i<UP_SIGNED;i++)if(h[i])return false;
 u.kind=UpdateKind(h[5]);u.clip=h[6];u.size=uint32_t(h[8])|uint32_t(h[9])<<8|uint32_t(h[10])<<16|uint32_t(h[11])<<24;
 memcpy(u.sha,h+12,32);memcpy(u.model,h+44,16);memcpy(u.version,h+60,24);
 return u.size&&(u.kind!=UP_CLIP||u.clip<UP_CLIPS);
}

// Each packet starts with its place in the file. One that arrives twice is
// skipped; after a gap nothing is taken until the phone goes back to `next`.
class UpdateFlow{
public:
 enum Take:uint8_t{SKIP,TAKE,GAP};
 void start(uint32_t size){size_=size;next_=0;gap_=false;}
 void again(){gap_=false;}
 // skip: how much of the packet was already here.
 Take packet(uint32_t at,size_t n,size_t room,size_t &skip){
  skip=0;if(!n||at>size_||n>size_-at)return SKIP;
  if(at+n<=next_)return SKIP;
  if(at>next_||n-(next_-at)>room){if(gap_)return SKIP;gap_=true;return GAP;}
  skip=next_-at;next_=uint32_t(at+n);gap_=false;return TAKE;
 }
 uint32_t next()const{return next_;}
 bool done()const{return size_&&next_==size_;}
private:
 uint32_t size_=0,next_=0;bool gap_=false;
};
