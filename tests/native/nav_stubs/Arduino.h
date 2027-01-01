#pragma once
#include <stdint.h>
#include <stdio.h>
#include <algorithm>
inline uint32_t fakeNow=1000;
inline uint32_t millis(){return fakeNow;}
template<class T> T max(T a,T b){return std::max(a,b);}
template<class T> T constrain(T x,T low,T high){return std::max(low,std::min(x,high));}
struct SerialStub {
 template<class... T> void printf(const char*,T...){}
 void println(const char*){}
};
inline SerialStub Serial;
struct EspStub{uint32_t getFreeHeap(){return 40960;}uint32_t getMinFreeHeap(){return 38400;}};
inline EspStub ESP;
