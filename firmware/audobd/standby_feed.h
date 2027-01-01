// Fills the standby screens (standby.h) with what is actually known: why
// there is no car data, the gauge's own record of the last drive (carlog.h),
// and history pages the phone computed from its recordings.
//
// Core 1 only: the renderer and the phone's request handler both run there.
#pragma once

#include <stdint.h>
#include "standby.h"

void standbyFeedBegin();

// Pages the phone sent (/api/standby). Replaces the previous set; persisted
// so the history is there at the next key-on before the phone reconnects.
constexpr uint8_t STANDBY_PHONE_PAGES = 6;
bool standbySetPhonePages(const StandbyPage *pages, uint8_t count);
uint8_t standbyPhonePageCount();

// Draw the standby screen for `panel` in place of live readings.
void standbyRender(uint8_t panel, uint32_t now);

// What each screen shows while there is no car data: at power-on during the
// startup sequence, and whenever car data stops. Tri: logo, connection,
// statistics. Pro: logo, then the card and history under a status line.
// Lite: the logo, then its own standby.
enum StandbyRole : uint8_t { SR_LOGO, SR_STATUS, SR_STATS, SR_COMBINED };
uint8_t standbyRoleOf(uint8_t panel);
// Any role but SR_LOGO, which startup.cpp draws.
void standbyRenderRole(uint8_t role, uint32_t now);

// Startup keeps a fixed page per panel until the gauges take over.
void standbyDrawStartup(uint8_t role, uint32_t now);
