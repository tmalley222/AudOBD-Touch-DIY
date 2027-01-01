#pragma once

// Shared recording requests, visible readings and optional logging picks.
//
// The generated automatic batches group the whole capture catalogue by ECU and
// service, so eight on-screen readings were scattered across batches full of
// unrelated DIDs and competed equally with 59 background requests: a host
// simulation of a loaded drive served RPM at 1.7 Hz. The lane
// builds its own requests from exactly the readings on the physical screens
// (plus up to two phone Live readings), packs them six to a request, fills
// spare slots with readings already proven on this link, and LaneArbiter gives
// it most of the link's time while guaranteeing background capture a floor.
//
// Pure and host-testable: no Arduino, no transport.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "signals.inc"
#include "store.h"
#include "polling_priority.h"
#include "recording_priority.h"
#include "logging_plan.h"
#include "hardware.h"

// The firmware twin of tools/signals.py request_text() + reply_frames().
// A wrong CAN frame count fails silently on the CX (it returns the header and
// frame 0 and stops), so tests/native/test_screen_lane.cpp proves this
// byte-identical against every generated batch.
inline bool buildBatchRequest(const uint8_t *ids,uint8_t count,char *out,size_t cap,uint8_t &frames) {
  if(!ids||!out||!count||count>6)return false;
  for(uint8_t i=0;i<count;i++)if(ids[i]>=SIG_COUNT)return false;
  const SignalDef &first=SIGNALS[ids[0]];
  uint16_t keys[6];uint8_t widths[6],unique=0;
  for(uint8_t i=0;i<count;i++){
    const SignalDef &d=SIGNALS[ids[i]];
    if(d.tx!=first.tx||d.rx!=first.rx||d.type!=first.type)return false;
    bool seen=false;
    for(uint8_t k=0;k<unique;k++)if(keys[k]==d.key)seen=true;
    if(!seen){keys[unique]=d.key;widths[unique]=d.width;unique++;}
  }
  const bool uds=first.type==MT_UDS22;
  if(uds&&unique>3)return false;  // tools/signals.py MAX_UDS_DIDS
  unsigned payload=1;
  for(uint8_t k=0;k<unique;k++)payload+=(uds?2u:1u)+widths[k];
  // ISO-TP: one single frame holds 7 bytes; otherwise 6 in the first frame
  // and 7 in each consecutive one.
  frames=(uint8_t)(payload<=7?1:1+(payload-6+6)/7);
  size_t used=0;
  auto put=[&](const char *fmt,unsigned v)->bool{
    if(used>=cap)return false;
    const int n=snprintf(out+used,cap-used,fmt,v);
    if(n<0||(size_t)n>=cap-used)return false;
    used+=(size_t)n;return true;
  };
  if(!uds){
    if(!put("01",0))return false;
    for(uint8_t k=0;k<unique;k++)if(!put("%02X",keys[k]))return false;
    return put("%u",frames);
  }
  if(!put("STPX H:%03X, D:22",first.tx))return false;
  for(uint8_t k=0;k<unique;k++)if(!put("%04X",keys[k]))return false;
  return put(", R:%u",frames);
}

// Refresh targets. Speed follows the physical quantity: a needle wants every
// update the link can carry, a temperature gains nothing past one a second.
// The fast target must sit BELOW the real round trip so a fast chunk is due
// again the moment its reply lands. 70 ms was set from the simulation's 60-80
// ms, but in the car a lambda request answers in 46-59 ms,
// so every cycle the lane held the link idle ~20 ms waiting for its own due
// time: lambda on screen got 10.5 Hz where the link could carry ~15.
inline uint16_t screenPeriodMs(uint8_t id) {
  switch(SIGNALS[id].screenTier){
    case T_FAST: return 40;
    case T_MEDIUM: return 250;
    case T_SLOW: return 1000;
    default: return 2000;
  }
}
// The phone is second: its Live tiles are a view of the recording, and a
// phone reading on the same route as a gauge reading rides at the gauge's rate.
inline uint16_t phonePeriodMs(uint8_t id) {
  switch(SIGNALS[id].screenTier){
    case T_FAST: return 70;
    case T_MEDIUM: return 1000;
    default: return 2000;
  }
}

// The readings readDriveContext (smart_capture.h) decides warm idle, load and
// pedal from.
inline bool driveModeInput(uint8_t id) {
  return id==SIG_ENGINE_SPEED||id==SIG_VEHICLE_SPEED||id==SIG_LOAD_CALCULATED||
         id==SIG_PEDAL_D||id==SIG_COOLANT_TEMP||id==SIG_OIL_TEMP;
}

// Include a worst-case split of every recording group plus all visible
// choices. A repeated reading occupies one slot regardless of its users.
constexpr uint8_t recordingReadingCount(){
  uint8_t count=0;
  for(const auto &request:RECORDING_REQUESTS)count+=request.count;
  return count;
}
// Touch shows one page at a time, so what a drive's graphs, the phone's Live
// screen and the alarms need cannot depend on which page is open: speed fell
// to 1 Hz and voltage to one reading in 40 s on other pages.
// These ride in the requests the page makes anyway; most cost nothing extra.
struct SteadyReading{uint8_t id;uint16_t period;bool alarm;};
inline constexpr SteadyReading STEADY[]={
  {SIG_ENGINE_SPEED,200,false},{SIG_VEHICLE_SPEED,200,false},{SIG_PEDAL_D,200,false},
  {SIG_BOOST_ACTUAL_A,200,false},{SIG_LOAD_CALCULATED,200,false},
  {SIG_COOLANT_TEMP,1000,true},{SIG_CHARGE_AIR_TEMP_B1S1,1000,true},{SIG_CONTROL_MODULE_VOLTAGE,1000,true},
  {SIG_BARO_PRESSURE,1000,false},{SIG_INTAKE_AIR_TEMP_B1S1,1000,false},{SIG_AMBIENT_TEMP,1000,true},
  {SIG_OIL_TEMP,2000,false}};
enum SteadyLevel:uint8_t{STEADY_OFF,STEADY_ALARMS,STEADY_ALL};
constexpr uint8_t STEADY_COUNT=sizeof(STEADY)/sizeof(STEADY[0]);
constexpr uint8_t LANE_MAX_READINGS=recordingReadingCount()+GAUGE_VISIBLE_CAPACITY+PHONE_VISIBLE_CAPACITY+LOG_PICKS+(AUDOBD_TOUCH?STEADY_COUNT:0), LANE_MAX_CHUNKS=LANE_MAX_READINGS;
// A background request costs 65-140 ms. When a screen chunk is due sooner
// than this, waiting for it beats starting background work that would make
// the needle late.
constexpr uint32_t LANE_HOLD_MS=40;
// Ranking only: a fast chunk is DUE 40 ms after it started (so the link never
// idles waiting for it) but does not count as LATE, against the slower chunks
// on screen, until 70 ms. Without this floor a 40 ms target reads as behind
// schedule on every reply and a gearbox temperature on screen halves its rate.
constexpr uint16_t LANE_RANK_MS=70;
constexpr uint32_t LANE_PROVEN_MS=60000;      // a top-up must have read VALID this recently
constexpr uint32_t LANE_TOPUP_REST_MS=30000;  // after a failed topped-up request

struct LaneChunk {
  uint32_t due=0,topUpOffUntil=0;
  uint16_t period=0;
  uint8_t ids[6]={};
  uint8_t count=0,failures=0;
  bool isolated=false; // A refused group recovers one identifier per request.
  uint8_t group=RG_OTHER,missing=0;
  bool worked=false;   // answered since the layout was built
  bool inLine=false;   // already part of the message being put together
  bool focused=false;
};

static_assert(sizeof(LaneChunk)<=24, "Watch padding in the OBD request queues");

template<uint8_t Capacity> class RequestLane {
 public:
  // Rebuild on the next turn without creating a second lane on the OBD stack.
  void reset(){wantN_=0xff;chunkN_=0;recording_=demand_=pairPending_=false;phase_=RECORD_CRUISE;quiet_=0;doubt_=trial_=rebuild_=false;}
  // With one request a message there is half the room. All but the core and
  // the temperatures that raise alarms come half as often then, so the rest of the list still gets read.
  void setSingle(bool single){single_=single;}
  // Cheap when nothing changed: the chunks, and their due times, survive.
  void setVisible(const uint8_t *glass,uint8_t glassN,const uint8_t *phone,uint8_t phoneN,uint32_t now,uint8_t phonePriority=PHONE_LOWER,bool contextEnabled=false,bool pack=true,bool recording=false,
                  SteadyLevel steady=STEADY_OFF,const LoggingPlan &logging={}) {
    Want want[Capacity];uint8_t n=0;
    auto add=[&](uint8_t id,uint16_t period,uint8_t group=RG_OTHER,uint16_t demand=0,bool focused=false){
      if(id>=SIG_COUNT||!SIGNALS[id].supported)return;
      if(!demand)demand=period;
      for(uint8_t i=0;i<n;i++)if(want[i].id==id){
        if(period<want[i].period)want[i].period=period;
        if(demand<want[i].demand)want[i].demand=demand;
        want[i].focused|=focused;
        return;
      }
      if(n<Capacity)want[n++]={id,group,period,demand,focused};
    };
    if(recording)for(uint8_t g=1;g<RG_COUNT;g++){
      const auto &r=RECORDING_REQUESTS[g];
      const uint16_t normal=single_?r.singleMs:r.normalMs;
      const uint16_t demand=single_?r.singleDemandMs:r.demandMs;
      for(uint8_t i=0;i<r.count;i++)add(r.ids[i],normal,g,demand);
    }
    // Only the extra display requests are optional. All modes preserve
    // the baseline groups, shared identifiers, alarms and background turns.
    if(logging.mode!=LOG_SELECTED_ONLY){
      auto visible=[&](uint8_t id,uint16_t period){
        const bool focus=logging.mode==LOG_VISIBLE;
        if(focus&&logging.targetMs<period)period=logging.targetMs;
        add(id,period,RG_OTHER,period,focus);
      };
      for(uint8_t i=0;i<glassN;i++)if(glass[i]<SIG_COUNT)visible(glass[i],screenPeriodMs(glass[i]));
      if(phonePriority!=PHONE_EXISTING)
        for(uint8_t i=0;i<phoneN;i++)if(phone[i]<SIG_COUNT)
          visible(phone[i],phonePriority==PHONE_SAME?screenPeriodMs(phone[i]):phonePeriodMs(phone[i]));
    }
    if(logging.mode>=LOG_SELECTED)for(uint8_t i=0;i<logging.count;i++)
      add(logging.ids[i],logging.targetMs,RG_OTHER,logging.targetMs,true);
    // When background features are enabled, their six driving-condition
    // dependencies need a bounded cadence even if an expensive module waits.
    // Gauges-only never adds these. Same-route values share existing requests.
    if(contextEnabled&&!recording){
      const uint8_t context[]={SIG_ENGINE_SPEED,SIG_VEHICLE_SPEED,SIG_LOAD_CALCULATED,
        SIG_PEDAL_D,SIG_COOLANT_TEMP,SIG_OIL_TEMP};
      for(uint8_t id:context)add(id,2000);
    }
    // The recording groups already have their own times.
    for(const auto &s:STEADY)if(steady==STEADY_ALL||(steady==STEADY_ALARMS&&s.alarm)){
      bool grouped=false;for(uint8_t i=0;i<n;i++)if(want[i].id==s.id&&want[i].group)grouped=true;
      if(!grouped)add(s.id,s.period);
    }
    // Boost is shown as gauge pressure: without a fresh baro it shows "wait".
    const uint8_t direct=n;
    for(uint8_t i=0;i<direct;i++){
      const DisplayDef &d=SIG_DISPLAY[want[i].id];
      if(d.kind==DK_GAUGE_PRESSURE)add(d.ref,1000);
    }
    // Group by route and service, fastest first, so fast readings share a
    // request and slow ones ride along in the spare slots for free.
    for(uint8_t i=1;i<n;i++)for(uint8_t j=i;j>0&&before(want[j],want[j-1]);j--){
      const Want t=want[j];want[j]=want[j-1];want[j-1]=t;
    }
    // Field by field: memcmp would read Want's padding byte.
    bool same=n==wantN_&&pack==pack_&&recording==recording_;
    for(uint8_t i=0;same&&i<n;i++)same=want[i].id==want_[i].id&&want[i].period==want_[i].period&&
      want[i].demand==want_[i].demand&&want[i].focused==want_[i].focused;
    if(same&&!rebuild_)return;
    if(!same)trial_=false;
    quiet_=0;doubt_=rebuild_=false;
    recording_=recording;pairPending_=false;demand_=false;phase_=RECORD_CRUISE;
    for(uint8_t i=0;i<n;i++)want_[i]=want[i];
    wantN_=n;
    pack_=pack;
    chunkN_=0;
    for(uint8_t i=0;i<n;i++){
      const SignalDef &d=SIGNALS[want[i].id];
      LaneChunk *c=chunkN_?&chunks_[chunkN_-1]:nullptr;
      if(c){
        const SignalDef &f=SIGNALS[c->ids[0]];
        if(c->group!=want[i].group||f.tx!=d.tx||f.rx!=d.rx||f.type!=d.type||(!pack&&f.key!=d.key)||!fits(*c,want[i].id))c=nullptr;
      }
      if(!c){
        if(chunkN_>=Capacity)break;
        c=&chunks_[chunkN_++];*c=LaneChunk{};
        c->period=want[i].period;c->due=now;c->group=want[i].group;
      }
      if(want[i].period<c->period)c->period=want[i].period;
      c->focused|=want[i].focused;
      c->ids[c->count++]=want[i].id;
    }
  }
  uint8_t chunkCount() const {return chunkN_;}
  // A rate transition must not reset failure recovery or unrelated deadlines.
  void setDemand(bool demand,uint32_t now){
    setPhase(demand?RECORD_PULL:RECORD_CRUISE,now);
  }
  void setPhase(RecordingPhase phase,uint32_t now){
    if(!recording_||phase_==phase)return;
    phase_=phase;demand_=phase==RECORD_PULL;
    for(uint8_t i=0;i<chunkN_;i++){
      LaneChunk &c=chunks_[i];if(!c.group)continue;
      const uint16_t period=targetPeriod(c);
      if(period<c.period&&!c.failures&&(int32_t)(c.due-now)>(int32_t)period)c.due=now;
      c.period=period;
    }
  }
  bool pairedTurn(uint8_t i,uint32_t now)const{
    return pairPending_&&sampleAge(now,pairAt_)<250&&chunks_[i].group==RG_TARGET&&
      !chunks_[i].failures&&contains(chunks_[i],SIG_RAIL_PRESSURE_TARGET);
  }
  // A message carries several requests. The shared core is placed by the
  // caller; everything else goes in by lateness, once.
  void lineBegin(){for(uint8_t i=0;i<chunkN_;i++)chunks_[i].inLine=false;}
  int8_t lineCore(uint32_t now)const{
    for(uint8_t i=0;i<chunkN_;i++)if(chunks_[i].group==RG_CORE&&!chunks_[i].isolated)
      return !chunks_[i].failures||(int32_t)(now-chunks_[i].due)>=0?(int8_t)i:-1;
    return -1;
  }
  int8_t lineNext(uint32_t now){
    // A pull has two non-core slots. If the other bank or the pressure
    // counterpart is due by the next round trip, take both in this message.
    // Never bypass recovery delays or pull an isolated identifier forward.
    if(demand_){
      uint8_t partner=RG_OTHER;
      for(uint8_t k=0;k<chunkN_;k++){
        const auto &c=chunks_[k];
        if(!c.inLine||c.isolated||c.failures)continue;
        if(c.group==RG_KNOCK_A)partner=RG_KNOCK_B;
        if(c.group==RG_KNOCK_B)partner=RG_KNOCK_A;
        if(c.group==RG_FUEL&&contains(c,SIG_FUEL_RAIL_PRESSURE))partner=RG_TARGET;
        if(c.group==RG_TARGET&&contains(c,SIG_RAIL_PRESSURE_TARGET))partner=RG_FUEL;
      }
      if(partner)for(uint8_t k=0;k<chunkN_;k++){
        auto &c=chunks_[k];
        if(c.group!=partner||c.inLine||c.failures||c.isolated||int32_t(c.due-now)>60)continue;
        if((partner==RG_TARGET&&!contains(c,SIG_RAIL_PRESSURE_TARGET))||
           (partner==RG_FUEL&&!contains(c,SIG_FUEL_RAIL_PRESSURE)))continue;
        c.inLine=true;return int8_t(k);
      }
    }
    const int8_t core=lineCore(now);
    const int8_t i=next(now,core>=0?RG_CORE:uint8_t(RG_COUNT));
    if(i>=0)chunks_[i].inLine=true;
    return i;
  }
  const LaneChunk &chunk(uint8_t i) const {return chunks_[i];}

  // The chunk furthest behind in units of its own period, or -1 when nothing
  // on screen is due. Relative lateness: when the screens ask for more than
  // the link can carry, every reading keeps the same fraction of its target
  // instead of the slow ones hogging turns by raw milliseconds.
  int8_t next(uint32_t now,uint8_t skipGroup=RG_COUNT) const {
    int8_t best=-1;uint32_t bestLate=0;
    for(uint8_t i=0;i<chunkN_;i++){
      if(chunks_[i].inLine||(chunks_[i].group==skipGroup&&!chunks_[i].isolated))continue;
      if(pairedTurn(i,now))return (int8_t)i;
      const int32_t late=(int32_t)(now-chunks_[i].due);
      if(late<0)continue;
      const uint16_t period=chunks_[i].period,rank=period<LANE_RANK_MS?LANE_RANK_MS:period;
      const int32_t rankLate=late-(int32_t)(rank-period);
      // Due but not yet late ranks 0: it goes only when nothing else is due.
      // With several fast displays, avoid allowing a 2.5 s temperature
      // request to run several full periods late.
      const uint16_t weight=chunks_[i].group&&rank>500?500:rank;
      uint32_t relative=rankLate<0?0:((uint32_t)rankLate*1000u)/weight+1u;
      // Reserve two rank periods for the shared core. Older requests can
      // overtake it. A split request must earn its own turn.
      if(chunks_[i].group==RG_CORE&&!chunks_[i].isolated){
        relative+=2000;
        // A full fuel request no longer has a spare slot for RPM. On a
        // slow single-request link protect a core request already 100 ms late.
        if(single_&&late>=100)relative+=700;
      }
      // A bounded head start. Older work still catches up on slow links.
      else if(chunks_[i].focused&&!chunks_[i].failures)relative+=1000;
      if(best<0||relative>bestLate){best=(int8_t)i;bestLate=relative;}
    }
    return best;
  }
  // Milliseconds until the next chunk is due; 0 when one already is.
  uint32_t untilDue(uint32_t now) const {
    uint32_t soonest=UINT32_MAX;
    for(uint8_t i=0;i<chunkN_;i++){
      const int32_t wait=(int32_t)(chunks_[i].due-now);
      const uint32_t w=wait>0?(uint32_t)wait:0;
      if(w<soonest)soonest=w;
    }
    return soonest;
  }

  // The wire batch for chunk i: its screen readings, every other output of
  // the identifiers it already asks for, then capture readings on the same
  // route that have read VALID recently (oldest first). An unproven DID in a
  // multi-DID request can make the ECU refuse the whole request, taking the
  // screen readings with it, so nothing unproven is ever added.
  bool compose(uint8_t i,const Store &st,uint32_t now,BatchDef &out,char *wire,size_t cap,bool &toppedUp,bool allowTopUps=true) const {
    toppedUp=false;
    if(i>=chunkN_)return false;
    const LaneChunk &c=chunks_[i];
    uint8_t ids[6];uint8_t n=c.count;memcpy(ids,c.ids,n);
    const SignalDef &f=SIGNALS[ids[0]];
    auto has=[&](uint8_t id){for(uint8_t k=0;k<n;k++)if(ids[k]==id)return true;return false;};
    auto keyed=[&](uint16_t key){for(uint8_t k=0;k<n;k++)if(SIGNALS[ids[k]].key==key)return true;return false;};
    auto sameRoute=[&](const SignalDef &d){return d.tx==f.tx&&d.rx==f.rx&&d.type==f.type;};
    for(uint8_t s=0;s<SIG_COUNT&&n<6;s++){
      const SignalDef &d=SIGNALS[s];
      if(!d.supported||has(s)||!sameRoute(d)||!keyed(d.key))continue;
      if(!d.capture&&!d.gaugeOk)continue;
      ids[n++]=s;
    }
    // Every engine request carries engine speed when there is room: it costs
    // three bytes and makes the needle twice as quick in a pull.
    if(c.group&&!c.isolated&&n<6&&!has(SIG_ENGINE_SPEED)&&sameRoute(SIGNALS[SIG_ENGINE_SPEED]))ids[n++]=SIG_ENGINE_SPEED;
    const uint8_t base=n;
    if(allowTopUps&&!c.group&&!c.isolated&&(int32_t)(now-c.topUpOffUntil)>=0){
      while(n<6){
        int16_t pick=-1;uint32_t oldest=0;
        for(uint8_t s=0;s<SIG_COUNT;s++){
          const SignalDef &d=SIGNALS[s];
          if(!d.capture||!d.supported||has(s)||!sameRoute(d))continue;
          if(!keyed(d.key)&&!fits(ids,n,s))continue;
          Sample v={};
          if(!st.get(s,v)||v.validity!=VALID||sampleAge(now,v.atMs)>LANE_PROVEN_MS)continue;
          // The drive-mode inputs go stale at 8 s (readDriveContext), so a
          // spare slot tops them up first once they are two seconds old.
          const uint32_t age=sampleAge(now,v.atMs)+(driveModeInput(s)&&sampleAge(now,v.atMs)>2000?LANE_PROVEN_MS:0);
          if(pick<0||age>oldest){pick=s;oldest=age;}
        }
        if(pick<0)break;
        ids[n++]=(uint8_t)pick;
      }
    }
    toppedUp=n>base;
    uint8_t frames=0;
    if(!buildBatchRequest(ids,n,wire,cap,frames))return false;
    out.request=wire;out.periodMs=c.period;out.frames=frames;out.count=n;
    memset(out.signals,0,sizeof(out.signals));memcpy(out.signals,ids,n);
    return true;
  }

  // A structurally valid reply can still omit individual PIDs. Recover
  // persistent omissions independently and keep the good members together.
  void recordedReply(uint8_t i,const Store &st,uint32_t at,bool usable) {
    LaneChunk &c=chunks_[i];
    // Answers of one message are gone through together, the core among them.
    if(c.group!=RG_CORE)pairPending_=false;
    if((!c.group&&!c.focused)||!usable||c.isolated){c.missing=0;return;}
    uint8_t missing=0;
    for(uint8_t j=0;j<c.count;j++){
      Sample s={};
      // A later request in the same message may have read it again since.
      // "No value" is an answer too: asking for it alone would change nothing.
      if(!st.get(c.ids[j],s)||(int32_t)(s.atMs-at)<0||
         (s.validity!=VALID&&s.validity!=NOT_AVAILABLE&&s.validity!=OUT_OF_RANGE))missing|=1u<<j;
      else if(c.ids[j]==SIG_FUEL_RAIL_PRESSURE&&s.validity==VALID){
        // Pair the two requests on the same engine. An on-screen fuel
        // pressure may be much faster than the target's own sampling rate.
        Sample target={};
        const uint32_t reuseMs=c.period>=500?100u:demand_?400u:1750u;
        if(!st.get(SIG_RAIL_PRESSURE_TARGET,target)||target.validity!=VALID||
           sampleAge(at,target.atMs)>=reuseMs){pairPending_=true;pairAt_=at;}
      }
    }
    const uint8_t repeat=c.missing&missing;
    c.missing=missing;
    if(repeat)splitRefused(i,at,repeat);
  }

  // Due from when the request STARTED, so a 100 ms target is reachable with a
  // 60-80 ms round trip. Failures back off; a failed topped-up request drops
  // the top-ups for a while before blaming the screen readings.
  void result(uint8_t i,uint32_t startedAt,uint32_t at,bool usable,bool toppedUp) {
    if(i>=chunkN_)return;
    LaneChunk &c=chunks_[i];
    if(usable){
      const bool back=c.failures>0;   // it failed itself a moment ago
      c.failures=0;c.due=startedAt+c.period;c.worked=true;quiet_=0;
      if(doubt_){
        // Nothing answered when the group was taken apart. Was it the group or
        // the whole car? A request that failed too and now works says the car.
        // Otherwise the group gets one more try before it stays apart.
        doubt_=false;
        if(back||!trial_)rebuild_=trial_=true;
      }else if(trial_&&!rebuild_){
        bool all=true;for(uint8_t j=0;j<chunkN_;j++)all=all&&chunks_[j].worked;
        if(all)trial_=false;
      }
      return;
    }
    if(quiet_<255)quiet_++;
    if(toppedUp)c.topUpOffUntil=at+LANE_TOPUP_REST_MS;
    if(c.failures<5)c.failures++;
    uint32_t wait=(uint32_t)c.period<<c.failures;
    const uint32_t ceiling=c.group&&c.isolated?10000u:2000u;
    if(wait>ceiling)wait=ceiling;
    c.due=at+wait;
    if(c.failures>=2&&!toppedUp&&splitRefused(i,at)&&quiet_>=2)doubt_=true;
  }

 private:
  static bool contains(const LaneChunk &c,uint8_t id){
    for(uint8_t j=0;j<c.count;j++)if(c.ids[j]==id)return true;
    return false;
  }
  uint16_t targetPeriod(const LaneChunk &c)const{
    uint16_t period=UINT16_MAX;
    for(uint8_t j=0;j<wantN_;j++)if(contains(c,want_[j].id)){
      const uint16_t own=demand_?want_[j].demand:want_[j].period;
      if(own<period)period=own;
    }
    // Keep corrections easy to inspect at a settled warm idle. While
    // warming up, use spare grouped capacity to watch both temperature banks.
    // A split or failing request keeps its independent recovery clock.
    if(!c.isolated){
      if(phase_==RECORD_IDLE&&c.group==RG_TRIMS){
        const uint16_t idle=single_?1000:250;
        if(period>idle)period=idle;
      }
      if(phase_==RECORD_WARMUP&&!single_&&c.group==RG_THERMAL&&period>500)period=500;
    }
    return period;
  }
  bool splitRefused(uint8_t index,uint32_t now,uint8_t missing=0){
    const LaneChunk original=chunks_[index];
    if(original.isolated||original.count<2)return false;
    LaneChunk singles[6];uint8_t n=0;
    if(missing){
      LaneChunk &good=singles[0];
      for(uint8_t i=0;i<original.count;i++)if(!(missing&(1u<<i)))good.ids[good.count++]=original.ids[i];
      if(good.count){good.group=original.group;good.due=original.due;n++;}
    }
    for(uint8_t i=0;i<original.count;i++){
      if(missing&&!(missing&(1u<<i)))continue;
      const uint8_t id=original.ids[i];uint8_t group=0;
      while(group<n&&SIGNALS[singles[group].ids[0]].key!=SIGNALS[id].key)group++;
      if(group==n){singles[n]=LaneChunk{};
        singles[n].group=original.group;singles[n].due=now;singles[n].isolated=true;n++;}
      auto &single=singles[group];single.ids[single.count++]=id;
    }
    if(n<2||chunkN_+n-1>Capacity)return false;
    for(int j=chunkN_-1;j>index;j--)chunks_[j+n-1]=chunks_[j];
    // Each part inherits only its own members' targets and priority.
    for(uint8_t j=0;j<n;j++){
      auto &part=singles[j];
      part.period=targetPeriod(part);
      for(uint8_t k=0;k<wantN_;k++)if(want_[k].focused&&contains(part,want_[k].id))part.focused=true;
      chunks_[index+j]=part;
    }
    chunkN_+=n-1;
    // Keep this working layout until visibility changes, the link resets or
    // the car comes back from silence (result). Re-probing a known-bad group
    // periodically would reintroduce pauses.
    return true;
  }
  struct Want {uint8_t id,group;uint16_t period,demand;bool focused;};
  static uint32_t routeOf(uint8_t id){
    const SignalDef &d=SIGNALS[id];return ((uint32_t)d.tx<<12)|((uint32_t)d.type<<11)|d.rx;
  }
  static bool before(const Want &a,const Want &b){
    if(a.group!=b.group)return a.group&&(a.group<b.group||!b.group);
    if(a.group)return false;  // stable recording order, with RPM first
    const uint32_t ra=routeOf(a.id),rb=routeOf(b.id);
    if(ra!=rb)return ra<rb;
    if(a.period!=b.period)return a.period<b.period;
    return a.id<b.id;
  }
  static bool fits(const uint8_t *ids,uint8_t n,uint8_t add){
    if(n>=6)return false;
    if(SIGNALS[add].type!=MT_UDS22)return true;
    uint16_t keys[6];uint8_t unique=0;
    for(uint8_t k=0;k<n;k++){
      bool seen=false;for(uint8_t j=0;j<unique;j++)if(keys[j]==SIGNALS[ids[k]].key)seen=true;
      if(!seen)keys[unique++]=SIGNALS[ids[k]].key;
    }
    for(uint8_t j=0;j<unique;j++)if(keys[j]==SIGNALS[add].key)return true;
    return unique<3;
  }
  static bool fits(const LaneChunk &c,uint8_t add){return fits(c.ids,c.count,add);}
  Want want_[Capacity]={};
  uint8_t wantN_=0xFF,chunkN_=0;
  bool pack_=true;
  bool single_=false;
  bool recording_=false,demand_=false,pairPending_=false;
  RecordingPhase phase_=RECORD_CRUISE;
  uint8_t quiet_=0;                     // requests in a row without an answer, any chunk
  bool doubt_=false,trial_=false,rebuild_=false;
  uint32_t pairAt_=0;
  LaneChunk chunks_[Capacity];
};
using ScreenLane=RequestLane<LANE_MAX_READINGS>;
// The Lite relay has four slots and can add at most one pressure reference
// per slot. It never includes recording, context or steady groups.
constexpr uint8_t LITE_READINGS=4,LITE_CAPACITY=2*LITE_READINGS;
using LiteLane=RequestLane<LITE_CAPACITY>;

// One background turn is admitted using measured request and route costs.
// The interval prevents accumulated background bursts; an eventual turn keeps
// enabled capture moving even with a heavily loaded screen layout.
class LaneArbiter {
 public:
  bool chooseScreen(bool screenDue,bool backgroundDue,uint32_t now,
                    uint32_t fastAge,uint32_t projectedCost,const PollingPriority &policy,
                    uint32_t minimumBackgroundIntervalMs=0,bool priorityTurn=false) {
    if(!screenDue)return false;
    if(!backgroundDue||policy.background==BACKGROUND_OFF)return true;
    uint32_t interval=backgroundIntervalMs(policy);
    if(minimumBackgroundIntervalMs>interval)interval=minimumBackgroundIntervalMs;
    if(!firstBackgroundDueAt_)firstBackgroundDueAt_=now;
    const uint32_t waited=sampleAge(now,lastBackgroundAt_?lastBackgroundAt_:firstBackgroundDueAt_);
    if(waited<interval)return true;
    if(waited>=interval*2)return false;   // owed(): the recording has no holes
    if(priorityTurn)return true;
    return fastAge+projectedCost>screenGapBudgetMs(policy);
  }
  // The rest of the list has waited long enough to go before the needle once.
  bool owed(uint32_t now,const PollingPriority &policy){
    if(!firstBackgroundDueAt_)firstBackgroundDueAt_=now;
    return sampleAge(now,lastBackgroundAt_?lastBackgroundAt_:firstBackgroundDueAt_)>=backgroundIntervalMs(policy)*2;
  }
  bool holdForScreen(uint32_t untilDue,uint32_t projectedCost) const {
    return untilDue<=LANE_HOLD_MS||untilDue<projectedCost;
  }
  void charge(bool screen,uint32_t ms,uint32_t now) {
    (screen?screenMs_:backgroundMs_)+=ms;
    if(!screen)lastBackgroundAt_=now;
    // A few seconds of memory: a long idle stretch must not bank a burst.
    if(screenMs_+backgroundMs_>6000){screenMs_*=0.5f;backgroundMs_*=0.5f;}
  }
  float screenShare() const {
    const float total=screenMs_+backgroundMs_;
    return total>0?screenMs_/total:0;
  }
  uint32_t lastBackgroundAt() const {return lastBackgroundAt_;}
 private:
  float screenMs_=0,backgroundMs_=0;
  uint32_t lastBackgroundAt_=0;
  uint32_t firstBackgroundDueAt_=0;
};
