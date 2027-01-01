// The glass itself: ELEGOO 2.8" ESP32 board, 320x240 on SPI, resistive touch
// on its own pins, PWM backlight. Core 1 only.
//
// Measured on the bench, 2026-12-26: colours are right with BGR on and
// inversion off; the panel ID reads back as zeros; 40 MHz sends a full screen
// in 35 ms. The touch chip shares no pins with the panel or the USB port.
#pragma once
#include <stdint.h>
#include "touch_input.h"

void panelBegin();
void panelPush(int x,int y,int w,int h,const uint16_t *px,int stride);
// Reads the touch layer when it is due. Cheap enough to call between bands.
void panelTouchPoll();
bool panelTouchEvent(TouchEvent &e);           // the oldest gesture not yet handled
void panelTouchCal(const TouchCal &c,uint16_t holdMs);
#if AUDOBD_TOUCH_BENCH
void benchSerial();                            // fake taps and screenshots over USB
#endif
