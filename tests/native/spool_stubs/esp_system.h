#pragma once
#include <stdint.h>
inline uint32_t fakeRandom=0x1000;
inline uint32_t esp_random(){return ++fakeRandom;}
