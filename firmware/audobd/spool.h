#pragma once
#include <stddef.h>
#include <stdint.h>

struct SpoolCapture {
 char id[13];
 char sha256[65];
 uint32_t catalogue;
 uint32_t size;
 bool retainedTail;
};

// Generate a stream boot ID without touching flash. No new gauge recordings.
uint32_t spoolBegin();
// Legacy recordings are mounted lazily only for an engine-off recovery request.
uint8_t spoolList(SpoolCapture *out,uint8_t cap,bool &more);
bool spoolRead(const char *id,uint32_t offset,uint32_t length,uint8_t *out,uint32_t &got,bool &eof);
bool spoolAck(const char *id,uint32_t size,const char *sha256,bool &retainedTail);
