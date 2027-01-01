// Current-session car summary in RAM. The phone owns persistent drive history.
#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

constexpr uint8_t CARLOG_KEYON = 8;
constexpr uint16_t CARLOG_VERSION = 1;

struct TripRecord {
  uint32_t seconds;      // first engine start to last running moment
  float km;              // vehicle speed integrated over gaps of 3 s or less
  float peakBoostKpa;    // gauge pressure, each sample paired with its own baro; NAN none
  float peakChargeAirC;  // NAN none
  float peakCoolantC;    // NAN none
  float peakSpeedKmh;    // NAN none
  float fuelPct;         // the last fuel level seen; NAN none
  float runningVolts;    // mean module voltage with the engine running; NAN none
  int32_t day;           // local days since 1970 when last saved; -1 unknown
  char when[10];         // the phone's name for that day ("SAT 28"); "" unknown
};

struct CarLog {
  uint16_t version;
  bool haveTrip;
  TripRecord trip;
  uint8_t keyOnCount;             // oldest first
  float keyOn[CARLOG_KEYON];      // module voltage before the engine started
  int8_t codes;                   // stored/pending codes at the last complete read; -1 never
  int32_t codesDay;
  char codesWhen[10];
};

inline CarLog carLogEmpty() {
  CarLog c = {};
  c.version = CARLOG_VERSION;
  c.codes = -1;
  c.codesDay = -1;
  c.trip.day = -1;
  return c;
}

inline void carLogAddKeyOn(CarLog &c, float volts) {
  if (c.keyOnCount == CARLOG_KEYON) {
    memmove(c.keyOn, c.keyOn + 1, sizeof(float) * (CARLOG_KEYON - 1));
    c.keyOnCount--;
  }
  c.keyOn[c.keyOnCount++] = volts;
}

class TripMeter {
 public:
  static constexpr float RUNNING_RPM = 400;
  static constexpr uint32_t FIRST_SAVE_MS = 60000, SAVE_EVERY_MS = 120000, MAX_GAP_MS = 3000;

  // Once per frame. rpmFresh: an engine-speed reading newer than a few
  // seconds. A trip spans engine stops (start-stop at lights); it ends only
  // when the car goes quiet, which in practice is the gauge losing power.
  void engine(bool linkReady, bool rpmFresh, float rpm, uint32_t now) {
    const bool running = linkReady && rpmFresh && rpm >= RUNNING_RPM;
    if (running) {
      if (!active_) {
        active_ = true; everRan_ = true;
        startMs_ = now; lastSaveMs_ = 0; saved_ = false;
        rec_ = {}; rec_.peakBoostKpa = rec_.peakChargeAirC = rec_.peakCoolantC = NAN;
        rec_.peakSpeedKmh = rec_.fuelPct = rec_.runningVolts = NAN; rec_.day = -1;
        voltSum_ = 0; voltN_ = 0; lastSpeedAt_ = 0; haveSpeed_ = false;
      }
      lastRunMs_ = now;
    }
    if (!active_) return;
    rec_.seconds = (lastRunMs_ - startMs_) / 1000;
    const uint32_t ran = lastRunMs_ - startMs_;
    if (!saved_) { if (ran >= FIRST_SAVE_MS) due_ = true; }
    else if (now - lastSaveMs_ >= SAVE_EVERY_MS) due_ = true;
    // The engine just stopped: likely the key, so save before the power goes.
    if (saved_ && wasRunning_ && !running) due_ = true;
    wasRunning_ = running;
  }
  void speed(float kmh, uint32_t at) {
    if (!active_ || !(kmh >= 0) || kmh >= 254.5f) { haveSpeed_ = false; return; }  // 255 = PID 0D saturation
    if (haveSpeed_ && at - lastSpeedAt_ <= MAX_GAP_MS && at > lastSpeedAt_)
      rec_.km += (lastSpeed_ + kmh) / 2 * (at - lastSpeedAt_) / 3600000.0f;
    lastSpeed_ = kmh; lastSpeedAt_ = at; haveSpeed_ = true;
    peak(rec_.peakSpeedKmh, kmh);
  }
  void boost(float gaugeKpa) { if (active_) peak(rec_.peakBoostKpa, gaugeKpa); }
  void chargeAir(float c) { if (active_) peak(rec_.peakChargeAirC, c); }
  void coolant(float c) { if (active_) peak(rec_.peakCoolantC, c); }
  void fuel(float pct) { if (active_ && pct >= 0 && pct <= 100) rec_.fuelPct = pct; }
  // Module voltage. Before the first start of this power-up, with the
  // engine read as stopped (still: a fresh rpm under 50, so never a
  // cranking dip), it is the battery at rest; running, it is the charging
  // voltage.
  void voltage(float v, bool running, bool still) {
    if (!(v > 5 && v < 20)) return;
    if (!everRan_ && still && !keyOnTaken_) { keyOnTaken_ = true; keyOn_ = v; keyOnReady_ = true; }
    if (active_ && running) { voltSum_ += v; voltN_++; rec_.runningVolts = voltSum_ / voltN_; }
  }
  // The key-on voltage, once per power-up. Missed when the engine was
  // already running when the link came up: no resting reading exists then.
  bool takeKeyOn(float &v) { if (!keyOnReady_) return false; keyOnReady_ = false; v = keyOn_; return true; }
  // A checkpoint is due: copy the drive so far and say it was saved.
  bool takeCheckpoint(TripRecord &out, uint32_t now) {
    if (!due_ || !active_) return false;
    due_ = false; saved_ = true; lastSaveMs_ = now;
    out = rec_;
    return true;
  }
  bool active() const { return active_; }
  const TripRecord &current() const { return rec_; }

 private:
  static void peak(float &slot, float v) { if (isfinite(v) && (!isfinite(slot) || v > slot)) slot = v; }
  TripRecord rec_ = {};
  bool active_ = false, everRan_ = false, saved_ = false, due_ = false, wasRunning_ = false;
  bool keyOnTaken_ = false, keyOnReady_ = false, haveSpeed_ = false;
  uint32_t startMs_ = 0, lastRunMs_ = 0, lastSaveMs_ = 0, lastSpeedAt_ = 0, voltN_ = 0;
  float lastSpeed_ = 0, voltSum_ = 0, keyOn_ = 0;
};

// Core 1: read the car's store once per frame and checkpoint to flash.
void carlogBegin();
void carlogTick(uint32_t now);
const CarLog &carlog();
// The drive in progress, or the last one; nullptr before any. live: the car
// is answering now.
const TripRecord *carlogTrip(bool &live);
