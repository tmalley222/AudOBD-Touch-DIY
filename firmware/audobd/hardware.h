#pragma once
#ifndef AUDOBD_HARDWARE_H
#define AUDOBD_HARDWARE_H
#include <stdint.h>

// The normal gauge remains the default. Lite must be selected explicitly by
// the build tool; never infer hardware from a missing panel or floating pins.
#ifndef AUDOBD_LITE
#define AUDOBD_LITE 0
#endif
#ifndef AUDOBD_TRI
#define AUDOBD_TRI 0
#endif
#ifndef AUDOBD_TOUCH
#define AUDOBD_TOUCH 0
#endif
#ifndef AUDOBD_TOUCH_BENCH
#define AUDOBD_TOUCH_BENCH 0
#endif
static_assert(AUDOBD_LITE == 0 || AUDOBD_LITE == 1, "Invalid hardware variant");
static_assert(AUDOBD_TRI == 0 || AUDOBD_TRI == 1, "Invalid Tri variant");
static_assert(AUDOBD_TOUCH == 0 || AUDOBD_TOUCH == 1, "Invalid Touch variant");
static_assert(AUDOBD_LITE + AUDOBD_TRI + AUDOBD_TOUCH <= 1, "Choose one hardware variant");
// Touch has one glass. Its two groups of readings, two large and four small,
// are panels 0 and 1 in the settings, so every app reads and writes them.
constexpr uint8_t GAUGE_SCREEN_COUNT = AUDOBD_TRI ? 3 : AUDOBD_LITE ? 1 : 2;
constexpr uint8_t GAUGE_CONFIG_PANEL_COUNT = AUDOBD_TRI ? 3 : 2;
constexpr uint8_t GAUGE_VISIBLE_CAPACITY = AUDOBD_TRI || AUDOBD_TOUCH ? 13 : 8;  // a calculated reading counts as its two parts
// Readings of the phone's Live screen the gauge keeps fresh.
constexpr uint8_t PHONE_VISIBLE_CAPACITY = AUDOBD_TOUCH ? 12 : 2;
constexpr bool GAUGE_HAS_ENCODER = !(AUDOBD_LITE || AUDOBD_TRI || AUDOBD_TOUCH);
constexpr const char *GAUGE_MODEL = AUDOBD_TRI ? "audobd-tri" : AUDOBD_LITE ? "audobd-lite" : AUDOBD_TOUCH ? "audobd-touch" : "audobd";
constexpr const char *GAUGE_NAME = AUDOBD_TRI ? "AudOBD Tri" : AUDOBD_LITE ? "AudOBD Lite" : AUDOBD_TOUCH ? "AudOBD Touch" : "AudOBD";
constexpr const char *GAUGE_CONFIG_KEY = AUDOBD_TRI ? "tri-config" : AUDOBD_TOUCH ? "touch-config" : "config";
#endif
