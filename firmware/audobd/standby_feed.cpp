#include "hardware.h"
#if !AUDOBD_TOUCH
#include "standby_feed.h"

#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

#include "carlog.h"
#include "config.h"
#include "display_rules.h"
#include "disp.h"
#include "hardware.h"
#include "link.h"
#include "obd.h"
#include "phone.h"
#include "screens.h"
#include "startup.h"

namespace {
StandbyPage phonePages[STANDBY_PHONE_PAGES];
uint8_t phoneCount = 0;
constexpr float KEYON_LOW = 12.2f;       // resting battery; below this it wants charging
constexpr uint32_t PAGE_MS = 6000;       // screen B, and each Lite page
constexpr uint32_t LITE_CARD_MS = 10000; // the Lite's card between rounds of pages

void copy(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src ? src : ""); }

// "17.8 psi", "97 C": a value in the signal's display base, in the gauge's units.
void reading(uint8_t id, float base, char *out, size_t n) {
  char text[12]; const char *unit = "";
  formatBase(id, base, screenConfig().options, text, sizeof(text), unit);
  snprintf(out, n, "%s %s", text, unit);
}

StandbyHeader header(uint32_t now) {
  StandbyHeader h = {"CONNECTING", nullptr, ST_BUSY, phoneConnected(), "", (now / 500) % 2 == 0};
  static char clock[6];
  h.clock = screenClockText(clock, sizeof(clock)) ? clock : "";
  if (AUDOBD_LITE) {
    h.status = phoneConnected() ? "WAITING FOR PRO" : "PHONE OFFLINE";
    h.tone = phoneConnected() ? ST_WAITING : ST_BUSY;
    return h;
  }
  const LinkFail why = carLink.lastFail();
  if (carLink.isReady()) { h.status = "ADAPTER OK"; h.tone = ST_WAITING; }
  else if (why == LF_NO_ANSWER && carLink.failures() >= 2) { h.status = "ADAPTER BUSY"; h.hint = "UNPLUG OTHER OBD APPS"; h.tone = ST_PROBLEM; }
  else if (why == LF_PAIRING) { h.status = "PAIR REFUSED"; h.hint = "REPLUG ADAPTER, OPEN APP"; h.tone = ST_PROBLEM; }
  else if (why == LF_NO_SERVICE) { h.status = "NOT AN OBD"; h.hint = "CHOOSE ADAPTER IN APP"; h.tone = ST_PROBLEM; }
  else if (why == LF_SETUP) { h.status = "SETUP FAILED"; h.hint = "REPLUG THE ADAPTER"; h.tone = ST_PROBLEM; }
  else if (why == LF_REFUSED) { h.status = "WRONG ADAPTER"; h.hint = "CHOOSE ADAPTER IN APP"; h.tone = ST_PROBLEM; }
  return h;
}

// The connection screen's three rows, from the same link state as header().
StandbyStatus status(uint32_t now) {
  StandbyStatus st = {};
  static char clock[6];
  st.clock = screenClockText(clock, sizeof(clock)) ? clock : "";
  st.blinkOn = (now / 500) % 2 == 0;
  const bool phone = phoneConnected();
  st.phone = phone ? SS_OK : SS_WAIT;
  st.phoneText = !phone ? "SEARCHING" : phoneStreamReady() ? "STREAM ON" : "LINKED";
  const StandbyHeader h = header(now);
  if (carLink.isReady()) { st.adapter = SS_OK; st.adapterText = "OK"; }
  else if (h.tone == ST_PROBLEM) {
    st.adapter = SS_PROBLEM;
    // "ADAPTER BUSY" -> "BUSY": the row already says adapter.
    st.adapterText = !strncmp(h.status, "ADAPTER ", 8) ? h.status + 8 : h.status;
    st.hint = h.hint;
  } else { st.adapter = SS_WAIT; st.adapterText = "CONNECTING"; }
  const bool car = obdLinkReady();
  st.car = car ? SS_OK : SS_WAIT;
  st.carText = car ? "LIVE" : "WAITING";
  return st;
}

const char *startupMode() {
  return "AUTOMATIC";   // there is nothing to choose any more
}

void startupInfo(uint32_t now) {
  StandbyPage p = {};
  p.kind = SK_ROWS;
  const bool lite = AUDOBD_LITE, live = lite ? screenRelayActive(now) : obdLinkReady();
  copy(p.title, sizeof(p.title), lite ? "PHONE RELAY" : live ? "LIVE DATA" : "STARTUP");
  // Keep the same row positions while data arrives. Only show current
  // measurements. In particular a dropped link must never show the last trip.
  if (lite) {
    snprintf(p.lines[0], STANDBY_LINE, "PHONE\t%s", phoneConnected() ? "LINKED" : "OFFLINE");
    snprintf(p.lines[1], STANDBY_LINE, "RELAY\t%s", live ? "LIVE" : "WAITING");
    snprintf(p.lines[2], STANDBY_LINE, "SAVED PAGES\t%u", (unsigned)phoneCount);
    char clock[6];
    if (screenClockText(clock, sizeof(clock))) snprintf(p.lines[3], STANDBY_LINE, "CLOCK\t%s", clock);
  } else if (!live) {
    const auto st = status(now);
    snprintf(p.lines[0], STANDBY_LINE, "MODE\t%s", startupMode());
    snprintf(p.lines[1], STANDBY_LINE, "PHONE\t%s", st.phoneText);
    snprintf(p.lines[2], STANDBY_LINE, "ADAPTER\t%s", st.adapterText);
    snprintf(p.lines[3], STANDBY_LINE, "CAR\t%s", st.carText);
  } else {
    if (dispW() >= 100) snprintf(p.title, sizeof(p.title), "LIVE / %s", startupMode());
    const struct { const char *label; uint8_t id; } rows[] = {
      {"ENGINE", SIG_ENGINE_SPEED}, {"VOLTAGE", SIG_CONTROL_MODULE_VOLTAGE},
      {"COOLANT", SIG_COOLANT_TEMP}, {"OIL", SIG_OIL_TEMP}, {"FUEL", SIG_FUEL_LEVEL}};
    for (uint8_t i = 0; i < 5; ++i) {
      const uint8_t id = rows[i].id;
      Sample sample;
      const bool fresh = store.get(id, sample) && sample.validity == VALID &&
                         sampleAge(now, sample.atMs) <= 3000 && isfinite(sample.value);
      if (i == 4 && !fresh) break;
      char value[14] = "--";
      if (fresh) reading(id, sample.value, value, sizeof(value));
      snprintf(p.lines[i == 4 ? 3 : i], STANDBY_LINE, "%s\t%s", rows[i].label, value);
      if (i == 3 && fresh) break;  // substitute fuel only if oil is missing
    }
  }
  standbyDrawPage(p, 0, 1, nullptr);
}

void when(int32_t day, const char *name, char *out, size_t n) {
  const int32_t today = screenDay();
  if (day >= 0 && today >= 0 && day == today) copy(out, n, "TODAY");
  else if (day >= 0 && today >= 0 && day == today - 1) copy(out, n, "YESTERDAY");
  else copy(out, n, name);
}

StandbyCard card() {
  const CarLog &log = carlog();
  const GaugeOptions &o = screenConfig().options;
  StandbyCard c = {};
  c.codes = log.codes;
  c.distanceUnit = o.speedUnit ? "mi" : "km";
  if (log.haveTrip) {
    const TripRecord &t = log.trip;
    c.haveDrive = true;
    when(t.day, t.when, c.when, sizeof(c.when));
    const float d = o.speedUnit ? t.km * 0.621371f : t.km;
    snprintf(c.distance, sizeof(c.distance), d < 99.95f ? "%.1f" : "%.0f", (double)d);
    const uint32_t min = (t.seconds + 30) / 60;
    if (min < 60) snprintf(c.duration, sizeof(c.duration), "%lu min", (unsigned long)min);
    else snprintf(c.duration, sizeof(c.duration), "%lu h %02lu", (unsigned long)(min / 60), (unsigned long)(min % 60));
    if (t.seconds >= 60 && t.km >= 0.1f)
      snprintf(c.average, sizeof(c.average), "avg %.0f %s", (double)(d / (t.seconds / 3600.0f)), o.speedUnit ? "mph" : "km/h");
    if (isfinite(t.fuelPct)) snprintf(c.fuel, sizeof(c.fuel), "%.0f%%", (double)t.fuelPct);
  }
  if (log.keyOnCount) {
    const float v = log.keyOn[log.keyOnCount - 1];
    snprintf(c.battery, sizeof(c.battery), "%.1fV", (double)v);
    c.batteryLow = v < KEYON_LOW;
  }
  return c;
}

// The gauge's own pages: last drive's peaks, and the battery at key-on.
uint8_t gaugePages(StandbyPage *out) {
  const CarLog &log = carlog();
  uint8_t n = 0;
  if (log.haveTrip) {
    const TripRecord &t = log.trip;
    StandbyPage &p = out[n] = {};
    p.kind = SK_ROWS;
    copy(p.title, sizeof(p.title), "LAST DRIVE PEAKS");
    struct { const char *label; uint8_t id; float v; } rows[] = {
      {"BOOST", SIG_BOOST_ACTUAL_A, t.peakBoostKpa}, {"CHARGE AIR", SIG_CHARGE_AIR_TEMP_B1S1, t.peakChargeAirC},
      {"COOLANT", SIG_COOLANT_TEMP, t.peakCoolantC}, {"SPEED", SIG_VEHICLE_SPEED, t.peakSpeedKmh}};
    uint8_t r = 0;
    for (auto &row : rows) {
      if (!isfinite(row.v)) continue;
      char value[14];
      reading(row.id, row.v, value, sizeof(value));
      snprintf(p.lines[r++], STANDBY_LINE, "%s\t%s", row.label, value);
    }
    if (r) n++;
  }
  if (log.keyOnCount) {
    StandbyPage &p = out[n++] = {};
    p.kind = SK_STAT;
    copy(p.title, sizeof(p.title), "BATTERY AT KEY-ON");
    const float last = log.keyOn[log.keyOnCount - 1];
    snprintf(p.value, sizeof(p.value), "%.1f", (double)last);
    copy(p.unit, sizeof(p.unit), "V");
    p.alert = last < KEYON_LOW;
    for (uint8_t i = 0; i < log.keyOnCount; i++) p.spark[p.sparkCount++] = log.keyOn[i];
    if (log.haveTrip && isfinite(log.trip.runningVolts))
      snprintf(p.lines[0], STANDBY_LINE, "running %.1f V", (double)log.trip.runningVolts);
    if (log.keyOnCount >= 3) {
      const float change = last - log.keyOn[0];
      if (fabsf(change) < 0.15f) snprintf(p.lines[1], STANDBY_LINE, "steady over %u starts", (unsigned)log.keyOnCount);
      else snprintf(p.lines[1], STANDBY_LINE, "%s %.1f V in %u starts", change < 0 ? "down" : "up",
                    (double)fabsf(change), (unsigned)log.keyOnCount);
    } else if (p.alert) copy(p.lines[1], STANDBY_LINE, "low: charge or test it");
    else copy(p.lines[1], STANDBY_LINE, "resting, before start");
  }
  return n;
}

// Every history page in rotation order: gauge peaks first (the drive that
// just happened), then the phone's pages with the battery second.
uint8_t allPages(StandbyPage *out) {
  static StandbyPage mine[2];  // off the loop task's stack
  const uint8_t own = gaugePages(mine);
  uint8_t n = 0, g = 0;
  if (own && !strcmp(mine[0].title, "LAST DRIVE PEAKS")) out[n++] = mine[g++];
  for (uint8_t i = 0; i < phoneCount; i++) {
    out[n++] = phonePages[i];
    if (i == 0 && g < own) out[n++] = mine[g++];
  }
  while (g < own) out[n++] = mine[g++];
  return n;
}
}  // namespace

void standbyFeedBegin() {
  Preferences p;
  if (!p.begin("standby", true)) return;
  const size_t size = p.getBytesLength("pages");
  if (size && size % sizeof(StandbyPage) == 0 && size <= sizeof(phonePages) &&
      p.getBytes("pages", phonePages, size) == size) {
    phoneCount = (uint8_t)(size / sizeof(StandbyPage));
    for (uint8_t i = 0; i < phoneCount; i++) {  // never trust a string's end from flash
      auto &pg = phonePages[i];
      pg.title[sizeof(pg.title) - 1] = pg.value[sizeof(pg.value) - 1] = pg.unit[sizeof(pg.unit) - 1] = 0;
      for (auto &l : pg.lines) l[STANDBY_LINE - 1] = 0;
      if (pg.sparkCount > STANDBY_SPARK) pg.sparkCount = 0;
    }
  }
  p.end();
}

bool standbySetPhonePages(const StandbyPage *pages, uint8_t count) {
  if (count > STANDBY_PHONE_PAGES) return false;
  // Unchanged history is common (every reconnect resends it): no flash write.
  if (count == phoneCount && !memcmp(pages, phonePages, sizeof(StandbyPage) * count)) return true;
  Preferences p;
  if (!p.begin("standby", false)) return false;
  bool ok = count ? p.putBytes("pages", pages, sizeof(StandbyPage) * count) == sizeof(StandbyPage) * count
                  : p.remove("pages") || !p.isKey("pages");
  p.end();
  if (!ok) return false;
  memcpy(phonePages, pages, sizeof(StandbyPage) * count);
  phoneCount = count;
  return true;
}

uint8_t standbyPhonePageCount() { return phoneCount; }

uint8_t standbyRoleOf(uint8_t panel) {
  if (AUDOBD_TRI) return panel == 0 ? SR_LOGO : panel == 1 ? SR_STATUS : SR_STATS;
  if (AUDOBD_LITE) return SR_LOGO;
  return panel == 0 ? SR_LOGO : SR_COMBINED;
}

void standbyDrawStartup(uint8_t role, uint32_t now) {
  if (role == SR_LOGO) { startupInfo(now); return; }
  const bool connection = role == SR_STATUS || role == SR_COMBINED;
  StandbyHeader h = header(now);
  if (connection && (role == SR_STATUS || h.tone == ST_PROBLEM || !phoneCount)) {
    standbyDrawStatus(status(now));
    return;
  }
  // Keep the last saved summary pinned, even if the clock crosses a normal
  // six-second standby page boundary during the one-second reading interval.
  if (phoneCount) {
    const StandbyPage *page = &phonePages[0];
    for (uint8_t i = 0; i < phoneCount; ++i) {
      if (!strcmp(phonePages[i].title, "LAST SAVED")) { page = &phonePages[i]; break; }
    }
    if (obdLinkReady()) {
      h.status = phoneConnected() && phoneStreamReady() ? "STREAM ON" : "CAR LIVE";
      h.tone = ST_WAITING;
    }
    standbyDrawPage(*page, 0, 1, connection && dispW() >= 100 ? &h : nullptr);
  } else if (carlog().haveTrip) {
    standbyDrawTrip(card(), 0, 1);
  } else {
    StandbyPage p = {};
    p.kind = SK_ROWS;
    copy(p.title, sizeof(p.title), "COLLECTION");
    snprintf(p.lines[0], STANDBY_LINE, "MODE\t%s", startupMode());
    copy(p.lines[1], STANDBY_LINE, "LAST DRIVE\t--");
    standbyDrawPage(p, 0, 1, nullptr);
  }
}

void standbyRenderRole(uint8_t role, uint32_t now) {
  if (role == SR_STATUS) { standbyDrawStatus(status(now)); return; }
  static StandbyPage pages[STANDBY_PHONE_PAGES + 2];
  const uint8_t n = allPages(pages);
  if (role == SR_STATS) {
    // The last drive first, then each history page.
    const uint8_t i = (uint8_t)((now / PAGE_MS) % (n + 1));
    if (!i) standbyDrawTrip(card(), 0, n + 1);
    else standbyDrawPage(pages[i - 1], i, n + 1, nullptr);
    return;
  }
  // SR_COMBINED: the card under the status line, then each page under it.
  // A problem keeps the card (and its hint) up: fixing it matters more.
  const StandbyHeader h = header(now);
  const uint32_t round = LITE_CARD_MS + (uint32_t)n * PAGE_MS;
  const uint32_t at = now % round;
  if (!n || h.tone == ST_PROBLEM || at < LITE_CARD_MS) { standbyDrawCard(h, card()); return; }
  const uint8_t i = (uint8_t)((at - LITE_CARD_MS) / PAGE_MS);
  standbyDrawPage(pages[i], i, n, &h);
}

void standbyRender(uint8_t panel, uint32_t now) {
  if (AUDOBD_TRI) {
    const uint8_t role = standbyRoleOf(panel);
    if (role == SR_LOGO) startupDrawLogo(now);
    else standbyRenderRole(role, now);
    return;
  }
  const StandbyHeader h = header(now);
  if (AUDOBD_LITE) {
    // Lite has no car connection or local drive log. Rotate the most recent
    // history the phone saved here, even after the phone goes away.
    if (!phoneCount) { standbyDrawEmpty(&h); return; }
    const uint8_t i = (uint8_t)((now / PAGE_MS) % phoneCount);
    standbyDrawPage(phonePages[i], i, phoneCount, &h);
    return;
  }
  if (GAUGE_SCREEN_COUNT > 1 && panel == 0) { standbyDrawCard(h, card()); return; }
  static StandbyPage pages[STANDBY_PHONE_PAGES + 2];
  const uint8_t n = allPages(pages);
  if (GAUGE_SCREEN_COUNT > 1) {
    if (!n) { standbyDrawEmpty(nullptr); return; }
    const uint8_t i = (uint8_t)((now / PAGE_MS) % n);
    standbyDrawPage(pages[i], i, n, nullptr);
    return;
  }
  // The Lite: the card, then each page under the status line, and around.
  // A problem keeps the card (and its hint) up: fixing it matters more.
  const uint32_t round = LITE_CARD_MS + (uint32_t)n * PAGE_MS;
  const uint32_t at = now % round;
  if (!n || h.tone == ST_PROBLEM || at < LITE_CARD_MS) { standbyDrawCard(h, card()); return; }
  const uint8_t i = (uint8_t)((at - LITE_CARD_MS) / PAGE_MS);
  standbyDrawPage(pages[i], i, n, &h);
}
#endif
