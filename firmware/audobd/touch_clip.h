// Rendered startup clips: JPEG pictures, read by touch_jpeg.h. The app
// has all of them and sends the one that was chosen (update.h); the gauge holds
// that one beside the program. Clips are numbered as in touch_intro.h from DRL
// on, then 9 for the A6 reveal and 10 for the A6 night drive. Without its clip
// the gauge plays a drawn animation instead.
//
// The file, little-endian: "AOBC", version, clips, bytes in all, CRC-32 of the
// tables; per clip its first picture, pictures and ms each; then where every
// picture starts, and one more for the end. "LINE" after all that means that the
// last picture is the line of light in introEnd() (touch_intro.h).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "touch_gfx.h"

class ClipFile{
public:
 // The data must stay where it is while this is used, on a 4-byte boundary.
 bool open(const uint8_t *data,size_t size){
  p_=nullptr;Head h;if(!data||size<sizeof(h))return false;memcpy(&h,data,sizeof(h));
  if(memcmp(h.magic,"AOBC",4)||h.version!=1||!h.clips||h.clips>32||h.bytes>size)return false;
  const Clip *c=reinterpret_cast<const Clip *>(data+sizeof(h));size_t tables=sizeof(h)+h.clips*sizeof(Clip);if(tables>h.bytes)return false;
  uint32_t pictures=0;for(int i=0;i<h.clips;i++){if(c[i].first!=pictures||!c[i].pictures||!c[i].ms)return false;pictures+=c[i].pictures;}
  const uint32_t *at=reinterpret_cast<const uint32_t *>(data+tables);tables+=(size_t(pictures)+1)*4;if(tables>h.bytes||crc(data+sizeof(h),tables-sizeof(h))!=h.crc)return false;
  if(at[0]<tables||at[pictures]!=h.bytes)return false;for(uint32_t i=0;i<pictures;i++)if(at[i+1]<=at[i])return false;
  p_=data;clip_=c;at_=at;n_=uint8_t(h.clips);lit_=size>=h.bytes+4u&&!memcmp(data+h.bytes,"LINE",4);return true;
 }
 uint8_t clips()const{return p_?n_:0;}
 bool lit()const{return p_&&lit_;}
 uint32_t ms(uint8_t clip)const{return p_&&clip<n_?uint32_t(clip_[clip].pictures)*clip_[clip].ms:0;}
 // The picture for t ms into the clip, numbered across the file; -1 for none.
 int at(uint8_t clip,uint32_t t)const{return t<ms(clip)?int(clip_[clip].first+t/clip_[clip].ms):-1;}
 const uint8_t *picture(int i,size_t &size)const{size=at_[i+1]-at_[i];return p_+at_[i];}
 static uint32_t crc(const uint8_t *d,size_t n){uint32_t c=~0u;while(n--){c^=*d++;for(int k=0;k<8;k++)c=c>>1^(0xEDB88320u&-(c&1));}return ~c;}
private:
 struct Head{char magic[4];uint16_t version,clips;uint32_t bytes,crc;};
 struct Clip{uint32_t first;uint16_t pictures,ms;};
 static_assert(sizeof(Head)==16&&sizeof(Clip)==8,"as written");
 const uint8_t *p_=nullptr;const Clip *clip_=nullptr;const uint32_t *at_=nullptr;uint8_t n_=0;bool lit_=false;
};

void clipBegin();                             // finds the clip; once, at power-up
int clipHeld();                               // which one is here, -1 for none
uint32_t clipSize();                          // its bytes, so the app can tell an older one of that name
int clipNew();                                // the one that has just arrived, once; else -1
// Replacing it, in update mode. clipKeep checks what was written before it counts.
bool clipClear(uint32_t size);
int clipWrite(uint32_t at,const uint8_t *data,size_t n);   // 4 KB at a time; an esp_err_t
bool clipKeep(uint8_t clip,uint32_t size);
uint32_t clipMs(uint8_t clip);                // 0 when the gauge does not have it
bool clipLit(uint8_t clip);                    // it ends on the line of light
void clipShow(uint8_t clip,uint32_t t);       // this frame is a picture, not a page
// Paints that picture and returns the cells sent, or -1 when this frame is a page.
int clipPaint(TPush push,void (*between)());
