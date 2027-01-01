// The touch gauge's pages and gestures. Records shapes with touch_gfx; reads
// touch_data, the settings and the link status. Core 1 only.
#pragma once
#include <stdint.h>
#include "touch_input.h"

void touchUiBegin();
// Plays the chosen startup animation; a touch skips it. seed picks for Shuffle.
void touchUiIntro(uint32_t now,uint32_t seed);
uint8_t touchClips();                          // rendered startup animations on this gauge
uint8_t touchIntro();                            // IntroStyle in touch_intro.h
bool touchSetIntro(uint8_t style);               // saves it and plays it
// The same choice with every clip in it: a drawn style, or 32 and up for clip 0 and up.
uint8_t touchStartup();
bool touchSetStartup(uint8_t choice);            // false for a clip that is not here
void touchUiDraw(uint32_t now);
void touchUiEvent(const TouchEvent &e,uint32_t now);
// The readings the current page needs from the car, most urgent first.
uint8_t touchUiVisible(uint8_t *ids,uint8_t max);
const TouchCal &touchUiCal();
uint16_t touchUiHoldMs();
// The Touch's own choices by name, for the phone. Unnamed ones ("") are shared
// settings the phone already has.
const char *touchSettingName(uint8_t i);         // nullptr past the last
int touchSettingValue(uint8_t i);                // -1: none of the choices
bool touchSetSetting(const char *name,int value);
bool touchNight();
bool touchSetNight(bool on);
const char *touchUiPage();                    // for the serial report

#if AUDOBD_MONITOR
struct GaugeConfig;
// Versioned phone format, independent of the on-flash VM7 record.
constexpr int TOUCH_PROFILE_BYTES=146;
const char *touchMonitorProfile();
uint32_t touchMonitorToken();
const char *touchPhoneConfig(const GaugeConfig &next,const char *profile,uint32_t expected);
#endif
