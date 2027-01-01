// Direct OLED panels: A/B on the existing hardware buses; Tri adds C in software.
//
// Runs on core 1, in loop(). It reads the store and never touches the link.
//
// Facts that cost real hours and must not be relearned:
//
//   * Both ELEGOO SSD1306 128x64 modules are fixed at address 0x3C, so they
//     CANNOT share a bus. Panel A is on Wire (D21/D22); panel B is hand-rolled
//     on D32/D33.
//   * U8g2's 2ND_HW_I2C (Wire1) silently loses bulk DATA on ESP32. Two-byte
//     COMMANDS get through, so the panel ACKs every scan and will even light
//     fully white on a raw 0xA5 -- but a 1 KB sendBuffer() never lands and the
//     glass shows uninitialised RAM as static. Every other suspect (bus speed,
//     SH1106 vs SSD1306, wiring, the module itself) was eliminated first.
//     Hence: U8g2 is used as a pure RENDERER for panel B and the page push is
//     hand-rolled. clearBuffer/drawStr are pure memory ops and need no bus.
//   * Earlier bench testing used 1 MHz, outside the SSD1306 timing spec.
//     Use 400 kHz with narrow dirty runs and checked writes. A failed write
//     invalidates the cache and retries a complete image after a short backoff.
//   * Wire.setClock() at runtime does NOTHING: u8x8's HW-I2C byte driver
//     re-applies its own stored bus_clock at the start of every transfer. It
//     must go through u8g2.setBusClock() BEFORE begin(), because begin()
//     re-runs Wire.begin().
//   * Default rotation is 2 for the physical mount. Runtime rotation is
//     persisted separately per panel; drawing uses logical dimensions.
//   * u8g2 draws BYTES, not codepoints. A UTF-8 degree sign renders as two
//     glyphs. Write "\xb0".
//   * The TCA9548A mux is at 0x74, not 0x70 (A2 is strapped high), and its
//     downstream side never worked. Both panels run direct.
//   * Power the panels from 3V3. They pull SDA/SCL up to their own VCC and
//     ESP32 pins are not 5 V tolerant. This was safe on the 5 V Mega.
#pragma once

#include <stdint.h>
#include "hardware.h"

#if AUDOBD_TRI
// Tri's A/B identities were swapped at the user's request.
#define PANEL_A_SDA 32
#define PANEL_A_SCL 33
#define PANEL_B_SDA 21
#define PANEL_B_SCL 22
#else
#define PANEL_A_SDA 21
#define PANEL_A_SCL 22
#define PANEL_B_SDA 32
#define PANEL_B_SCL 33
#endif
#define PANEL_C_SDA 18
#define PANEL_C_SCL 19
#define PANEL_ADDR 0x3C
#define PANEL_W 128
#define PANEL_H 64

// Font sizes for dispText. 0-3 are the original four (5x7, 7x13 bold,
// Logisoso 16 and 28); the rest belong to the gauge faces.
enum : uint8_t {
  FONT_LABEL = 4,   // Helvetica bold 8: reading names
  FONT_UNIT,        // 6x10, Latin-1 for the degree sign
  FONT_NUM11, FONT_NUM14, FONT_NUM17, FONT_NUM20,
  FONT_NUM25, FONT_NUM30, FONT_NUM35, FONT_NUM42,   // digits only
  FONT_TEXT10, FONT_TEXT14, FONT_TEXT18, FONT_TEXT24,   // words (states)
};

bool dispBegin();
void dispClear();
void dispPush(uint8_t panel);

// Drawing goes to whichever panel was last selected with dispTarget().
void dispTarget(uint8_t panel);
void dispText(int16_t x, int16_t y, const char *text, uint8_t size);
void dispNumber(int16_t x, int16_t y, float value, uint8_t decimals, uint8_t size);
void dispLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
void dispFrame(int16_t x, int16_t y, int16_t w, int16_t h);
void dispBox(int16_t x, int16_t y, int16_t w, int16_t h);
int16_t dispTextWidth(const char *text, uint8_t size);
// Filled triangle, one pixel, and draw colour (0 clear, 1 set, 2 XOR). Like
// the calls above, these honour the burn-in shift.
void dispTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2);
void dispPixel(int16_t x, int16_t y);
void dispColor(uint8_t color);

uint32_t dispLastPushMicros(uint8_t panel);
uint32_t dispBusErrors(uint8_t panel);

void dispBrightness(uint8_t level);
class U8G2;
U8G2 &dispCanvas();
int dispW();
int dispH();
void dispRotation(uint8_t panel,uint8_t rotation);
void dispShift(bool enabled,uint32_t now);
void dispShiftImage(uint32_t now);
