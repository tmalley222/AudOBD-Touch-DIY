// Which phone may use the gauge (phone_keys.h). The Touch only: a new phone is
// allowed on its glass. The other models have no way to ask.
#pragma once
#include <stddef.h>
#include <stdint.h>
struct cJSON;

void phoneLockBegin();
void phoneLockReset();                        // a phone joined or left; any task
bool phoneLockOpen();                         // this connection may use the gauge
const char *phoneLockWho();                   // the phone that opened it
// The one request a phone may make before that. Returns what went wrong, or nullptr.
const char *phoneLockHandle(const cJSON *req,cJSON *res);
bool phoneLockIdle(uint32_t now);             // joined, and has not tried to be let in for a while
bool carMoving();

// For the screen.
bool phoneAsks(char *name,size_t n);          // a new phone waits for an answer
void phoneAnswer(bool allow);
uint8_t phonesAllowed();
bool phonesForget();                          // all of them, the connected one too
