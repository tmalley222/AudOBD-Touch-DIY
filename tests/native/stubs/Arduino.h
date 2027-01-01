#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
inline uint32_t fakeNow=0;
inline uint32_t millis(){return fakeNow;}
inline void vTaskDelay(uint32_t n){fakeNow+=n;}
inline void xTaskCreatePinnedToCore(void(*)(void*),const char*,unsigned,void*,unsigned,void*,unsigned){}
using TaskHandle_t=void*;
inline unsigned uxTaskGetStackHighWaterMark(TaskHandle_t){return 0;}
#include <mutex>
using portMUX_TYPE=std::mutex;
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(p) ((p)->lock())
#define portEXIT_CRITICAL(p) ((p)->unlock())
#define pdMS_TO_TICKS(n) (n)
#define F(s) s
struct SerialStub {
 template<class... T> void printf(const char*,T...){}
 void println(const char*){}
};
inline SerialStub Serial;
