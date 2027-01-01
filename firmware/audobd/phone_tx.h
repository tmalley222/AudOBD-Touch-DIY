#pragma once
#include <stddef.h>
#include <stdint.h>

// A waiting command takes the next gap between notification frames even when
// the live queue remains full. The queue depth must not gate control traffic.
inline bool phoneCommandReady(bool connected,bool encrypted,bool suspended,
                              bool replyPending,bool livePending,bool packetActive){
  return connected&&encrypted&&!suspended&&!replyPending&&!livePending&&!packetActive;
}

// A single packet is in flight. All waits are state, never a sleep in loopTask.
// Transport completion (including congestion acceptance) advances the cursor;
// enqueue success alone does not. A retry cannot extend the packet deadline.
class PhonePacket {
 public:
  void start(uint32_t now){active_=true;waiting_=false;started_=now;}
  bool active()const{return active_;}
  bool waiting()const{return waiting_;}
  static constexpr uint32_t TIMEOUT_MS=1200;
  bool expired(uint32_t now)const{return active_&&uint32_t(now-started_)>=TIMEOUT_MS;}
  void queued(uint32_t count,size_t bytes){waiting_=true;before_=count;bytes_=bytes;}
  bool completed(uint32_t count)const{return waiting_&&count!=before_;}
  size_t bytes()const{return bytes_;}
  void retry(){waiting_=false;}
  void clear(){active_=waiting_=false;bytes_=0;}
 private:
  bool active_=false,waiting_=false;uint32_t started_=0,before_=0;size_t bytes_=0;
};

// The display can service TX many times per millisecond. Controller queue
// acceptance is much faster than transmission over the air. Pace notifications
// and back off rejected writes without blocking either task.
class PhonePace {
 public:
  bool ready(uint32_t now)const{return uint32_t(now-at_)>=delay_;}
  void queued(uint32_t now,bool updating){at_=now;delay_=updating?0:10;}
  void accepted(){backoff_=0;}
  void rejected(uint32_t now){
    at_=now;
    backoff_=backoff_==0?20:backoff_<160?backoff_*2:160;
    delay_=backoff_;
  }
 private:
  uint32_t at_=0;
  uint16_t delay_=0,backoff_=0;
};
