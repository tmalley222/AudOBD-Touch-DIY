#pragma once
#include <stdint.h>
#include <string.h>

// Readings on their way to the phone, packed: what every frame repeats (the
// list and boot numbers) is added when it is sent. A frame stays here after it
// was sent, until newer ones need the room, so a lost connection can go back a
// little and send again. The app ignores a frame it already has. When it is
// full the oldest goes, never the newest.
// Not thread safe: the caller holds its lock.
template <uint32_t BYTES> class LiveQueue {
 public:
  static constexpr uint8_t FRAME_MAX=60;
  void clear(){oldest_=done_=next_=end_;}
  bool empty()const{return next_==end_;}
  // Returns how many unsent frames had to make room.
  uint16_t push(uint32_t seq,uint32_t sentAt,uint32_t at,uint8_t count,const uint8_t *ids,const uint8_t *quality,const float *values){
    if(!count||count>6)return 0;
    const uint8_t size=uint8_t(1+12+count*6);uint16_t lost=0;
    while(end_+size-oldest_>BYTES){
      if(oldest_==done_)lost++;
      const uint32_t after=oldest_+sizeAt(oldest_);
      if(done_==oldest_)done_=after;
      if(next_==oldest_)next_=after;
      oldest_=after;
    }
    put(&count,1);put(&seq,4);put(&sentAt,4);put(&at,4);
    for(uint8_t i=0;i<count;i++){put(ids+i,1);put(quality+i,1);put(values+i,4);}
    return lost;
  }
  // Whole frames for one packet: always one, and more while they fit in room.
  // They count as sent at confirm(); retry() offers them again.
  uint16_t take(uint8_t *out,size_t cap,size_t room,uint32_t catalogue,uint32_t boot){
    size_t used=0;
    while(next_!=end_){
      uint8_t count;get(next_,&count,1);
      const size_t length=24+count*6;
      if(used+length>cap||(used&&used+length>room))break;
      uint8_t *f=out+used;f[0]=0xA5;f[1]=2;f[2]=count;f[3]=0;
      memcpy(f+4,&catalogue,4);memcpy(f+8,&boot,4);
      get(next_+1,f+12,12+count*6);
      next_+=1+12+count*6;used+=length;
    }
    return uint16_t(used);
  }
  uint16_t confirm(){
    uint16_t n=0;
    while(done_!=next_){get(done_+9,&confirmedAt_,4);done_+=sizeAt(done_);n++;}
    return n;
  }
  void retry(){next_=done_;}
  // After a lost connection: from this long before the last frame it took.
  void goBack(uint32_t ms){
    uint32_t p=oldest_;
    while(p!=done_){uint32_t at;get(p+9,&at,4);if(int32_t(at-(confirmedAt_-ms))>=0)break;p+=sizeAt(p);}
    next_=done_=p;
  }
 private:
  uint8_t data_[BYTES]={};
  // Counted up without end; the place in data_ is the remainder.
  uint32_t oldest_=0,done_=0,next_=0,end_=0,confirmedAt_=0;
  uint32_t sizeAt(uint32_t p)const{return 13u+data_[p%BYTES]*6u;}
  void put(const void *from,size_t n){for(size_t i=0;i<n;i++)data_[end_++%BYTES]=((const uint8_t*)from)[i];}
  void get(uint32_t p,void *to,size_t n)const{for(size_t i=0;i<n;i++)((uint8_t*)to)[i]=data_[(p+i)%BYTES];}
};
