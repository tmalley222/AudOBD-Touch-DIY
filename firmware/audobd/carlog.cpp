#include "carlog.h"

#include <Arduino.h>

#include "display_rules.h"
#include "fault_monitor.h"
#include "obd.h"
#include "screens.h"
#include "store.h"

namespace {
CarLog log_ = carLogEmpty();
TripMeter meter;
// One last-seen sequence per signal consumed by the trip meter.
template<uint8_t id> bool fresh(float &value, uint32_t &at) {
  static uint32_t seen=0;
  Sample s;
  if (!store.get(id, s) || s.seq == seen) return false;
  seen = s.seq;
  if (s.validity != VALID) return false;
  value = s.value; at = s.atMs;
  return true;
}

void stamp(int32_t &day, char *when, size_t n) {
  day = screenDay();
  snprintf(when, n, "%s", day >= 0 ? screenDayName() : "");
}
}  // namespace

void carlogBegin(){log_=carLogEmpty();}

const CarLog &carlog() { return log_; }
const TripRecord *carlogTrip(bool &live) {
  live = meter.active() && obdLinkReady();
  return meter.active() ? &meter.current() : log_.haveTrip ? &log_.trip : nullptr;
}

void carlogTick(uint32_t now) {
  const bool link = obdLinkReady();
  Sample rpm;
  const bool rpmFresh = store.get(SIG_ENGINE_SPEED, rpm) && rpm.validity == VALID && sampleAge(now, rpm.atMs) < 4000;
  const float rpmValue = rpmFresh ? rpm.value : 0;
  meter.engine(link, rpmFresh, rpmValue, now);
  const bool running = rpmFresh && rpmValue >= TripMeter::RUNNING_RPM;

  float v = 0; uint32_t at = 0;
  if (fresh<SIG_VEHICLE_SPEED>(v, at)) meter.speed(v, at);
  if (fresh<SIG_BOOST_ACTUAL_A>(v, at)) {
    // Gauge pressure needs a barometric reading of its own time, not just any.
    float baro = 0; uint32_t baroAt = 0;
    if (store.lastGood(SIG_BARO_PRESSURE, baro, baroAt) && sampleAge(at, baroAt) < 12000 && sampleAge(baroAt, at) < 12000)
      meter.boost(v - baro);
  }
  if (fresh<SIG_CHARGE_AIR_TEMP_B1S1>(v, at)) meter.chargeAir(v);
  if (fresh<SIG_COOLANT_TEMP>(v, at)) meter.coolant(v);
  if (fresh<SIG_FUEL_LEVEL>(v, at)) meter.fuel(v);
  if (fresh<SIG_CONTROL_MODULE_VOLTAGE>(v, at)) meter.voltage(v, running, rpmFresh && rpmValue < 50);

  float keyOn = 0;
  if (meter.takeKeyOn(keyOn)) { carLogAddKeyOn(log_, keyOn); }
  TripRecord trip;
  if (meter.takeCheckpoint(trip, now)) {
    stamp(trip.day, trip.when, sizeof(trip.when));
    log_.trip = trip; log_.haveTrip = true;
  }

  // Codes: only a complete read of a module counts, and only modules that
  // have been read. A failed read never turns into "no codes". Reads are
  // minutes apart, so looking once a second is plenty.
  static uint32_t faultsLookedAt = 0;
  if (now - faultsLookedAt < 1000) return;
  faultsLookedAt = now;
  FaultModuleSnapshot faults[FAULT_MODULE_COUNT];
  obdFaultSnapshot(faults);
  bool anyRead = false; int count = 0; uint32_t newest = 0;
  for (uint8_t i = 0; i < FAULT_MODULE_COUNT; i++) {
    if (!faults[i].observed) continue;
    anyRead = true; count += faults[i].count + (faults[i].truncated ? 1 : 0);
    if (faults[i].observedMs > newest) newest = faults[i].observedMs;
  }
  static uint32_t codesSeenAt = 0;
  if (anyRead && newest != codesSeenAt) {
    codesSeenAt = newest;
    const int8_t c = (int8_t)(count > 99 ? 99 : count);
    int32_t day = -1; char when[10];
    stamp(day, when, sizeof(when));
    if (c != log_.codes || day != log_.codesDay) {
      log_.codes = c; log_.codesDay = day;
      snprintf(log_.codesWhen, sizeof(log_.codesWhen), "%s", when);

    }
  }
}
