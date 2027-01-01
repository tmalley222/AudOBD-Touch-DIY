#include "hardware.h"
#if !AUDOBD_TOUCH
#include "faces.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <U8g2lib.h>

#include "disp.h"
#include "config.h"
#include "display_rules.h"
#include "signals.inc"
#include "store.h"
#include "views.h"

// The knob's order. Everything else in VIEWS is retired.
const uint8_t FACE_VIEWS[] = {VIEW_BIG, VIEW_TREND, VIEW_DIAL, VIEW_BAR,
                              VIEW_DUAL, VIEW_DUALTREND, VIEW_QUAD, VIEW_PEAKS};
const uint8_t FACE_VIEW_COUNT = sizeof(FACE_VIEWS);

bool faceSelectable(uint8_t view) {
  for (uint8_t v : FACE_VIEWS) if (v == view) return true;
  return false;
}
uint8_t faceSlots(uint8_t view) {
  return view == VIEW_QUAD || view == VIEW_PEAKS ? 4 : view == VIEW_DUAL || view == VIEW_DUALTREND ? 2 : 1;
}
const char *faceName(uint8_t view) { return view < VIEW_COUNT ? VIEWS[view].label : "?"; }

namespace {

const float PI_F = 3.14159265f;

struct Box { int16_t x, y, w, h; };

int16_t R(float v) { return (int16_t)lroundf(v); }

int ascentOf(uint8_t font) {
  dispTextWidth("", font);   // selects the font
  return dispCanvas().getAscent();
}

bool digitsOnly(const char *t) {
  for (; *t; t++) if (!strchr("0123456789.-+: ", *t)) return false;
  return true;
}

int16_t digitCell(uint8_t font) {
  static int16_t widths[FONT_TEXT24+1]={};
  if(!widths[font]){
    dispTextWidth("",font);
    for(char ch='0';ch<='9';ch++){
      const int16_t w=u8g2_GetGlyphWidth(dispCanvas().getU8g2(),ch);
      if(w>widths[font])widths[font]=w;
    }
  }
  return widths[font];
}
int16_t numberWidth(const char *text,uint8_t font){
  const int16_t cell=digitCell(font);int16_t width=0;
  dispTextWidth("",font);
  for(;*text;text++)width+=(*text>='0'&&*text<='9')||*text==' '?cell:u8g2_GetGlyphWidth(dispCanvas().getU8g2(),*text);
  return width;
}
void numberText(int16_t x,int16_t y,const char *text,uint8_t font){
  const int16_t cell=digitCell(font);dispTextWidth("",font);
  for(;*text;text++){
    const int16_t glyph=u8g2_GetGlyphWidth(dispCanvas().getU8g2(),*text);
    const int16_t advance=(*text>='0'&&*text<='9')||*text==' '?cell:glyph;
    const char one[]={*text,0};
    dispText(x+(advance-glyph)/2,y,one,font);x+=advance;
  }
}

bool same(const char *a, const char *b) {
  for (; *a && *b; a++, b++) {
    const char x = (*a >= 'a' && *a <= 'z') ? *a - 32 : *a, y = (*b >= 'a' && *b <= 'z') ? *b - 32 : *b;
    if (x != y) return false;
  }
  return !*a && !*b;
}

// The unit as the panel prints it: once, and not at all when the name
// already says it.
void unitText(const FaceSlot &s, char *out, size_t n) {
  const char *u = s.unit ? s.unit : "";
  if (!*u || same(u, s.label) || !strcmp(u, "lam") || !strcmp(u, "lambda") || !strncmp(u, "raw", 3)) u = "";
  if (!strcmp(u, "C") || !strcmp(u, "F")) snprintf(out, n, "\xb0%s", u);
  else if (!strcmp(u, "deg")) snprintf(out, n, "\xb0");
  else snprintf(out, n, "%s", u);
}

// The widest text this reading's fixed scale can produce, in `font`. A
// number sized from its current text shrinks the moment it gains a digit.
int16_t stableWidth(const FaceSlot &s, const FaceContext &c, const char *text, uint8_t font) {
  int16_t w = numberWidth(text, font);
  if (gaugeScaleId(s.id) < SIG_COUNT && s.valid && s.numeric && SIG_SCALE[gaugeScaleId(s.id)].have) {
    const auto &sc = SIG_SCALE[gaugeScaleId(s.id)];
    char t[18];
    const char *u;
    const float ends[2] = {sc.lo, sc.hi};
    for (float v : ends) {
      formatBase(gaugeScaleId(s.id), v, *c.options, t, sizeof(t), u);
      const int16_t tw = numberWidth(t, font);
      if (tw > w) w = tw;
    }
  }
  return w;
}

enum Align : uint8_t { CENTRE, LEFT, RIGHT };

// The reading, as large as fits in `b`, its unit small on the same baseline.
// An invalid reading shows "--" with the reason where the unit would be.
void reading(const Box &b, const FaceSlot &s, const FaceContext &c, Align align,
             uint8_t maxFont = FONT_NUM42) {
  if (b.w < 8 || b.h < 6) return;
  char unit[12];
  unitText(s, unit, sizeof(unit));
  const char *text = s.valid ? s.text : "--";
  const char *tail = s.valid ? unit : s.text;
  const bool digits = digitsOnly(text);
  static const uint8_t WORDS[] = {FONT_TEXT24, FONT_TEXT18, FONT_TEXT14, FONT_TEXT10, FONT_LABEL};
  uint8_t font = FONT_NUM11;
  int16_t w = 0, a = 0, tailW = *tail ? dispTextWidth(tail, FONT_UNIT) + 2 : 0;
  bool found = false;
  for (int pass = 0; pass < 2 && !found; pass++) {
    if (pass) tailW = 0;   // no size fits with the unit: drop the unit, not the number
    if (digits) {
      for (int f = maxFont; f >= FONT_NUM11 && !found; f--) {
        w = stableWidth(s, c, text, (uint8_t)f);
        a = (int16_t)ascentOf((uint8_t)f);
        if (w + tailW <= b.w && a <= b.h) { font = (uint8_t)f; found = true; }
      }
    } else {
      const int cap = ascentOf(maxFont);
      for (uint8_t f : WORDS) {
        w = dispTextWidth(text, f);
        a = (int16_t)ascentOf(f);
        if (a <= cap && w + tailW <= b.w && a <= b.h) { font = f; found = true; break; }
      }
    }
  }
  if (!found) { font = digits ? FONT_NUM11 : FONT_LABEL; w = digits?numberWidth(text,font):dispTextWidth(text, font); a = (int16_t)ascentOf(font); }
  const int16_t group = w + tailW;
  const int16_t x0 = align == LEFT ? b.x : align == RIGHT ? b.x + b.w - group : b.x + (b.w - group) / 2;
  const int16_t base = b.y + (b.h + a) / 2;
  // Use tabular advances, not getStrWidth's ink bounds. The last glyph's
  // overhang used to move the entire reading as e.g. 1888 changed to 1881.
  if(digits)numberText(x0+w-numberWidth(text,font),base,text,font);
  else dispText(x0+w-dispTextWidth(text,font),base,text,font);
  if (tailW) dispText(x0 + w + 2, base, tail, FONT_UNIT);
}

// The reading's name at the top-left of `b`. A reading at a warning shows its
// name inverted; the full-panel alert covers the alarm itself.
int16_t label(const Box &b, const FaceSlot &s, const FaceContext &c, bool peak) {
  const int a = ascentOf(FONT_LABEL);
  int16_t x = b.x + 1;
  if (peak) {   // a small up-arrow: this is the session high, not the reading
    dispTriangle(x, b.y + a, x + 6, b.y + a, x + 3, b.y + 2);
    x += 9;
  }
  const int16_t w = dispTextWidth(s.label, FONT_LABEL);
  const bool mark = s.warning && c.options && c.options->gaugeStates;
  if (mark) {
    dispBox(x - 1, b.y, w + 3, a + 2);
    dispColor(0);
    dispText(x, b.y + a + 1, s.label, FONT_LABEL);
    dispColor(1);
  } else {
    dispText(x, b.y + a + 1, s.label, FONT_LABEL);
  }
  return (int16_t)(a + 3);   // height the name takes
}

void dottedH(int16_t x0, int16_t x1, int16_t y, int step) { for (int16_t x = x0; x <= x1; x += step) dispPixel(x, y); }
void dottedV(int16_t x, int16_t y0, int16_t y1, int step) { for (int16_t y = y0; y <= y1; y += step) dispPixel(x, y); }

float fraction(const FaceSlot &s) { return s.valid && s.numeric ? scaleFraction(gaugeScaleId(s.id), s.base) : 0.0f; }
bool scaled(const FaceSlot &s) { return gaugeScaleId(s.id) < SIG_COUNT && SIG_SCALE[gaugeScaleId(s.id)].have && s.numeric; }
bool highFraction(const FaceSlot &s, float &f) {
  float lo, hi;
  if (!scaled(s) || !viewExtremes(s.id, lo, hi)) return false;
  f = scaleFraction(gaugeScaleId(s.id), hi);
  return true;
}

// history -----------------------------------------------------------------

const uint8_t HISTORY = 64;
const uint32_t HISTORY_MAX_AGE = 120000;

// The recent trace on the reading's FIXED scale, newest at the right edge,
// with faint guides at the top, bottom and (for signed readings) centre.
void graph(const Box &b, const FaceSlot &s, const FaceContext &c, uint32_t maxGap) {
  if (b.w < 8 || b.h < 6) return;
  dottedH(b.x, b.x + b.w - 1, b.y, 4);
  dottedH(b.x, b.x + b.w - 1, b.y + b.h - 1, 4);
  if (!scaled(s)) return;
  const auto &sc = SIG_SCALE[gaugeScaleId(s.id)];
  if (sc.centred) dottedH(b.x, b.x + b.w - 1, (int16_t)(b.y + b.h - 1 - R(scaleCentre(gaugeScaleId(s.id)) * (b.h - 1))), 2);
  float v[HISTORY];
  uint32_t at[HISTORY];
  const uint8_t n = viewHistory(s.id, v, at, HISTORY);
  bool connected = false;
  int16_t px = 0, py = 0;
  uint32_t prev = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (!isfinite(v[i]) || sampleAge(c.now, at[i]) > HISTORY_MAX_AGE) { connected = false; continue; }
    const int16_t x = (int16_t)(b.x + b.w - 1 - (int)(n - 1 - i) * (b.w - 1) / (HISTORY - 1));
    const int16_t y = (int16_t)(b.y + b.h - 1 - R(scaleFraction(gaugeScaleId(s.id), v[i]) * (b.h - 1)));
    if (connected && at[i] - prev <= maxGap) dispLine(px, py, x, y);
    else dispPixel(x, y);
    connected = true; px = x; py = y; prev = at[i];
  }
  if (connected) dispBox(px - 1, py - 1, 3, 3);
}

// shapes --------------------------------------------------------------------

// u8g2 takes unsigned coordinates: a -1 wraps to 65535 and draws a line
// clean across the panel. Every computed line goes through here.
void line(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  if (x0 < 0 || y0 < 0 || x1 < 0 || y1 < 0) return;
  dispLine(x0, y0, x1, y1);
}
void arc(float cx, float cy, float r, float a0, float a1) {
  const int n = (int)(fabsf(a1 - a0) * r / 2.0f) + 8;
  int16_t px = R(cx + cosf(a0) * r), py = R(cy + sinf(a0) * r);
  for (int i = 1; i <= n; i++) {
    const float t = a0 + (a1 - a0) * i / n;
    const int16_t x = R(cx + cosf(t) * r), y = R(cy + sinf(t) * r);
    line(px, py, x, y);
    px = x; py = y;
  }
}
void band(float cx, float cy, float ro, float ri, float a0, float a1) {
  if (a1 < a0) { const float t = a0; a0 = a1; a1 = t; }
  const int n = (int)((a1 - a0) * ro * 3.0f) + 2;
  for (int i = 0; i <= n; i++) {
    const float t = a0 + (a1 - a0) * i / n, co = cosf(t), si = sinf(t);
    line(R(cx + co * ri), R(cy + si * ri), R(cx + co * ro), R(cy + si * ro));
  }
}
void spoke(float cx, float cy, float ri, float ro, float t) {
  line(R(cx + cosf(t) * ri), R(cy + sinf(t) * ri), R(cx + cosf(t) * ro), R(cy + sinf(t) * ro));
}

// An arc gauge: a thin track with ticks, a solid band to the reading (from
// the centre for signed readings) and a spoke at the session high.
void gaugeArc(float cx, float cy, float r, float a0, float a1, const FaceSlot &s) {
  arc(cx, cy, r, a0, a1);
  for (int i = 0; i <= 10; i++) spoke(cx, cy, r + 1, r + (i % 5 ? 2.0f : 3.5f), a0 + (a1 - a0) * i / 10);
  if (!scaled(s)) return;
  const float f = fraction(s), from = SIG_SCALE[gaugeScaleId(s.id)].centred ? scaleCentre(gaugeScaleId(s.id)) : 0.0f;
  if (s.valid && fabsf(f - from) > 0.002f) band(cx, cy, r - 2, r - 6, a0 + (a1 - a0) * from, a0 + (a1 - a0) * f);
  float high;
  if (highFraction(s, high)) spoke(cx, cy, r - 9, r, a0 + (a1 - a0) * high);
}

// A horizontal bar on the fixed scale, the session high as a tall pip.
void scaleBar(const Box &b, const FaceSlot &s) {
  dispFrame(b.x, b.y, b.w, b.h);
  for (int i = 1; i < 10; i++) dispPixel((int16_t)(b.x + b.w * i / 10), (int16_t)(b.y + b.h));
  if (!scaled(s)) return;
  const int inner = b.w - 4;
  const float f = fraction(s), from = SIG_SCALE[gaugeScaleId(s.id)].centred ? scaleCentre(gaugeScaleId(s.id)) : 0.0f;
  if (s.valid) {
    const int16_t x0 = (int16_t)(b.x + 2 + R(fminf(f, from) * inner)), x1 = (int16_t)(b.x + 2 + R(fmaxf(f, from) * inner));
    if (x1 > x0) dispBox(x0, b.y + 2, x1 - x0, b.h - 4);
  }
  if (from > 0) dispLine((int16_t)(b.x + 2 + R(from * inner)), b.y - 2, (int16_t)(b.x + 2 + R(from * inner)), b.y + b.h + 1);
  float high;
  if (highFraction(s, high)) {
    const int16_t x = (int16_t)(b.x + 2 + R(high * inner));
    dispTriangle(x - 2, b.y - 4, x + 2, b.y - 4, x, b.y - 1);
  }
}

// cells -----------------------------------------------------------------

// Name at the top, the reading filling the rest. Big, Two, Four and Peaks.
void numberCell(const Box &b, const FaceSlot &s, const FaceContext &c, bool peak, uint8_t maxFont) {
  const int16_t top = label(b, s, c, peak);
  reading({b.x, (int16_t)(b.y + top), b.w, (int16_t)(b.h - top)}, s, c, CENTRE, maxFont);
}

// Name and reading above (or beside) the trace.
void graphCell(const Box &b, const FaceSlot &s, const FaceContext &c, uint32_t maxGap) {
  if (b.w >= 100 && b.h >= 48) {           // landscape Big + graph
    const int16_t top = label(b, s, c, false);
    const int16_t lw = dispTextWidth(s.label, FONT_LABEL) + 6;
    reading({(int16_t)(b.x + lw), b.y, (int16_t)(b.w - lw - 1), 24}, s, c, RIGHT, FONT_NUM20);
    (void)top;
    graph({b.x, (int16_t)(b.y + 27), b.w, (int16_t)(b.h - 27)}, s, c, maxGap);
  } else if (b.w >= 100) {                 // a landscape row of Two + graphs
    const int16_t side = 50;
    const int16_t top = label({b.x, b.y, side, b.h}, s, c, false);
    reading({b.x, (int16_t)(b.y + top), side, (int16_t)(b.h - top)}, s, c, LEFT, FONT_NUM17);
    dottedV((int16_t)(b.x + side + 2), b.y + 2, (int16_t)(b.y + b.h - 3), 2);
    graph({(int16_t)(b.x + side + 6), (int16_t)(b.y + 2), (int16_t)(b.w - side - 7), (int16_t)(b.h - 4)}, s, c, maxGap);
  } else {                                 // portrait: stacked
    const int16_t top = label(b, s, c, false);
    const int16_t numH = b.h >= 100 ? 30 : 20;
    reading({b.x, (int16_t)(b.y + top), b.w, numH}, s, c, CENTRE, FONT_NUM25);
    const int16_t gy = b.y + top + numH + 3;
    graph({b.x, gy, b.w, (int16_t)(b.y + b.h - gy)}, s, c, maxGap);
  }
}

void dialCell(const Box &b, const FaceSlot &s, const FaceContext &c) {
  if (b.w > b.h) {   // a half dial across the panel, the reading inside it
    const float r = fminf(b.w / 2.0f - 5, b.h - 8.0f), cx = b.x + b.w / 2.0f, cy = b.y + b.h - 3.0f;
    gaugeArc(cx, cy, r, PI_F, 2 * PI_F, s);
    const int a = ascentOf(FONT_LABEL);
    const int16_t lw = dispTextWidth(s.label, FONT_LABEL);
    const int16_t ly = (int16_t)(cy - r + 12 + a);
    dispText((int16_t)(cx - lw / 2), ly, s.label, FONT_LABEL);
    if (s.warning && c.options && c.options->gaugeStates) dottedH((int16_t)(cx - lw / 2), (int16_t)(cx + lw / 2), ly + 2, 2);
    const int16_t top = ly + 3, room = (int16_t)(r * 1.5f);
    reading({(int16_t)(cx - room / 2), top, room, (int16_t)(cy + 1 - top)}, s, c, CENTRE, FONT_NUM30);
  } else {           // portrait: a 270 degree dial, the reading beneath
    const int16_t top = label(b, s, c, false);
    const float r = fminf(b.w / 2.0f - 5, (b.h - top) / 3.0f), cx = b.x + b.w / 2.0f, cy = b.y + top + 4 + r;
    gaugeArc(cx, cy, r, 0.75f * PI_F, 2.25f * PI_F, s);
    const int16_t ny = (int16_t)(cy + r * 0.8f + 4);
    reading({b.x, ny, b.w, (int16_t)(b.y + b.h - ny)}, s, c, CENTRE, FONT_NUM25);
  }
}

void barCell(const Box &b, const FaceSlot &s, const FaceContext &c) {
  const int16_t top = label(b, s, c, false);
  const int16_t barH = 9, barY = (int16_t)(b.y + b.h - barH - 9);
  reading({b.x, (int16_t)(b.y + top), b.w, (int16_t)(barY - 5 - b.y - top)}, s, c, CENTRE, FONT_NUM30);
  scaleBar({(int16_t)(b.x + 1), barY, (int16_t)(b.w - 2), barH}, s);
  if (!scaled(s)) return;
  // The scale's ends, so the bar says what full means.
  const auto &sc = SIG_SCALE[gaugeScaleId(s.id)];
  char lo[12], hi[12];
  const char *u;
  formatBase(gaugeScaleId(s.id), sc.lo, *c.options, lo, sizeof(lo), u);
  formatBase(gaugeScaleId(s.id), sc.hi, *c.options, hi, sizeof(hi), u);
  const int16_t y = b.y + b.h - 1;
  dispText((int16_t)(b.x + 1), y, lo, 0);
  dispText((int16_t)(b.x + b.w - 1 - dispTextWidth(hi, 0)), y, hi, 0);
}

// The i-th of `cols` x `rows` cells, a one-pixel gap between neighbours for
// the dotted separators.
Box cellOf(int W, int H, int cols, int rows, int i) {
  const int sw = (W + 1) / cols, sh = (H + 1) / rows;
  return {(int16_t)((i % cols) * sw), (int16_t)((i / cols) * sh), (int16_t)(sw - 1), (int16_t)(sh - 1)};
}
void separators(int W, int H, int cols, int rows) {
  for (int i = 1; i < cols; i++) dottedV((int16_t)(i * ((W + 1) / cols) - 1), 0, (int16_t)(H - 1), 2);
  for (int i = 1; i < rows; i++) dottedH(0, (int16_t)(W - 1), (int16_t)(i * ((H + 1) / rows) - 1), 2);
}

}  // namespace

void drawFace(uint8_t view, const FaceSlot *slots, uint8_t count, const FaceContext &ctx) {
  const int W = dispW(), H = dispH();
  const bool wide = W > H;
  const Box all = {0, 0, (int16_t)W, (int16_t)H};
  const uint8_t n = faceSlots(view) < count ? faceSlots(view) : count;
  if (!n || slots[0].id == SLOT_EMPTY) return;
  switch (view) {
    case VIEW_TREND: graphCell(all, slots[0], ctx, ctx.maxGap[0]); return;
    case VIEW_DIAL: dialCell(all, slots[0], ctx); return;
    case VIEW_BAR: barCell(all, slots[0], ctx); return;
    case VIEW_BIG: numberCell(all, slots[0], ctx, false, FONT_NUM42); return;
    default: break;
  }
  int cols = 1, rows = n;
  if (view == VIEW_DUAL) { cols = wide ? 2 : 1; rows = wide ? 1 : 2; }
  else if (view == VIEW_QUAD || view == VIEW_PEAKS) { cols = wide ? 2 : 1; rows = wide ? 2 : 4; }
  separators(W, H, cols, rows);
  for (uint8_t i = 0; i < n; i++) {
    if (slots[i].id == SLOT_EMPTY) continue;
    const Box b = cellOf(W, H, cols, rows, i);
    if (view == VIEW_DUALTREND) graphCell(b, slots[i], ctx, ctx.maxGap[i]);
    else numberCell(b, slots[i], ctx, view == VIEW_PEAKS, view == VIEW_DUAL ? FONT_NUM30 : FONT_NUM20);
  }
}
#endif
