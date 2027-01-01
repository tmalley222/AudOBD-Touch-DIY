#include "hardware.h"
#if !AUDOBD_TOUCH
#include "standby.h"
#include "disp.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {
const uint8_t SMALL = 0;   // 5x7
const uint8_t BOLD = FONT_LABEL;  // Helvetica bold 8

int16_t textW(const char *t, uint8_t f) { return t && *t ? dispTextWidth(t, f) : 0; }
void right(int16_t x, int16_t y, const char *t, uint8_t f) { dispText(x - textW(t, f), y, t, f); }
void centre(int16_t y, const char *t, uint8_t f) { dispText((dispW() - textW(t, f)) / 2, y, t, f); }
// The bigger font when it fits, the 5x7 when it does not.
uint8_t fit(const char *t, int16_t room) { return textW(t, BOLD) <= room ? BOLD : SMALL; }

void dotted(int16_t x0, int16_t x1, int16_t y) { for (int16_t x = x0; x <= x1; x += 2) dispPixel(x, y); }

// A 5x5 round dot, filled or as a ring.
void dot(int16_t x, int16_t y, bool filled) {
  dispLine(x + 1, y, x + 3, y);
  dispLine(x + 1, y + 4, x + 3, y + 4);
  dispLine(x, y + 1, x, y + 3);
  dispLine(x + 4, y + 1, x + 4, y + 3);
  if (filled) dispBox(x + 1, y + 1, 3, 3);
}

void phoneGlyph(int16_t x, int16_t y) {  // 5 x 9
  dispFrame(x, y, 5, 9);
  dispLine(x + 1, y + 1, x + 3, y + 1);
  dispPixel(x + 2, y + 7);
}

void batteryGlyph(int16_t x, int16_t y) {  // 9 x 6, y is the top
  dispFrame(x, y, 8, 6);
  dispLine(x + 8, y + 2, x + 8, y + 3);
  dispBox(x + 2, y + 2, 4, 2);
}

void fuelGlyph(int16_t x, int16_t y) {  // 7 x 7, y is the top
  dispFrame(x, y, 5, 7);
  dispLine(x + 1, y + 2, x + 3, y + 2);
  dispLine(x + 5, y + 2, x + 6, y + 3);
  dispLine(x + 6, y + 3, x + 6, y + 5);
}

// Inverted text: a box with the words cut out of it.
void chip(int16_t x, int16_t baseline, const char *t, uint8_t f) {
  const int16_t w = textW(t, f) + 4, h = f == SMALL ? 9 : 11;
  dispBox(x, baseline - h + 2, w, h);
  dispColor(0);
  dispText(x + 2, baseline, t, f);
  dispColor(1);
}

// The status line. Returns the y of the first free row under it.
int16_t header(const StandbyHeader &h) {
  const int16_t W = dispW();
  int16_t x = 0;
  if (h.tone == ST_PROBLEM) {
    dispBox(0, 1, 5, 9);
    dispColor(0);
    dispLine(2, 2, 2, 6);
    dispPixel(2, 8);
    dispColor(1);
  } else {
    dot(0, 3, h.tone == ST_WAITING || h.blinkOn);
  }
  x = 8;
  int16_t rightEdge = W - 1;
  if (h.clock && *h.clock) {
    right(rightEdge, 9, h.clock, BOLD);
    rightEdge -= textW(h.clock, BOLD) + 4;
  }
  if (h.phone) {
    phoneGlyph(rightEdge - 5, 1);
    rightEdge -= 9;
  }
  const char *s = h.status ? h.status : "";
  dispText(x, 9, s, fit(s, rightEdge - x));
  dispLine(0, 12, W - 1, 12);
  return 13;
}

void spark(const float *v, uint8_t n, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  float lo = INFINITY, hi = -INFINITY;
  uint8_t good = 0;
  for (uint8_t i = 0; i < n; i++)
    if (isfinite(v[i])) { lo = fminf(lo, v[i]); hi = fmaxf(hi, v[i]); good++; }
  if (good < 2) return;
  if (hi - lo < 1e-3f) { lo -= 1; hi += 1; }
  const int16_t h = y1 - y0;
  int16_t px = 0, py = 0;
  bool have = false;
  for (uint8_t i = 0; i < n; i++) {
    if (!isfinite(v[i])) { have = false; continue; }
    const int16_t x = x0 + (int16_t)((int32_t)(x1 - x0) * i / (n - 1));
    const int16_t y = y1 - (int16_t)lroundf((v[i] - lo) / (hi - lo) * h);
    if (have) dispLine(px, py, x, y);
    else dispPixel(x, y);
    px = x; py = y; have = true;
  }
  if (have) dispBox(px - 1, py - 1, 3, 3);  // the newest point
  // Baseline ticks so the eye reads it as a chart, not a scribble.
  for (int16_t x = x0; x <= x1; x += 4) dispPixel(x, y1 + 2);
}

void cardFooter(const StandbyCard &c);

void pageDots(uint8_t index, uint8_t count, int16_t y) {
  if (count < 2) return;
  const int16_t W = dispW();
  int16_t x = W - 1 - (count - 1) * 5 - 3;
  for (uint8_t i = 0; i < count; i++, x += 5) {
    if (i == index) dispBox(x, y, 3, 3);
    else dispPixel(x + 1, y + 1);
  }
}

// Portrait panels are 64 wide: the same facts, stacked, in the small font.
void portraitCard(const StandbyHeader &h, const StandbyCard &c) {
  const int16_t W = dispW(), H = dispH();
  dot(0, 1, h.tone != ST_BUSY || h.blinkOn);
  if (h.phone) phoneGlyph(W - 6, 0);
  dispText(0, 17, h.status ? h.status : "", SMALL);
  if (h.clock && *h.clock) dispText(0, 26, h.clock, SMALL);
  dispLine(0, 29, W - 1, 29);
  if (!c.haveDrive) {
    centre(48, "AudOBD", BOLD);
    centre(60, "no drive yet", SMALL);
  } else {
    dispText(0, 39, "LAST DRIVE", SMALL);
    if (*c.when) dispText(0, 48, c.when, SMALL);
    dispText(0, 70, c.distance, FONT_NUM17);
    dispText(textW(c.distance, FONT_NUM17) + 2, 70, c.distanceUnit, SMALL);
    dispText(0, 81, c.duration, SMALL);
    if (*c.average) dispText(0, 90, c.average, SMALL);
  }
  dispLine(0, H - 32, W - 1, H - 32);
  char codes[12];
  if (c.codes < 0) snprintf(codes, sizeof(codes), "CODES --");
  else if (!c.codes) snprintf(codes, sizeof(codes), "NO CODES");
  else snprintf(codes, sizeof(codes), "%d CODES", c.codes);
  dispText(0, H - 22, codes, SMALL);
  if (*c.fuel) { fuelGlyph(0, H - 18); dispText(10, H - 12, c.fuel, SMALL); }
  if (*c.battery) { batteryGlyph(0, H - 7); dispText(12, H - 1, c.battery, SMALL); }
}

void portraitPage(const StandbyPage &p, uint8_t index, uint8_t count) {
  const int16_t W = dispW();
  dispText(0, 7, p.title, SMALL);
  dispLine(0, 10, W - 1, 10);
  int16_t y = 20;
  if (p.kind == SK_STAT) {
    dispText(0, 36, p.value, FONT_NUM17);
    dispText(0, 46, p.unit, SMALL);
    if (p.sparkCount > 1) spark(p.spark, p.sparkCount, 1, 52, W - 3, 70);
    y = 84;
  }
  for (uint8_t i = 0; i < STANDBY_ROWS && y < 128; i++) {
    const char *line = p.lines[i];
    if (!*line) continue;
    const char *tab = strchr(line, '\t');
    char label[STANDBY_LINE];
    if (tab) { snprintf(label, sizeof(label), "%.*s", (int)(tab - line), line); dispText(0, y, label, SMALL); y += 9; dispText(4, y, tab + 1, fit(tab + 1, W - 4)); }
    else dispText(0, y, line, SMALL);
    y += 11;
  }
  (void)index; (void)count;
}
}  // namespace

void standbyDrawCard(const StandbyHeader &h, const StandbyCard &c) {
  if (dispW() < 100) { portraitCard(h, c); return; }
  const int16_t W = dispW();
  header(h);
  if (!c.haveDrive) {
    centre(34, "AudOBD", FONT_TEXT14);
    centre(45, "no drive logged yet", SMALL);
  } else {
    dispText(0, 22, "LAST DRIVE", SMALL);
    if (*c.when) right(W - 1, 22, c.when, SMALL);
    dispText(0, 46, c.distance, FONT_NUM20);
    const int16_t ux = textW(c.distance, FONT_NUM20) + 2;
    dispText(ux, 46, c.distanceUnit, BOLD);
    right(W - 1, 35, c.duration, BOLD);
    if (*c.average) right(W - 1, 46, c.average, SMALL);
  }
  dotted(0, W - 1, 50);
  if (h.tone == ST_PROBLEM && h.hint && *h.hint) {
    dispBox(0, 53, W, 11);
    dispColor(0);
    centre(62, h.hint, SMALL);
    dispColor(1);
    return;
  }
  cardFooter(c);
}

namespace {
// Codes left, fuel in the middle, battery right, along the bottom row.
void cardFooter(const StandbyCard &c) {
  const int16_t W = dispW();
  char codes[12];
  if (c.codes < 0) snprintf(codes, sizeof(codes), "CODES --");
  else if (!c.codes) snprintf(codes, sizeof(codes), "NO CODES");
  else snprintf(codes, sizeof(codes), c.codes == 1 ? "1 CODE" : "%d CODES", c.codes);
  if (c.codes > 0) chip(0, 62, codes, SMALL);
  else dispText(0, 62, codes, SMALL);
  if (*c.fuel) {
    const int16_t w = 9 + textW(c.fuel, SMALL), x = 62 - w / 2;
    fuelGlyph(x, 55);
    dispText(x + 9, 62, c.fuel, SMALL);
  }
  if (*c.battery) {
    const int16_t w = textW(c.battery, SMALL);
    if (c.batteryLow) {
      chip(W - w - 4, 62, c.battery, SMALL);
      batteryGlyph(W - w - 16, 56);
    } else {
      dispText(W - w, 62, c.battery, SMALL);
      batteryGlyph(W - w - 12, 56);
    }
  }
}

}  // namespace

void standbyDrawPage(const StandbyPage &p, uint8_t index, uint8_t count, const StandbyHeader *h) {
  if (dispW() < 100) {
    if (h) { standbyDrawCard(*h, StandbyCard{}); return; }
    portraitPage(p, index, count);
    return;
  }
  const int16_t W = dispW();
  const int16_t top = h ? header(*h) : 0;
  // Title row: the page's name, and where it sits in the rotation.
  dispText(0, top + 7, p.title, SMALL);
  pageDots(index, count, top + 3);
  if (!h) dotted(0, W - 1, top + 10);
  if (p.kind == SK_STAT) {
    const int16_t base = h ? 42 : 38;
    int16_t x = 0;
    if (p.alert) {
      const int16_t w = textW(p.value, FONT_NUM20) + 4;
      dispBox(0, base - 22, w, 24);
      dispColor(0);
      dispText(2, base, p.value, FONT_NUM20);
      dispColor(1);
      x = w + 2;
    } else {
      dispText(0, base, p.value, FONT_NUM20);
      x = textW(p.value, FONT_NUM20) + 2;
    }
    dispText(x, base, p.unit, BOLD);
    x += textW(p.unit, BOLD) + 8;
    if (x < 64) x = 64;
    if (p.sparkCount > 1) spark(p.spark, p.sparkCount, x, base - 19, W - 3, base - 3);
    if (h) {  // under a status line there is room for the small font only
      dispText(0, 52, p.lines[0], SMALL);
      dispText(0, 62, p.lines[1], SMALL);
    } else {
      dispText(0, 51, p.lines[0], fit(p.lines[0], W));
      dispText(0, 62, p.lines[1], SMALL);
    }
    return;
  }
  // Rows: label on the left, value on the right, a dotted leader between.
  const int16_t first = h ? 30 : 23, pitch = h ? 10 : 11;
  for (uint8_t i = 0; i < STANDBY_ROWS; i++) {
    const char *line = p.lines[i];
    if (!*line) continue;
    const int16_t y = first + i * pitch;
    const char *tab = strchr(line, '\t');
    if (!tab) { dispText(0, y, line, SMALL); continue; }
    char label[STANDBY_LINE];
    snprintf(label, sizeof(label), "%.*s", (int)(tab - line), line);
    dispText(0, y, label, SMALL);
    const char *value = tab + 1;
    const int16_t vw = textW(value, BOLD);
    const bool flagged = p.alert && i == 0;
    if (flagged) chip(W - vw - 4, y, value, BOLD);
    else dispText(W - vw, y, value, BOLD);
    const int16_t from = textW(label, SMALL) + 3, to = W - vw - (flagged ? 7 : 4);
    if (to > from) dotted(from + (from & 1), to, y);
  }
}

void standbyDrawEmpty(const StandbyHeader *h) {
  const int16_t top = h && dispW() >= 100 ? header(*h) : 0;
  centre(top + 24, "AudOBD", FONT_TEXT14);
  centre(top + 36, "history arrives", SMALL);
  centre(top + 45, "after a drive", SMALL);
}

void standbyDrawStatus(const StandbyStatus &st) {
  const int16_t W = dispW();
  if (W < 100) {
    StandbyPage p = {};
    p.kind = SK_ROWS;
    snprintf(p.title, sizeof(p.title), "CONNECTION");
    snprintf(p.lines[0], STANDBY_LINE, "PHONE\t%s", st.phoneText);
    snprintf(p.lines[1], STANDBY_LINE, "ADAPTER\t%s", st.adapterText);
    snprintf(p.lines[2], STANDBY_LINE, "CAR\t%s", st.carText);
    if (st.clock && *st.clock) snprintf(p.lines[3], STANDBY_LINE, "CLOCK\t%s", st.clock);
    portraitPage(p, 0, 1);
    const char *hint = st.hint;
    for (int y = 103; hint && *hint && y <= 123; y += 10) {
      size_t len = strlen(hint);
      if (len > 12) {
        len = 12;
        while (len && hint[len] != ' ') --len;
        if (!len) len = 12;
      }
      char line[13];
      snprintf(line, sizeof(line), "%.*s", (int)len, hint);
      dispText(0, y, line, SMALL);
      hint += len;
      while (*hint == ' ') ++hint;
    }
    return;
  }
  dispText(0, 9, "CONNECTION", BOLD);
  if (st.clock && *st.clock) right(W - 1, 9, st.clock, BOLD);
  dispLine(0, 12, W - 1, 12);
  const bool hint = st.hint && *st.hint;
  struct { const char *name; uint8_t step; const char *text; } rows[] = {
    {"PHONE", st.phone, st.phoneText}, {"ADAPTER", st.adapter, st.adapterText}, {"CAR", st.car, st.carText}};
  for (uint8_t i = 0; i < 3; i++) {
    const int16_t y = hint ? 24 + i * 10 : 26 + i * 13;
    const auto &r = rows[i];
    if (r.step == SS_PROBLEM) {
      dispBox(0, y - 8, 5, 9);
      dispColor(0);
      dispLine(2, y - 7, 2, y - 3);
      dispPixel(2, y - 1);
      dispColor(1);
    } else if (r.step == SS_OK || st.blinkOn) {
      dot(0, y - 6, r.step == SS_OK);
    }
    dispText(9, y, r.name, SMALL);
    const char *text = r.text ? r.text : "";
    if (r.step == SS_PROBLEM) chip(W - textW(text, SMALL) - 4, y, text, SMALL);
    else right(W - 1, y, text, r.step == SS_OK ? BOLD : SMALL);
  }
  if (hint) {
    dispBox(0, 53, W, 11);
    dispColor(0);
    centre(62, st.hint, SMALL);
    dispColor(1);
  }
}

void standbyDrawTrip(const StandbyCard &c, uint8_t index, uint8_t count) {
  if (dispW() < 100) {  // portrait has no room for a title row
    const StandbyHeader none = {"", nullptr, ST_WAITING, false, "", true};
    portraitCard(none, c);
    return;
  }
  const int16_t W = dispW();
  char title[STANDBY_LINE];
  snprintf(title, sizeof(title), *c.when ? "LAST DRIVE  %s" : "LAST DRIVE", c.when);
  dispText(0, 7, title, SMALL);
  pageDots(index, count, 3);
  dotted(0, W - 1, 10);
  if (!c.haveDrive) {
    centre(32, "no drive logged yet", SMALL);
  } else {
    dispText(0, 38, c.distance, FONT_NUM20);
    dispText(textW(c.distance, FONT_NUM20) + 2, 38, c.distanceUnit, BOLD);
    right(W - 1, 27, c.duration, BOLD);
    if (*c.average) right(W - 1, 38, c.average, SMALL);
  }
  dotted(0, W - 1, 50);
  cardFooter(c);
}
#endif
