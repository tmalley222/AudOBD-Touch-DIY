#pragma once

// Pure, host-testable policy. The transport owns CAN routing and UDS sessions;
// this class owns deadlines, measured request budget, and check windows.
#include <stdint.h>
#include "signals.inc"
#include "store.h"
#include "polling_priority.h"

enum CheckState : uint8_t { CHECK_WAITING, CHECK_IN_PROGRESS, CHECK_COMPLETE, CHECK_INTERRUPTED, CHECK_PAUSED, CHECK_WAITING_POLL };
struct CheckSnapshot {
  uint8_t kind;
  uint8_t family;
  uint8_t state;
  uint8_t acquired;
  uint8_t required;
  uint32_t lastCompletedMs;
  uint32_t completions;
};
constexpr uint8_t CHECK_COUNT = 5;
constexpr uint32_t CHECK_REST_MS = 15UL * 60UL * 1000UL;
enum CheckKind : uint8_t { CK_WARM_IDLE, CK_TIMING_LOAD, CK_FUEL, CK_THERMAL, CK_TRANSMISSION };
inline const char *checkId(uint8_t kind) {
  switch (kind) {
    case CK_WARM_IDLE: return "warm_idle";
    case CK_TIMING_LOAD: return "timing_load";
    case CK_FUEL: return "fuel";
    case CK_THERMAL: return "thermal";
    default: return "transmission";
  }
}
inline const char *checkLabel(uint8_t kind) {
  switch (kind) {
    case CK_WARM_IDLE: return "WARM IDLE";
    case CK_TIMING_LOAD: return "TIMING LOAD";
    case CK_FUEL: return "FUEL";
    case CK_THERMAL: return "COOLING";
    default: return "GEARBOX";
  }
}
inline const char *checkStateName(uint8_t state) {
  switch (state) {
    case CHECK_IN_PROGRESS: return "in_progress";
    case CHECK_COMPLETE: return "complete";
    case CHECK_INTERRUPTED: return "interrupted";
    case CHECK_PAUSED: return "paused";
    case CHECK_WAITING_POLL: return "waiting_for_polling";
    default: return "waiting";
  }
}

struct DriveContext {
  bool running = false, moving = false, loaded = false, warm = false, demanding = false;
  bool warmIdle = false, timing = false, fuel = false, thermal = false, transmission = false;
  float rpm = 0;
};
inline bool contextValue(const Store &st, uint8_t id, uint32_t now, float &v) {
  Sample s;
  if (!st.get(id,s) || s.validity != VALID || sampleAge(now,s.atMs)>8000) return false;
  v=s.value; return true;
}
inline DriveContext readDriveContext(const Store &st,uint32_t now) {
  DriveContext c; float rpm=0,speed=0,load=0,pedal=0,coolant=0,oil=0;
  const bool haveRpm=contextValue(st,SIG_ENGINE_SPEED,now,rpm);
  c.rpm=rpm;
  const bool haveSpeed=contextValue(st,SIG_VEHICLE_SPEED,now,speed);
  const bool haveLoad=contextValue(st,SIG_LOAD_CALCULATED,now,load);
  const bool havePedal=contextValue(st,SIG_PEDAL_D,now,pedal);
  const bool haveCoolant=contextValue(st,SIG_COOLANT_TEMP,now,coolant);
  const bool haveOil=contextValue(st,SIG_OIL_TEMP,now,oil);
  c.running=haveRpm&&rpm>400;
  c.moving=haveSpeed&&speed>=8;
  c.loaded=haveLoad&&load>=25;
  c.demanding=(havePedal&&pedal>=22)||(haveLoad&&load>=40);
  c.warm=haveCoolant&&coolant>=70;
  c.warmIdle=c.running&&rpm>=550&&rpm<=950&&haveSpeed&&speed<3&&
             c.warm&&haveOil&&oil>=70;
  c.timing=c.running&&rpm>=1200&&c.loaded;
  c.fuel=c.running&&rpm>=1200&&c.demanding;
  c.thermal=c.running&&c.warm;
  c.transmission=c.running&&c.moving;
  return c;
}

class DriveModeFilter {
 public:
  DriveContext update(const DriveContext &raw,uint32_t now) {
    const bool input[5]={raw.warmIdle,raw.timing,raw.fuel,raw.thermal,raw.transmission};
    bool output[5];
    for(uint8_t i=0;i<5;i++){
      bool value=input[i];
      if(i==0&&value){
        if(!idleAt_){idleAt_=now;idleMin_=idleMax_=raw.rpm;}
        if(raw.rpm<idleMin_)idleMin_=raw.rpm;
        if(raw.rpm>idleMax_)idleMax_=raw.rpm;
        if(idleMax_-idleMin_>100){idleAt_=now;idleMin_=idleMax_=raw.rpm;}
        value=sampleAge(now,idleAt_)>=3000;
      }else if(i==0){idleAt_=0;}
      if(value!=pending_[i]){pending_[i]=value;changedAt_[i]=now;}
      if(value!=active_[i]&&sampleAge(now,changedAt_[i])>=(value?1500u:500u))active_[i]=value;
      output[i]=active_[i];
    }
    DriveContext result=raw;
    result.warmIdle=output[0];result.timing=output[1];result.fuel=output[2];
    result.thermal=output[3];result.transmission=output[4];
    return result;
  }
 private:
  bool pending_[5]={},active_[5]={};
  uint32_t changedAt_[5]={},idleAt_=0;
  float idleMin_=0,idleMax_=0;
};

inline bool checkRequired(uint8_t kind,uint8_t id);

// Every member already read VALID within maxAge, typically by the screen
// lane's top-ups. Sending the batch again would spend link time on nothing new.
inline bool batchFresh(const BatchDef &b,const Store &st,uint32_t now,uint32_t maxAge) {
  for(uint8_t j=0;j<b.count;j++){
    Sample v={};
    if(!st.get(b.signals[j],v)||v.validity!=VALID||sampleAge(now,v.atMs)>maxAge)return false;
  }
  return b.count>0;
}

class SmartPlanner {
 public:
  void setBackground(uint8_t level){background_=level;}
  void setHealthPreference(bool more){healthMore_=more;}
  void begin(uint32_t now) {
    for(uint16_t i=0;i<AUTO_BATCH_COUNT;i++){due_[i]=now+i*17;periods_[i]=0;failures_[i]=0;sent_[i]=0;deferredUntil_[i]=0;}
    budgetAt_=now;creditMs_=800;meanCostMs_=70;
  }
  uint16_t count() const {return AUTO_BATCH_COUNT;}
  const BatchDef &batch(uint16_t i) const {return AUTO_BATCHES[i];}
  uint32_t sentCount(uint16_t i) const {return i<AUTO_BATCH_COUNT?sent_[i]:0;}
  void chargeExternal(uint32_t elapsedMs){creditMs_-=elapsedMs;}
  float budgetCreditMs() const {return creditMs_;}
  uint16_t period(uint16_t i,const DriveContext &c,const uint8_t *glass,uint8_t glassN,
                  const uint8_t *phone,uint8_t phoneN) const {
    const BatchDef &b=batch(i);
    uint16_t p=25000;
    // Generator groups by ECU/service and can put several capture families
    // into one wire request. Every member's condition must influence it.
    for(uint8_t j=0;j<b.count;j++){
      const uint8_t id=b.signals[j],family=SIGNALS[id].family;
      const uint16_t member=family==CF_CONTEXT?1800:
        family==CF_TIMING?(c.warmIdle&&checkRequired(CK_WARM_IDLE,id)?2000:c.timing?4500:20000):
        family==CF_FUEL?(c.fuel?4500:20000):
        family==CF_THERMAL?(c.thermal?6000:22000):
        family==CF_TRANSMISSION?(c.transmission?5000:22000):25000;
      if(member<p)p=member;
    }
    // Screen speed follows the physical quantity. Temperatures and levels do
    // not gain meaning at ten samples per second.
    for(uint8_t j=0;j<b.count;j++){
      const uint8_t id=b.signals[j];
      for(uint8_t k=0;k<glassN;k++)if(glass[k]==id){
        const uint16_t target=SIGNALS[id].tier==T_FAST?150:
          SIGNALS[id].tier==T_MEDIUM?300:650;
        if(target<p)p=target;
      }
      for(uint8_t k=0;k<phoneN;k++)if(phone[k]==id){
        const uint16_t target=SIGNALS[id].tier==T_FAST?200:500;
        if(target<p)p=target;
      }
    }
    if(healthMore_&&(c.warmIdle||c.timing||c.fuel||c.thermal||c.transmission))p=(uint16_t)(p*3/4);
    if(background_==0)p=(uint16_t)(p>20000?30000:p*3/2);
    else if(background_==2)p=(uint16_t)(p*3/4);
    return p;
  }
  int16_t next(uint32_t now,uint16_t route,const DriveContext &c,
               const uint8_t *glass,uint8_t glassN,const uint8_t *phone,uint8_t phoneN) {
    if(background_==3)return -1;
    const uint32_t elapsed=sampleAge(now,budgetAt_);
    if(elapsed){
      creditMs_+=elapsed*0.82f; // measured wall cost includes CAN route changes.
      if(creditMs_>850)creditMs_=850;
      budgetAt_=now;
    }
    if(creditMs_<meanCostMs_)return -1;
    int16_t best=-1;int32_t bestScore=-2147483647;
    for(uint16_t i=0;i<AUTO_BATCH_COUNT;i++){
      if((int32_t)(now-deferredUntil_[i])<0)continue;
      const uint16_t p=period(i,c,glass,glassN,phone,phoneN);
      if(periods_[i]&&p<periods_[i]&&
         (int32_t)(due_[i]-(now+100+(i%8)*20))>0)
        due_[i]=now+100+(i%8)*20;
      periods_[i]=p;
      const int32_t late=(int32_t)(now-due_[i]);
      if(late<0)continue;
      const uint16_t target=SIGNALS[batch(i).signals[0]].tx;
      bool physical=false,handset=false;uint8_t physicalTier=T_BACKGROUND;
      for(uint8_t j=0;j<batch(i).count;j++){
        const uint8_t id=batch(i).signals[j];
        for(uint8_t k=0;k<glassN;k++)if(glass[k]==id){
          physical=true;
          if(SIGNALS[id].tier<physicalTier)physicalTier=SIGNALS[id].tier;
        }
        for(uint8_t k=0;k<phoneN;k++)if(phone[k]==id)handset=true;
      }
      // Absolute lateness guarantees every deadline eventually wins. A
      // bounded bonus gives the physical readings their practical priority.
      const int32_t screenBonus=!physical?0:physicalTier==T_FAST?5000:
        physicalTier==T_MEDIUM?2600:900;
      const bool baseline=SIGNALS[batch(i).signals[0]].family==CF_CONTEXT;
      const int32_t score=late+screenBonus+(handset?700:0)+
          (baseline?(late>1500?20000:1200):0)+
          (target==route?90:0);
      if(best<0||score>bestScore){best=(int16_t)i;bestScore=score;}
    }
    return best;
  }
  // Capacity deferral is not a failed ECU read and must not alter its quality.
  void defer(uint16_t i,uint32_t now){if(i<AUTO_BATCH_COUNT)deferredUntil_[i]=now+500;}
  void result(uint16_t i,uint32_t at,uint32_t elapsed,bool usable,
              const DriveContext &c,const uint8_t *glass,uint8_t glassN,
              const uint8_t *phone,uint8_t phoneN) {
    if(i>=AUTO_BATCH_COUNT)return;
    const uint16_t p=period(i,c,glass,glassN,phone,phoneN);
    if(usable)failures_[i]=0;
    else if(failures_[i]<6)failures_[i]++;
    uint32_t wait=p;
    if(failures_[i]){
      const uint32_t backoff=500UL<<failures_[i];
      if(backoff>wait)wait=backoff;
      if(wait>30000)wait=30000;
    }
    due_[i]=at+wait;
    if(elapsed>0){meanCostMs_=meanCostMs_*0.85f+elapsed*0.15f;creditMs_-=elapsed;}
    sent_[i]++;
  }
 private:
  uint32_t due_[AUTO_BATCH_COUNT]={},sent_[AUTO_BATCH_COUNT]={},budgetAt_=0;
  uint32_t deferredUntil_[AUTO_BATCH_COUNT]={};
  uint16_t periods_[AUTO_BATCH_COUNT]={};
  uint8_t failures_[AUTO_BATCH_COUNT]={};
  float creditMs_=800,meanCostMs_=70;
  uint8_t background_=BACKGROUND_NORMAL;
  bool healthMore_=false;
};

inline bool checkRequired(uint8_t kind,uint8_t id) {
  if(id>=SIG_COUNT||!SIGNALS[id].capture)return false;
  switch(kind){
    case CK_WARM_IDLE:
      return id==SIG_CAM_ADAPTATION_B1||id==SIG_CAM_ADAPTATION_B2||
        id==SIG_CAM_INTAKE_TARGET_B1||id==SIG_CAM_INTAKE_ACTUAL_B1||
        id==SIG_CAM_INTAKE_TARGET_B2||id==SIG_CAM_INTAKE_ACTUAL_B2;
    case CK_TIMING_LOAD:
      return (id>=SIG_TIMING_RETARD_CYL1&&id<=SIG_TIMING_RETARD_CYL6)||
        (id>=SIG_MISFIRE_CYL1&&id<=SIG_MISFIRE_CYL4)||
        id==SIG_MISFIRE_CYL5||id==SIG_MISFIRE_CYL6;
    case CK_FUEL:
      return id==SIG_FUEL_RAIL_PRESSURE||id==SIG_RAIL_PRESSURE_TARGET||
        id==SIG_LAMBDA_B1S1||id==SIG_LAMBDA_B2S1||id==SIG_LAMBDA_COMMANDED||
        id==SIG_STFT_B1||id==SIG_STFT_B2;
    case CK_THERMAL:
      return id==SIG_OIL_TEMP||id==SIG_COOLANT_TEMP||
        id==SIG_CHARGE_AIR_TEMP_B1S1||id==SIG_CHARGE_AIR_TEMP_B2S1;
    default:
      return id==SIG_ATF_TEMP||id==SIG_TRANSMISSION_MODULE_TEMP||
        id==SIG_TCU_DID_2102||id==SIG_TCU_DID_2103;
  }
}

class HealthTracker {
 public:
  void begin(uint32_t now) {
    for(uint8_t i=0;i<CHECK_COUNT;i++){
      auto &w=windows_[i];w={};w.kind=i;
      w.family=i<=CK_TIMING_LOAD?CF_TIMING:i==CK_FUEL?CF_FUEL:
        i==CK_THERMAL?CF_THERMAL:CF_TRANSMISSION;
      w.state=CHECK_WAITING;
      for(uint8_t s=0;s<SIG_COUNT;s++)if(checkRequired(i,s))w.required++;
    }
    lastTick_=now;
  }
  void tick(uint32_t now,const Store &st,bool online,const DriveContext &c,uint8_t enabled=0x1f) {
    if(sampleAge(now,lastTick_)<200)return;
    lastTick_=now;
    for(uint8_t i=0;i<CHECK_COUNT;i++){
      auto &w=windows_[i];
      if(!(enabled&(1u<<i))){w.state=CHECK_PAUSED;w.eligibleSince=0;w.acquired=0;continue;}
      if(w.state==CHECK_PAUSED)w.state=CHECK_WAITING;
      // One snapshot per rest period. Re-running a check the moment it
      // finished kept its readings accelerated for the whole drive, which is
      // what starved the screen readings.
      if(resting(i,now)){w.eligibleSince=0;continue;}
      const bool eligible=online&&w.required&&
        (w.kind==CK_WARM_IDLE?c.warmIdle:w.kind==CK_TIMING_LOAD?c.timing:
         w.kind==CK_FUEL?c.fuel:w.kind==CK_THERMAL?c.thermal:c.transmission);
      if(!eligible){
        w.eligibleSince=0;
        if(w.state==CHECK_IN_PROGRESS){w.state=CHECK_INTERRUPTED;w.acquired=0;}
        else if(w.state!=CHECK_COMPLETE)w.state=CHECK_WAITING;
        continue;
      }
      if(!w.eligibleSince){w.eligibleSince=now;continue;}
      if(sampleAge(now,w.eligibleSince)<2000)continue; // condition dwell
      if(w.state!=CHECK_IN_PROGRESS&&w.state!=CHECK_WAITING_POLL){
        w.state=CHECK_IN_PROGRESS;w.started=now;w.lastProgressMs=now;w.acquired=0;
      }
      if(sampleAge(now,w.started)>30000){w.state=CHECK_INTERRUPTED;w.eligibleSince=now;w.acquired=0;continue;}
      uint8_t fresh=0;bool invalid=false;
      for(uint8_t s=0;s<SIG_COUNT;s++){
        if(!checkRequired(w.kind,s))continue;
        Sample v={};if(!st.get(s,v))continue;
        if(!v.seq||(int32_t)(v.atMs-w.started)<=0)continue;
        if(v.validity!=VALID){invalid=true;break;}
        if(sampleAge(now,v.atMs)<=30000)fresh++;
      }
      if(invalid){w.state=CHECK_INTERRUPTED;w.eligibleSince=now;w.acquired=0;continue;}
      if(fresh>w.acquired){w.lastProgressMs=now;if(w.state==CHECK_WAITING_POLL)w.state=CHECK_IN_PROGRESS;}
      w.acquired=fresh;
      if(fresh<w.required&&sampleAge(now,w.lastProgressMs)>5000){w.state=CHECK_WAITING_POLL;continue;}
      if(fresh==w.required){w.state=CHECK_COMPLETE;w.lastCompletedMs=now;w.completions++;w.eligibleSince=now;}
    }
  }
  // Completed within the rest period: its readings drop back to their floor.
  bool resting(uint8_t i,uint32_t now) const {
    const auto &w=windows_[i];
    return w.completions&&w.state==CHECK_COMPLETE&&sampleAge(now,w.lastCompletedMs)<CHECK_REST_MS;
  }
  // The planner's view of the drive: conditions of resting checks are off.
  DriveContext planning(const DriveContext &c,uint32_t now,uint8_t enabled=0x1f) const {
    DriveContext out=c;
    if(!(enabled&(1u<<CK_WARM_IDLE)))out.warmIdle=false;
    if(!(enabled&(1u<<CK_TIMING_LOAD)))out.timing=false;
    if(!(enabled&(1u<<CK_FUEL)))out.fuel=false;
    if(!(enabled&(1u<<CK_THERMAL)))out.thermal=false;
    if(!(enabled&(1u<<CK_TRANSMISSION)))out.transmission=false;
    if(resting(CK_WARM_IDLE,now))out.warmIdle=false;
    if(resting(CK_TIMING_LOAD,now))out.timing=false;
    if(resting(CK_FUEL,now))out.fuel=false;
    if(resting(CK_THERMAL,now))out.thermal=false;
    if(resting(CK_TRANSMISSION,now))out.transmission=false;
    return out;
  }
  CheckSnapshot get(uint8_t i) const {
    const auto &w=windows_[i];return {w.kind,w.family,w.state,w.acquired,w.required,w.lastCompletedMs,w.completions};
  }
 private:
  struct Window {
    uint8_t kind=0,family=0,state=0,acquired=0,required=0;
    uint32_t started=0,eligibleSince=0,lastProgressMs=0,lastCompletedMs=0,completions=0;
  } windows_[CHECK_COUNT];
  uint32_t lastTick_=0;
};
