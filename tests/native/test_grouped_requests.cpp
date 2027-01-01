// The real car task against a pretend adapter and car that answer the actual
// request text, with Bluetooth's 20 ms slots. The rates printed are of this
// model, not of the car.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "obd.cpp"
#include "needle.h"
#include "live_queue.h"
Store store;Link carLink;
void bootObdStage(uint32_t){}
static int checks=0,failures=0;
static void check(bool ok,const char *name){checks++;if(!ok){failures++;std::printf("FAIL: %s\n",name);}}

// ---- the adapter and the car
struct Car{
 bool batches=true,ready=true,asleep=false,mute=false,muteGroups=false;
 int skipEcho=0,echoes=0,resets=0;
 int denied=0;bool echoProbe=false;
 int errorAt=-1;                    // the request in a message that ends it with an error
 int garbleAt=-1,mtu=247;bool errorDone=false;
 std::string command;size_t longest=0;
 int pedal=20,load=60,speed=50;unsigned rpm=8000;
 std::map<uint16_t,int> asked;unsigned messages=0,requests=0,most=0,sessions=0,commands=0;
}car;
static std::string hex(unsigned v,int digits){char t[12];snprintf(t,sizeof(t),"%0*X",digits,v);return t;}
static std::string frames(uint16_t rx,const std::string &body){
 const size_t n=body.size()/2;std::string out;
 if(n<=7)return hex(rx,3)+hex(unsigned(n),2)+body+std::string(14-body.size(),'0')+"\r";
 out=hex(rx,3)+"1"+hex(unsigned(n),3)+body.substr(0,12)+"\r";int k=1;
 for(size_t p=12;p<body.size();p+=14,k++){std::string part=body.substr(p,14);part.resize(14,'0');out+=hex(rx,3)+"2"+hex(k&15,1)+part+"\r";}
 return out;
}
static int widthOf(uint16_t tx,MethodType type,uint16_t key){for(const auto &d:SIGNALS)if(d.tx==tx&&d.type==type&&d.key==key)return d.width;return 0;}
static std::string data(uint16_t tx,MethodType type,uint16_t key){
 const int w=widthOf(tx,type,key);
 if(type==MT_OBD01)switch(key){
  case 0x0C:return hex(car.rpm,4);
  case 0x0D:return hex(car.speed,2);
  case 0x49:return hex(car.pedal*255/100,2);
  case 0x04:return hex(car.load*255/100,2);
  case 0x70:return "02000010200000000000";
 }
 // Bytes that make sense for every reading in this answer.
 static std::map<uint32_t,std::string> known;std::string &s=known[uint32_t(tx)<<18|uint32_t(type)<<16|key];
 if(!s.empty())return s;
 int best=-1;
 for(int first=0;first<256;first+=1)for(int rest:{0,0x40,0x80}){
  uint8_t d[40];for(int i=0;i<w;i++)d[i]=uint8_t(i?rest:first);
  int good=0;for(uint16_t i=0;i<SIG_COUNT;i++){const auto &def=SIGNALS[i];if(def.tx!=tx||def.type!=type||def.key!=key||!sigValid(uint8_t(i),d))continue;
   const float v=sigDecode(uint8_t(i),d+def.offset);if(sigInRange(uint8_t(i),v))good++;}
  if(good>best){best=good;s.clear();for(int i=0;i<w;i++)s+=hex(d[i],2);}
 }
 return s;
}
static std::string answer(const std::string &one,uint32_t &ms){
 unsigned tx=0,n=0;char body[80]="";
 if(sscanf(one.c_str(),"STPX H:%X, D:%79[0-9A-F], R:%u",&tx,body,&n)<2&&sscanf(one.c_str(),"STPX H:%X, D:%79[0-9A-F]",&tx,body)<2){car.commands++;return "OK\r";}
 car.requests++;const std::string d=body;const uint16_t rx=uint16_t(tx+8);
 if(car.asleep){ms+=60;return "NO DATA\r";}
 std::string out;
 if(d.substr(0,2)=="01"){
  out="41";ms+=8;
  for(size_t p=2;p<d.size();p+=2){const uint16_t key=uint16_t(strtoul(d.substr(p,2).c_str(),nullptr,16));out+=d.substr(p,2)+data(uint16_t(tx),MT_OBD01,key);car.asked[key]++;}
 }else if(d.substr(0,2)=="22"){
  out="62";ms+=11;
  for(size_t p=2;p<d.size();p+=4){const uint16_t key=uint16_t(strtoul(d.substr(p,4).c_str(),nullptr,16));out+=d.substr(p,4)+data(uint16_t(tx),MT_UDS22,key);car.asked[key]++;}
 }else if(d=="1003"){out="5003003201F4";ms+=10;car.sessions++;}
 else if(d=="3E00"){out="7E00";ms+=6;}
 else if(d.substr(0,2)=="19"){out="5902FF";ms+=15;}
 else{ms+=60;return "NO DATA\r";}
 const std::string f=frames(rx,out);const unsigned got=unsigned(std::count(f.begin(),f.end(),'\r'));
 ms+=got;
 if(n&&n!=got){check(false,"the frame count asked for is the one the car sends");}
 return f;
}
bool Link::begin(){return true;}void Link::loadAdapter(){}uint64_t Link::adapter()const{return 0;}bool Link::setAdapter(uint64_t){return true;}
bool Link::bonded()const{return true;}void Link::forgetBond(){}void Link::noteSetupFailed(){}uint8_t Link::scan(uint32_t,AdapterSeen*,uint8_t){return 0;}
bool Link::connect(){car.ready=true;return true;}void Link::disconnect(){car.ready=false;}bool Link::isReady()const{return car.ready;}
void Link::drain(){}void Link::resetServiceStats(){}
uint16_t Link::negotiatedMtu(){return uint16_t(car.mtu);}
bool Link::write(const char *s){
 if(car.denied>0&&strchr(s,'|')){
  --car.denied;car.command.clear();fakeNow+=150;return false;
 }
 car.command=s;if(car.command=="ATE0")car.echoes++;if(car.command=="ATZ")car.resets++;
 if(car.command.size()>car.longest)car.longest=car.command.size();return car.ready;}
int Link::readToPrompt(char *out,size_t cap,uint32_t timeout){
 out[0]=0;const std::string text=car.command;car.command.clear();
 if(!car.ready||car.mute||text.empty()){fakeNow+=timeout;return -1;}
 if(text=="ATE0"&&car.skipEcho>0){car.skipEcho--;fakeNow+=timeout;return -1;}
 if(car.muteGroups&&text.find('|')!=std::string::npos){fakeNow+=timeout;return -1;}
 uint32_t ms=0;std::string reply;
 if(text=="ATE0"&&car.echoProbe)reply="ATE0\rOK\r";
 else if(text=="STBC 1")reply=car.batches?"OK\r":"?\r";
 else if(text.find('|')!=std::string::npos){
  if(!car.batches)reply="?\r";
  else{
   unsigned n=0;size_t p=0;
   while(true){
    const size_t e=text.find('|',p);const std::string one=text.substr(p,e==std::string::npos?e:e-p);
    if(n)reply+="|";
    if(int(n)==car.errorAt){reply+="CAN ERROR\r";car.errorDone=true;n++;break;}
    std::string a=answer(one,ms);if(int(n)==car.garbleAt)a="7E8\x01zz\r";
    reply+=a;n++;if(e==std::string::npos)break;p=e+1;
   }
   if(text.find("STPX")!=std::string::npos){car.messages++;if(n>car.most)car.most=n;}
  }
 }else reply=answer(text,ms);
 const auto slot=[](uint32_t t){return (t/20+1)*20;};
 fakeNow=slot(slot(fakeNow)+ms);
 snprintf(out,cap,"%s",reply.c_str());return int(reply.size());
}
// ---- the phone
struct Got{uint32_t at;uint8_t id;Sample s;};
static std::vector<Got> got;static uint32_t lastFrameAt=0;static bool inOrder=true;
void phonePublishBatch(const uint8_t *ids,uint8_t count,uint32_t at){
 if(int32_t(at-lastFrameAt)<0)inOrder=false;lastFrameAt=at;
 for(uint8_t i=0;i<count;i++){Sample s={};store.get(ids[i],s);got.push_back({at,ids[i],s});}
}
static bool appAttached=true;
bool phoneConnected(){return appAttached;}bool phoneStreamReady(){return appAttached;}
bool phoneHold(bool){return true;}

static void start(){
 obdSetPollingPriority(defaultPollingPriority(),1);
 fakeNow=1000;car=Car{};got.clear();lastFrameAt=0;inOrder=true;
 store.begin();sched.begin(0,fakeNow);smart.begin(fakeNow);health.begin(fakeNow);
 lane=ScreenLane{};liteLane=LiteLane{};arbiter=LaneArbiter{};recordingDemand=RecordingDemand{};
 for(auto &r:recovery)r.reset();for(auto &m:modules)m={};
 failedInARow=0;lastGoodMs=0;glassCount=phoneCount=0;phoneExpires=0;faultMonitor=FaultMonitor{};
}
static void run(uint32_t ms){const uint32_t end=fakeNow+ms;while(int32_t(fakeNow-end)<0){const uint32_t was=fakeNow;serveOnce();if(fakeNow==was)fakeNow++;}}
struct Rate{float hz;uint32_t gap;unsigned bad;};
static Rate rate(uint8_t id,uint32_t from,uint32_t to){
 unsigned n=0,bad=0;uint32_t last=from,gap=0;
 for(const auto &g:got)if(g.id==id&&g.at>=from&&g.at<to){if(g.s.validity!=VALID){bad++;continue;}n++;gap=std::max(gap,g.at-last);last=g.at;}
 return {n*1000.f/(to-from),std::max(gap,to-last),bad};
}
// Every one-second window should let the driver compare real measurements,
// including both banks, all six cylinders and each requested/actual pair.
static bool covered(uint32_t from,uint32_t to,std::initializer_list<uint8_t> ids){
 for(uint32_t t=from;t+1000<=to;t+=1000){
  bool seen[SIG_COUNT]={};
  for(const auto &g:got)if(g.at>=t&&g.at<t+1000&&g.s.validity==VALID)seen[g.id]=true;
  for(uint8_t id:ids)if(!seen[id])return false;
 }
 return true;
}
static void show(const char *name,uint32_t from,uint32_t to){
 std::printf("%s:",name);
 for(uint8_t id:{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_IGNITION_TIMING,SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1,SIG_FUEL_RAIL_PRESSURE,SIG_RAIL_PRESSURE_TARGET,SIG_TIMING_RETARD_CYL1,SIG_TIMING_RETARD_CYL6,SIG_GEAR_UDS,SIG_CHARGE_AIR_TEMP_B1S1,SIG_OIL_TEMP,SIG_ATF_TEMP,SIG_STFT_B1,SIG_LTFT_B2}){
  const Rate r=rate(id,from,to);std::printf(" %s %.1f/s (%u ms)",SIGNALS[id].name,double(r.hz),unsigned(r.gap));}
 std::printf("\n");
}

int main(){
 const uint8_t page[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE};
 float single=0;
 for(const bool grouped:{false,true}){
  start();car.batches=grouped;
  check(runSetup()&&directRouting&&lineReady==grouped,"the adapter is asked for grouped requests and believed only when it does them");
  obdSetGlassVisible(page,6);
  run(20000);const uint32_t a=fakeNow;run(60000);const uint32_t b=fakeNow;
  car.pedal=100;car.load=95;run(500);const uint32_t c=fakeNow;run(8000);const uint32_t d=fakeNow;
  std::printf("\n%s: %u messages, most in one %u, longest %zu characters\n",grouped?"grouped":"one at a time",car.messages,car.most,car.longest);
  show(" driving",a,b);show(" pull",c,d);
  check(inOrder,"readings reach the phone in the order they were taken");
  check(car.longest+4<=size_t(car.mtu),"a message fits one Bluetooth packet");
  const Rate rpm=rate(SIG_ENGINE_SPEED,c,d);
  if(!grouped){single=rpm.hz;check(car.messages==0,"an older adapter is never sent a group");continue;}
  check(lineReady&&car.most>=3,"requests travel together");
  check(rpm.hz>single*1.25f&&rpm.gap<=120,"engine speed is quicker in a pull than one at a time");
  for(uint8_t id:{SIG_LAMBDA_B2S1,SIG_FUEL_RAIL_PRESSURE,SIG_LAMBDA_COMMANDED,SIG_LOAD_CALCULATED})check(rate(id,c,d).hz>=5,"mixture and fuel pressure keep up in a pull");
  for(uint8_t id:{SIG_TIMING_RETARD_CYL1,SIG_TIMING_RETARD_CYL4,SIG_TIMING_RETARD_CYL6})check(rate(id,c,d).hz>=3,"every cylinder's timing pull is seen in a pull");
  check(rate(SIG_RAIL_PRESSURE_TARGET,c,d).hz>=2.5f&&rate(SIG_GEAR_UDS,c,d).hz>=2.5f,"gear and fuel target too");
  check(rate(SIG_CHARGE_AIR_TEMP_B1S1,c,d).gap<=1600&&rate(SIG_COOLANT_TEMP,a,b).gap<=1600,"temperatures never go quiet");
  check(rate(SIG_STFT_B1,a,b).hz>1.6f&&rate(SIG_STFT_B1,c,d).gap<1000,"automatic trims keep up under load");
  check(covered(c,d,{SIG_THROTTLE_COMMANDED,SIG_THROTTLE_POSITION,SIG_FUEL_RAIL_PRESSURE,SIG_RAIL_PRESSURE_TARGET,
    SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1,SIG_LAMBDA_COMMANDED,SIG_STFT_B1,SIG_STFT_B2,
    SIG_DID_39C1,SIG_DID_437C,SIG_DID_2032}),"the whole pull has paired readings and power context");
  check(covered(c,d,{SIG_TIMING_RETARD_CYL1,SIG_TIMING_RETARD_CYL2,SIG_TIMING_RETARD_CYL3,
    SIG_TIMING_RETARD_CYL4,SIG_TIMING_RETARD_CYL5,SIG_TIMING_RETARD_CYL6}),"every pull second covers all cylinders");
  check(rate(SIG_THROTTLE_COMMANDED,c,d).hz==rate(SIG_THROTTLE_POSITION,c,d).hz,"throttle actual and target share the request");
  // The whole list, in ordinary driving.
  unsigned seen=0,all=0;std::string missing;
  for(uint16_t i=0;i<SIG_COUNT;i++)if(SIGNALS[i].capture&&SIGNALS[i].supported){all++;const Rate r=rate(uint8_t(i),a,b);if(r.hz>0)seen++;else missing+=std::string(" ")+SIGNALS[i].name;}
  std::printf(" %u of %u recorded readings in a minute;%s\n",seen,all,missing.c_str());
  check(seen==all,"a minute of driving records the whole list");
  // A long climb lets the rest back in.
  const uint32_t e=fakeNow;run(40000);
  check(rate(SIG_AMBIENT_TEMP,e,fakeNow).hz>0&&rate(SIG_LTFT_B1,e,fakeNow).gap<12000,"a long climb does not starve the slow readings");
 }
 {
  start();runSetup();obdSetGlassVisible(page,6);run(3000);
  // One request ends the message with an error: what came before counts, what
  // was never sent is not a failure.
  car.errorAt=1;const size_t before=got.size();const uint32_t t0=fakeNow;for(int i=0;i<9&&!car.errorDone;i++)serveOnce();car.errorAt=-1;
  unsigned good=0,bad=0;for(size_t i=before;i<got.size();i++)(got[i].s.validity==VALID?good:bad)++;
  check(good>0&&bad>0&&lineReady&&car.ready,"an error in the middle keeps the answers before it");
  run(1500);check(rate(SIG_ENGINE_SPEED,t0,fakeNow).gap<400,"and the needle goes on");
  // Force three actual grouped requests. A single between them would never see the group fault.
  car.garbleAt=0;for(int i=0;i<3;i++){lane.reset();serveOnce();}car.garbleAt=-1;
  check(!lineReady&&car.ready&&directRouting,"replies that do not add up put it back to one at a time");
  const unsigned m=car.messages;const uint32_t t1=fakeNow;run(5000);
  check(car.messages==m&&rate(SIG_ENGINE_SPEED,t1,fakeNow).hz>5,"which still works");
  run(62000);check(lineReady&&car.messages>m,"and groups are tried again a minute later");
  car.muteGroups=true;
  for(int i=0;i<3;i++){lane.reset();serveOnce();}
  check(car.ready&&!lineReady&&!failedInARow,"a responsive adapter survives three missing group replies");
  const uint32_t at=fakeNow;run(4000);
  check(car.ready&&rate(SIG_ENGINE_SPEED,at,fakeNow).hz>5,"single requests recover readings without reconnecting");
  car.muteGroups=false;check(runSetup()&&lineReady,"grouped again for the silence test");
  // Silence.
  car.mute=true;for(int i=0;i<3&&car.ready;i++)serveOnce();
  check(!car.ready&&noPromptReconnects==1,"three messages and an unanswered probe reconnect");
  car.mute=false;car.ready=true;check(runSetup()&&lineReady,"and a new connection has groups again");
  // Asleep, then awake.
  car.asleep=true;run(15000);check(car.ready&&lineReady,"a car that is asleep costs neither the link nor the groups");
  car.asleep=false;const uint32_t t2=fakeNow;run(12000);
  check(rate(SIG_ENGINE_SPEED,t2+6000,fakeNow).hz>8&&rate(SIG_LAMBDA_B2S1,t2+6000,fakeNow).hz>2,"and everything is back once it wakes");
  // The speed that is not one.
  car.speed=255;const uint32_t t3=fakeNow;run(1000);Sample v={};store.get(SIG_VEHICLE_SPEED,v);
  check(v.validity!=VALID&&rate(SIG_VEHICLE_SPEED,t3+100,fakeNow).hz==0&&rate(SIG_ENGINE_SPEED,t3,fakeNow).hz>8,"255 is no speed, and the rest of the request is fine");
  car.speed=60;run(5000);store.get(SIG_VEHICLE_SPEED,v);check(v.validity==VALID&&v.value==60&&lane.chunk(0).count==6,"the next real speed counts");
  // Three queue refusals in a row. The controller is writable again
  // by the time the adapter can be checked locally.
  for(int mode=0;mode<3;mode++){
   start();runSetup();obdSetGlassVisible(page,6);run(3000);
   const auto previous=noPromptReconnects.load();
   car.denied=3;car.echoProbe=mode==1;car.skipEcho=mode==2?1:0;
   for(int i=0;i<3;i++){lane.reset();serveOnce();}
   check(!car.denied,"the controller refused exactly three grouped writes");
   if(mode==0){
    check(car.ready&&!lineReady&&!failedInARow&&noPromptReconnects==previous,
          "a brief controller stall does not close a responsive link");
    if(car.ready){
     const uint32_t from=fakeNow;run(4000);
     check(rate(SIG_ENGINE_SPEED,from,fakeNow).hz>5&&car.resets==1,
           "readings resume without resetting the adapter");
    }
   }else{
    check(!car.ready&&noPromptReconnects==previous+1,"a reset or silent adapter still reconnects");
   }
  }
  // Keep one session through repeated stalls, alternating phone presence.
  start();runSetup();obdSetGlassVisible(page,6);run(3000);
  const auto reconnects=noPromptReconnects.load();
  for(int turn=0;turn<12;turn++){
   appAttached=turn%2==0;
   car.denied=3;
   for(int i=0;i<3;i++){lane.reset();serveOnce();}
   check(!car.denied&&car.ready&&!lineReady,"repeated queue stall switches to single requests");
   if(!car.ready)break;
   const uint32_t recovering=fakeNow;
   run(4000);
   check(rate(SIG_ENGINE_SPEED,recovering,fakeNow).hz>5,"readings resume for each stall");
   run(59000);
   check(lineReady&&car.resets==1&&noPromptReconnects==reconnects,"groups resume on the same connection");
  }
  appAttached=true;
  start();car.skipEcho=1;
  check(runSetup()&&car.echoes==2&&car.resets==1,"a missed setup command retries without resetting the adapter twice");
  start();car.skipEcho=2;
  check(!runSetup()&&car.echoes==2,"setup retries are bounded");
  start();car.mtu=23;runSetup();obdSetGlassVisible(page,6);const uint32_t t4=fakeNow;run(5000);
  check(car.messages==0&&rate(SIG_ENGINE_SPEED,t4,fakeNow).hz>5,"a link with short packets is asked one at a time");
 }
 {
  for(bool grouped:{false,true})for(uint8_t mode:{LOG_VISIBLE,LOG_SELECTED,LOG_SELECTED_ONLY}){
   start();car.batches=grouped;runSetup();
   LoggingPlan plan{250,mode,4,{SIG_STFT_B1,SIG_STFT_B2,SIG_LTFT_B1,SIG_LTFT_B2}};
   obdSetPollingPriority(defaultPollingPriority(),42,plan);
   if(mode==LOG_VISIBLE)obdSetGlassVisible(plan.ids,4);else obdSetGlassVisible(page,6);
   run(5000);const uint32_t a=fakeNow;run(60000);const uint32_t b=fakeNow;
   car.pedal=100;car.load=95;run(500);const uint32_t c=fakeNow;run(8000);const uint32_t d=fakeNow;
   std::printf("\n%s focus %u\n",grouped?"grouped":"single",mode);show(" driving",a,b);show(" pull",c,d);
   for(uint8_t k=0;k<4;k++){
    const auto id=plan.ids[k];
    check(rate(id,a,b).hz>(grouped?3.f:1.5f)&&rate(id,c,d).gap<(grouped?600u:1500u),"each focused trim is served in both conditions");
   }
   check(rate(SIG_ENGINE_SPEED,a,b).hz>5&&rate(SIG_COOLANT_TEMP,c,d).gap<3000,"focus preserves RPM and alert inputs");
   check(inOrder&&lineReady==grouped,"focused frames stay ordered and the adapter stays online");
   if(grouped)for(uint8_t i=0;i<SIG_COUNT;i++)if(SIGNALS[i].capture&&SIGNALS[i].supported)
    check(rate(i,a,b).hz>0,"focus retains full background coverage");
  }
 }
 {
  static LiveQueue<1024> q;uint8_t ids[6]={1,2,3,4,5,6},quality[6]={0,1,0,0,0,0};float values[6]={1,2,3,4,5,6.5f};uint8_t out[244];
  for(uint32_t i=1;i<=3;i++)q.push(i,i*100-50,i*100,6,ids,quality,values);
  uint16_t n=q.take(out,sizeof(out),182,0xAABBCCDD,7);uint32_t word=0;float f=0;
  check(n==180&&out[0]==0xA5&&out[1]==2&&out[2]==6&&out[60]==0xA5,"three frames share an iPhone's packet");
  memcpy(&word,out+4,4);check(word==0xAABBCCDD,"the list number is put back");memcpy(&word,out+60+12,4);check(word==2,"frames stay in order");
  memcpy(&word,out+20,4);check(word==100,"and keep their time");memcpy(&f,out+24+5*6+2,4);check(out[24+5*6]==6&&f==6.5f&&out[24+6+1]==1,"and their readings");
  q.retry();check(q.take(out,sizeof(out),20,0,0)==60,"a refused packet is offered again, a frame at least");
  check(q.confirm()==1&&!q.empty(),"only what was taken counts as sent");
  while(q.take(out,sizeof(out),182,0,0))q.confirm();check(q.empty(),"the queue empties");
  q.goBack(100);q.take(out,sizeof(out),60,0,0);memcpy(&word,out+12,4);check(word==2,"after a drop it goes back a little");
  q.retry();unsigned lost=0;for(uint32_t i=4;i<=60;i++)lost+=q.push(i,0,i*100,6,ids,quality,values);
  n=q.take(out,sizeof(out),60,0,0);memcpy(&word,out+12,4);check(lost>30&&word==60-1024/49+1,"when it is full the oldest goes");
  bool whole=true;uint32_t next=word+1;q.confirm();
  while((n=q.take(out,sizeof(out),182,9,9))){
   for(uint16_t p=0;p<n;p+=60){memcpy(&word,out+p+12,4);whole=whole&&word==next++&&out[p]==0xA5;}
   q.confirm();
  }
  check(whole&&next==61,"and the rest arrives whole");
 }
 {
  Needles n;float worst=0,last=n.at(1,1000,0);bool past=false;
  // 1,000 rpm a second and a reading every 75 ms: never a jump, never beyond.
  for(uint32_t t=25;t<3000;t+=25){const float reading=1000+float(t/75*75);const float v=n.at(1,reading,t);worst=std::max(worst,v-last);past=past||v>reading+.1f||v<last-.1f;last=v;}
  check(worst<30&&!past,"a pointer glides between readings and never past one");
  check(n.at(1,5000,9000)==5000,"back on the glass it goes straight to the reading");
  n.at(1,0,9025);n.at(1,0,9050);n.at(1,0,9075);n.at(1,0,9100);check(n.at(1,0,9150)==0,"and it always gets there");
 }
 std::printf("grouped requests: %d checks, %d failures\n",checks,failures);
 return failures?1:0;
}
