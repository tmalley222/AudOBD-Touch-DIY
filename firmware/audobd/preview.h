// Preview data: plausible fake readings drawn while the gauge is still
// looking for the car, so the screens show a layout instead of "Connecting".
//
// The fake values live in their own Store. They never reach the link, the
// phone stream, the recorder or the offline spool; only the screens and the
// display history read them, through displayStore().
//
// Preview runs only until the first car data of this power-up. A link that
// drops mid-drive shows the real reason screen, never fake numbers that
// could pass for the car's. When car data first arrives the screens show
// "ECU CONNECTED" and the display history and session peaks start clean.
//
// Only the Touch still offers it: More, Settings, Simulation data, or the phone.
// It is off at every start and goes off when car data arrives. It can play a
// recorded drive in four conditions, follow a pedal drawn on the glass, or show
// a past drive the phone sends.
//
// The switch is stored in NVS ("ui"/"preview"), not in GaugeConfig: that
// blob's size is how a saved schema is recognised, so it cannot grow for a
// display toggle.
#pragma once
#include <stdint.h>
#include "hardware.h"
#include "store.h"

void previewBegin();
bool previewEnabled();
bool previewSetEnabled(bool on);  // persists; false if NVS refused it
// Enabled and no car data yet since power-up.
bool previewActive();
// Once per frame, before rendering.
void previewTick(uint32_t now);
// The store the screens and display history read.
Store &displayStore();
#if AUDOBD_TOUCH
enum PreviewScene : uint8_t { SCENE_DRIVE, SCENE_COLD, SCENE_SOAK, SCENE_LOSS, SCENES };
uint8_t previewScene();
bool previewSetScene(uint8_t scene);
// By hand: the readings follow this pedal (0-100) instead of the recorded drive.
bool previewByHand();
void previewSetByHand(bool on);
void previewPedal(float percent);
float previewPedalNow();
void previewHandHeat(bool hot);      // hot charge air
void previewHandBaro(bool lost);     // no outside pressure, so no boost
bool previewHandHeatOn();
bool previewHandBaroOn();
// A past drive from the phone. Starts it if needed; false while the car answers.
// It ends by itself when the phone sends nothing for ten seconds.
bool previewReplayStart(const char *name);
bool previewReplayValue(uint8_t id, float value);
void previewReplayStop();
bool previewReplaying();
const char *previewReplayName();
#endif
// Banner text to draw over the readings right now, or nullptr.
// connected is true for the "ECU CONNECTED" banner.
const char *previewBanner(uint32_t now, bool &connected);
