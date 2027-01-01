// Execute the production OBD service loop with a scripted transport. This
// tests routing, failure publication and retry bounds, not physical BLE.
#include <vector>
#include <string>
#include <deque>
#include <thread>
#include <cstdio>
#include "obd.cpp"
#include "offline_policy.h"
Store store;
void bootObdStage(uint32_t){}
Link carLink;
static bool linkReady=true,writeOK=true,phoneReady=true;
static int disconnects=0,checks=0,failures=0;
static std::vector<std::string> writes;
static std::deque<std::string> replies;
static std::vector<uint32_t> readLimits;
struct Publication { std::vector<uint8_t> ids; std::vector<Sample> samples;uint32_t at; };
static std::vector<Publication> publications;
bool Link::begin(){return true;}
uint64_t hostAdapter=0;int forgets=0,setupFailures=0;
void Link::loadAdapter(){}
uint64_t Link::adapter()const{return hostAdapter;}
bool Link::setAdapter(uint64_t mac){hostAdapter=mac;return true;}
bool Link::bonded()const{return true;}
void Link::forgetBond(){forgets++;}
void Link::noteSetupFailed(){setupFailures++;}
uint8_t Link::scan(uint32_t,AdapterSeen *,uint8_t){return 0;}
bool Link::connect(){linkReady=true;return true;}
void Link::disconnect(){linkReady=false;disconnects++;}
bool Link::isReady()const{return linkReady;}
bool Link::write(const char *s){writes.emplace_back(s);return writeOK;}
void Link::drain(){}
void Link::resetServiceStats(){}
uint16_t Link::negotiatedMtu(){return 247;}
int Link::readToPrompt(char *out,size_t cap,uint32_t timeout){
 readLimits.push_back(timeout);
 if(replies.empty()){out[0]=0;fakeNow+=timeout;return -1;}
 auto s=replies.front();replies.pop_front();fakeNow+=50;
 snprintf(out,cap,"%s",s.c_str());return (int)s.size();
}
void phonePublishBatch(const uint8_t *ids,uint8_t count,uint32_t at){
 Publication p;p.at=at;
 for(uint8_t i=0;i<count;i++){Sample s;store.get(ids[i],s);p.ids.push_back(ids[i]);p.samples.push_back(s);}
 publications.push_back(p);
}
bool phoneConnected(){return phoneReady;}
bool phoneHold(bool){return true;}
static bool subscribed=true;
bool phoneStreamReady(){return phoneReady&&subscribed;}
static void check(bool ok,const char *name){checks++;if(!ok){failures++;std::printf("FAIL: %s\n",name);}}
static void reset(){
 fakeNow=1000;store.begin();sched.begin(0,fakeNow);smart.begin(fakeNow);health.begin(fakeNow);
 directRouting=false;directRejected=true;lineReady=lineKnown=false;
 lane=ScreenLane{};arbiter=LaneArbiter{};screenCost=RequestCost{};
 recordingDemand=RecordingDemand{};subscribed=true;
 for(auto &cost:backgroundCosts)cost=RequestCost{};
 for(auto &cost:faultCosts)cost=RequestCost{};
 for(auto &r:recovery)r.reset();for(auto &m:modules)m={};
 writes.clear();replies.clear();readLimits.clear();publications.clear();
 linkReady=writeOK=phoneReady=true;disconnects=0;failedInARow=0;lastGoodMs=0;
 routedTx=0x7E0;routedRx=0x7E8;glassCount=phoneCount=0;phoneExpires=0;
}
// Exercise this batch's decoder/recovery independently of lane scheduling.
static void primaryTurn(const char *reply){smart.begin(fakeNow);replies.emplace_back(reply);serveBackground(0,DriveContext{});}
int main(){
 reset();for(const char *cmd:SETUP){(void)cmd;replies.emplace_back("OK");}
 for(int i=0;i<8;i++)replies.emplace_back("OK"); // direct routing, tried on every connection
 {
  uint64_t mac=0;char text[18];
  check(adapterParse("02:00:00:00:00:Ab",mac)&&mac==0x0200000000abull,"adapter address parses either case");
  adapterFormat(mac,text);check(!strcmp(text,"02:00:00:00:00:ab"),"adapter address prints back exactly");
  check(!adapterParse("02:00:00:00:00",mac)&&!adapterParse("02-00-00-00-00-ab",mac)&&!adapterParse("00:00:00:00:00:00",mac),"malformed and empty adapter addresses rejected");
  const char *why=nullptr;
  check(!obdAdapterSelect("00:00:00:00:00:00",why)&&why,"an empty address cannot be chosen");
  check(obdAdapterSelect("02:00:00:00:00:cd",why)&&hostAdapter==0x0200000000cdull,"a chosen adapter is stored");
  AdapterReport report;obdAdapterReport(report);
  check(!strcmp(report.address,"02:00:00:00:00:cd"),"the report names the stored adapter");
 }
 replies.emplace_back("?");
 check(runSetup()&&directRouting&&!lineReady,"production adapter setup completes, direct routing retried despite an earlier fallback");
 bool filter=false,header=false,timeout=false;
 for(const auto &s:writes){filter|=s=="ATCRA7E8";header|=s=="ATSH7E0";timeout|=s=="ATST0F";}
 check(filter&&header&&timeout,"engine response filtering and proven timeout sent to adapter");

 reset();primaryTurn("garbled");primaryTurn("garbled");
 check(recovery[0].split(),"production repeated bad batch enables individual recovery");
 check(publications.size()==2&&publications[0].samples[0].validity==ADAPTER_ERROR,"bad batches published with original failure quality");
 primaryTurn("410C1F40");
 check(writes.back()=="010C1","production fallback actually sends one correctly framed PID");
 const auto &p=publications.back();
 check(p.ids.size()==1&&p.ids[0]==SIG_ENGINE_SPEED&&p.samples[0].validity==VALID&&p.samples[0].value==2000,"phone receives only actual recovered RPM with real value");
 check(p.at==p.samples[0].atMs&&p.samples[0].txMs<p.at,"recording retains request and receive timestamps");
 Sample speed;store.get(SIG_VEHICLE_SPEED,speed);
 check(speed.validity==ADAPTER_ERROR,"single recovery cannot mark unqueried signals valid");

 reset();replies={"7F107F"};
 ModuleSession &engine=sessionFor(0x7E0,0x7E8);
 check(!openUdsSession(engine),"refused engine session is unavailable");
 const auto n=writes.size();fakeNow+=1000;
 check(!openUdsSession(engine)&&writes.size()==n,"refused optional UDS session respects retry backoff");
 check(readLimits.size()==1&&readLimits[0]==400,"UDS setup is bounded per target");
 fakeNow=12000;replies={"5003"};
 check(openUdsSession(engine),"engine UDS session recovers on later success");
 ModuleSession &trans=sessionFor(0x7E1,0x7E9);
 replies={"OK","OK","5003"};
 check(openUdsSession(trans)&&trans.open&&engine.open,"transmission session opens independently");
 check(routedTx==0x7E1&&routedRx==0x7E9,"transmission route switches request and response IDs");

 reset();smart.begin(fakeNow);
 ModuleSession &alive=sessionFor(0x7E0,0x7E8);alive.open=true;alive.lastUdsMs=fakeNow-1600;
 replies={"7E00"};const float beforeKeepalive=smart.budgetCreditMs();
 keepUdsAlive();
 check(writes.back()=="3E00"&&alive.open,"extended engine session gets a tester present");
 check(beforeKeepalive-smart.budgetCreditMs()==50.0f,"keepalive wall cost debits polling budget");

 reset();
 const uint8_t promoted[]={SIG_ENGINE_SPEED,SIG_FUEL_RAIL_PRESSURE};
 check(obdSetPhoneVisible(promoted,2,true)&&phoneCount==2&&phoneExpires==fakeNow+6000,
       "two phone readings are promoted only with a fresh heartbeat");
 const uint8_t tooMany[]={SIG_ENGINE_SPEED,SIG_FUEL_RAIL_PRESSURE,SIG_VEHICLE_SPEED};
 check(!obdSetPhoneVisible(tooMany,3,true),"phone cannot consume more than two priority slots");
 fakeNow+=6001;publishSmart(fakeNow,true,DriveContext{});
 SmartCaptureSnapshot snapshot={};obdSmartSnapshot(snapshot);
 check(snapshot.visibleCount==0,"expired phone heartbeat removes its priority");
 check(obdSetPhoneVisible(promoted,2,false)&&phoneCount==0,"screen exit clears phone priority");

 reset();writeOK=false;
 for(int i=0;i<3;i++){primaryTurn("");}
 check(disconnects==1,"three failed writes trigger reconnect instead of an endless dead link");
 check(publications.size()==3&&publications.back().samples[0].validity==COMM_FAIL,"failed writes remain failed in phone stream");

 reset();lastGoodMs=1020;
 check(obdLinkReady(),"measurement arriving after a reader clock cannot flicker connection off");
 fakeNow=6021;check(!obdLinkReady(),"real sustained loss still removes live status");
 {
  // Whatever an older app or a saved setting asks for, the drive is recorded.
  for(uint8_t mode=0;mode<=POLL_CUSTOM;mode++){
   reset();PollingPriority asked=defaultPollingPriority();asked.mode=mode;
   if(mode==POLL_CUSTOM){asked.background=BACKGROUND_OFF;asked.checks=0;asked.phone=PHONE_EXISTING;}
   const uint8_t thermal[]={SIG_COOLANT_TEMP,SIG_OIL_TEMP};
   subscribed=mode%2;                    // with or without a phone
   obdSetPollingPriority(asked,16+mode);obdSetGlassVisible(thermal,2);
   replies={"410C1F400D32491A70020000102000000000000E903480008000"};
   serveOnce();
   check(writes.size()==1&&!strncmp(writes[0].c_str(),"010C0D49700E34",14),"every drive starts with the shared engine request, whatever is chosen");
   PollingPriority applied={};uint32_t revision=0;obdPollingApplied(applied,revision);
   check(revision==uint32_t(16+mode)&&applied.background!=BACKGROUND_OFF&&applied.checks==0x1f,"a choice is confirmed and changes nothing");
  }
  reset();obdSetPollingPriority(defaultPollingPriority(),30);
  const uint8_t thermal[]={SIG_COOLANT_TEMP,SIG_OIL_TEMP};obdSetGlassVisible(thermal,2);
  const char *six="410C1F400D32491A70020000102000000000000E903480008000";
  replies={six};serveOnce();
  check(publications.size()==1&&publications[0].ids.size()==6&&
        publications[0].samples[0].value==2000&&publications[0].samples[1].value==50,
        "one shared reply reaches the phone with RPM and speed");
  for(const auto &sample:publications.front().samples)
    check(sample.validity==VALID&&sample.atMs==1050&&sample.txMs==1000,"all six measurements share real request and reply times");
  const uint8_t changed[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A};
  obdSetGlassVisible(changed,2);fakeNow+=100;replies={six};serveOnce();
  check(!strncmp(writes.back().c_str(),"010C0D49700E34",14)&&lane.chunk(0).period==40,
        "screen change keeps shared capture and accelerates the selected fast channel");
  // Consecutive missing boost replies must not break valid RPM and speed.
  for(int j=0;j<2;j++){replies={"410C1F400D32491A0E903480008000"};serveScreen(0,fakeNow);}
  int alone=-1;for(uint8_t i=0;i<lane.chunkCount();i++)if(lane.chunk(i).isolated)alone=i;
  check(lane.chunk(0).count==5&&alone>=0&&lane.chunk(uint8_t(alone)).ids[0]==SIG_BOOST_ACTUAL_A,
        "persistent partial replies retain five working PIDs and isolate the omitted one");
  replies={"NO DATA"};serveScreen(int8_t(alone),fakeNow);
  check(!strncmp(writes.back().c_str(),"0170",4)&&lane.chunk(uint8_t(alone)).failures==1&&lane.chunk(uint8_t(alone)).due>fakeNow,
        "isolated PID retries independently with backoff");
 }
 // A refused PID must not hold the rest of its request hostage.
 reset();obdSetPollingPriority(defaultPollingPriority(),18);
 const uint8_t refusedGroup[]={SIG_ENGINE_SPEED,SIG_COOLANT_TEMP};
 obdSetGlassVisible(refusedGroup,2);
 replies={"NO DATA"};serveOnce();lane.result(0,fakeNow,fakeNow,false,false);
 int rpmAlone=-1;for(uint8_t i=0;i<lane.chunkCount();i++)if(lane.chunk(i).ids[0]==SIG_ENGINE_SPEED)rpmAlone=i;
 replies={"410C1F40"};if(rpmAlone>=0)serveScreen(int8_t(rpmAlone),fakeNow);
 Sample recoveredRpm={};store.get(SIG_ENGINE_SPEED,recoveredRpm);
 check(writes.back()=="010C1"&&recoveredRpm.validity==VALID&&recoveredRpm.value==2000,
       "repeatedly refused group recovers good readings with separate requests");
 // Readers may run on the other core at any point during a 40 Hz publication.
 uint8_t demandA[GAUGE_VISIBLE_CAPACITY],demandB[GAUGE_VISIBLE_CAPACITY];
 for(uint8_t i=0;i<GAUGE_VISIBLE_CAPACITY;i++){demandA[i]=i;demandB[i]=uint8_t(i+20);}
 obdSetGlassVisible(demandA,GAUGE_VISIBLE_CAPACITY);
 std::atomic<bool> publishing{true};
 std::thread writer([&]{for(unsigned i=0;i<100000;i++)obdSetGlassVisible(i&1?demandA:demandB,GAUGE_VISIBLE_CAPACITY);publishing=false;});
 bool coherent=true;
 do {
   uint8_t copied[GAUGE_VISIBLE_CAPACITY];
   const uint8_t count=visibleIds(glassIds,glassCount,copied,GAUGE_VISIBLE_CAPACITY);
   if(count!=GAUGE_VISIBLE_CAPACITY)coherent=false;
   else for(uint8_t i=1;i<count;i++)if(copied[i]!=copied[0]+i)coherent=false;
 }while(publishing);
 writer.join();
 check(coherent,"screen demand publication never exposes an empty or mixed list to polling");
 reset();
 for(int i=0;i<8;i++)replies.emplace_back("OK");
 check(configureDirectRouting()&&directRouting,"direct routing configures explicit engine/TCU filters");
 writes.clear();
 const uint32_t directCycleStart=fakeNow;
 check(routeTo(0x7E1,0x7E9)&&writes.empty(),"TCU selection needs no switching commands");
 replies={"7E90662F40C1F4000"};char routed[128];
 check(writeDiagnostic("22F40C",1)&&readDiagnostic(routed,sizeof(routed),400)>0,
       "direct request uses source-checked response");
 check(writes.back()=="STPX H:7E1, D:22F40C, R:1"&&!strcmp(routed,"62F40C1F4000\r"),"header and frame hint retained");
 check(routeTo(0x7E0,0x7E8)&&writes.size()==1,"return to engine needs no switching commands");
 replies={"7E804410C1F40"};
 check(writeDiagnostic("010C",1)&&readDiagnostic(routed,sizeof(routed),400)>0&&!strcmp(routed,"410C1F40\r"),"engine source is verified after TCU read");
 check(writes.size()==2&&fakeNow-directCycleStart==100,"engine/TCU cycle costs two replies, no four routing round trips");
 const uint8_t selected[]={SIG_ENGINE_SPEED,SIG_ATF_TEMP};
 lane=ScreenLane{};lane.setVisible(selected,2,nullptr,0,fakeNow,PHONE_EXISTING,false);
 ModuleSession &tcu=sessionFor(0x7E1,0x7E9);tcu.open=true;tcu.lastUdsMs=fakeNow;
 writes.clear();replies={"7E804410C1F40","7E90462210464","7E804410C2000"};
 serveScreen(0,fakeNow);serveScreen(1,fakeNow);serveScreen(0,fakeNow);
 Sample atf={},engineRpm={};store.get(SIG_ATF_TEMP,atf);store.get(SIG_ENGINE_SPEED,engineRpm);
 check(writes.size()==3&&writes[0]=="STPX H:7E0, D:010C, R:1"&&writes[1]=="STPX H:7E1, D:222104, R:1",
       "production screen batches retain exact payloads and frame counts without route commands");
 check(atf.validity==VALID&&atf.value==60&&engineRpm.validity==VALID&&engineRpm.value==2048,
       "production screen decoders receive real ATF and RPM after fast routing");
 char mixed[128]="7E904410C0000\r7E804410C1F40";
 check(normalizeCanReply(mixed,sizeof(mixed),0x7E8)&&!strcmp(mixed,"410C1F40\r"),"other ECU cannot contaminate matching PID");
 char multi[128]="7E8100B620001112233\r7E82144556677880000";
 check(normalizeCanReply(multi,sizeof(multi),0x7E8)&&!strcmp(multi,"6200011122334455667788\r"),"ISO-TP length and padding handled");
 char truncated[128]="7E8100B620001112233";
 check(!normalizeCanReply(truncated,sizeof(truncated),0x7E8),"truncated ISO-TP rejected");
 char reordered[128]="7E8100B620001112233\r7E82244556677880000";
 check(!normalizeCanReply(reordered,sizeof(reordered),0x7E8),"out-of-order ISO-TP rejected");
 replies={"7E904410C1F40","OK","OK","OK","OK"};
 check(readDiagnostic(routed,sizeof(routed),400)==1&&!directRouting&&directRejected,
       "wrong-source-only reply is discarded and strict routing restored");
 // A lost reply is the link, not the routing. Only two in a row fall back.
 for(int i=0;i<8;i++)replies.emplace_back("OK");
 check(configureDirectRouting()&&directRouting,"direct routing reconfigures");
 directTimeouts=0;replies.clear();
 check(readDiagnostic(routed,sizeof(routed),400)<0&&directRouting,"one lost direct reply keeps direct routing");
 replies={"7E804410C1F40"};
 check(readDiagnostic(routed,sizeof(routed),400)>0&&directRouting,"a good reply resets the lost-reply count");
 replies.clear();
 check(readDiagnostic(routed,sizeof(routed),400)<0&&directRouting,"a later isolated loss still keeps direct routing");
 const int disconnectsBefore=disconnects;
 check(readDiagnostic(routed,sizeof(routed),400)<0&&!directRouting&&directRejected&&disconnects==disconnectsBefore+1,
       "a second lost reply in a row leaves direct routing (strict restore failing reconnects)");
 linkReady=true;replies.clear();
 for(const char *cmd:SETUP){(void)cmd;replies.emplace_back("OK");}
 for(int i=0;i<8;i++)replies.emplace_back("OK");
 check(runSetup()&&directRouting&&!directRejected&&directTimeouts==0,"a new connection tries direct routing again");
 // A lost OK to the header switch: the adapter may point anywhere.
 reset();replies={"?"};
 check(!routeTo(0x7E1,0x7E9)&&!routedTx&&!routedRx,"a header switch without its OK forgets the route");
 writes.clear();replies={"OK","OK"};
 check(routeTo(0x7E0,0x7E8)&&writes.size()==2&&writes[0]=="ATSH7E0"&&routedTx==0x7E0,"and the next request sets it again");
 // An adapter that lost its setup repeats the command. One that kept it, or
 // simply has a sleeping car, is left alone.
 reset();fakeNow=60000;setupCheckAt=0;writes.clear();replies={"OK"};
 check(!adapterForgotSetup(fakeNow)&&writes.size()==1&&writes[0]=="ATE0"&&linkReady,"a quiet car does not cost the connection");
 check(!adapterForgotSetup(fakeNow+1000)&&writes.size()==1,"asked once in five seconds");
 lastGoodMs=fakeNow+5000;check(!adapterForgotSetup(fakeNow+6000)&&writes.size()==1,"never asked while the car answers");
 replies={"ATE0\rOK"};check(adapterForgotSetup(fakeNow+20000)&&!linkReady&&disconnects==1,"a lost setup reconnects");
 linkReady=true;setupCheckAt=0;replies.clear();check(!adapterForgotSetup(fakeNow+40000)&&linkReady,"no answer at all is left to the request that finds it");
 check(!allowOfflineTransfer(10000,false,true,false,0)&&!allowOfflineTransfer(40000,true,false,false,0)&&
       !allowOfflineTransfer(40000,false,true,false,0),"archive transfer cannot race connection or missing first RPM");
 check(!allowOfflineTransfer(40000,false,true,true,700)&&allowOfflineTransfer(40000,false,true,true,0)&&
       allowOfflineTransfer(40000,false,false,false,0),"archive transfer waits for confirmed engine off or disconnected adapter");
 std::printf("OBD runtime: %d checks, %d failures\n",checks,failures);
 return failures?1:0;
}
