#pragma once
#include <stdint.h>
#include <stddef.h>
#include <algorithm>
#include <stdio.h>
inline uint32_t fakeNow=0;
inline uint32_t millis(){return fakeNow;}
inline uint32_t micros(){return fakeNow*1000;}
inline void delay(uint32_t n){fakeNow+=n;}
template<class A,class B> auto min(A a,B b){return std::min(a,b);}
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
struct SerialStub {template<class... T> void printf(const char*,T...) {} void println(const char*){}};
inline SerialStub Serial;
