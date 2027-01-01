#include "obd.h"

#include <Arduino.h>

#include "link.h"
#include "phone.h"
#include "reply.h"
#include "store.h"
#include "recovery.h"
#include "screen_lane.h"
#include "request_cost.h"
#include "can_reply.h"
#include "boot_diag.h"

namespace {

Schedule sched;
SmartPlanner smart;
HealthTracker health;
FaultMonitor faultMonitor;
FaultModuleSnapshot faultPublished[FAULT_MODULE_COUNT];
portMUX_TYPE faultMux=portMUX_INITIALIZER_UNLOCKED;
DriveModeFilter modes;
RecordingDemand recordingDemand;
ScreenLane lane;
LiteLane liteLane;
LaneArbiter arbiter;
PollingPriority requestedPriority=defaultPollingPriority(),activePriority=defaultPollingPriority();
LoggingPlan requestedLogging,activeLogging;
uint32_t requestedPriorityRevision=0,activePriorityRevision=0;
bool priorityDirty=true;
portMUX_TYPE priorityMux=portMUX_INITIALIZER_UNLOCKED;
BatchRecovery recovery[AUTO_BATCH_COUNT];
SmartCaptureSnapshot smartPublished={};
portMUX_TYPE smartMux = portMUX_INITIALIZER_UNLOCKED;
std::atomic<uint8_t> glassIds[GAUGE_VISIBLE_CAPACITY], phoneIds[PHONE_VISIBLE_CAPACITY], liteIds[LITE_READINGS];
std::atomic<uint8_t> glassCount{0}, phoneCount{0}, liteCount{0};
std::atomic<uint32_t> phoneExpires{0}, liteExpires{0};
portMUX_TYPE visibleMux=portMUX_INITIALIZER_UNLOCKED;
uint16_t rateCounts[SIG_COUNT]={};
uint32_t lastValidAt[SIG_COUNT]={},recentGapMs[SIG_COUNT]={};
uint32_t rateAt=0;
uint32_t gapWindowAt=0;
float routeCostMs=70;
RequestCost backgroundCosts[AUTO_BATCH_COUNT],faultCosts[FAULT_MODULE_COUNT],screenCost;
RequestCost liteCosts[LITE_CAPACITY];
uint8_t liteTurns=0;
std::atomic<uint8_t> wantPreset{0};
std::atomic<bool> presetDirty{false};
TaskHandle_t obdTaskHandle=nullptr;

LinkStats stats = {}, publishedStats = {};

// Phone requests for the adapter, carried out on this task.
std::atomic<bool> scanWanted{false}, redialWanted{false}, forgetWanted{false};
std::atomic<uint8_t> scanState{0};
std::atomic<uint32_t> scanAt{0};
AdapterSeen adapterSeen[ADAPTER_SEEN_MAX];
uint8_t seenCount = 0;
portMUX_TYPE seenMux = portMUX_INITIALIZER_UNLOCKED;
std::atomic<uint32_t> lastGoodMs{0};
portMUX_TYPE statsMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t latHist[128] = {0};   // 1 ms buckets, last is overflow
uint32_t latCount = 0;
uint32_t windowStart = 0;
uint32_t windowRequests = 0;
uint32_t windowValues = 0;

// The extended diagnostic session drops back after about 5 s of silence, and a
// sweep or a log that does not keep it alive silently reverts to
// default-session results mid-run. Only mode 22 needs it.
struct ModuleSession {uint16_t tx=0,rx=0;uint32_t lastUdsMs=0,retryAt=0;bool open=false;};
ModuleSession modules[12];
uint16_t routedTx=0,routedRx=0;
bool directRouting=false,directRejected=false;
// Lost replies in a row while direct. One is the link, not the routing.
uint8_t directTimeouts=0;
bool configureDirectRouting();
bool restoreStrictRouting();
// Several requests in one message (OBDLink manual F, section 16; adapter
// software 5.12.1 and later). One at a time, most of a request's 40-60 ms went
// on waiting for the Bluetooth slots, not on the car.
bool lineReady=false,lineKnown=false;
uint8_t lineFaults=0;
uint32_t lineTryAt=0;
void beginLines();
bool writeDiagnostic(const char *wire,uint8_t responseFrames=0);
int readDiagnostic(char *out,size_t cap,uint32_t timeout);

// Requests that got no prompt back, in a row. One is a lost BLE packet or a
// slow ECU; several in a row is an adapter that has gone away.
uint8_t failedInARow = 0;
std::atomic<uint32_t> noPromptReconnects{0};
const uint8_t FAILS_BEFORE_RECONNECT = 3;

// After a timeout the reply may still be on its way. Swallow it here so the
// next request cannot read it as its own answer.
void absorbLateReply() {
  char scratch[256];
  carLink.readToPrompt(scratch, sizeof(scratch), 250);
  carLink.drain();
}

void noteLinkFailure() {
  if (++failedInARow < FAILS_BEFORE_RECONNECT) { absorbLateReply(); return; }
  Serial.printf("obd: %u requests in a row got no prompt; reconnecting the adapter\n",
                (unsigned)failedInARow);
  failedInARow = 0;
  if(carLink.isReady())noPromptReconnects++;
  carLink.disconnect();
}

// The adapter setup. Short and deliberate: the frame-count hint in every
// request is what removes the CX's ATST hold, so the timing commands matter
// far less than they used to.
const char *SETUP[] = {
    "ATZ",     // reset
    "ATE0",    // echo off
    "ATL0",    // no linefeeds
    "ATS0",    // no spaces -- fewer bytes over BLE, simpler parse
    "ATH0",    // no headers
    "ATSP6",   // CAN 11-bit / 500k, measured protocol on this car
    "ATAT2",   // adaptive timing, aggressive
    "ATST0F",  // previous gauge's 60 ms ceiling; frame hints still end replies early
    "ATSH7E0", // address the engine, rather than all functional responders
    "ATCRA7E8",// accept only that ECU's reply (as in the previous gauge)
};

bool runSetup() {
  char buf[256];
  for (size_t i = 0; i < sizeof(SETUP) / sizeof(SETUP[0]); i++) {
    carLink.drain();
    // Reset only once. Allow it extra time to restart. Retry a missed
    // configuration command once, only on the same live connection.
    const bool written=carLink.write(SETUP[i]);
    int n=written?carLink.readToPrompt(buf,sizeof(buf),i?2000:3500):-1;
    if(n<0&&i&&carLink.isReady()){
      if(written)absorbLateReply();
      if(carLink.isReady()&&carLink.write(SETUP[i]))n=carLink.readToPrompt(buf,sizeof(buf),2000);
    }
    if (n < 0 || (i > 0 && strstr(buf, "OK") == nullptr)) {
      Serial.printf("elm: %s timed out\n", SETUP[i]);
      return false;
    }
  }
  Serial.println(F("elm: ready"));
  routedTx=0x7E0;routedRx=0x7E8;
  // Every connection tries direct routing again. A fallback used to last
  // until reboot, so one lost reply cost the whole drive a route change on
  // every engine/gearbox switch.
  directRouting=false;directRejected=false;directTimeouts=0;
  if(!directRejected&&!configureDirectRouting()&&!restoreStrictRouting())return false;
  beginLines();
  return true;
}

ModuleSession &sessionFor(uint16_t tx,uint16_t rx) {
  for(auto &m:modules)if(m.tx==tx&&m.rx==rx)return m;
  for(auto &m:modules)if(!m.tx){m.tx=tx;m.rx=rx;return m;}
  // The generated catalogue has fewer than twelve physical targets.
  return modules[0];
}
bool commandOk(const char *wire,uint16_t timeout=400) {
  char buf[256];
  carLink.drain();
  return carLink.write(wire)&&carLink.readToPrompt(buf,sizeof(buf),timeout)>=0&&strstr(buf,"OK");
}
bool routeTo(uint16_t tx,uint16_t rx) {
  if(directRouting){
    if((tx==0x7E0||tx==0x7E1)&&rx==tx+8){routedTx=tx;routedRx=rx;return true;}
    if(!restoreStrictRouting())return false;
  }
  if(routedTx==tx&&routedRx==rx)return true;
  const uint32_t routeStarted=millis();
  char wire[24];
  snprintf(wire,sizeof(wire),"ATSH%03X",(unsigned)tx);
  // Without its OK the adapter may point at either computer. Forget where, so
  // the next request sets it again.
  if(!commandOk(wire)){routedTx=0;routedRx=0;return false;}
  snprintf(wire,sizeof(wire),"ATCRA%03X",(unsigned)rx);
  if(!commandOk(wire)){routedTx=0;routedRx=0;return false;}
  routedTx=tx;routedRx=rx;
  const uint32_t elapsed=sampleAge(millis(),routeStarted);
  routeCostMs=elapsed>routeCostMs?elapsed:routeCostMs*0.95f+elapsed*0.05f;
  return true;
}
bool restoreStrictRouting(){
 directRouting=false;directRejected=true;lineReady=false;routedTx=routedRx=0;
 const bool ok=commandOk("ATAR")&&commandOk("ATH0")&&commandOk("ATSH7E0")&&commandOk("ATCRA7E8");
 if(ok){routedTx=0x7E0;routedRx=0x7E8;}
 Serial.println("obd: direct routing unavailable; strict per-ECU routing until reconnect");
 return ok;
}
bool configureDirectRouting(){
 // OBDLink FRPM E sections 7.2, 8.6, 8.8, 8.10 and 12. Headers identify
 // source ECU; the explicit FC filter admits only engine and transmission.
 // ATCRA without an argument resets the hardware filter, not ECU data.
 const char *commands[]={"ATAR","ATCRA","STFAC","STFFCA7E8,7FE","ATH1","ATD0","ATCAF1","STCSEGR0"};
 for(const char *cmd:commands)if(!commandOk(cmd))return false;
 directRouting=true;routeCostMs=0;
 Serial.println("obd: direct engine/TCU requests with verified reply addresses");
 return true;
}
// The adapter is asked, and then has to prove it with two harmless commands.
// Older adapter software answers "?" and everything goes one at a time.
void beginLines(){
 lineReady=false;lineFaults=0;lineTryAt=millis();
 if(!directRouting)return;
 lineKnown=commandOk("STBC 1");
 if(!lineKnown)return;
 char buf[64];
 carLink.drain();
 lineReady=carLink.write("ATE0|ATH1")&&carLink.readToPrompt(buf,sizeof(buf),400)>=0&&strchr(buf,'|')&&strstr(buf,"OK");
 Serial.printf("obd: requests %s\n",lineReady?"grouped":"one at a time");
}
bool writeDiagnostic(const char *wire,uint8_t responseFrames){
 if(!directRouting||!strncmp(wire,"STPX",4))return carLink.write(wire);
 char request[96];
 const int n=responseFrames?snprintf(request,sizeof(request),"STPX H:%03X, D:%s, R:%u",routedTx,wire,responseFrames):
   snprintf(request,sizeof(request),"STPX H:%03X, D:%s",routedTx,wire);
 return n>0&&(size_t)n<sizeof(request)&&carLink.write(request);
}
int readDiagnostic(char *out,size_t cap,uint32_t timeout){
 const int n=carLink.readToPrompt(out,cap,timeout);
 if(!directRouting)return n;
 if(n>=0&&normalizeCanReply(out,cap,routedRx)){directTimeouts=0;return (int)strlen(out);}
 // A single timeout is handled like any other: the caller absorbs the late
 // reply and counts it toward a reconnect. A second in a row, or any
 // malformed, truncated or wrong-source reply, drops to strict routing for
 // the rest of this connection. Nothing unverified reaches a decoder.
 if(n<0&&++directTimeouts<2)return n;
 directTimeouts=0;
 if(n<0)absorbLateReply();
 if(!restoreStrictRouting())carLink.disconnect();
 if(cap>1){out[0]='?';out[1]=0;}
 return n<0?n:1;
}
bool openUdsSession(ModuleSession &module) {
  const uint32_t now=millis();
  if(module.retryAt&&(int32_t)(now-module.retryAt)<0)return false;
  module.retryAt=now+10000;
  if(!routeTo(module.tx,module.rx))return false;
  char buf[256];
  carLink.drain();
  if (!writeDiagnostic("1003",1)) return false;
  if (readDiagnostic(buf, sizeof(buf), 400) < 0) { noteLinkFailure(); return false; }
  module.open = (strstr(buf, "5003") != nullptr);
  if(module.open)module.retryAt=0;
  Serial.printf("uds: %03X extended session %s\n",(unsigned)module.tx,module.open ? "OK" : "refused");
  module.lastUdsMs=millis();
  return module.open;
}

// An adapter that restarted while Bluetooth stayed up has lost its setup: it
// echoes every command and no reply can be read, yet each one arrives, so
// nothing counts as a lost link. With no car data for a while, ask for echo to
// be off, which it already is. Only an adapter that forgot repeats the command.
constexpr uint32_t SETUP_CHECK_MS=5000;
uint32_t setupCheckAt=0;
bool adapterForgotSetup(uint32_t now){
  const uint32_t good=lastGoodMs.load();
  if((good&&sampleAge(now,good)<SETUP_CHECK_MS)||sampleAge(now,setupCheckAt)<SETUP_CHECK_MS)return false;
  setupCheckAt=now;
  char buf[64];
  carLink.drain();
  if(!carLink.write("ATE0")||carLink.readToPrompt(buf,sizeof(buf),400)<0){absorbLateReply();return false;}
  if(!strstr(buf,"ATE0"))return false;
  Serial.println(F("obd: the adapter lost its setup; reconnecting"));
  carLink.disconnect();
  return true;
}

void keepUdsAlive() {
  if(!routedTx)return;
  ModuleSession &module=sessionFor(routedTx,routedRx);
  if(!module.open || sampleAge(millis(),module.lastUdsMs)<1500)return;
  const uint32_t started=millis();
  char buf[64];
  carLink.drain();
  writeDiagnostic("3E00",1);
  const int n=readDiagnostic(buf, sizeof(buf), 500);
  if(n<0){module.open=false;noteLinkFailure();}
  else if(strstr(buf,"7E00")==nullptr)module.open=false;
  module.lastUdsMs=millis();
  smart.chargeExternal(sampleAge(millis(),started));
}

// Only read fault memory after ten seconds stationary. One ECU per turn,
// at least twenty seconds apart, with all work charged to the same budget.
int faultOpportunity(uint32_t now) {
  Sample rpm={},speed={};
  const bool stationary=store.get(SIG_ENGINE_SPEED,rpm)&&rpm.validity==VALID&&
    store.get(SIG_VEHICLE_SPEED,speed)&&speed.validity==VALID&&
    sampleAge(now,rpm.atMs)<=2500&&sampleAge(now,speed.atMs)<=2500&&
    rpm.value>=0&&rpm.value<1100&&speed.value>=0&&speed.value<1;
  return faultMonitor.next(now,stationary);
}
// On the OBD task a fault read always takes the place of a grouped request.
// Neither parser keeps pointers into its reply after that turn.
char adapterReply[2048];
void serveFaultOpportunity(int index) {
  const auto &target=faultMonitor.get((uint8_t)index);
  const uint32_t started=millis();
  auto &faultWire=adapterReply;
  static FaultScan parsed;
  uint8_t error=1;
  if(routeTo(target.tx,target.rx)){
    carLink.drain();
    if(writeDiagnostic("1902FF")){
      const int n=readDiagnostic(faultWire,sizeof(faultWire),400);
      stats.requests++;windowRequests++;
      sessionFor(target.tx,target.rx).lastUdsMs=millis();
      if(n>=0){error=parseFaultReply(faultWire,parsed)?0:2;failedInARow=0;}
      else {stats.timeouts++;noteLinkFailure();}
    }else noteLinkFailure();
  }else noteLinkFailure();
  const uint32_t finished=millis();
  faultCosts[index].observe(sampleAge(finished,started));
  faultMonitor.result((uint8_t)index,finished,error?nullptr:&parsed,error);
  portENTER_CRITICAL(&faultMux);
  for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++)faultPublished[i]=faultMonitor.get(i);
  portEXIT_CRITICAL(&faultMux);
  smart.chargeExternal(sampleAge(finished,started));
}

void noteLatency(uint32_t ms) {
  if (ms > stats.latencyMaxMs) stats.latencyMaxMs = ms;
  latHist[ms/4 < 127 ? ms/4 : 127]++;
  latCount++;
  if (latCount) {
    uint32_t seen = 0;
    for (uint16_t i = 0; i < 128; i++) {
      seen += latHist[i];
      if (seen >= (latCount+1) / 2) { stats.latencyP50Ms = i*4; break; }
    }
  }
}

void rollWindow(uint32_t now) {
  portENTER_CRITICAL(&statsMux);publishedStats=stats;portEXIT_CRITICAL(&statsMux);
  const uint32_t elapsed = now - windowStart;
  if (elapsed < 2000) return;
  stats.reqPerS = windowRequests * 1000.0f / elapsed;
  stats.valuesPerS = windowValues * 1000.0f / elapsed;
  windowStart = now;
  windowRequests = 0;
  windowValues = 0;
}

uint8_t visibleIds(std::atomic<uint8_t> *source,const std::atomic<uint8_t> &publishedCount,uint8_t *out,uint8_t limit) {
  portENTER_CRITICAL(&visibleMux);
  uint8_t count=publishedCount.load();
  if(count>limit)count=limit;
  for(uint8_t i=0;i<count;i++)out[i]=source[i].load();
  portEXIT_CRITICAL(&visibleMux);
  return count;
}

void publishSmart(uint32_t now,bool online,const DriveContext &context,RecordingPhase phase=RECORD_CRUISE,bool grouped=false) {
  health.tick(now,store,online,context,activePriority.checks);
  SmartCaptureSnapshot next={};next.mode=online?1:0;
  next.screenShare=arbiter.screenShare();
  next.backgroundStatus=activePriority.background==BACKGROUND_OFF?0:
    !online||!arbiter.lastBackgroundAt()||sampleAge(now,arbiter.lastBackgroundAt())>6000?1:
    activePriority.background==BACKGROUND_LIGHT?2:3;
  for(uint8_t i=0;i<CHECK_COUNT;i++)next.checks[i]=health.get(i);
  uint8_t ids[GAUGE_VISIBLE_CAPACITY>PHONE_VISIBLE_CAPACITY?GAUGE_VISIBLE_CAPACITY:PHONE_VISIBLE_CAPACITY];
  const uint8_t glassN=visibleIds(glassIds,glassCount,ids,GAUGE_VISIBLE_CAPACITY);
  for(uint8_t i=0;i<glassN;i++)next.visible[next.visibleCount++]=ids[i];
  if(phoneConnected()&&(int32_t)(now-phoneExpires.load())<0){
    const uint8_t phoneN=visibleIds(phoneIds,phoneCount,ids,PHONE_VISIBLE_CAPACITY);
    for(uint8_t i=0;i<phoneN;i++){
      const uint8_t id=ids[i];bool seen=false;
      for(uint8_t j=0;j<next.visibleCount;j++)if(next.visible[j]==id)seen=true;
      if(!seen&&next.visibleCount<sizeof(next.visible))next.visible[next.visibleCount++]=id;
    }
  }
  next.displayCount=next.visibleCount;
  next.grouped=grouped;
  next.recordingPhase=phase;
  if(phoneConnected()&&(int32_t)(now-liteExpires.load())<0){
    const uint8_t count=visibleIds(liteIds,liteCount,ids,4);
    for(uint8_t i=0;i<count;i++){
      const uint8_t id=ids[i];bool seen=false;
      for(uint8_t j=0;j<next.visibleCount;j++)if(next.visible[j]==id)seen=true;
      if(!seen&&next.visibleCount<sizeof(next.visible))next.visible[next.visibleCount++]=id;
    }
  }
  if(sampleAge(now,rateAt)>=4000){
    const float seconds=sampleAge(now,rateAt)/1000.0f;
    for(uint8_t i=0;i<SIG_COUNT;i++){
      next.hz[i]=rateCounts[i]/seconds;rateCounts[i]=0;
    }
    rateAt=now;
  }else{
    portENTER_CRITICAL(&smartMux);
    for(uint8_t i=0;i<SIG_COUNT;i++)next.hz[i]=smartPublished.hz[i];
    portEXIT_CRITICAL(&smartMux);
  }
  if(sampleAge(now,gapWindowAt)>=30000){
    memset(recentGapMs,0,sizeof(recentGapMs));gapWindowAt=now;
  }
  for(uint8_t i=0;i<next.visibleCount;i++){
    const uint8_t id=next.visible[i];
    if(id>=SIG_COUNT||!lastValidAt[id])continue;
    next.hasValid[i]=true;
    next.ageMs[i]=sampleAge(now,lastValidAt[id]);
    next.gapMs[i]=recentGapMs[id]>next.ageMs[i]?recentGapMs[id]:next.ageMs[i];
  }
  portENTER_CRITICAL(&smartMux);smartPublished=next;portEXIT_CRITICAL(&smartMux);
}

// How one request ended. The caller owns scheduling; everything the store,
// the phone and the counters need is done here, identically for both lanes.
enum SendOutcome : uint8_t { SO_ROUTE, SO_SESSION, SO_WRITE, SO_TIMEOUT, SO_REPLY, SO_DATA };
struct Sent { SendOutcome outcome; bool usable; uint32_t atMs; };

// Everything an answer needs once it is here: decode, store, publish, count.
Sent takeReply(const BatchDef &batch,const char *buf,uint32_t atMs,uint32_t txMs) {
  ReplyBytes bytes;
  const ReplyKind kind = parseReply(buf, bytes);
  if (kind != RK_DATA) {
    if (kind == RK_TRUNCATED) {
      stats.truncated++;
      // A wrong CAN frame count is the only thing that does this, and the
      // counts are generated (or built by the proven twin in screen_lane.h),
      // so this should be zero forever. If it is not, it must be loud.
      Serial.printf("elm: TRUNCATED on %s (declared more than it sent)\n",
                    batch.request);
    } else if (kind == RK_ADAPTER_ERROR) {
      stats.adapterErrors++;
    }
    applyFailure(batch, validityForKind(kind), store, atMs, txMs);
    phonePublishBatch(batch.signals,batch.count,atMs);
    if(kind==RK_NRC)sessionFor(SIGNALS[batch.signals[0]].tx,SIGNALS[batch.signals[0]].rx).open=false;
    return {SO_REPLY,false,atMs};
  }

  stats.replies++;
  const uint8_t stored = applyReply(batch, bytes, store, atMs, txMs);
  const bool usable=batchUsable(batch,store);
  if(stored)lastGoodMs=atMs;
  for(uint8_t j=0;j<batch.count;j++){
    Sample sample={};
    const uint8_t id=batch.signals[j];
    if(store.get(id,sample)&&sample.validity==VALID&&sample.atMs==atMs){
      if(rateCounts[id]<65535)rateCounts[id]++;
      if(lastValidAt[id]){
        const uint32_t gap=sampleAge(atMs,lastValidAt[id]);
        if(gap>recentGapMs[id])recentGapMs[id]=gap;
      }
      lastValidAt[id]=atMs;
    }
  }
  stats.values += stored;
  windowValues += stored;
  // The phone gets the batch exactly as the car answered it: one timestamp,
  // the values that shared a reply. Flattening it per-sample would throw away
  // the simultaneity that makes a preset worth having.
  phonePublishBatch(batch.signals, batch.count, atMs);
  rollWindow(atMs);
  return {SO_DATA,usable,atMs};
}

Sent sendBatch(const BatchDef &batch) {
  const SignalDef &first=SIGNALS[batch.signals[0]];
  const bool isUds=first.type==MT_UDS22;
  const uint32_t requestStarted=millis();
  ModuleSession &module=sessionFor(first.tx,first.rx);
  if(!routeTo(first.tx,first.rx)){
    const uint32_t atMs=millis();
    applyFailure(batch,COMM_FAIL,store,atMs,requestStarted);
    phonePublishBatch(batch.signals,batch.count,atMs);
    noteLinkFailure();
    return {SO_ROUTE,false,atMs};
  }
  // Keep each ECU's session independent. Switching CAN target cannot make an
  // engine session count as a transmission session.
  if(isUds&&(!module.open||sampleAge(millis(),module.lastUdsMs)>3500)&&!openUdsSession(module)){
    const uint32_t atMs=millis();
    applyFailure(batch, NOT_AVAILABLE, store, atMs, requestStarted);
    phonePublishBatch(batch.signals,batch.count,atMs);
    return {SO_SESSION,false,atMs};
  }

  char buf[512];
  const uint32_t txMs = millis();
  carLink.drain();
  char directWire[48];const char *request=batch.request;
  if(directRouting&&!isUds){
    const size_t len=strlen(request);
    if(len<2||len>=sizeof(directWire))return {SO_WRITE,false,txMs};
    memcpy(directWire,request,len-1);directWire[len-1]=0;request=directWire;
  }
  if (!writeDiagnostic(request,directRouting&&!isUds?batch.frames:0)) {
    const uint32_t atMs=millis();
    applyFailure(batch, COMM_FAIL, store, atMs, txMs);
    phonePublishBatch(batch.signals,batch.count,atMs);
    noteLinkFailure();
    return {SO_WRITE,false,atMs};
  }

  // A generous ceiling: a real reply lands in 30-80 ms, so anything near this
  // is a fault, not slowness.
  const int n = readDiagnostic(buf, sizeof(buf), 400);
  const uint32_t atMs = millis();

  stats.requests++;
  windowRequests++;
  if(isUds)module.lastUdsMs=atMs;

  if (n < 0) {
    stats.timeouts++;
    applyFailure(batch, TIMEOUT, store, atMs, txMs);
    phonePublishBatch(batch.signals,batch.count,atMs);
    if(isUds)module.open=false;
    noteLinkFailure();
    return {SO_TIMEOUT,false,atMs};
  }
  failedInARow = 0;
  noteLatency(atMs - txMs);
  return takeReply(batch,buf,atMs,txMs);
}

void backgroundResult(int16_t i,const BatchDef &batch,bool wasSplit,const Sent &sent,uint32_t cost,const DriveContext &context) {
  auto &repair=recovery[(uint16_t)i];
  smart.result(i,sent.atMs,cost,sent.usable,context,nullptr,0,nullptr,0);
  if(sent.outcome==SO_SESSION)return;
  repair.result(sent.usable);
  if(sent.outcome==SO_REPLY){
    if(!wasSplit&&repair.split())Serial.printf("obd: batch recovery, individual PIDs for %s\n",smart.batch((uint16_t)i).request);
  }else if(sent.outcome==SO_DATA){
    if(wasSplit&&!repair.split())Serial.printf("obd: full batch restored %s\n",batch.request);
    else if(!wasSplit&&repair.split())Serial.printf("obd: batch recovery, individual PIDs for %s\n",batch.request);
  }
}

void serveBackground(int16_t i,const DriveContext &context) {
  char recoveryWire[48];
  auto &repair=recovery[(uint16_t)i];
  const bool wasSplit=repair.split();
  const BatchDef batch=repair.request(smart.batch((uint16_t)i),recoveryWire,sizeof(recoveryWire));
  const uint32_t requestStarted=millis();
  const Sent sent=sendBatch(batch);
  // Screen readings are the lane's job; the planner schedules capture only.
  backgroundCosts[i].observe(sampleAge(sent.atMs,requestStarted));
  backgroundResult(i,batch,wasSplit,sent,sampleAge(sent.atMs,requestStarted),context);
}

void laneResult(int8_t i,const Sent &sent,uint32_t started,bool toppedUp) {
  const auto &chunk=lane.chunk((uint8_t)i);
  bool usable=sent.usable;
  if(chunk.group&&chunk.count==1){
    Sample sample={};
    usable=usable&&store.get(chunk.ids[0],sample)&&sample.validity==VALID&&(int32_t)(sample.atMs-sent.atMs)>=0;
  }
  lane.result((uint8_t)i,started,sent.atMs,usable,toppedUp);
  lane.recordedReply((uint8_t)i,store,sent.atMs,usable);
}
void serveScreen(int8_t i,uint32_t now) {
  char wire[64];BatchDef batch={};bool toppedUp=false;
  // Gauges-first requests contain only selected readings and shared outputs;
  // optional identifiers must earn a separately budgeted background turn.
  const bool topUps=activePriority.background!=BACKGROUND_OFF&&activePriority.gauges>0;
  if(!lane.compose((uint8_t)i,store,now,batch,wire,sizeof(wire),toppedUp,topUps)){
    lane.result((uint8_t)i,now,now,false,false);
    return;
  }
  const uint32_t requestStarted=millis();
  const Sent sent=sendBatch(batch);
  screenCost.observe(sampleAge(sent.atMs,requestStarted));
  if(!sent.usable&&toppedUp&&sent.outcome==SO_REPLY)
    Serial.printf("obd: screen request refused with top-ups, resting them: %s\n",batch.request);
  laneResult(i,sent,requestStarted,toppedUp);
}

constexpr uint8_t LINE_PARTS=4;
struct LineRequest {
  BatchDef batch;char wire[64];
  int8_t chunk;int16_t background;bool split,ran;Sent sent;
};
LineRequest line[LINE_PARTS];
char lineText[250];
uint8_t lineCount=0;size_t lineUsed=0;

bool lineAdd(const BatchDef &batch,int8_t chunk,int16_t background,bool split,size_t room){
  const SignalDef &f=SIGNALS[batch.signals[0]];
  char *at=lineText+lineUsed;const char *join=lineCount?"|":"";
  int n;
  if(f.type==MT_UDS22)n=snprintf(at,sizeof(lineText)-lineUsed,"%s%s",join,batch.request);
  else n=snprintf(at,sizeof(lineText)-lineUsed,"%sSTPX H:%03X, D:%.*s, R:%u",join,(unsigned)f.tx,
                  (int)strlen(batch.request)-1,batch.request,(unsigned)batch.frames);
  if(n<=0||lineUsed+n>=room){*at=0;return false;}
  LineRequest &r=line[lineCount++];
  if(batch.request!=r.wire)snprintf(r.wire,sizeof(r.wire),"%s",batch.request);
  r.batch=batch;r.batch.request=r.wire;r.chunk=chunk;r.background=background;r.split=split;r.ran=false;
  lineUsed+=n;return true;
}
// Mode 22 needs its module awake. Opening one is an exchange of its own.
bool lineSession(const BatchDef &batch,Sent &sent){
  const SignalDef &f=SIGNALS[batch.signals[0]];
  if(f.type!=MT_UDS22)return true;
  ModuleSession &module=sessionFor(f.tx,f.rx);
  if(module.open&&sampleAge(millis(),module.lastUdsMs)<=3000)return true;
  const uint32_t started=millis();
  if(openUdsSession(module))return true;
  sent={SO_SESSION,false,(uint32_t)millis()};
  applyFailure(batch,NOT_AVAILABLE,store,sent.atMs,started);
  phonePublishBatch(batch.signals,batch.count,sent.atMs);
  return false;
}
bool lineChunk(int8_t i,uint32_t now,size_t room){
  char wire[64];BatchDef batch={};bool toppedUp=false;Sent sent={};
  if(!lane.compose((uint8_t)i,store,now,batch,wire,sizeof(wire),toppedUp,false)){lane.result((uint8_t)i,now,now,false,false);return false;}
  if(!lineSession(batch,sent)){lane.result((uint8_t)i,now,sent.atMs,false,false);return false;}
  return lineAdd(batch,i,-1,false,room);
}
bool lineBackground(uint32_t now,const DriveContext &plan,size_t room){
  for(uint16_t n=0;n<AUTO_BATCH_COUNT;n++){
    const int16_t i=smart.next(now,routedTx,plan,nullptr,0,nullptr,0);
    if(i<0)return false;
    char wire[48];auto &repair=recovery[(uint16_t)i];const bool split=repair.split();
    const BatchDef batch=repair.request(smart.batch((uint16_t)i),wire,sizeof(wire));
    if(batchFresh(batch,store,now,smart.period((uint16_t)i,plan,nullptr,0,nullptr,0))){smart.result(i,now,0,true,plan,nullptr,0,nullptr,0);continue;}
    Sent sent={};
    if(!lineSession(batch,sent)){smart.result(i,sent.atMs,sampleAge(sent.atMs,now),false,plan,nullptr,0,nullptr,0);continue;}
    smart.defer((uint16_t)i,now);        // not twice in one message
    return lineAdd(batch,-1,i,split,room);
  }
  return false;
}
void lineTrouble(){
  if(++lineFaults<3)return;
  // One at a time is always there to fall back on. Worth another try later.
  lineReady=false;lineTryAt=millis();
  Serial.println(F("obd: grouped replies did not add up; one at a time for a minute"));
}
// The answers come back together, each one read at its own moment. Bluetooth
// takes about this much of the whole; the rest is shared out evenly.
constexpr uint32_t LINE_AIR_MS=25;

// One message: what is due, and always the needles, last so they are newest.
// In a pull they go in twice. False when there was nothing to send.
bool serveLine(uint32_t now,const DriveContext &plan,bool pull,bool rest){
  auto &lineReply=adapterReply;
  const uint16_t mtu=Link::negotiatedMtu();
  size_t room=mtu>4?mtu-3:0;if(room>sizeof(lineText))room=sizeof(lineText);
  lineCount=0;lineUsed=0;lineText[0]=0;
  lane.lineBegin();
  const uint8_t slots=pull?4:3;
  const bool owed=rest&&sampleAge(now,arbiter.lastBackgroundAt())>=300;
  bool gave=false;
  for(uint8_t slot=0;slot<slots;slot++){
    const int8_t core=lane.lineCore(now);
    if(core>=0&&(slot==slots-1||(pull&&slot==1))){
      if(!lineCount||line[lineCount-1].chunk!=core)lineChunk(core,now,room);
      continue;
    }
    // Leave space for the needles at the end.
    const size_t left=core>=0&&room>50?room-50:room;
    if(owed&&!gave){gave=true;if(lineBackground(now,plan,left))continue;}
    const int8_t i=lane.lineNext(now);
    if(i>=0)lineChunk(i,now,left);
    else if(rest)lineBackground(now,plan,left);
  }
  lane.lineBegin();
  if(!lineReady||!carLink.isReady())return true;    // opening a session lost the link
  if(!lineCount)return false;
  const uint32_t txMs=millis();
  carLink.drain();
  int n=-1;const bool written=carLink.write(lineText);
  if(written)n=carLink.readToPrompt(lineReply,sizeof(lineReply),400+60u*lineCount);
  const uint32_t atMs=millis(),took=sampleAge(atMs,txMs);
  if(n<0){
    if(written)stats.timeouts++;
    for(uint8_t i=0;i<lineCount;i++){
      LineRequest &r=line[i];r.ran=true;r.sent={written?SO_TIMEOUT:SO_WRITE,false,atMs};
      applyFailure(r.batch,written?TIMEOUT:COMM_FAIL,store,atMs,txMs);
      phonePublishBatch(r.batch.signals,r.batch.count,atMs);
      const SignalDef &f=SIGNALS[r.batch.signals[0]];
      if(f.type==MT_UDS22)sessionFor(f.tx,f.rx).open=false;
    }
    lineTrouble();
    // A full BLE queue can reject a write before the CX sees it. On the
    // switch to single requests, give the queue time to clear and check the
    // CX once, whether the last group went out or not. The failed readings
    // stay failed. Only a clean, echo-free reply can keep this connection.
    bool responsive=false;
    if(!lineReady&&carLink.isReady()&&failedInARow+1>=FAILS_BEFORE_RECONNECT){
      absorbLateReply();
      char answer[32];
      const int n=carLink.isReady()&&carLink.write("ATE0")?
                  carLink.readToPrompt(answer,sizeof(answer),400):-1;
      if(n>=2){
        const char *at=answer+strspn(answer," \r\n\t");
        responsive=!strncmp(at,"OK",2)&&at+2+strspn(at+2," \r\n\t")==answer+n;
      }
    }
    if(responsive)failedInARow=0;
    else noteLinkFailure();
  }else{
    failedInARow=0;noteLatency(took);
    const uint32_t each=took>LINE_AIR_MS?(took-LINE_AIR_MS)/lineCount:0;
    char *at=lineReply;bool whole=true;
    for(uint8_t i=0;i<lineCount;i++){
      // The adapter stops at the first error. What it never sent is still due.
      if(!at){whole=false;break;}
      LineRequest &r=line[i];char *bar=strchr(at,'|');if(bar)*bar=0;
      const SignalDef &f=SIGNALS[r.batch.signals[0]];
      const uint32_t done=atMs-each*(lineCount-1-i),asked=i?done-each:txMs;
      stats.requests++;windowRequests++;r.ran=true;
      if(f.type==MT_UDS22)sessionFor(f.tx,f.rx).lastUdsMs=atMs;
      if(normalizeCanReply(at,strlen(at)+1,f.rx))r.sent=takeReply(r.batch,at,done,asked);
      else{
        whole=false;stats.adapterErrors++;r.sent={SO_REPLY,false,done};
        applyFailure(r.batch,ADAPTER_ERROR,store,done,asked);
        phonePublishBatch(r.batch.signals,r.batch.count,done);
      }
      at=bar?bar+1:nullptr;
    }
    if(at)whole=false;
    if(whole)lineFaults=0;else lineTrouble();
  }
  const uint32_t share=took/lineCount;
  for(uint8_t i=0;i<lineCount;i++)if(line[i].background>=0&&line[i].ran){
    backgroundResult(line[i].background,line[i].batch,line[i].split,line[i].sent,share,plan);
    arbiter.charge(false,share,atMs);
  }
  // A result can take a refused group apart, which moves the ones after it:
  // go from the last group to the first. The needles count once.
  for(int k=LANE_MAX_CHUNKS-1;k>=0;k--)for(int i=lineCount-1;i>=0;i--)if(line[i].chunk==k&&line[i].ran){
    laneResult((int8_t)k,line[i].sent,txMs,false);arbiter.charge(true,share,atMs);break;
  }
  return true;
}

void serveLite(int8_t i,uint32_t now) {
  char wire[64];BatchDef batch={};bool toppedUp=false;
  if(!liteLane.compose((uint8_t)i,store,now,batch,wire,sizeof(wire),toppedUp,false)){
    liteLane.result((uint8_t)i,now,now,false,false);
    return;
  }
  const uint32_t started=millis();
  const Sent sent=sendBatch(batch);
  liteCosts[(uint8_t)i].observe(sampleAge(sent.atMs,started));
  liteLane.result((uint8_t)i,started,sent.atMs,sent.usable,false);
}

uint32_t fastScreenAge(const uint8_t *glass,uint8_t count,uint32_t now){
  uint32_t age=0;
  for(uint8_t i=0;i<count;i++){
    const uint8_t id=glass[i];if(id>=SIG_COUNT||SIGNALS[id].tier!=T_FAST)continue;
    if(!lastValidAt[id])return screenGapBudgetMs(activePriority);
    const uint32_t a=sampleAge(now,lastValidAt[id]);if(a>age)age=a;
  }
  return age;
}
uint32_t projectedBackgroundCost(int16_t batch,int fault){
  const uint16_t tx=fault>=0?faultMonitor.get((uint8_t)fault).tx:
    batch>=0?SIGNALS[smart.batch((uint16_t)batch).signals[0]].tx:routedTx;
  const uint16_t rx=fault>=0?faultMonitor.get((uint8_t)fault).rx:
    batch>=0?SIGNALS[smart.batch((uint16_t)batch).signals[0]].rx:routedRx;
  uint32_t cost=fault>=0?faultCosts[fault].ms:batch>=0?backgroundCosts[batch].ms:90;
  if(fault>=0&&cost<220)cost=220;
  if(!directRouting&&(tx!=routedTx||rx!=routedRx))cost+=(uint32_t)(routeCostMs*2); // there and back
  if(batch>=0&&SIGNALS[smart.batch((uint16_t)batch).signals[0]].type==MT_UDS22){
    const ModuleSession &m=sessionFor(tx,rx);
    if(!m.open||sampleAge(millis(),m.lastUdsMs)>3500)cost+=120;
  }
  // Include the next physical screen reply, not just the background turn.
  return cost+screenCost.ms;
}

uint32_t projectedLiteCost(int8_t i){
  const LaneChunk &chunk=liteLane.chunk((uint8_t)i);
  const SignalDef &signal=SIGNALS[chunk.ids[0]];
  uint32_t cost=liteCosts[(uint8_t)i].ms;
  if(!directRouting&&(signal.tx!=routedTx||signal.rx!=routedRx))cost+=(uint32_t)(routeCostMs*2);
  if(signal.type==MT_UDS22){
    const ModuleSession &m=sessionFor(signal.tx,signal.rx);
    if(!m.open||sampleAge(millis(),m.lastUdsMs)>3500)cost+=120;
  }
  return cost+screenCost.ms;
}

void serveOnce() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&priorityMux);
  if(priorityDirty){activePriority=automaticPolling();activeLogging=requestedLogging;
    activePriorityRevision=requestedPriorityRevision;priorityDirty=false;}
  portEXIT_CRITICAL(&priorityMux);
  // Asking for more at once leaves time for the whole list, more often.
  smart.setBackground(lineReady?uint8_t(BACKGROUND_THOROUGH):activePriority.background);
  smart.setHealthPreference(activePriority.health!=0);
  rollWindow(now);
  const DriveContext raw=readDriveContext(store,now);
  const DriveContext context=modes.update(raw,now);
  const bool pull=recordingDemand.update(store,now);
  float coolant=0;
  const bool warming=raw.running&&contextValue(store,SIG_COOLANT_TEMP,now,coolant)&&coolant<70;
  const RecordingPhase phase=pull?RECORD_PULL:warming?RECORD_WARMUP:
    context.warmIdle&&raw.warmIdle?RECORD_IDLE:RECORD_CRUISE;
  uint8_t glass[GAUGE_VISIBLE_CAPACITY],phone[PHONE_VISIBLE_CAPACITY],lite[LITE_READINGS];
  const uint8_t glassN=visibleIds(glassIds,glassCount,glass,GAUGE_VISIBLE_CAPACITY);
  const uint8_t phoneN=phoneConnected()&&(int32_t)(now-phoneExpires.load())<0?
    visibleIds(phoneIds,phoneCount,phone,PHONE_VISIBLE_CAPACITY):0;
  const uint8_t liteN=phoneConnected()&&(int32_t)(now-liteExpires.load())<0?
    visibleIds(liteIds,liteCount,lite,LITE_READINGS):0;
  liteLane.setVisible(nullptr,0,lite,liteN,now,PHONE_SAME,false,false);
  publishSmart(now,obdLinkReady(),context,phase,lineReady&&!liteN);
  if(!liteN)liteTurns=0;
  lane.setSingle(!lineReady||liteN);
  lane.setVisible(glass,glassN,phone,phoneN,now,activePriority.phone,true,true,true,
                  AUDOBD_TOUCH?STEADY_ALL:STEADY_OFF,activeLogging);
  lane.setPhase(phase,now);
  // In a pull nothing else is asked for, unless it turns out to be a long climb.
  const bool rest=!pull||recordingDemand.longHaul(now);
  // Automatic faults compete for a background turn like every other request.
  int fault=automaticFaultsEnabled(activePriority)&&rest?
    faultOpportunity(now):faultMonitor.next(now,false);
  // Resting checks no longer accelerate their readings.
  const DriveContext plan=health.planning(context,now,activePriority.checks);
  if(!lineReady&&lineKnown&&directRouting&&sampleAge(now,lineTryAt)>=60000)beginLines();
  // A fault read goes alone, and takes the turn the rest of the list would have.
  const bool faultTurn=fault>=0&&sampleAge(now,arbiter.lastBackgroundAt())>=backgroundIntervalMs(activePriority);
  if(lineReady&&!liteN){
    if(faultTurn){
      const uint32_t started=millis();serveFaultOpportunity(fault);
      arbiter.charge(false,sampleAge(millis(),started),millis());return;
    }
    if(serveLine(now,plan,pull,rest&&fault<0))return;
  }
  const int8_t li=lane.next(now);
  const int8_t liteIndex=liteLane.next(now);
  int16_t bi=rest?smart.next(now,routedTx,plan,nullptr,0,nullptr,0):-1;
  const uint32_t fastAge=fastScreenAge(glass,glassN,now);
  if(li>=0&&!arbiter.owed(now,activePriority)){
    // An expensive overdue module must not hide cheaper engine work behind it.
    if(fault>=0&&fastAge+projectedBackgroundCost(-1,fault)>screenGapBudgetMs(activePriority))fault=-1;
    for(uint16_t n=0;bi>=0&&n<AUTO_BATCH_COUNT;n++){
      const uint32_t cost=projectedBackgroundCost(bi,-1),room=screenGapBudgetMs(activePriority);
      // One that can never fit waits for its owed turn; put off, it never came.
      if(fastAge+cost<=room||cost>room)break;
      smart.defer((uint16_t)bi,now);
      bi=smart.next(now,routedTx,plan,nullptr,0,nullptr,0);
    }
  }
  bool liteTurn=liteIndex>=0&&(liteTurns<1||(bi<0&&fault<0));
  if(liteTurn&&li>=0&&!arbiter.owed(now,activePriority)&&
     fastAge+projectedLiteCost(liteIndex)>screenGapBudgetMs(activePriority))liteTurn=false;
  const bool backgroundDue=liteTurn||bi>=0||fault>=0;
  const uint32_t cost=liteTurn?projectedLiteCost(liteIndex):projectedBackgroundCost(bi,fault);
  if(li<0&&backgroundDue){
    const uint32_t wait=lane.untilDue(now);
    // Between recording requests, use spare link time for the full rotation.
    if(wait<=LANE_HOLD_MS){
      vTaskDelay(pdMS_TO_TICKS(wait?wait:1));return;
    }
  }
  if (li < 0 && !backgroundDue) {
    keepUdsAlive();
    vTaskDelay(1);
    return;
  }
  // The arbiter, not the planner's credit, divides the link between them.
  PollingPriority arbitration=activePriority;
  if(liteTurn&&arbitration.background==BACKGROUND_OFF)arbitration.background=BACKGROUND_LIGHT;
  const bool priorityTurn=li>=0&&
    (lane.chunk((uint8_t)li).group==RG_CORE||lane.pairedTurn((uint8_t)li,now));
  const bool screen=arbiter.chooseScreen(li>=0,backgroundDue,now,
    fastAge,cost,arbitration,liteN?500:0,priorityTurn);
  if(!screen&&!liteTurn&&fault<0&&bi>=0&&batchFresh(smart.batch((uint16_t)bi),store,now,smart.period((uint16_t)bi,plan,nullptr,0,nullptr,0))){
    smart.result(bi,now,0,true,plan,nullptr,0,nullptr,0);
    return;
  }
  const uint32_t started=millis();
  if(screen)serveScreen(li,now);
  else if(liteTurn){serveLite(liteIndex,now);if(liteTurns<1)liteTurns++;}
  else if(fault>=0)serveFaultOpportunity(fault);
  else serveBackground(bi,plan);
  if(!screen&&!liteTurn)liteTurns=0;
  arbiter.charge(screen,sampleAge(millis(),started),millis());
}

void obdTask(void *) {
  store.begin();
  for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++)faultPublished[i]=faultMonitor.get(i);
  sched.begin(wantPreset, millis());
  smart.begin(millis());
  health.begin(millis());
  rateAt=millis();
  windowStart = millis();

  if (!carLink.begin()) {
    Serial.println(F("obd: BLE would not start; task idle"));
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
  }

  uint32_t nextAttempt = 0;
  for (;;) {
    if (forgetWanted.exchange(false)) {
      carLink.disconnect();
      carLink.forgetBond();
      nextAttempt = 0;
    }
    if (redialWanted.exchange(false)) {
      carLink.disconnect();
      nextAttempt = 0;
    }
    if (scanWanted.exchange(false)) {
      // Blocks this task for the scan: car data pauses for four seconds.
      scanState = 1;
      AdapterSeen found[ADAPTER_SEEN_MAX];
      const uint8_t n = carLink.scan(4, found, ADAPTER_SEEN_MAX);
      portENTER_CRITICAL(&seenMux);
      memcpy(adapterSeen, found, sizeof(adapterSeen));
      seenCount = n;
      portEXIT_CRITICAL(&seenMux);
      scanAt = millis();
      scanState = 2;
    }
    if (presetDirty.exchange(false)) {
      sched.setPreset(wantPreset, millis());
      // Legacy profile setting remains readable. Automatic capture has its
      // own deadline policy and does not drop a running check on this change.
    }

    rollWindow(millis());
    if (!carLink.isReady()) {
      faultMonitor.next(millis(),false);
      for(auto &m:modules)m.open=false;
      routedTx=routedRx=0;lastGoodMs=0;
      publishSmart(millis(),false,readDriveContext(store,millis()));
      if (!carLink.adapter() || (int32_t)(millis() - nextAttempt) < 0) {
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      failedInARow = 0;
      bootObdStage(1);
      const bool linked = carLink.connect();
      bootObdStage(2);
      const bool setup = linked && runSetup();
      if (linked && !setup) carLink.noteSetupFailed();
      if (setup) {
        phoneHold(false);
        for(auto &m:modules){m.open=false;m.retryAt=0;m.lastUdsMs=0;}
        lane.reset();liteLane.reset();
        recordingDemand=RecordingDemand{};
        smart.begin(millis());
        for(auto &r:recovery)r.reset();
        carLink.resetServiceStats();
        setupCheckAt=millis();
      } else {
        carLink.disconnect();
        if(linked)phoneHold(false);
        // Not heard: listen again soon. Heard and failed: let it settle.
        nextAttempt = millis() + (linked ? 3000 : 500);
      }
      continue;
    }

    bootObdStage(3);if(!adapterForgotSetup(millis()))serveOnce();bootObdStage(0);
  }
}

}  // namespace

void obdStart(uint8_t presetIndex) {
  wantPreset = presetIndex;
  // Core 0, beside the BLE stack. Core 1 belongs to the display, and nothing
  // about rendering may ever gate the car link again.
  xTaskCreatePinnedToCore(obdTask, "obd", 8192, nullptr, 3, &obdTaskHandle, 0);
}
uint32_t obdStackFree() { return obdTaskHandle ? uxTaskGetStackHighWaterMark(obdTaskHandle) : 0; }

void obdSetPreset(uint8_t presetIndex) {
  if (presetIndex >= PRESET_COUNT) return;
  wantPreset = presetIndex;
  presetDirty = true;
}

void obdSetPollingPriority(const PollingPriority &priority,uint32_t revision,const LoggingPlan &logging){
  if(!pollingPriorityValid(priority)||!logging.valid())return;
  portENTER_CRITICAL(&priorityMux);
  requestedPriority=priority;requestedLogging=logging;requestedPriorityRevision=revision;priorityDirty=true;
  portEXIT_CRITICAL(&priorityMux);
}
void obdPollingApplied(PollingPriority &priority,uint32_t &revision){
  portENTER_CRITICAL(&priorityMux);
  priority=activePriority;revision=activePriorityRevision;
  portEXIT_CRITICAL(&priorityMux);
}

uint8_t obdPreset() { return wantPreset; }

void obdStats(LinkStats &out) { portENTER_CRITICAL(&statsMux);out = publishedStats;portEXIT_CRITICAL(&statsMux); }

const Schedule &obdSchedule() { return sched; }

void obdAdapterReport(AdapterReport &out) {
  out = {};
  if (carLink.adapter()) adapterFormat(carLink.adapter(), out.address);
  else out.address[0] = 0;
  out.connected = carLink.isReady();
  out.bonded = carLink.bonded();
  out.fail = carLink.lastFail();
  out.authReason = carLink.lastAuthReason();
  out.failures = carLink.failures();
  out.noPrompt = noPromptReconnects;
  const uint32_t failAt = carLink.lastFailAt();
  out.failAgoMs = failAt ? (sampleAge(millis(), failAt) ? sampleAge(millis(), failAt) : 1u) : 0;
  out.scan = scanState;
  out.scanAgoMs = scanAt ? sampleAge(millis(), scanAt) : 0;
  portENTER_CRITICAL(&seenMux);
  out.seenCount = seenCount;
  memcpy(out.seen, adapterSeen, sizeof(out.seen));
  portEXIT_CRITICAL(&seenMux);
}

void obdAdapterScan() {
  if (scanState != 1) { scanState = 1; scanWanted = true; }
}

bool obdAdapterSelect(const char *address, const char *&why) {
  uint64_t mac = 0;
  if (!adapterParse(address, mac)) { why = "Not a Bluetooth address"; return false; }
  if (!carLink.setAdapter(mac)) { why = "The gauge could not save the adapter"; return false; }
  redialWanted = true;
  return true;
}

void obdAdapterPairAgain() { forgetWanted = true; }

bool obdLinkReady() {
  const uint32_t at=lastGoodMs.load();
  return carLink.isReady()&&at!=0&&sampleAge(millis(),at)<5000;
}
float obdScreenShare() {
  portENTER_CRITICAL(&smartMux);const float share=smartPublished.screenShare;portEXIT_CRITICAL(&smartMux);
  return share;
}
void obdSmartSnapshot(SmartCaptureSnapshot &out) {
  portENTER_CRITICAL(&smartMux);out=smartPublished;portEXIT_CRITICAL(&smartMux);
}
void obdSetGlassVisible(const uint8_t *ids,uint8_t count) {
  if(count>GAUGE_VISIBLE_CAPACITY)count=GAUGE_VISIBLE_CAPACITY;
  // Publishing is all-or-nothing: the other core must never see an empty
  // intermediate list and reset every chunk's due time during a redraw.
  portENTER_CRITICAL(&visibleMux);
  for(uint8_t i=0;i<count;i++)glassIds[i]=ids[i];
  glassCount=count;
  portEXIT_CRITICAL(&visibleMux);
}
bool obdSetPhoneVisible(const uint8_t *ids,uint8_t count,bool active) {
  if(!active){portENTER_CRITICAL(&visibleMux);phoneCount=0;phoneExpires=0;portEXIT_CRITICAL(&visibleMux);return true;}
  if(!phoneConnected()||count>PHONE_VISIBLE_CAPACITY)return false;
  for(uint8_t i=0;i<count;i++){
    if(ids[i]>=SIG_COUNT||!SIGNALS[ids[i]].gaugeOk)return false;
    for(uint8_t j=0;j<i;j++)if(ids[j]==ids[i])return false;
  }
  portENTER_CRITICAL(&visibleMux);
  for(uint8_t i=0;i<count;i++)phoneIds[i]=ids[i];
  phoneExpires=millis()+6000;
  phoneCount=count;
  portEXIT_CRITICAL(&visibleMux);
  return true;
}
bool obdSetLiteDesired(const uint8_t *ids,uint8_t count,bool active) {
  if(!active){portENTER_CRITICAL(&visibleMux);liteCount=0;liteExpires=0;portEXIT_CRITICAL(&visibleMux);return true;}
  if(!phoneConnected()||count>LITE_READINGS||count==0)return false;
  for(uint8_t i=0;i<count;i++){
    if(ids[i]>=SIG_COUNT||!SIGNALS[ids[i]].gaugeOk||!SIGNALS[ids[i]].capture)return false;
    for(uint8_t j=0;j<i;j++)if(ids[j]==ids[i])return false;
  }
  portENTER_CRITICAL(&visibleMux);
  for(uint8_t i=0;i<count;i++)liteIds[i]=ids[i];
  liteExpires=millis()+6000;
  liteCount=count;
  portEXIT_CRITICAL(&visibleMux);
  return true;
}

void obdFaultSnapshot(FaultModuleSnapshot *out) {
  portENTER_CRITICAL(&faultMux);
  for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++)out[i]=faultPublished[i];
  portEXIT_CRITICAL(&faultMux);
}
