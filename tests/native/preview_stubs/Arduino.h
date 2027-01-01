#pragma once
#include <stdint.h>
#include <stdio.h>
inline uint32_t fakeNow=0;
inline uint32_t millis(){return fakeNow;}
struct SerialStub {template<class... T> void printf(const char*,T...){} };
inline SerialStub Serial;
