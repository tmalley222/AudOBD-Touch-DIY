// Updates from the phone. The gauge restarts into update mode, where only the
// screen and the phone link run: no car, no pages, no graphs. That leaves the
// memory and the radio to the transfer. It takes the program or one startup
// clip, both signed (update_package.h), and restarts into the normal gauge.
//
// A new program is written beside the running one. It has to talk to the phone
// once; if the gauge restarts before that, the chip goes back to the old one.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "hardware.h"
struct TouchEvent;

void updateBoot();                            // first thing at power-up
bool updateMode();
bool updateBegin();                           // false if the transfer buffers could not be reserved
void updateTick(uint32_t now);                // both modes
void updateDraw(uint32_t now);
void updateTouch(const TouchEvent &e);
// The Cancel button (100,194 to 220,230) and a little around it. A stray touch
// elsewhere must not end an update.
constexpr bool updateCancelAt(int x,int y){return x>=84&&x<236&&y>=180;}

bool updatePossible();                        // this gauge has room for two programs
void updateEnter(const char *phone);          // restarts into update mode, once the reply is out
// The gauge talks to one phone at a time. From the update's start until that
// phone has seen the result, another allowed phone nearby must not take its place.
bool updateAllows(const char *phone);
// The three steps, from the phone's requests. They return what went wrong, or nullptr.
const char *updateStart(const uint8_t *head,size_t n);
const char *updateFinish();
void updateCancel();
void updateData(const uint8_t *data,size_t n);  // Bluetooth task: place in the file (LE), then bytes
struct UpdateState{uint8_t kind;uint32_t next,size;const char *version;};
UpdateState updateState();
void updateConfirm();                         // the phone has spoken to this program: keep it
