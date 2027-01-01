#pragma once
#include <stdint.h>

enum class CardState : uint8_t { Off, Checking, Ready, Recording, Closing, Closed, Missing, Full, Error };
CardState cardState();
const char *cardStatus();
uint32_t cardDrops();
void cardEnable();
void cardFinish();
void suiteSample(uint32_t boot, uint32_t seq, uint32_t tx, uint32_t rx, uint8_t count,
                 const uint8_t *ids, const uint8_t *quality, const float *values);
