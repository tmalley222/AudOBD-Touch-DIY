// The standby screens: what the panels show while there is no car data.
//
// Screen A (and the Lite's only screen) is the car card: why there is no
// data, the last drive as the gauge itself measured it, and codes / fuel /
// battery along the bottom. Screen B pages through history, several of the
// pages computed by the phone (trims, health changes, the week) and some by
// the gauge (last drive's peaks, key-on battery). The Lite alternates the
// card with the same pages under a fixed status line.
//
// Drawing only: everything arrives already formatted. No store, no link, no
// settings, so the host renderer (tests/native/render) draws exactly these
// pixels on a PC.
#pragma once

#include <stdint.h>

// How the status dot reads. Busy blinks; problem shows an inverted "!".
enum StandbyTone : uint8_t { ST_BUSY, ST_WAITING, ST_PROBLEM };

struct StandbyHeader {
  const char *status;   // "CONNECTING", "ADAPTER BUSY", ...
  const char *hint;     // what to do about a problem, or nullptr
  uint8_t tone;
  bool phone;           // phone linked right now
  const char *clock;    // "7:42", or "" before the phone sets the time
  bool blinkOn;         // the busy dot's phase
};

struct StandbyCard {
  bool haveDrive;
  char when[12];        // "TODAY", "YESTERDAY", "SAT 28", or ""
  char distance[8];     // "23.4"
  const char *distanceUnit;  // "mi" / "km"
  char duration[10];    // "38 min", "1 h 12"
  char average[16];     // "avg 31 mph", or ""
  int8_t codes;         // stored engine+gearbox codes; -1 never read
  char fuel[6];         // "42%", or ""
  char battery[7];      // "12.4V", or ""
  bool batteryLow;
};

constexpr uint8_t STANDBY_PAGES = 8, STANDBY_LINE = 24, STANDBY_ROWS = 4, STANDBY_SPARK = 8;
enum StandbyKind : uint8_t {
  SK_STAT,   // a big value, a sparkline, two lines under it
  SK_ROWS,   // up to four "LABEL\tVALUE" rows (a row without a tab is a line)
};
struct StandbyPage {
  uint8_t kind;
  uint8_t alert;               // 1: the value is worth a look (inverted)
  char title[20];
  char value[10];
  char unit[8];
  char lines[STANDBY_ROWS][STANDBY_LINE];
  float spark[STANDBY_SPARK];  // oldest first
  uint8_t sparkCount;
};

// The connection screen (Tri middle): one row each for the phone, the
// adapter and the car. A row waits (blinking ring), is done (filled dot), or
// has a problem (inverted "!"), which also puts its hint along the bottom.
enum StandbyStep : uint8_t { SS_WAIT, SS_OK, SS_PROBLEM };
struct StandbyStatus {
  uint8_t phone, adapter, car;          // StandbyStep each
  const char *phoneText, *adapterText, *carText;  // "LINKED", "CONNECTING", ...
  const char *hint;                     // what to do about a problem, or nullptr
  const char *clock;                    // "7:42", or ""
  bool blinkOn;
};
void standbyDrawStatus(const StandbyStatus &status);
// The last-drive card without a status line, as the first page of a rotation
// (the Tri's right screen, where the connection has a screen of its own).
void standbyDrawTrip(const StandbyCard &card, uint8_t index, uint8_t count);

// The whole card, header included.
void standbyDrawCard(const StandbyHeader &header, const StandbyCard &card);
// One history page. With a header (the Lite) the status line stays on top
// and the page draws under it; without one (Pro screen B) it has the panel.
void standbyDrawPage(const StandbyPage &page, uint8_t index, uint8_t count,
                     const StandbyHeader *header);
// Screen B before anything is known: no pages from the phone, no drive yet.
void standbyDrawEmpty(const StandbyHeader *header);
