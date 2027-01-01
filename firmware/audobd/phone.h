// The phone link: a GATT server on the same Bluedroid instance that is already
// a client of the OBDLink CX.
//
// Two channels:
//
//   CONTROL  line-delimited JSON, request/reply. Small things only: state,
//            preset changes, panel layout.
//   STREAM   binary sample frames, pushed as notifications. One frame per
//            reply from the car, carrying ONE timestamp and up to six values.
//
// The stream is binary and batch-shaped on purpose. A preset is one request,
// one reply, and every value in it shares a timestamp -- that is what makes a
// preset simultaneous, and flattening it into per-sample JSON would throw the
// property away and cost about ten times the bytes.
//
// The catalogue never crosses BLE: the app ships the same generated
// signals.json the firmware tables come from.
#pragma once
// Nonblocking transport progress between display transfers; no API parsing.
void phoneServiceTx();

#include <stdint.h>

void phoneBegin();
void phoneCaptureBegin();
void phoneTick();
bool phoneConnected();
bool phoneStreamReady();

// Called from the OBD task when a batch has been stored, so the stream carries
// exactly the batches the car answered.
void phonePublishBatch(const uint8_t *ids, uint8_t count, uint32_t atMs);

uint32_t phoneConnectCount();
uint32_t phoneDropCount();
uint32_t phoneFramesSent();
uint32_t phoneFramesDropped();
// Largest /api/state reply sent, and replies too big for the buffer.
uint16_t phoneStateBytesMax();
uint32_t phoneStateTreeMax();  // heap the /api/state JSON tree held, largest
uint32_t phoneOversizeReplies();
// Packets that had to wait for Bluetooth buffer room, and ones given up on.
uint32_t phoneTxWaits();
// Packets the stack refused (link congested) and that were sent again.
uint32_t phoneTxBusy();
// Packets the stack accepted, then dropped (its confirm said so), and resent.
uint32_t phoneTxResent();
uint32_t phoneTxGiveUps();
uint32_t phoneWritesSeen();
uint32_t phoneRequestsHandled();

// Whether a phone can find the gauge, as the Bluetooth stack reports it.
void phoneOffered(bool on);
void phoneOfferStopped(bool ok);
bool phoneVisible();
// On the OBD task only. True means advertising has stopped and any phone
// that beat the stop has finished encrypting. Release after adapter setup.
bool phoneHold(bool on);
void phoneProgress(uint8_t status,uint32_t at);   // update mode
void phoneSecurityEvent(const uint8_t *address, bool success);
