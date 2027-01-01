// Turning an adapter reply into decoded samples.
//
// Deliberately free of Arduino headers so it can be compiled and tested on a
// host. The transport lives in link.*; this file only knows bytes.
#pragma once

#include <stdint.h>
#include <string.h>
#include <math.h>

#include "signals.inc"
#include "store.h"

// A batch's reply, once the adapter chatter is stripped.
struct ReplyBytes {
  uint8_t data[128];
  uint8_t len;
};

inline int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

inline bool startsWith(const char *s, const char *prefix) {
  return strncmp(s, prefix, strlen(prefix)) == 0;
}

// What the adapter said, before we look at any payload.
enum ReplyKind : uint8_t {
  RK_DATA = 0,
  RK_NO_DATA,
  RK_NRC,
  RK_ADAPTER_ERROR,
  RK_TRUNCATED,
  RK_EMPTY,
};

// Strip the ELM/STN presentation and hex-decode.
//
// A multi-frame reply arrives as a 3-hex-digit declared LENGTH followed by
// ISO-TP line numbers -- `00B`, then `0:`, `1:` ... Comparing the declared
// length against what actually arrived is the only way to notice a truncated
// reply, and truncation is exactly what a wrong CAN frame count produces on
// this adapter. Silent truncation is the bug that cost this project weeks.
inline ReplyKind parseReply(const char *text, ReplyBytes &out) {
  out.len=0;int declared=-1,nextLine=0;bool numbered=false;
  const char *p=text;
  while(*p){
    while(*p==' '||*p=='\r'||*p=='\n'||*p=='>')p++;
    if(!*p)break;
    char line[270];size_t n=0;
    while(*p&&*p!='\r'&&*p!='\n'&&*p!='>'){
      if(*p!=' '&&*p!='\t'){if(n>=sizeof(line)-1)return RK_TRUNCATED;line[n++]=*p;}p++;
    }
    line[n]=0;
    if(!strcmp(line,"NODATA"))return RK_NO_DATA;
    if(startsWith(line,"SEARCHING"))continue;
    if(!n)continue;
    if(n==3&&declared<0&&out.len==0&&hexNibble(line[0])>=0&&hexNibble(line[1])>=0&&hexNibble(line[2])>=0){
      declared=(hexNibble(line[0])<<8)|(hexNibble(line[1])<<4)|hexNibble(line[2]);continue;
    }
    size_t at=0;
    if(n>1&&line[1]==':'){
      if(hexNibble(line[0])!=(nextLine++ & 15)||declared<0)return RK_ADAPTER_ERROR;
      numbered=true;at=2;
    }else if(numbered||declared>=0)return RK_ADAPTER_ERROR;
    if((n-at)%2)return RK_ADAPTER_ERROR;
    while(at<n){
      const int a=hexNibble(line[at]),b=hexNibble(line[at+1]);
      if(a<0||b<0)return RK_ADAPTER_ERROR;
      if(out.len>=sizeof(out.data))return RK_TRUNCATED;
      out.data[out.len++]=(uint8_t)((a<<4)|b);at+=2;
    }
  }
  if(!out.len)return RK_EMPTY;
  if(declared>=0&&out.len<declared)return RK_TRUNCATED;
  // The last CAN frame is always 8 bytes on the wire, and the CX prints it
  // whole: a reply that does not exactly fill it carries padding after the
  // declared length. In testing, every batch that did not fill its
  // last frame was rejected here on every request, both drives -- 18 of the
  // pull preset's 31 signals never showed a value. Padding is less than one
  // consecutive frame; anything longer is a real disagreement.
  if(declared>=0&&out.len>declared){
    if(out.len-declared>=7)return RK_ADAPTER_ERROR;
    out.len=(uint8_t)declared;
  }
  if(out.data[0]==0x7F)return out.len==3?RK_NRC:RK_ADAPTER_ERROR;
  return RK_DATA;
}

// Walk a decoded reply and store every value it carries.
//
// The walk keys off the identifier the ECU ECHOES BACK, not off the order we
// asked in. An ECU may omit a value from an otherwise good reply, and a walker
// that assumes position would then decode every following field from the wrong
// bytes -- silently, and plausibly.
//
// Returns how many signals were stored as VALID.
inline uint8_t applyReply(const BatchDef &batch, const ReplyBytes &reply,
                          Store &st, uint32_t atMs, uint32_t txMs) {
  bool seen[6] = {false, false, false, false, false, false};
  uint8_t stored = 0;

  const uint8_t expected=SIGNALS[batch.signals[0]].type==MT_UDS22?0x62:0x41;
  if(reply.len<1||reply.data[0]!=expected){
    for(uint8_t i=0;i<batch.count;i++)st.set(batch.signals[i],0,PARSE_ERROR,atMs,txMs);
    return 0;
  }
  const uint8_t mode = reply.data[0];
  const bool isUds = (mode == 0x62);
  const uint8_t echoBytes = isUds ? 2 : 1;

  // Validate the entire structure before committing any part of a batch.
  uint8_t checkAt=1;bool validated[6]={};
  while(checkAt<reply.len){
    if(checkAt+echoBytes>reply.len)break;
    uint16_t key=reply.data[checkAt];
    if(isUds)key=(uint16_t)((key<<8)|reply.data[checkAt+1]);
    checkAt+=echoBytes;uint8_t width=0;
    for(uint8_t i=0;i<batch.count;i++)if(SIGNALS[batch.signals[i]].key==key){
      if(validated[i]){width=0;break;}validated[i]=true;width=SIGNALS[batch.signals[i]].width;
    }
    if(!width||checkAt+width>reply.len){
      for(uint8_t i=0;i<batch.count;i++)st.set(batch.signals[i],0,PARSE_ERROR,atMs,txMs);
      return 0;
    }
    checkAt+=width;
  }
  if(checkAt!=reply.len){
    for(uint8_t i=0;i<batch.count;i++)st.set(batch.signals[i],0,PARSE_ERROR,atMs,txMs);
    return 0;
  }
  uint8_t at = 1;
  while (at + echoBytes <= reply.len) {
    uint16_t key = reply.data[at];
    if (isUds) key = (uint16_t)((key << 8) | reply.data[at + 1]);
    at += echoBytes;

    // Which of the batch's signals live on this identifier? PID 34 carries
    // both lambda and sensor current, so there may be more than one.
    uint8_t width = 0;
    for (uint8_t i = 0; i < batch.count; i++) {
      const SignalDef &def = SIGNALS[batch.signals[i]];
      if (def.key == key) { width = def.width; break; }
    }
    if (width == 0 || at + width > reply.len) break;  // unknown field: stop

    const uint8_t *pidBytes = &reply.data[at];
    for (uint8_t i = 0; i < batch.count; i++) {
      const uint8_t id = batch.signals[i];
      const SignalDef &def = SIGNALS[id];
      if (def.key != key) continue;
      seen[i] = true;
      // 255 km/h is how the car says it has no speed to give; it came through
      // for a moment after starts and between 60 and 70.
      if (!sigValid(id, pidBytes) || (id == SIG_VEHICLE_SPEED && pidBytes[0] == 0xFF)) {
        st.set(id, 0.0f, NOT_AVAILABLE, atMs, txMs);
        continue;
      }
      const float value=sigDecode(id,pidBytes+def.offset);
      const bool valid=isfinite(value)&&sigInRange(id,value);
      st.set(id,value,valid?VALID:OUT_OF_RANGE,atMs,txMs);
      if(valid)stored++;
    }
    at += width;
  }

  // Anything we asked for and did not get back is ABSENT -- recorded as a
  // reason, never left showing its previous value as though it were fresh.
  for (uint8_t i = 0; i < batch.count; i++) {
    if (!seen[i]) st.set(batch.signals[i], 0.0f, ABSENT, atMs, txMs);
  }
  return stored;
}

// Store one reason against every member of a batch, for the cases where no
// payload arrived at all.
inline void applyFailure(const BatchDef &batch, uint8_t validity, Store &st,
                         uint32_t atMs, uint32_t txMs) {
  for (uint8_t i = 0; i < batch.count; i++)
    st.set(batch.signals[i], 0.0f, validity, atMs, txMs);
}

inline uint8_t validityForKind(ReplyKind kind) {
  switch (kind) {
    case RK_NO_DATA: return NO_DATA;
    case RK_NRC: return NRC;
    case RK_ADAPTER_ERROR: return ADAPTER_ERROR;
    case RK_TRUNCATED: return TRUNCATED;
    case RK_EMPTY: return PARSE_ERROR;
    default: return VALID;
  }
}
