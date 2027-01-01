#pragma once
#include <stdint.h>

// A reading arrives 10 to 20 times a second and the glass draws 40. Pointers
// and bars glide from one reading to the next in the time the last one took,
// so they never step. Numbers, graphs and alarms keep the reading itself.
class Needles {
 public:
  float at(uint8_t id,float v,uint32_t now){
    One *e=nullptr,*oldest=&all_[0];
    for(One &o:all_){
      if(o.used&&o.id==id){e=&o;break;}
      if(!o.used||(oldest->used&&int32_t(o.seen-oldest->seen)<0))oldest=&o;
    }
    // New on the glass, or away for a moment: straight to the reading.
    if(!e||now-e->seen>300){
      if(!e)e=oldest;
      *e=One{id,true,v,v,now,FRAME_MS,now};return v;
    }
    e->seen=now;
    if(v!=e->to){
      uint32_t took=now-e->since;
      if(took<FRAME_MS)took=FRAME_MS;if(took>LONGEST_MS)took=LONGEST_MS;
      e->from=place(*e,now);e->to=v;e->since=now;e->span=took;
    }
    return place(*e,now);
  }
 private:
  static constexpr uint32_t FRAME_MS=25,LONGEST_MS=120;
  struct One{uint8_t id;bool used;float from,to;uint32_t since,span,seen;};
  One all_[10]={};
  // The first step is taken in the frame the reading arrives.
  static float place(const One &e,uint32_t now){
    const uint32_t gone=now-e.since+FRAME_MS;
    return gone>=e.span?e.to:e.from+(e.to-e.from)*float(gone)/float(e.span);
  }
};
