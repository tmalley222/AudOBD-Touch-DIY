#include <initializer_list>
#include <cstdio>
#include <cstring>
#include "smart_capture.h"
#include "screen_lane.h"
#include "request_cost.h"
#include "display_cadence.h"
#include "config.h"

static int failures=0;
static void check(bool ok,const char *what){if(!ok){failures++;std::printf("FAIL: %s\n",what);}}
static bool contains(const BatchDef &b,uint8_t id){for(uint8_t i=0;i<b.count;i++)if(b.signals[i]==id)return true;return false;}

// The longest any steady reading waited beyond its own period, in periods.
static float steadyWorst=0;
static uint32_t steadyGap[STEADY_COUNT]={};
struct DriveResult {float rpmHz,atfHz,firstHz,auxHz,coreHz;uint32_t rpmWorst,worst,contextAge;uint16_t never;bool checksOff,composeFailed;uint32_t backgroundRequests,railPairs;};

// A loaded drive with every check condition on: screen lane + planner +
// checks, with measured-looking costs (65 ms a request, 75 ms more to change
// ECU, 3 ms per extra CAN frame).
static DriveResult runDrive(const char *label,const uint8_t *glass,uint8_t glassN,const uint8_t *phone,uint8_t phoneN,
                            PollingPriority chosen=automaticPolling(),uint32_t baseCost=65,uint32_t timeoutEvery=0,
                            const uint8_t *aux=nullptr,uint8_t auxN=0,bool demand=false,SteadyLevel steady=STEADY_OFF){
  steadyWorst=0;
  const PollingPriority policy=chosen;
  constexpr bool recording=true;
  uint32_t coreUpdates=0,railPairs=0;
  bool previousRail=false;
  bool r0=false;
  DriveContext drive={};drive.running=true;drive.moving=true;drive.timing=true;
  drive.fuel=true;drive.thermal=true;drive.transmission=true;
  Store st;st.begin();
  SmartPlanner planner;planner.begin(1000);planner.setBackground(policy.background);
  ScreenLane sim;LiteLane liteLane;LaneArbiter arbiter;HealthTracker health;health.begin(1000);
  uint32_t last[AUTO_BATCH_COUNT]={},maxGap[AUTO_BATCH_COUNT]={};
  uint32_t t=1000,firstUpdates=0,rpmUpdates=0,atfUpdates=0,auxUpdates=0,screenRequests=0,backgroundRequests=0,rpmLast=0,rpmWorst=0;
  uint8_t liteTurns=0;
  uint32_t requestNumber=0;
  uint16_t route=0x7E0;uint32_t contextAge=0,perChunk[LANE_MAX_CHUNKS]={},covered=0;
  const uint8_t contextIds[]={SIG_ENGINE_SPEED,SIG_VEHICLE_SPEED,SIG_LOAD_CALCULATED,SIG_PEDAL_D,SIG_COOLANT_TEMP,SIG_OIL_TEMP};
  while(t<181000){
    if(t>11000)for(uint8_t id:contextIds){Sample v={};st.get(id,v);if(sampleAge(t,v.atMs)>contextAge)contextAge=sampleAge(t,v.atMs);}
    health.tick(t,st,true,drive,policy.checks);
    sim.setSingle(true);sim.setVisible(glass,glassN,phone,phoneN,t,policy.phone,policy.background!=BACKGROUND_OFF,true,recording,steady);
    if(t>11000&&steady!=STEADY_OFF)for(uint8_t k=0;k<STEADY_COUNT;k++){Sample v={};
      if(steady==STEADY_ALARMS&&!STEADY[k].alarm)continue;
      const uint32_t age=st.get(STEADY[k].id,v)&&v.seq?sampleAge(t,v.atMs):99999;
      if(age>steadyGap[k])steadyGap[k]=age;const float n=age/float(STEADY[k].period);if(n>steadyWorst)steadyWorst=n;}
    sim.setDemand(demand,t);
    liteLane.setVisible(nullptr,0,aux,auxN,t,PHONE_SAME,false,false);
    const DriveContext plan=health.planning(drive,t,policy.checks);
    const int8_t li=sim.next(t);
    const int8_t ai=liteLane.next(t);
    int16_t bi=demand?-1:planner.next(t,route,plan,nullptr,0,nullptr,0);
    uint32_t fastAge=0;
    for(uint8_t k=0;k<glassN;k++)if(SIGNALS[glass[k]].tier==T_FAST){Sample v={};
      if(!st.get(glass[k],v)||!v.seq)fastAge=screenGapBudgetMs(policy);
      else if(sampleAge(t,v.atMs)>fastAge)fastAge=sampleAge(t,v.atMs);}
    auto projectedCost=[&](int16_t candidate){
      const uint16_t nextTx=candidate>=0?SIGNALS[planner.batch((uint16_t)candidate).signals[0]].tx:route;
      return baseCost*2+(nextTx!=route?150:0);
    };
    if(li>=0&&!arbiter.owed(t,policy))for(uint16_t n=0;bi>=0&&n<AUTO_BATCH_COUNT;n++){
      if(fastAge+projectedCost(bi)<=screenGapBudgetMs(policy)||projectedCost(bi)>screenGapBudgetMs(policy))break;
      planner.defer((uint16_t)bi,t);bi=planner.next(t,route,plan,nullptr,0,nullptr,0);
    }
    bool liteTurn=ai>=0&&(liteTurns<1||bi<0);
    const uint32_t liteCost=baseCost*2+(ai>=0&&SIGNALS[liteLane.chunk((uint8_t)ai).ids[0]].tx!=route?150:0);
    if(liteTurn&&li>=0&&!arbiter.owed(t,policy)&&fastAge+liteCost>screenGapBudgetMs(policy))liteTurn=false;
    const uint32_t projected=liteTurn?liteCost:projectedCost(bi);
    if(li<0&&(liteTurn||bi>=0)){const uint32_t wait=sim.untilDue(t);if(wait<=LANE_HOLD_MS){t+=wait?wait:1;continue;}}
    if(li<0&&!liteTurn&&bi<0){t+=5;continue;}
    PollingPriority arbitration=policy;
    if(liteTurn&&arbitration.background==BACKGROUND_OFF)arbitration.background=BACKGROUND_LIGHT;
    const bool priority=recording&&li>=0&&(sim.chunk(li).group==RG_CORE||sim.pairedTurn(li,t));
    const bool screen=arbiter.chooseScreen(li>=0,liteTurn||bi>=0,t,fastAge,projected,arbitration,auxN?500:0,priority);
    if(!screen&&!liteTurn&&batchFresh(planner.batch((uint16_t)bi),st,t,planner.period((uint16_t)bi,plan,nullptr,0,nullptr,0))){
      if(last[bi]){const uint32_t gap=t-last[bi];if(gap>maxGap[bi])maxGap[bi]=gap;}
      last[bi]=t;covered++;
      planner.result((uint16_t)bi,t,0,true,plan,nullptr,0,nullptr,0);
      continue;
    }
    BatchDef b={};char wire[64];bool topped=false;
    if(screen){if(!sim.compose((uint8_t)li,st,t,b,wire,sizeof(wire),topped,
      policy.background!=BACKGROUND_OFF&&policy.gauges>0)){r0=true;break;}}
    else if(liteTurn){if(!liteLane.compose((uint8_t)ai,st,t,b,wire,sizeof(wire),topped,false)){r0=true;break;}}
    else b=planner.batch((uint16_t)bi);
    const uint16_t tx=SIGNALS[b.signals[0]].tx;
    const bool timeout=timeoutEvery&&++requestNumber%timeoutEvery==0;
    const uint32_t cost=timeout?400:baseCost+(tx!=route?75:0)+(b.frames>1?(b.frames-1)*3:0);
    route=tx;
    for(uint8_t j=0;j<b.count;j++)st.set(b.signals[j],timeout?0.f:1.f,timeout?TIMEOUT:VALID,t+cost,t);
    if(!timeout&&contains(b,SIG_ENGINE_SPEED)){rpmUpdates++;if(rpmLast&&t-rpmLast>rpmWorst)rpmWorst=t-rpmLast;rpmLast=t;}
    if(!timeout&&contains(b,SIG_ATF_TEMP))atfUpdates++;
    if(!timeout&&auxN&&contains(b,aux[0]))auxUpdates++;
    if(!timeout&&glassN&&contains(b,glass[0]))firstUpdates++;
    if(previousRail&&!timeout&&contains(b,SIG_RAIL_PRESSURE_TARGET))railPairs++;
    previousRail=!timeout&&contains(b,SIG_FUEL_RAIL_PRESSURE);
    if(screen){
      if(!timeout&&sim.chunk(li).group==RG_CORE&&b.count==6)coreUpdates++;
      sim.result((uint8_t)li,t,t+cost,!timeout,topped);sim.recordedReply((uint8_t)li,st,t+cost,!timeout);
      screenRequests++;perChunk[li]++;
    }
    else if(liteTurn){liteLane.result((uint8_t)ai,t,t+cost,!timeout,false);backgroundRequests++;if(liteTurns<1)liteTurns++;}
    else{
      if(last[bi]){const uint32_t gap=t-last[bi];if(gap>maxGap[bi])maxGap[bi]=gap;}
      last[bi]=t;
      planner.result((uint16_t)bi,t+cost,cost,!timeout,plan,nullptr,0,nullptr,0);
      backgroundRequests++;
      liteTurns=0;
    }
    arbiter.charge(screen,cost,t+cost);
    t+=cost;
  }
  uint32_t worst=0,contextWorst=0;uint16_t never=0;
  for(uint16_t i=0;i<AUTO_BATCH_COUNT;i++){
    if(!last[i])never++;
    if(maxGap[i]>worst)worst=maxGap[i];
    if(SIGNALS[planner.batch(i).signals[0]].family==CF_CONTEXT&&maxGap[i]>contextWorst)contextWorst=maxGap[i];
  }
  DriveResult r={};
  r.rpmHz=rpmUpdates/180.0f;r.firstHz=firstUpdates/180.0f;r.auxHz=auxUpdates/180.0f;r.rpmWorst=rpmWorst;r.atfHz=atfUpdates/180.0f;r.never=never;r.worst=worst;
  r.contextAge=contextAge;
  r.backgroundRequests=backgroundRequests;
  r.coreHz=coreUpdates/180.f;r.railPairs=railPairs;
  if(recording)std::printf("  six together %.2f Hz, %u adjacent rail pairs, %u unserved background groups\n",r.coreHz,railPairs,never);
  for(uint8_t kind=0;kind<CHECK_COUNT;kind++)if(kind!=CK_WARM_IDLE&&health.get(kind).completions!=1)r.checksOff=true;
  const float rpmHz=r.rpmHz;
  std::printf("%s: %u chunks, RPM %.1f Hz (worst gap %lu ms), ATF %.1f Hz, auxiliary %.1f Hz, screen %.0f%% of link, "
              "%lu screen / %lu background requests (%lu skipped as fresh), background worst %lu ms, context batch %lu ms, context age %lu ms\n",
    label,(unsigned)sim.chunkCount(),rpmHz,(unsigned long)rpmWorst,atfUpdates/180.0f,r.auxHz,arbiter.screenShare()*100,
    (unsigned long)screenRequests,(unsigned long)backgroundRequests,(unsigned long)covered,(unsigned long)worst,
    (unsigned long)contextWorst,(unsigned long)contextAge);
  for(uint8_t i=0;i<sim.chunkCount();i++){
    std::printf("  chunk %u: every %u ms, %.1f Hz:",(unsigned)i,(unsigned)sim.chunk(i).period,perChunk[i]/180.0f);
    for(uint8_t j=0;j<sim.chunk(i).count;j++)std::printf(" %s",SIGNALS[sim.chunk(i).ids[j]].name);
    std::printf("\n");
  }
  r.composeFailed=r0;
  return r;
}

int main(){
 {
  PreviousGaugeConfig old=defaultConfig();old.schema=AUDOBD_TRI?7:6;old.brightness=67;old.polling.mode=POLL_CUSTOM;
  GaugeConfig next={};
  check(migrateConfig(old,next)&&next.brightness==67&&next.polling.mode==POLL_CUSTOM&&
        !memcmp(old.panels,next.panels,sizeof(old.panels))&&next.logging.mode==LOG_AUTO,
        "existing settings migrate in automatic mode without changing panels");
  old.schema=99;check(!migrateConfig(old,next),"refuse an unknown settings version");
  LoggingPlan plan{250,LOG_SELECTED_ONLY,2,{SIG_STFT_B1,SIG_OIL_TEMP}};
  check(plan.valid(),"custom picks accepted");
  auto bad=plan;bad.ids[1]=bad.ids[0];check(!bad.valid(),"no duplicate IDs");
  bad=plan;bad.ids[1]=SIG_BOOST_COMMANDED_A;check(!bad.valid(),"no unsupported ID");
  bad=plan;bad.ids[1]=255;check(!bad.valid(),"no out of bounds ID");
  bad=plan;bad.count=0;check(!bad.valid(),"a selected plan requires a pick");
  bad=plan;bad.count=7;check(!bad.valid(),"no oversized lists");
  bad=plan;bad.targetMs=1;check(!bad.valid(),"only published intervals allowed");
  const uint8_t visible[]={SIG_FUEL_LEVEL},live[]={SIG_THROTTLE_RELATIVE};
  ScreenLane custom;
  auto update=[&](){custom.setVisible(visible,1,live,1,1000,PHONE_LOWER,true,true,true,STEADY_OFF,plan);};
  auto period=[&](uint8_t id){
   for(uint8_t i=0;i<custom.chunkCount();i++)for(uint8_t j=0;j<custom.chunk(i).count;j++)
    if(custom.chunk(i).ids[j]==id)return int(custom.chunk(i).period);
   return -1;
  };
  update();custom.setDemand(true,1000);
  check(period(SIG_FUEL_LEVEL)<0&&period(SIG_THROTTLE_RELATIVE)<0&&period(SIG_LOAD_CALCULATED)>0,
        "selected only suppresses screen boosts without losing load");
  check(period(SIG_STFT_B2)==250&&period(SIG_OIL_TEMP)==250,"bank groups and picks stay fast under load");
  plan.mode=LOG_SELECTED;update();check(period(SIG_FUEL_LEVEL)>0&&period(SIG_THROTTLE_RELATIVE)>0,"selected first also serves both displays");
  plan.mode=LOG_VISIBLE;update();check(period(SIG_FUEL_LEVEL)<=250&&period(SIG_OIL_TEMP)==2000,"visible mode follows screens and ignores saved picks");
  plan.mode=LOG_SELECTED_ONLY;plan.ids[1]=SIG_FUEL_LEVEL;plan.targetMs=100;update();
  check(period(SIG_FUEL_LEVEL)==100,"a background signal can move to the foreground");
  plan.mode=LOG_AUTO;update();
  check(period(SIG_STFT_B1)==330&&period(SIG_OIL_TEMP)==2000,"automatic restores the baseline");
 }
#if AUDOBD_TOUCH
  {
    // Every page of the Touch, with the phone's Live screen open: what drive
    // graphs, Live and the alarms need keeps coming at its own pace.
    const uint8_t live[]={SIG_VEHICLE_SPEED,SIG_BOOST_ACTUAL_A,SIG_ENGINE_SPEED,SIG_COOLANT_TEMP,SIG_OIL_TEMP,SIG_INTAKE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE};
    const struct{const char *name;uint8_t n,ids[8];}pages[]={
      {"Touch Drive",7,{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_VEHICLE_SPEED,SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_PEDAL_D}},
      {"Touch Power",5,{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_PEDAL_D,SIG_IGNITION_TIMING,SIG_CHARGE_AIR_TEMP_B1S1}},
      {"Touch Temps",7,{SIG_ENGINE_SPEED,SIG_COOLANT_TEMP,SIG_OIL_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_ATF_TEMP,SIG_AMBIENT_TEMP,SIG_PEDAL_D}},
      {"Touch Fuel",8,{SIG_ENGINE_SPEED,SIG_LAMBDA_B1S1,SIG_LAMBDA_COMMANDED,SIG_STFT_B1,SIG_LTFT_B1,SIG_STFT_B2,SIG_LTFT_B2,SIG_PEDAL_D}},
      {"Touch More",2,{SIG_ENGINE_SPEED,SIG_PEDAL_D}}};
    for(const auto &p:pages)for(uint8_t phone:{uint8_t(0),uint8_t(sizeof(live))}){
      std::printf("%s, %u phone readings\n",p.name,phone);
      for(auto &g:steadyGap)g=0;
      const DriveResult r=runDrive("  steady",p.ids,p.n,live,phone,automaticPolling(),55,0,nullptr,0,false,STEADY_ALL);
      std::printf("  longest wait ms:");for(uint8_t k=0;k<STEADY_COUNT;k++)std::printf(" %s %lu",SIGNALS[STEADY[k].id].name,(unsigned long)steadyGap[k]);std::printf("\n");
      check(!r.composeFailed&&!r.never,"every page records the whole list");
      check(r.rpmHz>=7.f,"the needle keeps moving on every page, one request at a time");
      for(uint8_t k=0;k<STEADY_COUNT;k++)check(steadyGap[k]<=6000,"what the alarms and graphs need keeps coming on every page");
    }
  }
#endif
  DisplayCadence cadence;
  check(!cadence.due(24)&&cadence.due(27)&&!cadence.due(49)&&cadence.due(50),"display keeps its 25 ms clock despite loop jitter");
  check(cadence.due(138)&&cadence.skipped()==2&&!cadence.due(139)&&cadence.due(150),"slow display work skips old slots without catching up in bursts");
  DisplayCadence wrap;wrap.due(UINT32_MAX-20);
  check(wrap.due(29)&&!wrap.due(30),"display cadence survives millisecond clock rollover");
  // 1. The on-gauge request builder is the generator's twin, byte for byte.
  unsigned compared=0;
  auto same=[&](const BatchDef &b,const char *what){
    char wire[64];uint8_t frames=0;
    const bool ok=buildBatchRequest(b.signals,b.count,wire,sizeof(wire),frames);
    if(!ok||strcmp(wire,b.request)||frames!=b.frames){
      failures++;
      std::printf("FAIL: %s parity: built %s (R %u), generated %s (R %u)\n",
                  what,ok?wire:"(refused)",(unsigned)frames,b.request,(unsigned)b.frames);
    }
    compared++;
  };
  for(uint16_t i=0;i<AUTO_BATCH_COUNT;i++)same(AUTO_BATCHES[i],"automatic batch");
  for(uint16_t i=0;i<BATCH_COUNT;i++)same(BATCHES[i],"preset batch");
  check(compared==AUTO_BATCH_COUNT+BATCH_COUNT,"every generated batch compared");
  {
    char wire[64];uint8_t frames=0;
    const uint8_t mixed[]={SIG_ENGINE_SPEED,SIG_ATF_TEMP};
    check(!buildBatchRequest(mixed,2,wire,sizeof(wire),frames),"one request never mixes modules");
    uint8_t dids[4];uint8_t n=0;
    for(uint8_t s=0;s<SIG_COUNT&&n<4;s++){
      const SignalDef &d=SIGNALS[s];
      if(d.type!=MT_UDS22||d.tx!=0x7E0)continue;
      bool fresh=true;for(uint8_t k=0;k<n;k++)if(SIGNALS[dids[k]].key==d.key)fresh=false;
      if(fresh)dids[n++]=s;
    }
    check(n==4&&!buildBatchRequest(dids,4,wire,sizeof(wire),frames),"four DIDs are refused");
    check(!buildBatchRequest(dids,2,wire,8,frames),"a short buffer is refused, not overrun");
  }

  // 2. Lane layout for a full Pro: two panels of four plus two phone tiles.
  const uint8_t glass[]={SIG_ENGINE_SPEED,SIG_VEHICLE_SPEED,SIG_COOLANT_TEMP,
    SIG_BOOST_ACTUAL_A,SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1,SIG_OIL_TEMP,SIG_ATF_TEMP};
  const uint8_t phone[]={SIG_FUEL_RAIL_PRESSURE,SIG_CHARGE_AIR_TEMP_B2S1};
  ScreenLane lane;lane.setVisible(glass,8,phone,2,1000);
  check(lane.chunkCount()>0&&lane.chunkCount()<=6,"visible readings pack into a few requests");
  Store empty;empty.begin();
  bool sawRpm=false,sawBaro=false;
  for(uint8_t i=0;i<lane.chunkCount();i++){
    BatchDef b={};char wire[64];bool topped=false;
    check(lane.compose(i,empty,1000,b,wire,sizeof(wire),topped),"every chunk composes");
    check(!topped,"nothing unproven is added");
    if(contains(b,SIG_ENGINE_SPEED)){sawRpm=true;check(lane.chunk(i).period<46,"RPM is due again before the fastest measured reply lands");}
    if(contains(b,SIG_BARO_PRESSURE))sawBaro=true;
  }
  check(sawRpm,"RPM is in the lane");
  if(SIG_DISPLAY[SIG_BOOST_ACTUAL_A].kind==DK_GAUGE_PRESSURE)check(sawBaro,"boost brings its baro reference");
  for(uint8_t i=0;i<lane.chunkCount();i++)if(SIGNALS[lane.chunk(i).ids[0]].tier==T_SLOW&&lane.chunk(i).count==1)
    check(lane.chunk(i).period>=1000,"a lone temperature is not polled like a needle");
  // Unchanged visibility must not reset the schedule.
  const int8_t first=lane.next(1000);
  check(first>=0,"a fresh lane is due");
  lane.result((uint8_t)first,1000,1070,true,false);
  const uint32_t due=lane.chunk((uint8_t)first).due;
  lane.setVisible(glass,8,phone,2,1100);
  check(lane.chunk((uint8_t)first).due==due,"re-publishing the same screens keeps due times");
  {
    const uint8_t selected[]={SIG_ENGINE_SPEED,SIG_COOLANT_TEMP,SIG_LAMBDA_B1S1,SIG_O2_B1S1_CURRENT,SIG_ATF_TEMP};
    ScreenLane recovering;recovering.setVisible(selected,5,nullptr,0,1000);
    const uint8_t oldCount=recovering.chunkCount();
    const LaneChunk unaffected=recovering.chunk(oldCount-1);
    recovering.result(0,1000,1050,false,false);recovering.result(0,1200,1250,false,false);
    check(recovering.chunkCount()==oldCount+2,"refused group splits by PID, keeping shared lambda/current together");
    bool fast=false,slow=false,shared=false;
    for(uint8_t i=0;i<recovering.chunkCount();i++){
      const auto &c=recovering.chunk(i);BatchDef b={};char wire[64];bool topped=false;
      check(recovering.compose(i,empty,1250,b,wire,sizeof(wire),topped,true),"recovered chunks compose");
      if(contains(b,SIG_ENGINE_SPEED))fast=c.period==40&&c.isolated;
      if(contains(b,SIG_COOLANT_TEMP))slow=c.period==1000&&c.isolated;
      if(contains(b,SIG_LAMBDA_B1S1))shared=contains(b,SIG_O2_B1S1_CURRENT)&&c.count==2;
    }
    check(fast&&slow&&shared,"recovery keeps each reading's intended cadence and shared outputs");
    check(recovering.chunk(recovering.chunkCount()-1).ids[0]==unaffected.ids[0]&&recovering.chunk(recovering.chunkCount()-1).due==unaffected.due,"unrelated requests keep their deadlines after recovery");
    recovering.setVisible(selected,5,nullptr,0,1300);
    check(recovering.chunkCount()==oldCount+2,"normal redraws do not recreate a refused group");
  }
  // Boost and RPM fell from 13 a second to under 4 when the car was still
  // asleep for the first two requests: the requests came apart for good.
  for(int mode=0;mode<5;mode++){                  // 0 the car sleeps, 1 one group is refused, 2 refused with a dead reading in it, 3 and 4 the same with nothing else on screen
    const uint8_t shown=mode<3?6:4;
    const uint8_t selected[]={SIG_ENGINE_SPEED,SIG_COOLANT_TEMP,SIG_BOOST_ACTUAL_A,SIG_PEDAL_D,SIG_OIL_TEMP,SIG_ATF_TEMP};
    static Store cold;cold.begin();
    ScreenLane l;uint32_t now=1000;l.setVisible(selected,shown,nullptr,0,now);
    const uint8_t whole=l.chunkCount();int grouped=0,late=0;uint8_t most=0;
    while(now<61000){
      l.setVisible(selected,shown,nullptr,0,now);
      if(l.chunkCount()>most)most=l.chunkCount();
      const int8_t i=l.next(now);if(i<0){now++;continue;}
      BatchDef b={};char wire[64];bool topped=false;l.compose((uint8_t)i,cold,now,b,wire,sizeof(wire),topped,false);
      const bool bad=contains(b,SIG_ENGINE_SPEED)&&l.chunk((uint8_t)i).count>1,dead=mode&&mode%2==0&&contains(b,SIG_COOLANT_TEMP);
      const bool ok=mode?!bad&&!dead:now>=(now<31000?2000u:33000u);      // asleep twice
      if(bad){grouped++;if(now>5000)late++;}
      l.result((uint8_t)i,now,now+57,ok,topped);now+=57;
    }
    if(!mode)check(most>whole&&l.chunkCount()==whole,"a car that was asleep gets its shared requests back, every time");
    else check(l.chunkCount()>whole&&grouped<=4&&!late,"a refused group gets one more try and then stays apart");
  }

  // 3. Top-ups: proven readings on the same route only.
  {
    Store st;st.begin();
    uint8_t rpmChunk=0xff;
    for(uint8_t i=0;i<lane.chunkCount();i++)for(uint8_t j=0;j<lane.chunk(i).count;j++)
      if(lane.chunk(i).ids[j]==SIG_ENGINE_SPEED)rpmChunk=i;
    uint8_t extra=0xff;
    for(uint8_t s=0;s<SIG_COUNT&&extra==0xff;s++){
      const SignalDef &d=SIGNALS[s];
      if(d.capture&&d.supported&&d.type==MT_OBD01&&d.tx==0x7E0&&s!=SIG_ENGINE_SPEED){
        bool onScreen=false;for(uint8_t g:glass)if(g==s)onScreen=true;
        if(!onScreen&&s!=SIG_BARO_PRESSURE)extra=s;
      }
    }
    check(rpmChunk!=0xff&&extra!=0xff,"test found an OBD top-up candidate");
    if(rpmChunk!=0xff&&extra!=0xff&&lane.chunk(rpmChunk).count<6){
      BatchDef b={};char wire[64];bool topped=false;
      st.set(extra,1,VALID,5000,4990);
      lane.compose(rpmChunk,st,90000,b,wire,sizeof(wire),topped);
      check(!contains(b,extra),"a reading proven 85 s ago is not trusted as a top-up");
      lane.compose(rpmChunk,st,20000,b,wire,sizeof(wire),topped);
      check(topped&&contains(b,extra)&&b.count<=6,"a recently proven reading fills a spare slot");
      uint8_t frames=0;char again[64];
      check(buildBatchRequest(b.signals,b.count,again,sizeof(again),frames)&&!strcmp(again,b.request),
            "a topped-up request is well formed");
      lane.result(rpmChunk,20000,20080,false,true);
      lane.compose(rpmChunk,st,21000,b,wire,sizeof(wire),topped);
      check(!topped,"a refused topped-up request rests its top-ups");
      lane.compose(rpmChunk,st,20080+LANE_TOPUP_REST_MS,b,wire,sizeof(wire),topped);
      check(topped||st.isStale(extra,20080+LANE_TOPUP_REST_MS,LANE_PROVEN_MS),"top-ups return after the rest");
    }
  }

  // 4. Background turns are spaced and include projected route-return cost.
  {
    LaneArbiter a;const PollingPriority firstPolicy=automaticPolling();
    check(a.chooseScreen(true,true,1000,100,300,firstPolicy),"expensive cross-ECU work waits for the screen");
    check(!a.chooseScreen(true,true,13000,100,300,firstPolicy),"but not for ever: the recording gets its turn");
    a.charge(false,300,13300);
    check(a.chooseScreen(true,true,13400,40,120,firstPolicy),"background does not accumulate a burst");
    check(!a.chooseScreen(false,true,13400,0,120,firstPolicy)&&a.chooseScreen(true,false,13400,0,120,firstPolicy),"an idle side gives its time away");
  }
  check(automaticFaultsEnabled(automaticPolling())&&automaticPolling().checks==0x1f&&pollingPriorityValid(automaticPolling()),
    "there is one way to share the link, with everything in it");
  {
    RecordingDemand activity;Store samples;samples.begin();
    samples.set(SIG_PEDAL_D,14,VALID,1000,950);
    check(!activity.update(samples,1000),"a steady pedal starts at the normal cadence");
    samples.set(SIG_PEDAL_D,28,VALID,1200,1150);
    check(activity.update(samples,1200),"rapid pedal movement increases capture");
    samples.set(SIG_PEDAL_D,14,VALID,1350,1300);
    check(activity.update(samples,3100)&&!activity.update(samples,3200),"short hold after lift and expiry with no fresh demand");
    samples.set(SIG_LOAD_CALCULATED,20,VALID,3300,3200);activity.update(samples,3300);
    samples.set(SIG_LOAD_CALCULATED,45,VALID,4800,4700);
    check(!activity.update(samples,4800),"stale context cannot trigger a rapid change");
    samples.set(SIG_LOAD_CALCULATED,85,VALID,5000,4900);
    check(activity.update(samples,5000),"heavy load accelerates recording");
    check(!activity.longHaul(24000),"a pull is only a pull");
    for(uint32_t at=5100;at<26000;at+=100){samples.set(SIG_PEDAL_D,90,VALID,at,at-50);activity.update(samples,at);}
    check(activity.longHaul(26000),"twenty seconds of it is a climb");
    ScreenLane rec;rec.setVisible(nullptr,0,nullptr,0,1000,PHONE_SAME,true,true,true);
    check(rec.chunkCount()==RG_COUNT-1&&rec.chunk(0).count==6&&rec.chunk(0).period==100,
          "all compatible groups fit and the core is asked for ten times a second");
    rec.setDemand(true,1200);
    auto requestPeriod=[&](uint8_t group){
      for(uint8_t i=0;i<rec.chunkCount();i++)if(rec.chunk(i).group==group)return int(rec.chunk(i).period);
      return -1;
    };
    rec.setPhase(RECORD_IDLE,1200);
    check(requestPeriod(RG_TRIMS)==250,"a settled idle favors fuel corrections");
    rec.setPhase(RECORD_WARMUP,1200);
    check(requestPeriod(RG_THERMAL)==500&&requestPeriod(RG_TRIMS)==330,"warm-up gives the heat sensors the spare turns");
    rec.setDemand(true,1200);
    bool sped=true;for(uint8_t i=0;i<rec.chunkCount();i++)sped=sped&&rec.chunk(i).period==RECORDING_REQUESTS[rec.chunk(i).group].demandMs;
    check(sped,"in a pull every group keeps the pace it has for one");
    rec.lineBegin();const int8_t core=rec.lineCore(1200);check(core==0&&rec.chunk(core).group==RG_CORE,"the core has its own place in a message");
    bool once[LANE_MAX_CHUNKS]={},twice=false;for(int8_t i;(i=rec.lineNext(1200))>=0;){twice=twice||once[i]||i==core;once[i]=true;}
    check(!twice&&rec.lineNext(1200)<0,"and nothing else goes into a message twice");rec.lineBegin();
    rec.result(0,1200,1260,false,false);
    const uint32_t retry=rec.chunk(0).due;
    rec.setDemand(false,1270);rec.setDemand(true,1280);
    check(rec.chunk(0).due==retry&&rec.chunk(0).failures==1,"changing demand cannot reset retry backoff");
  }
  const PollingPriority capture=automaticPolling();
  const uint8_t temp[]={SIG_OIL_TEMP,SIG_COOLANT_TEMP};
  const auto steady=runDrive("Recording first, thermal gauges",temp,2,nullptr,0,capture,50);
  const auto burst=runDrive("Recording first, high load",temp,2,nullptr,0,capture,50,0,nullptr,0,true);
  const auto busy=runDrive("Recording first, full display",glass,8,phone,2,capture,65);
  const auto lossy=runDrive("Recording first, periodic timeouts",glass,8,phone,2,capture,65,19);
  check(!steady.composeFailed&&steady.coreHz>=6&&steady.railPairs>=30,"off-screen core stays grouped and pressure readings are paired");
  check(burst.coreHz>steady.coreHz&&burst.railPairs>200,"a pull quickens the core and keeps the pressures paired");
  check(busy.coreHz>=4&&busy.atfHz>0.2,"busy gauges still get simultaneous core readings and gearbox updates");
  check(!lossy.composeFailed&&lossy.coreHz>1&&lossy.backgroundRequests>100&&lossy.rpmWorst<2000,
        "timeouts back off without stalling recorded RPM or background requests");
  for(const auto &drive:{steady,burst,busy})
    check(!drive.composeFailed&&drive.contextAge<8000&&drive.rpmWorst<1000,"driving context stays current and engine speed never waits a second");
  check(!steady.never&&!busy.never,"in ordinary driving every group of the list gets its turn");
  ScreenLane existing;existing.setVisible(glass,8,phone,2,1000,PHONE_EXISTING);
  bool phoneAdded=false;for(uint8_t c=0;c<existing.chunkCount();c++)for(uint8_t j=0;j<existing.chunk(c).count;j++)
    if(existing.chunk(c).ids[j]==SIG_FUEL_RAIL_PRESSURE||existing.chunk(c).ids[j]==SIG_CHARGE_AIR_TEMP_B2S1)phoneAdded=true;
  check(!phoneAdded,"phone existing-only choice adds no tile requests");
  HealthTracker paused;paused.begin(1000);Store pausedStore;pausedStore.begin();
  paused.tick(2000,pausedStore,true,DriveContext{},0);
  const uint8_t fuelGlass[]={SIG_FUEL_RAIL_PRESSURE};
  ScreenLane fuelLane;fuelLane.setVisible(fuelGlass,1,nullptr,0,2000,PHONE_EXISTING);
  check(paused.get(CK_FUEL).state==CHECK_PAUSED&&fuelLane.chunkCount()==1,
    "disabling a check never blocks its reading on a physical gauge");

  // 5. Loaded drives. Worst case: a full Pro, two phone tiles, a gearbox
  // reading on screen.
  const DriveResult full=runDrive("worst case",glass,8,phone,2);
  check(!full.composeFailed,"every lane chunk composes during the drive");
  check(full.rpmHz>=5.5f,"RPM on screen updates at least five times a second on a loaded drive");
  check(full.rpmWorst<=600,"RPM never waits more than 600 ms");
  check(full.atfHz>=0.2f,"a gearbox temperature on screen still updates every few seconds");
  check(full.backgroundRequests>0,"affordable background work remains enabled");
  check(full.backgroundRequests>100,"gauge-first still makes background progress");
  check(full.contextAge<8000,"drive-mode context readings never go stale (8 s)");

  const DriveResult slow=runDrive("slow replies",glass,8,phone,2,automaticPolling(),110);
  check(slow.rpmHz>3&&slow.rpmWorst<1000&&slow.backgroundRequests>0,"slow replies still serve screens and background");
  const DriveResult losses=runDrive("periodic timeouts",glass,8,phone,2,automaticPolling(),65,19);
  check(losses.rpmHz>3.5f&&losses.rpmWorst<2000&&losses.backgroundRequests>0,"timeouts back off without starving live screens");
  // A typical Pro and a Lite: engine readings only, phone in the pocket.
  const uint8_t pro[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_VEHICLE_SPEED,SIG_COOLANT_TEMP,
    SIG_CHARGE_AIR_TEMP_B1S1,SIG_LAMBDA_B1S1,SIG_OIL_TEMP,SIG_CONTROL_MODULE_VOLTAGE};
  const DriveResult typical=runDrive("typical Pro",pro,8,nullptr,0);
  check(typical.rpmHz>=full.rpmHz&&typical.contextAge<8000&&typical.backgroundRequests>0,"typical Pro keeps gauges and context fresh");
  const uint8_t liteDemand[]={SIG_LAMBDA_B2S1,SIG_FUEL_RAIL_PRESSURE,SIG_ATF_TEMP};
  ScreenLane independent;
  independent.setVisible(nullptr,0,liteDemand,3,1000,PHONE_SAME,false,false);
  check(independent.chunkCount()==3,"unproven Lite readings use separate car requests");
  const DriveResult oneLite=runDrive("typical Pro + Lite lambda",pro,8,nullptr,0,automaticPolling(),65,0,liteDemand,1);
  const DriveResult withLite=runDrive("typical Pro + independent Lite",pro,8,nullptr,0,automaticPolling(),65,0,liteDemand,3);
  check(oneLite.auxHz>=0.8f,"one independent Lite lambda gets bounded spare turns");
  check(withLite.auxHz>=0.3f,"multiple off-screen Lite readings get bounded spare turns");
  check(withLite.rpmHz>=typical.rpmHz*.95f&&withLite.rpmWorst<=typical.rpmWorst+100,
    "Lite demand stays inside background turns without reducing Pro RPM rate");
  const uint8_t lite[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_COOLANT_TEMP,SIG_OIL_TEMP};
  const DriveResult small=runDrive("Lite",lite,4,nullptr,0);
  check(small.rpmHz>=full.rpmHz&&small.contextAge<8000&&small.backgroundRequests>0,"Lite keeps gauges and context fresh");
  // Vehicle timing: lambda alone on screen, a request answering in ~47 ms.
  // The old 70 ms target idled the link ~20 ms a cycle and held lambda at
  // 10.5 Hz; the link carries about 15.
  const uint8_t lam[]={SIG_LAMBDA_B1S1};
  const DriveResult car=runDrive("car lambda",lam,1,nullptr,0,automaticPolling(),47);
  std::printf("  lambda %.1f Hz\n",car.firstHz);
  check(car.firstHz>=12.f,"lambda alone on screen keeps twelve updates a second beside the whole recording");
  check(car.backgroundRequests>0,"affordable background work continues beside fast lambda");
#if AUDOBD_TRI
  const uint8_t tri[]={SIG_ENGINE_SPEED,SIG_LAMBDA_COMMANDED,SIG_LAMBDA_B1S1,
    SIG_INTAKE_AIR_TEMP_B1S1,SIG_COOLANT_TEMP,SIG_FAN_1_ACTIVATION,SIG_FAN_2_ACTIVATION,SIG_CONTROL_MODULE_VOLTAGE};
  const DriveResult triDefault=runDrive("Tri defaults",tri,8,nullptr,0);
  check(triDefault.rpmHz>=5.5f&&triDefault.rpmWorst<600&&triDefault.backgroundRequests>0,"three-screen default layout keeps fast data and background progress");
  const uint8_t triFull[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_LAMBDA_B1S1,SIG_LAMBDA_COMMANDED,
    SIG_VEHICLE_SPEED,SIG_THROTTLE_POSITION,SIG_FUEL_RAIL_PRESSURE,SIG_FUEL_LEVEL,
    SIG_COOLANT_TEMP,SIG_INTAKE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE,SIG_FAN_1_ACTIVATION,SIG_FAN_2_ACTIVATION};
  const DriveResult triLoaded=runDrive("Tri full + phone",triFull,13,phone,2);
  check(!triLoaded.composeFailed&&triLoaded.rpmHz>=4&&triLoaded.rpmWorst<700&&triLoaded.backgroundRequests>0,"full three-screen layout and phone remain bounded");
#endif
  std::printf("screen lane: %u batch comparisons, failures %d\n",compared,failures);
  RequestCost measured;measured.observe(600);check(measured.ms==600,"slow requests immediately raise estimate");
  measured.observe(50);check(measured.ms>500,"a single fast reply cannot hide a slow tail");
  return failures?1:0;
}
