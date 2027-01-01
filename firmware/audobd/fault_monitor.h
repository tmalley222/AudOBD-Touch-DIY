#pragma once
#include "faults.h"

// Read-only engine/TCU snapshots. Failed reads retain the last successful
// observation; they can never manufacture a clean result.
constexpr uint8_t FAULT_MODULE_COUNT=2, FAULT_VISIBLE_MAX=8;
struct FaultModuleSnapshot {
  uint16_t tx=0,rx=0,recordCount=0;
  uint32_t observedMs=0,attemptMs=0;
  bool observed=false,attempted=false,complete=false,truncated=false;
  uint8_t count=0,error=0; // 0 none, 1 transport, 2 invalid/negative reply
  FaultRecord records[FAULT_VISIBLE_MAX]={};
};
class FaultMonitor {
 public:
  FaultMonitor(){modules_[0].tx=0x7E0;modules_[0].rx=0x7E8;
    modules_[1].tx=0x7E1;modules_[1].rx=0x7E9;}
  int next(uint32_t now,bool stationary){
    if(!stationary){dwelling_=false;return -1;}
    if(!dwelling_){dwelling_=true;stationaryAt_=now;return -1;}
    if(uint32_t(now-stationaryAt_)<10000u)return -1;
    if(anyAttempt_&&uint32_t(now-lastAttempt_)<20000u)return -1;
    for(uint8_t offset=0;offset<FAULT_MODULE_COUNT;offset++){
      const uint8_t i=uint8_t((nextModule_+offset)%FAULT_MODULE_COUNT);
      if(!modules_[i].attempted||uint32_t(now-modules_[i].attemptMs)>=120000u)return i;
    }
    return -1;
  }
  void result(uint8_t i,uint32_t now,const FaultScan *scan,uint8_t error){
    if(i>=FAULT_MODULE_COUNT)return;
    auto &m=modules_[i];m.attempted=true;m.attemptMs=now;
    m.complete=scan&&scan->complete&&!error;m.error=m.complete?0:(error?error:2);
    anyAttempt_=true;lastAttempt_=now;nextModule_=uint8_t((i+1)%FAULT_MODULE_COUNT);
    if(!m.complete)return;
    m.observed=true;m.observedMs=now;m.recordCount=scan->count;m.count=0;m.truncated=false;
    for(uint16_t n=0;n<scan->count;n++)if(faultPresent(scan->records[n].status)){
      if(m.count<FAULT_VISIBLE_MAX)m.records[m.count++]=scan->records[n];
      else m.truncated=true;
    }
  }
  const FaultModuleSnapshot &get(uint8_t i)const{return modules_[i];}
 private:
  FaultModuleSnapshot modules_[FAULT_MODULE_COUNT];
  uint32_t stationaryAt_=0,lastAttempt_=0;
  uint8_t nextModule_=0;
  bool dwelling_=false,anyAttempt_=false;
};
