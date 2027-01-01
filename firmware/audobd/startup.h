#pragma once
#include <stdint.h>
// The marks a panel can show full time (screen content 2-4), and the logo.
enum BootScene : uint8_t {
  BS_RINGS,
  BS_S_BADGE,
  BS_QUATTRO,
  BS_AUDOBD,
  BS_COUNT
};
void drawBootScene(uint8_t scene,uint8_t prog,int yOff=0);

// The power-on sequence. The left screen draws the four rings, which then
// slide and thicken into the AudOBD logo while "BD" wipes in. The other
// screens show the connection and the driving statistics from the first
// frame. Once the logo has finished AND car data is flowing, a live summary
// stays up for a full second before the screens wipe into their gauges.
// Lite can hand off to its normal offline pages when no relay is connected.
void startupReplay(uint32_t now);
// The knob: skip the animation and read time. Still wait for car data.
void startupSkip();
// The knob can skip the intro or read time.
bool startupActive(uint32_t now);
// Draws this panel's part of the sequence and returns true, or returns false
// once the panel has handed over to its gauges.
bool startupRender(uint8_t panel,uint32_t now);
// The finished logo, burn-in shift included: the left screen's standby.
void startupDrawLogo(uint32_t now);
