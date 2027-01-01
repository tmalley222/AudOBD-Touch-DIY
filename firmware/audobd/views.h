// Display history: every signal's recent samples, session peaks and lows.
//
// Screens are drawn by screens.cpp (layouts and the number tile) and
// styles.cpp (slot styles). The standalone views that used to live here
// (graph, bars, dial, shift, pair, link) were never reachable from settings
// and are gone; their rows stay in signals/views.toml because saved settings
// store view numbers.
//
// Runs on core 1. Reads the store, never the link.
#pragma once

#include <stdint.h>

void viewsBegin();

// Sample the store into the rolling history the trend view and slot styles
// draw from. Called once per frame.
void viewsTick(uint32_t nowMs);

// Highest value each signal has reached since boot, for the peaks view.
void viewsResetPeaks();

bool viewPeak(uint8_t id, float &value);

// Up to `max` of the newest history samples for `id`, oldest first, in
// display-base units. A missing sample is NAN; `at` is its millis() time.
uint8_t viewHistory(uint8_t id, float *values, uint32_t *at, uint8_t max);
// Lowest and highest history value since power-up (or the last peak reset).
bool viewExtremes(uint8_t id, float &lo, float &hi);
void viewTrace(uint8_t id,uint32_t now,uint32_t maxGap);
