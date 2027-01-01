#include "preview.h"
#include "hardware.h"
#include "obd.h"
#include "views.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <new>
#include <stdio.h>

extern Store store;

namespace {
// The enlarged raw catalogue must not reserve a second Store when preview is off.
Store *fake=nullptr;
bool ensureFake(){
 if(!fake){fake=new(std::nothrow) Store;if(fake)fake->begin();}
 return fake!=nullptr;
}
void releaseFake(){delete fake;fake=nullptr;}
bool enabled = false;
bool everConnected = false;  // car data seen since power-up
bool showing = false;        // fake data was on screen last frame
uint32_t bannerUntil = 0, lastFake = 0;

#if AUDOBD_TOUCH
uint32_t startedAt = 0;                  // the drive begins when it is switched on
uint32_t steadyAt, sampleAt;

uint8_t scene = SCENE_DRIVE;
bool byHand = false, handHot = false, handNoBaro = false, replaying = false;
float handPedal = 0, handRpm = 760, handBoost = -60, handCharge = 38, handSpeed = 0;
uint32_t replayAt = 0;
char replayName[28] = "";

void put(uint8_t id, float v, uint32_t now) {
  if (id < SIG_COUNT && SIGNALS[id].gaugeOk && sigInRange(id, v)) fake->set(id, v, VALID, now, now);
}
// A pedal reading of 0-100 % in the units its sensor sends.
float pedalRaw(float percent) {
  const auto &d = SIG_DISPLAY[SIG_PEDAL_D];
  return d.zero + (d.full - d.zero) * percent / 100;
}
// Readings the car derives from one of these, or that the simulated drive lacks.
void derive(uint8_t id, float v, uint32_t now) {
  switch (id) {
    case SIG_PEDAL_D: put(SIG_PEDAL_E, v * 0.5f + 7.8f, now); break;
    case SIG_LOAD_CALCULATED: put(SIG_LOAD_ABSOLUTE, v * 1.6f + 4, now); put(SIG_DID_437C, (v - 16) * 5.5f, now); break;
    case SIG_BOOST_COMMANDED_A: put(SIG_DID_39C1, v, now); break;
    case SIG_VEHICLE_SPEED: {
      // The gear whose ratio fits: the output shaft turns 22.9 rpm for each km/h.
      static const float ratio[8] = {4.71f, 3.14f, 2.11f, 1.67f, 1.29f, 1.0f, 0.84f, 0.67f};
      static const uint8_t code[8] = {0, 1, 2, 3, 4, 5, 10, 9};
      float rpm = 0; uint32_t at = 0; uint8_t best = 0;
      if (v < 5 || !fake->lastGood(SIG_ENGINE_SPEED, rpm, at)) { put(SIG_GEAR_UDS, 8, now); break; }
      for (uint8_t i = 1; i < 8; i++) if (fabsf(ratio[i] - rpm / (v * 22.9f)) < fabsf(ratio[best] - rpm / (v * 22.9f))) best = i;
      put(SIG_GEAR_UDS, code[best], now);
      break;
    }
    case SIG_FUEL_RAIL_PRESSURE: put(SIG_RAIL_PRESSURE_TARGET, roundf(v / 100) * 100, now); break;
    case SIG_LAMBDA_COMMANDED: put(SIG_FUEL_SYSTEM_STATUS, v < 0.9f || v > 1.1f ? 4 : 2, now); break;
    case SIG_LAMBDA_B1S1: {
      const float two = v < 1.9f ? v * 0.994f + 0.004f * sinf(now / 730.0f) : v;
      put(SIG_O2_B1S1_CURRENT, (v - 1) * 2.5f, now);
      put(SIG_LAMBDA_B2S1, two, now);
      put(SIG_O2_B2S1_CURRENT, (two - 1) * 2.5f, now);
      break;
    }
    case SIG_THROTTLE_POSITION:
      put(SIG_THROTTLE_POSITION_B, v, now);
      put(SIG_THROTTLE_COMMANDED, v > 10.6f ? (v - 10.6f) * 0.89f : 0, now);
      put(SIG_THROTTLE_RELATIVE, v > 10.6f ? (v - 10.6f) * 0.88f : 0, now);
      break;
    case SIG_CONTROL_MODULE_VOLTAGE: put(SIG_BATTERY_VOLTAGE_UDS, v - 0.1f, now); break;
    case SIG_CHARGE_AIR_TEMP_B1S1: put(SIG_CHARGE_AIR_TEMP_B2S1, v + 2, now); break;
    case SIG_OIL_TEMP: put(SIG_OIL_TEMP_CALCULATED, v - 3, now); break;
    case SIG_ATF_TEMP: put(SIG_TRANSMISSION_MODULE_TEMP, v + 4, now); break;
    case SIG_COOLANT_TEMP: {
      // The fans come in as the coolant passes 93 C.
      const float fan = v < 93 ? 0 : v > 103 ? 90 : 20 + (v - 93) * 7;
      put(SIG_FAN_1_ACTIVATION, fan, now);
      put(SIG_FAN_2_ACTIVATION, fan > 40 ? fan - 15 : 0, now);
      break;
    }
    default: break;
  }
}
void both(uint8_t id, float v, uint32_t now) { put(id, v, now); derive(id, v, now); }
void steady(uint32_t now, float seconds, bool baro) {
  if (baro) put(SIG_BARO_PRESSURE, 101, now);
  put(SIG_COMPRESSOR_INLET_PRESSURE_A, 100, now);
  put(SIG_AMBIENT_TEMP, scene == SCENE_COLD ? 2 : scene == SCENE_SOAK ? 34 : 26, now);
  put(SIG_FUEL_LEVEL, 53, now);
  put(SIG_RUN_TIME, (scene == SCENE_COLD ? 20 : 1260) + seconds, now);
}
// What each condition does to the simulated drive.
float inScene(uint8_t id, float v, float t) {
  const float warm = 1 - expf(-t / 90);     // a cold start, about four times faster than the car
  if (scene == SCENE_COLD) switch (id) {
    case SIG_OIL_TEMP: return 6 + 88 * (1 - expf(-t / 110));
    case SIG_COOLANT_TEMP: return 5 + 86 * warm;
    case SIG_ATF_TEMP: return 4 + 78 * (1 - expf(-t / 170));
    case SIG_CHARGE_AIR_TEMP_B1S1: case SIG_INTAKE_AIR_TEMP_B1S1: return v - 24;
    default: return v;
  }
  if (scene == SCENE_SOAK) switch (id) {
    case SIG_CHARGE_AIR_TEMP_B1S1: return v + 26;
    case SIG_INTAKE_AIR_TEMP_B1S1: return v + 14;
    case SIG_COOLANT_TEMP: return v + 9;
    case SIG_OIL_TEMP: return v + 10;
    case SIG_IGNITION_TIMING: return v - 3;
    default: return v;
  }
  return v;
}

// An engine that follows the pedal on the glass.
void fillByHand(uint32_t now) {
  static uint32_t slowAt = 0;
  const float p = handPedal / 100, wantRpm = 760 + 5900 * p;
  handRpm += (wantRpm - handRpm) * (wantRpm > handRpm ? 0.07f : 0.12f);
  const float wantBoost = p < 0.05f ? -62 : -55 + 145 * powf(p, 1.2f) * fminf(1, handRpm / 2600);
  handBoost += (wantBoost - handBoost) * 0.25f;
  handSpeed += ((handRpm - 760) / 5900 * 190 - handSpeed) * 0.02f;
  const float wantCharge = (handHot ? 78 : 34) + 14 * p;
  handCharge += (wantCharge - handCharge) * 0.03f;
  const bool full = p > 0.8f, cut = p < 0.02f && handRpm > 1500;
  const float lambda = cut ? 1.999f : full ? 0.85f : 1.0f + 0.006f * sinf(now / 410.0f);
  put(SIG_ENGINE_SPEED, handRpm, now);
  both(SIG_VEHICLE_SPEED, handSpeed, now);
  both(SIG_PEDAL_D, pedalRaw(handPedal), now);
  both(SIG_LOAD_CALCULATED, 16 + 82 * p, now);
  both(SIG_THROTTLE_POSITION, 12 + 72 * p, now);
  put(SIG_IGNITION_TIMING, full ? 13 - (handHot ? 4 : 0) : 27 - 10 * p, now);
  both(SIG_LAMBDA_COMMANDED, full ? 0.85f : 1, now);
  both(SIG_LAMBDA_B1S1, lambda, now);
  both(SIG_FUEL_RAIL_PRESSURE, 5000 + 13500 * p, now);
  put(SIG_BOOST_ACTUAL_A, 101 + handBoost, now);
  both(SIG_BOOST_COMMANDED_A, 101 + wantBoost, now);
  if (slowAt && now - slowAt < 1000) return;
  slowAt = now;
  both(SIG_CHARGE_AIR_TEMP_B1S1, handCharge, now);
  put(SIG_INTAKE_AIR_TEMP_B1S1, 30, now);
  both(SIG_COOLANT_TEMP, 92 + 6 * p, now);
  both(SIG_OIL_TEMP, 97 + 8 * p, now);
  both(SIG_ATF_TEMP, 84, now);
  both(SIG_CONTROL_MODULE_VOLTAGE, 14.1f, now);
  put(SIG_STFT_B1, 1.6f, now); put(SIG_STFT_B2, -0.8f, now); put(SIG_LTFT_B1, 3.9f, now); put(SIG_LTFT_B2, 5.5f, now);
  steady(now, now / 1000.0f, !handNoBaro);
}

// Synthetic one-minute cycle. Never populated from a real journey.
void fill(uint32_t now) {
  if (!startedAt) { startedAt = now ? now : 1; steadyAt = UINT32_MAX; sampleAt = UINT32_MAX; }
  if (replaying) return;               // the phone sends every value
  if (byHand) { fillByHand(now); return; }
  const uint32_t t = now - startedAt;
  // Signal loss: twelve quiet seconds in every thirty.
  if (scene == SCENE_LOSS && t % 30000 >= 18000) return;
  if (sampleAt == t / 100) return;
  sampleAt = t / 100;
  const float sec = t / 1000.f;
  const float phase = fmaxf(0, (t % 60000) / 1000.f - 10);
  const float load = .5f - .5f * cosf(phase * .125663706f);
  auto emit = [&](uint8_t id, float value) { both(id, inScene(id, value, sec), now); };
  emit(SIG_ENGINE_SPEED, 760 + 4900 * load);
  emit(SIG_VEHICLE_SPEED, 130 * load);
  emit(SIG_PEDAL_D, 84 * load);
  emit(SIG_BOOST_ACTUAL_A, 38 + 142 * load);
  emit(SIG_BOOST_COMMANDED_A, 40 + 144 * load);
  emit(SIG_LOAD_CALCULATED, 16 + 77 * load);
  emit(SIG_THROTTLE_POSITION, 12 + 72 * load);
  emit(SIG_IGNITION_TIMING, 12 + 8 * load);
  emit(SIG_LAMBDA_COMMANDED, 1 - .15f * load);
  emit(SIG_LAMBDA_B1S1, 1 - .16f * load);
  emit(SIG_FUEL_RAIL_PRESSURE, 5000 + 12000 * load);
  emit(SIG_STFT_B1, 1 + load); emit(SIG_STFT_B2, -1 - load);
  if (steadyAt != UINT32_MAX && now - steadyAt < 1000) return;
  steadyAt = now;
  emit(SIG_LTFT_B1, 2); emit(SIG_LTFT_B2, 3);
  emit(SIG_CONTROL_MODULE_VOLTAGE, 14.1f);
  emit(SIG_CHARGE_AIR_TEMP_B1S1, 38 + 14 * load);
  emit(SIG_INTAKE_AIR_TEMP_B1S1, 29 + 3 * load);
  emit(SIG_COOLANT_TEMP, 92 + 4 * load);
  emit(SIG_OIL_TEMP, 96 + 7 * load);
  emit(SIG_ATF_TEMP, 82 + 4 * load);
  steady(now, sec, true);
}
#else
float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
float ease(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }

// A 40 s loop that looks like driving: idle, a pull, a lift, a cruise and a
// coast back to idle. Raw units as the car reports them (rpm, km/h, kPa
// absolute, degC), so every display rule applies exactly as for real data.
void fill(uint32_t now) {
  const float t = (now % 40000u) / 1000.0f, s = now / 1000.0f;
  float rpm, kph, pedal;
  if (t < 8) { rpm = 760; kph = 0; pedal = 0; }
  else if (t < 14) { const float a = ease((t - 8) / 6); rpm = 1500 + 4300 * a; kph = 15 + 75 * a; pedal = 0.92f; }
  else if (t < 16) { const float a = ease((t - 14) / 2); rpm = 5800 - 3700 * a; kph = 90; pedal = 0.92f - 0.65f * a; }
  else if (t < 32) { rpm = 1950; kph = 92; pedal = 0.27f; }
  else { const float a = ease((t - 32) / 8); rpm = 1950 - 1190 * a; kph = 92 * (1 - a); pedal = 0; }
  rpm += 25 * sinf(s * 7.1f);
  const bool wot = pedal > 0.8f;
  const float boostAbs = rpm < 1300 ? 38 : 45 + 145 * powf(pedal, 1.3f);
  const float lambda = wot ? 0.82f : 1.0f;
  const float rail = 4000 + 16000 * pedal;
  auto put = [&](uint8_t id, float v) {
    if (id < SIG_COUNT && SIGNALS[id].gaugeOk && sigInRange(id, v)) fake->set(id, v, VALID, now, now);
  };
  put(SIG_ENGINE_SPEED, rpm);
  put(SIG_VEHICLE_SPEED, kph);
  put(SIG_THROTTLE_POSITION, 12 + 70 * pedal);
  put(SIG_THROTTLE_COMMANDED, 2 + 64 * pedal);
  put(SIG_THROTTLE_RELATIVE, 75 * pedal);
  put(SIG_THROTTLE_POSITION_B, 14 + 64 * pedal);
  put(SIG_PEDAL_D, 15 + 72 * pedal);
  put(SIG_PEDAL_E, 7 + 36 * pedal);
  put(SIG_LOAD_CALCULATED, 22 + 70 * pedal);
  put(SIG_LOAD_ABSOLUTE, 18 + 140 * pedal);
  put(SIG_IGNITION_TIMING, wot ? 11 : rpm < 1000 ? 13 : 26);
  put(SIG_LAMBDA_COMMANDED, lambda);
  put(SIG_LAMBDA_B1S1, lambda + 0.01f * sinf(s * 3.3f));
  put(SIG_O2_B1S1_CURRENT, (1 - lambda) * -2.5f);
  put(SIG_FUEL_RAIL_PRESSURE, rail);
  put(SIG_RAIL_PRESSURE_TARGET, rail * 1.02f);
  put(SIG_BOOST_ACTUAL_A, boostAbs);
  put(SIG_BOOST_COMMANDED_A, boostAbs + 4);
  put(SIG_CHARGE_AIR_TEMP_B1S1, 38 + 10 * pedal + sinf(s * 0.2f));
  put(SIG_INTAKE_AIR_TEMP_B1S1, 31);
  put(SIG_COMPRESSOR_INLET_PRESSURE_A, 98 - 3 * pedal);
  put(SIG_COOLANT_TEMP, 90 + sinf(s * 0.05f));
  put(SIG_OIL_TEMP, 96 + 2 * sinf(s * 0.04f));
  put(SIG_ATF_TEMP, 82 + sinf(s * 0.03f));
  put(SIG_AMBIENT_TEMP, 22);
  put(SIG_STFT_B1, 1.5f * sinf(s * 1.7f));
  put(SIG_STFT_B2, 1.5f * sinf(s * 1.9f + 1));
  put(SIG_LTFT_B1, 4.7f);
  put(SIG_LTFT_B2, 3.9f);
  put(SIG_FUEL_SYSTEM_STATUS, wot ? 4 : 2);
  put(SIG_CONTROL_MODULE_VOLTAGE, 14.1f + 0.08f * sinf(s * 0.9f));
  put(SIG_BARO_PRESSURE, 100.5f);
  put(SIG_FUEL_LEVEL, 62);
  put(SIG_RUN_TIME, s);
}
#endif
}  // namespace

// Retired 2026-10-15: the startup sequence (startup.h) fills the wait for
// the car with the logo, the connection and the drive history instead of
// fake numbers. A saved "on" is ignored and cannot be set again.
void previewBegin() {
  enabled = false;
  Serial.printf("preview: retired\n");
}

bool previewEnabled() { return enabled; }

bool previewSetEnabled(bool on) {
#if AUDOBD_TOUCH
  // On the Touch it is a switch under More, Settings. Not saved: the gauge always
  // starts with the car. Refused while car data is arriving.
  if (on && (obdLinkReady() || !ensureFake())) return false;
  if (on && !enabled) {
    everConnected = false; startedAt = 0; lastFake = 0;
#if AUDOBD_MONITOR
    viewsBegin();   // no previously recorded car trace under a simulated reading
#endif
  }
  enabled = on;
  if (!on) {
    byHand = handHot = handNoBaro = replaying = false;
    // At once, so no reply to the phone can fall between the switch and the next frame.
    if (showing) { showing = false; releaseFake(); viewsBegin(); }
  }
  return true;
#else
  if(on)return false;
  Preferences prefs;
  if (!prefs.begin("ui", false)) {if(!enabled)releaseFake();return false;}
  const bool ok = prefs.putBool("preview", on) == 1;
  prefs.end();
  if (ok) {enabled = on;if(!on)releaseFake();}
  else if(!enabled)releaseFake();
  return ok;
#endif
}

#if AUDOBD_TOUCH_BENCH
bool previewBench(bool on) { return previewSetEnabled(on); }
#endif

bool previewActive() { return enabled && !everConnected && fake; }

void previewTick(uint32_t now) {
  if (obdLinkReady()) {
    if (!everConnected) {
      everConnected = true;
#if AUDOBD_TOUCH
      enabled = byHand = handHot = handNoBaro = replaying = false;   // a lost link must not bring it back
#endif
      releaseFake();
      // Start the session clean: no fake samples in the trace or the peaks.
      if (showing) { bannerUntil = now + 2500; viewsBegin(); }
      Serial.printf("preview: car data arrived%s\n", showing ? ", showing ECU CONNECTED" : "");
    }
    showing = false;
    return;
  }
  if (previewActive()) {
    showing = true;
    if (!lastFake || now - lastFake >= 100) { lastFake = now ? now : 1; fill(now); }
#if AUDOBD_TOUCH
    if (replaying && now - replayAt > 10000) previewSetEnabled(false);   // the phone went away
#endif
  } else if (showing) {
    showing = false;  // switched off while previewing
    releaseFake();
    viewsBegin();
  }
}

#if AUDOBD_TOUCH
namespace {
// A different source: nothing of the old one may stay in graphs, peaks or pulls.
void startOver() {
  startedAt = 0; handPedal = 0; handRpm = 760; handBoost = -60; handCharge = 38; handSpeed = 0;
  if (fake) fake->begin();
  if (previewActive()) viewsBegin();
}
}  // namespace
uint8_t previewScene() { return scene; }
bool previewSetScene(uint8_t s) {
  if (s >= SCENES) return false;
  if (s != scene || byHand || replaying) { scene = s; byHand = replaying = false; startOver(); }
  return true;
}
bool previewByHand() { return byHand && previewActive(); }
void previewSetByHand(bool on) { if (on != byHand && enabled) { byHand = on; replaying = false; handHot = handNoBaro = false; startOver(); } }
void previewPedal(float percent) { handPedal = percent < 0 ? 0 : percent > 100 ? 100 : percent; }
float previewPedalNow() { return handPedal; }
void previewHandHeat(bool hot) { handHot = hot; }
void previewHandBaro(bool lost) { handNoBaro = lost; }
bool previewHandHeatOn() { return handHot; }
bool previewHandBaroOn() { return handNoBaro; }
bool previewReplayStart(const char *name) {
  if (!enabled && !previewSetEnabled(true)) return false;
  if (!previewActive()) return false;
  replaying = true; byHand = false; replayAt = millis();
  snprintf(replayName, sizeof(replayName), "%s", name ? name : "");
  startOver();
  return true;
}
bool previewReplayValue(uint8_t id, float value) {
  if (!previewReplaying()) return false;
  const uint32_t now = millis();
  replayAt = now;
  put(id, value, now);
  return true;
}
void previewReplayStop() { if (previewReplaying()) previewSetEnabled(false); }
bool previewReplaying() { return replaying && previewActive(); }
const char *previewReplayName() { return replayName; }
#endif

Store &displayStore() { return previewActive() ? *fake : store; }

const char *previewBanner(uint32_t now, bool &connected) {
  connected = false;
  if (bannerUntil && (int32_t)(bannerUntil - now) > 0) { connected = true; return "ECU CONNECTED"; }
  // A reminder every 6 s so a preview is never taken for the car.
  if (previewActive() && now % 6000u < 1500u) return "PREVIEW DATA";
  return nullptr;
}
