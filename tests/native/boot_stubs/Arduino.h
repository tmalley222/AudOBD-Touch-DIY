#pragma once
#include <stdint.h>
inline uint32_t fakeNow=0,fakeMinimum=0;
inline uint32_t millis(){return fakeNow;}
struct ESPStub {uint32_t getMinFreeHeap(){return fakeMinimum;}};
inline ESPStub ESP;
struct SerialStub {template<class... T> void printf(const char*,T...) {}};
inline SerialStub Serial;
struct arduino_panic_info_t{int core;const char *reason;const void *pc;bool backtrace_corrupt,backtrace_continues;unsigned int backtrace_len;unsigned int backtrace[60];};
typedef void (*arduino_panic_handler_t)(arduino_panic_info_t*,void*);
inline arduino_panic_handler_t fakePanic=nullptr;
inline void set_arduino_panic_handler(arduino_panic_handler_t h,void*){fakePanic=h;}
