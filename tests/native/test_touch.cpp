// The touch gauge's own code on a PC: pages, gestures, alarms, marks, pulls
// and graphs. With a folder argument it also writes every screen as a PPM.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>
#include "Arduino.h"
#include "Preferences.h"
#include "boot_diag.h"
#include "carlog.h"
#include "config.h"
#include "link.h"
#include "obd.h"
#include "phone.h"
#include "phone_lock.h"
#include "phone_keys.h"
#include "update_package.h"
#include "preview.h"
#include "screens.h"
#include "store.h"
#include "touch_clip.h"
#include "touch_data.h"
#include "touch_gfx.h"
#include "touch_history.h"
#include "touch_intro.h"
#include "touch_heat.h"
#include "touch_labels.h"
#include "touch_prefs.h"
#include "touch_ui.h"
#include "views.h"

#define CHECK(x) do{if(!(x)){printf("FAILED line %d: %s\n",__LINE__,#x);exit(1);}}while(0)

// ---- the rest of the gauge, scripted
Store store;Link carLink;
struct Fake{bool car=true,adapter=true,bonded=true,phone=true,preview=false,saveFails=false;LinkFail fail=LF_NONE;uint32_t failures=0;bool hand=false,hot=false,noBaro=false,replay=false;uint8_t scene=0;float pedal=0;int dbm=-71;uint32_t crashes=0;bool trip=true;TripRecord rec={};FaultModuleSnapshot faults[2];}f;
GaugeConfig config=defaultConfig();
const GaugeConfig &screenConfig(){return config;}
bool screenApplyConfig(const GaugeConfig &c){GaugeConfig n=c;fitTouchPanels(n,config);if(f.saveFails||!configValid(n))return false;config=n;config.revision++;return true;}
bool haveClips=true;int clipAsked=-1;uint32_t clipAt=0;
uint32_t clipMs(uint8_t c){return haveClips&&c<INTRO_CLIPS?3000+c*100:
#if AUDOBD_MONITOR
 haveClips&&c==10?3000:haveClips&&c==9?2412:
#endif
 0;}
void clipShow(uint8_t c,uint32_t t){clipAsked=c;clipAt=t;}
bool clipsLit=true;bool clipLit(uint8_t){return clipsLit;}
int clipArrived=-1;int clipNew(){const int c=clipArrived;clipArrived=-1;return c;}
std::string asker;int answered=-1;uint8_t phones=1;
bool phoneAsks(char *name,size_t n){snprintf(name,n,"%s",asker.c_str());return !asker.empty();}
void phoneAnswer(bool allow){answered=allow;asker.clear();}
uint8_t phonesAllowed(){return phones;}
bool phonesForget(){phones=0;return true;}
uint32_t screenAgeLimit(uint8_t id){if(id==SIG_BARO_PRESSURE)return 12000;const uint8_t t=SIGNALS[id].tier;return t==T_FAST?5000:t==T_MEDIUM?7000:t==T_SLOW?12000:30000;}
bool Link::isReady()const{return f.adapter;}
uint64_t fakeCX=0x0200000000abull;
uint8_t scans=0,repairs=0,selections=0;
AdapterReport fakeScan{};
uint64_t Link::adapter()const{return fakeCX;}
void obdAdapterReport(AdapterReport &report){
 report=fakeScan;report.connected=f.adapter;report.bonded=f.bonded;
 if(fakeCX)adapterFormat(fakeCX,report.address);
}
void obdAdapterScan(){scans++;fakeScan={};fakeScan.scan=1;}
void obdAdapterPairAgain(){repairs++;}
bool obdAdapterSelect(const char *address,const char *&why){
 if(f.saveFails){why="Could not save adapter";return false;}
 selections++;return adapterParse(address,fakeCX);
}
bool Link::bonded()const{return f.bonded;}
bool obdLinkReady(){return f.car;}
void obdFaultSnapshot(FaultModuleSnapshot *out){out[0]=f.faults[0];out[1]=f.faults[1];}
bool phoneConnected(){return f.phone;}
#ifndef REAL_TOUCH_PREVIEW
bool previewActive(){return f.preview;}
bool previewEnabled(){return f.preview;}
bool previewSetEnabled(bool on){if(on&&f.car)return false;f.preview=on;if(!on)f.hand=false;return true;}
uint8_t previewScene(){return f.scene;}
bool previewSetScene(uint8_t s){if(s>=SCENES)return false;f.scene=s;f.hand=false;return true;}
bool previewByHand(){return f.hand&&f.preview;}
void previewSetByHand(bool on){f.hand=on;}
void previewPedal(float p){f.pedal=p;}
float previewPedalNow(){return f.pedal;}
void previewHandHeat(bool on){f.hot=on;}
void previewHandBaro(bool on){f.noBaro=on;}
bool previewHandHeatOn(){return f.hot;}
bool previewHandBaroOn(){return f.noBaro;}
bool previewReplaying(){return f.replay;}
const char *previewReplayName(){return "Dec 24, 5:10 PM";}
#endif
int Link::signal(){return f.dbm;}
void obdStats(LinkStats &o){o={};o.reqPerS=21;o.latencyP50Ms=42;}
bool phoneStreamReady(){return f.phone;}
bool screenClockText(char *o,size_t n){snprintf(o,n,"7:42");return true;}
CrashRecord crash={0,0x4000abcd,42000,{},"assert failed in the Bluetooth stack"};
const CrashRecord *bootLastCrash(){return f.crashes?&crash:nullptr;}
uint32_t bootCrashes(){return f.crashes;}
#ifndef REAL_TOUCH_PREVIEW
Store &displayStore(){return store;}
#endif
const TripRecord *carlogTrip(bool &live){live=f.car&&f.trip;return f.trip?&f.rec:nullptr;}

// ---- glass
uint16_t glass[TW*TH];int pushes=0;
void push(int x,int y,int w,int h,const uint16_t *px,int stride){pushes++;CHECK(x>=0&&y>=0&&x+w<=TW&&y+h<=TH);for(int j=0;j<h;j++)for(int i=0;i<w;i++)glass[(y+j)*TW+x+i]=px[j*stride+i];}
std::string folder;
int frame(){touchUiDraw(fakeNow);const int n=gfxPaint(push);if(gfxOverflow()){printf("too many shapes on %s\n",touchUiPage());exit(1);}return n;}
// Lets a page that is opening finish.
void settle(){for(int i=0;i<24;i++){fakeNow+=50;frame();}}
void shot(const char *name){
 gfxForget();frame();if(folder.empty())return;
 FILE *o=fopen((folder+"/"+name+".ppm").c_str(),"wb");fprintf(o,"P6 %d %d 255\n",TW,TH);
 for(uint16_t p:glass){const uint8_t c[3]={uint8_t((p>>11)*255/31),uint8_t((p>>5&63)*255/63),uint8_t((p&31)*255/31)};fwrite(c,1,3,o);}fclose(o);
}
TouchEvent ev(TouchKind k,float x=0,float y=0){return {k,x,y,x,y};}
void tap(float x,float y){touchUiEvent(ev(TE_TAP,x,y),fakeNow);frame();}
void hold(float x,float y){touchUiEvent(ev(TE_HOLD,x,y),fakeNow);frame();}
bool on(const char *p){return !strcmp(touchUiPage(),p);}
void swipe(TouchKind k){touchUiEvent(ev(TE_DOWN,160,120),fakeNow);touchUiEvent(ev(TE_MOVE,k==TE_LEFT?90.f:230.f,120),fakeNow);touchUiEvent(ev(k,160,120),fakeNow);frame();}
void slide(float x0,float y0,float x1,float y1,bool lift=true){
 touchUiEvent(ev(TE_DOWN,x0,y0),fakeNow);frame();for(int i=1;i<=4;i++){touchUiEvent(ev(TE_MOVE,x0+(x1-x0)*i/4,y0+(y1-y0)*i/4),fakeNow);frame();}
 if(lift){touchUiEvent(ev(TE_UP,x1,y1),fakeNow);frame();}
}
void lift(float x,float y){touchUiEvent(ev(TE_UP,x,y),fakeNow);frame();}
void settings(){
 for(int i=0;i<6;i++){bool page=false;for(const char *p:{"Drive","Power","Temps","Fuel","More"})page|=on(p);if(!page)tap(5,5);}
 tap(288,220);tap(240,175);CHECK(on("Settings"));}

// ---- a car
struct Car{float rpm=1980,boost=-34,speed=101,pedal=17,load=33,timing=28.4f,lam=1,cmd=1,rail=8600,oil=96,cool=91,atf=82,chg=38,iat=24,amb=17,volts=14.1f,fuel=61,st1=.8f,lt1=6.8f,st2=-1.4f,lt2=3.9f;}car;
float wobble=1;
void feed(){
 static uint32_t n=0;const uint32_t t=fakeNow;const float w=wobble*sinf(n++*.021f);
 auto put=[&](uint8_t id,float v){store.set(id,v,VALID,t,t);};
 auto span=[&](uint8_t id,float pct){const auto &d=SIG_DISPLAY[id];put(id,d.zero+(d.full-d.zero)*pct/100);};
 put(SIG_BARO_PRESSURE,99);put(SIG_ENGINE_SPEED,car.rpm+w*260);put(SIG_BOOST_ACTUAL_A,99+car.boost+w*19);put(SIG_VEHICLE_SPEED,car.speed+w*3);span(SIG_PEDAL_D,car.pedal);
 put(SIG_LOAD_CALCULATED,car.load);put(SIG_IGNITION_TIMING,car.timing+w);put(SIG_LAMBDA_B1S1,car.lam+w*.014f);put(SIG_LAMBDA_COMMANDED,car.cmd);put(SIG_FUEL_RAIL_PRESSURE,car.rail);
 put(SIG_OIL_TEMP,car.oil);put(SIG_COOLANT_TEMP,car.cool);put(SIG_ATF_TEMP,car.atf);put(SIG_CHARGE_AIR_TEMP_B1S1,car.chg);put(SIG_INTAKE_AIR_TEMP_B1S1,car.iat);put(SIG_AMBIENT_TEMP,car.amb);
 put(SIG_CONTROL_MODULE_VOLTAGE,car.volts);put(SIG_FUEL_LEVEL,car.fuel);put(SIG_STFT_B1,car.st1);put(SIG_LTFT_B1,car.lt1);put(SIG_STFT_B2,car.st2);put(SIG_LTFT_B2,car.lt2);put(SIG_FUEL_SYSTEM_STATUS,2);put(SIG_RUN_TIME,923);
 f.rec.seconds=fakeNow/1000;
}
void run(float seconds,void (*step)(float)=nullptr){for(float t=0;t<seconds;t+=.1f){fakeNow+=100;if(step)step(t);feed();viewsTick(fakeNow);}}
float peak=83;
void pullStep(float t){
 const bool up=t<6.9f;car.pedal=up?100:3;car.rpm=up?2400+t*600:6500-(t-6.9f)*1580;
 car.boost=up?peak*(1-expf(-(car.rpm-1500)/620))*fminf(1,t*2+.3f)*(car.rpm>5200?1-powf((car.rpm-5200)/4600,2):1):-62;car.timing=up?13.4f+(t<1?6:0):28;car.lam=car.cmd=up?.85f:1;car.chg=38+(up?t:0);
}
void pull(float p){peak=p;wobble=0;run(9,pullStep);wobble=1;}

void pure(){
 // Touch: calibration, tap, hold, swipe, stray samples.
 TouchTracker t;auto raw=[&](float x,float y,int &rx,int &ry){const auto &c=t.cal;const float d=c.ax*c.by-c.bx*c.ay,u=x-c.cx,v=y-c.cy;rx=int(lrintf((u*c.by-c.bx*v)/d));ry=int(lrintf((c.ax*v-u*c.ay)/d));};
 uint32_t now=1000;int downs=0,moves=0,ends=0;bool held=false;auto press=[&](float x0,float y0,float x1,float y1,int n,bool stray){
  TouchEvent out=ev(TE_NONE);int rx,ry;
  for(int i=0;i<n;i++,now+=8){const float k=n>1?float(i)/(n-1):0;raw(x0+(x1-x0)*k,y0+(y1-y0)*k,rx,ry);const auto e=t.sample(true,rx,ry,now);if(e.kind==TE_DOWN)downs++;else if(e.kind==TE_MOVE)moves++;else if(e.kind)out=e;if(e.kind==TE_HOLD)held=true;}
  if(stray){raw(344,-19,rx,ry);const auto e=t.sample(true,rx,ry,now);if(e.kind>=TE_TAP&&e.kind<=TE_RIGHT)out=e;now+=8;}
  for(int i=0;i<8;i++,now+=8){const auto e=t.sample(false,0,0,now);if(e.kind){out=e;ends++;}}return out;};
 auto e=press(100,60,101,61,12,true);CHECK(e.kind==TE_TAP&&fabsf(e.x-100)<3&&fabsf(e.y-60)<3);
 CHECK(downs==1&&moves==0&&ends==1);e=press(60,120,60,120,80,false);CHECK(held&&e.kind==TE_UP&&ends==2);held=false;t.holdMs=1200;press(60,120,60,120,80,false);CHECK(!held);t.holdMs=500;moves=ends=0;
 e=press(250,120,90,126,25,true);CHECK(e.kind==TE_LEFT&&moves>8&&ends==1);e=press(60,120,220,110,25,false);CHECK(e.kind==TE_RIGHT);
 e=press(100,40,104,170,25,false);CHECK(e.kind==TE_UP&&fabsf(e.x-104)<8&&e.y>140);CHECK(press(100,40,100,40,1,false).kind==TE_NONE);
 const float px[4][2]={{24,24},{296,24},{296,216},{24,216}};float r[4][2];for(int i=0;i<4;i++){int a,b;raw(px[i][0]+(i&1?2:-2),px[i][1],a,b);r[i][0]=float(a);r[i][1]=float(b);}
 TouchCal c;CHECK(touchSolve(r,px,c)&&touchCalValid(TOUCH_CAL));r[1][0]+=900;CHECK(!touchSolve(r,px,c));for(auto &q:r)q[0]=q[1]=5;CHECK(!touchSolve(r,px,c));
 // The choice follows the catalogue's groups, and likely readings carry a ?.
 for(int i=0;i<TOUCH_LABELS;i++){const auto &l=TOUCH_LABEL[i];if(i)CHECK(touchGroup(TOUCH_LABEL[i-1].id)<=touchGroup(l.id));const size_t n=strlen(l.name);CHECK((l.name[n-1]=='?')==(l.id<SIG_COUNT&&SIGNALS[l.id].likely));}
 CHECK(TOUCH_LABEL[0].id==SIG_ENGINE_SPEED&&TOUCH_LABELS==SIG_EXTRAS+51&&TOUCH_PAGES.first[TOUCH_PAGES.count]==TOUCH_LABELS);
 {ExtraPool<3> p;p.clear();bool fresh;for(uint8_t id:{1,2,3})p.claim(id,id*10,fresh);p.claim(1,40,fresh);CHECK(!fresh);p.claim(4,50,fresh);CHECK(fresh&&p.find(2)<0&&p.find(1)>=0&&p.find(3)>=0);}
 // Every reading a gauge may show has a name, once.
 for(int i=0;i<SIG_COUNT;i++){int n=0;for(const auto &l:TOUCH_LABEL)n+=l.id==i;CHECK(n==(SIGNALS[i].gaugeOk?1:0));}
 for(int i=SIG_COUNT;i<256;i++){int n=0;for(const auto &l:TOUCH_LABEL)n+=l.id==i;CHECK(n==(calcSlot(i)?1:0)&&gaugeSlotEligible(i)==calcSlot(i));}
 // Saved choices: the first firmware's record keeps its alignment.
 {TouchPrefsV1 old={1,1,IN_TUNNEL,0,TOUCH_CAL};old.cal.cx+=3;TouchPrefs n;CHECK(touchPrefsFrom(old,n)&&touchPrefsValid(n)&&n.night==1&&n.intro==IN_TUNNEL&&n.cal.cx==old.cal.cx&&n.graph==2&&n.max60==1);old.version=9;CHECK(!touchPrefsFrom(old,n));n.accent=7;CHECK(!touchPrefsValid(n));
  // The second record keeps everything the owner chose; the new choices start at their defaults.
  TouchPrefsV2 two={};two.version=2;two.night=1;two.intro=IN_BAR;two.start=2;two.accent=3;two.hold=1;two.graph=1;two.back=2;two.face=FACE_CORNERS;two.dayLight=90;two.haveMine=1;two.mineFace=FACE_TWIN;two.mine[0]=SIG_OIL_TEMP;two.cal=TOUCH_CAL;two.cal.cy-=4;
  CHECK(touchPrefsFrom(two,n)&&n.version==3&&n.night==1&&n.start==2&&n.accent==3&&n.hold==1&&n.graph==1&&n.back==2&&n.face==FACE_CORNERS&&n.dayLight==90&&n.mine[0]==SIG_OIL_TEMP&&n.mineFace==FACE_TWIN&&n.cal.cy==two.cal.cy&&n.full==1&&n.bars==1);
  two.face=99;CHECK(!touchPrefsFrom(two,n));}
 {HeatMap h;h.clear();h.add(3000,90,20);h.add(3000,90,30);CHECK(isnan(h.mean(0,2)));h.add(3000,90,40);CHECK(h.mean(0,2)==30);h.add(0,90,5);h.add(3000,90,NAN);CHECK(h.n[0][2]==3);
  Recovery r;r.sample(20,true,0);r.sample(35,true,900);r.pulled(1000);r.sample(41,false,4000);r.sample(60,false,12000);CHECK(r.have&&r.peak==41);r.tick(25,30000);CHECK(!r.done);r.tick(24,31000);CHECK(r.done&&r.after==24);r.tick(9,40000);CHECK(r.after==24);
  r.sample(80,true,41000);r.idle();CHECK(r.peak==41);}
 // Pull timing: 3000 to 6000 rpm at 500 rpm/s is 6 s, crossing between samples.
 PullMeter p;uint32_t at=0;
 auto runPull=[&](float from,float to,float boost){for(float v=from;v<=to;v+=37,at+=74){p.pedal(95,at);p.rpm(v,at);p.boost(boost,at);p.timing(12);p.chargeAir(40);}p.pedal(5,at);at+=3000;};
 runPull(2500,6400,80);CHECK(p.count()==1&&fabsf(p.last().seconds-6)<.02f&&p.last().peakBoost==80&&!p.previous().have);
 runPull(3500,6400,84);CHECK(p.count()==2&&isnan(p.last().seconds)&&p.previous().peakBoost==80);
 runPull(2500,3600,90);CHECK(p.count()==2);                            // too short
 for(float v=2500;v<4600;v+=37,at+=74){p.pedal(95,at);p.rpm(v,at);p.boost(70,at);}p.tick(at+2000);CHECK(p.count()==3&&!p.active());   // readings stopped
 // Graph memory.
 MinuteRange m;m.clear();float lo,hi;CHECK(!m.get(lo,hi));m.open(1);m.add(0,5);m.add(0,-3);CHECK(m.get(lo,hi)&&lo==-3&&hi==5);for(int b=1;b<=13;b++){m.open(b);m.add(b,1);}CHECK(m.get(lo,hi)&&lo==1&&hi==1);
 TripTrace q;for(int s=0;s<4000;s++)q.add(s,float(s/20));CHECK(q.count>=50&&q.count<=100&&q.step==64&&abs(q.kmh[10]-10*64/20)<=4);q.add(3,9);CHECK(q.count==1&&q.step==1);
}

int main(int argc,char **argv){
 {// the gauge's graph curve: exact peaks, rounded steps, no overshoot, holes kept
  const float speed[]={50,50,51,51,52,52,53,60,53,53,52,NAN,40,41};
  auto at=[&](int k){return k<14?speed[k]:NAN;};
  CHECK(traceSmooth(at,7)==60&&traceSmooth(at,0)==50&&!isfinite(traceSmooth(at,10.5f))&&!isfinite(traceSmooth(at,11))&&isfinite(traceSmooth(at,12.5f)));
  float before=traceSmooth(at,0),widest=0;
  for(float x=.05f;x<=10;x+=.05f){const float v=traceSmooth(at,x);CHECK(v<=60.001f&&v>=49.999f);if(x<4.5f){CHECK(v>=before-.001f);widest=fmaxf(widest,v-before);}before=v;}
  CHECK(widest<.12f);
 }

 if(argc>1)folder=argv[1];
 pure();
 store.begin();viewsBegin();touchUiBegin();fakeNow=100000;
 f.rec.km=23.4f;f.rec.peakBoostKpa=83;f.rec.peakCoolantC=94;f.rec.day=-1;
 // Full screen has its own part below; the rest leaves long gaps between touches.
 CHECK(touchSettingValue(24)==1&&touchSetSetting("full",0)&&!touchSetSetting("full",4));
 // Every startup animation fits the shape list on every frame, ends on the
 // pages and leaves nothing behind. A touch skips it.
 {
  haveClips=false;settle();const std::vector<uint16_t> page(glass,glass+TW*TH);auto same=[&]{return std::equal(page.begin(),page.end(),glass);};
  for(uint8_t s=0;s<INTRO_COUNT;s++){
   CHECK(touchSetIntro(s)&&touchIntro()==s);const uint32_t began=fakeNow;
   if(s==IN_OFF){frame();CHECK(same());break;}
   for(int ms=0;ms<3500;ms+=20){
    fakeNow=began+uint32_t(ms);frame();char name[24];snprintf(name,sizeof(name),"i%d-%04d",s,ms);if(ms%100==0&&s<IN_SHUFFLE)shot(name);
    if(ms==2300)CHECK(!same());
   }
   // The line of light it ends on opens the page, and nothing of that is left either.
   fakeNow=began+3500;frame();CHECK(!same());for(int ms=20;ms<1040;ms+=20){fakeNow=began+3500+uint32_t(ms);frame();}
   fakeNow+=60;frame();CHECK(same());gfxForget();frame();CHECK(same());
  }
  CHECK(!touchSetIntro(INTRO_COUNT)&&touchIntro()==IN_OFF);touchUiIntro(fakeNow,3);frame();CHECK(same());
  for(uint32_t seed=0;seed<9;seed++){CHECK(touchSetIntro(IN_SHUFFLE));touchUiIntro(fakeNow,seed);fakeNow+=2300;frame();CHECK(!same());tap(96,220);CHECK(on("Drive")&&same());}
  haveClips=true;
  CHECK(touchSetIntro(IN_RINGS));tap(160,120);CHECK(same());fakeNow=100000;
 }
 for(auto &m:f.faults)m.observed=m.complete=true;f.faults[0].count=1;f.faults[0].records[0]={0x045500,4};
 run(70);frame();
 CHECK(on("Drive"));shot("01-drive");
 // Unchanged readings send nothing; a changed one sends a little.
 frame();CHECK(frame()==0);run(.1f);{const int n=frame();CHECK(n>0&&n<120);printf("cells for one new set of readings: %d of 300\n",n);}
 tap(96,220);CHECK(on("Power"));shot("02-power-empty");tap(100,180);CHECK(on("Pulls"));shot("03-pulls-empty");tap(290,20);tap(20,20);CHECK(on("Power"));
 tap(100,90);CHECK(on("Compare"));shot("03-compare-empty");tap(20,20);
 pull(80.5f);tap(100,90);shot("03-compare-one");tap(20,20);pull(84);car={};CHECK(touchPulls().count()==2);run(30);shot("04-power");tap(100,180);shot("05-pulls");tap(290,20);CHECK(on("Compare"));shot("05-compare");
 slide(60,130,250,130,false);shot("05-compare-drag");lift(250,130);CHECK(on("Compare"));tap(80,220);tap(290,20);CHECK(touchPinned().have);car={};pull(78);car={};run(2);shot("05-compare-kept");tap(290,20);CHECK(!touchPinned().have);
 tap(20,20);CHECK(on("Pulls"));tap(20,20);CHECK(on("Power"));
 car.rpm=5480;car.boost=81;car.pedal=100;car.timing=13.2f;car.lam=car.cmd=.85f;run(.5f);shot("06-power-pull");car={};run(3);
 swipe(TE_LEFT);CHECK(on("Temps"));shot("07-temps");
 // Charge air: recovery after the pull, then the heat map.
 run(30);tap(160,150);CHECK(on("Charge air"));shot("07-soak");tap(290,20);CHECK(on("Heat map"));shot("07-heat");tap(70,70);tap(120,150);shot("07-heat-two");tap(70,70);tap(20,20);CHECK(on("Charge air"));tap(200,120);CHECK(on("Detail"));tap(20,20);CHECK(on("Charge air"));tap(20,20);CHECK(on("Temps"));
 swipe(TE_LEFT);CHECK(on("Fuel"));run(30);shot("08-fuel");tap(150,100);CHECK(on("Detail"));shot("09-detail-lambda");tap(160,160);CHECK(on("Banks"));tap(20,20);tap(20,20);CHECK(on("Fuel"));
 tap(100,160);CHECK(on("Banks"));shot("09-banks");tap(290,20);CHECK(on("Trio"));shot("09-trio-fuel");tap(20,20);tap(20,20);CHECK(on("Fuel"));
 swipe(TE_LEFT);CHECK(on("More"));shot("10-more");
 tap(80,50);CHECK(on("Health"));shot("11-health");tap(100,50);CHECK(on("Code"));shot("12-code");tap(20,20);CHECK(on("Health"));
 f.faults[1].count=2;f.faults[1].records[0]={0x073000,9};f.faults[1].records[1]={0xC10000,8};frame();tap(100,85);CHECK(on("Code"));shot("13-code-gearbox");tap(300,20);shot("14-code-second");tap(20,20);tap(20,20);CHECK(on("More"));
 tap(80,90);CHECK(on("Trip"));shot("15-trip");slide(60,110,200,110);shot("15-trip-cursor");tap(100,160);shot("15-trip-more");tap(20,20);tap(80,130);CHECK(on("Pulls"));tap(20,20);CHECK(on("More"));
 // Quick settings, then every page of Settings.
 const int b=config.brightness;tap(240,90);CHECK(config.brightness!=b);
 tap(240,50);CHECK(touchNight());tap(32,220);shot("17-night");tap(288,220);tap(240,50);CHECK(!touchNight());
 settings();shot("40-settings");
 tap(240,60);CHECK(on("Shift"));shot("41-shift");tap(230,150);const int was=config.options.shiftRpm;tap(280,150);CHECK(config.options.shiftRpm==was+100);tap(130,150);CHECK(config.options.shiftRpm==was);
 tap(210,105);CHECK(config.options.shiftStyle==4);tap(280,20);fakeNow+=1500;shot("41-shift-edges");fakeNow+=2000;tap(280,105);tap(280,20);fakeNow+=2300;shot("41-shift-both");fakeNow+=3000;tap(140,105);CHECK(config.options.shiftStyle==3);tap(20,20);CHECK(on("Settings"));
 tap(80,215);CHECK(on("Units"));shot("42-units");tap(260,60);CHECK(!config.options.tempUnit&&config.options.pressureUnit==2);tap(32,20);tap(290,20);CHECK(on("Drive"));run(1);shot("16-drive-metric");settings();tap(80,215);tap(140,60);CHECK(config.options.tempUnit==1&&config.options.pressureUnit==1);tap(20,20);
 tap(80,160);CHECK(on("Appearance"));shot("43-look");tap(170,55);shot("43-look-mint");tap(290,215);tap(210,175);tap(32,20);tap(290,20);run(1);shot("44-large-only");settings();tap(80,160);tap(210,215);tap(290,175);tap(130,55);tap(20,20);
 tap(240,110);CHECK(on("Touch"));shot("45-touch");tap(290,90);tap(210,55);CHECK(touchUiHoldMs()==800);tap(20,20);tap(290,20);tap(240,120);CHECK(on("Detail"));tap(20,20);hold(240,120);CHECK(on("Drive"));shot("45-locked");lift(240,120);settings();tap(240,110);tap(210,90);tap(130,55);CHECK(touchUiHoldMs()==500);
 tap(290,175);tap(20,20);tap(290,20);fakeNow+=4000;run(1);shot("45-left-hand");settings();tap(240,110);tap(210,175);tap(20,20);
 tap(240,160);CHECK(on("Startup"));shot("46-startup");tap(160,155);CHECK(on("Animation"));shot("46-animation-0");
 tap(80,130);CHECK(touchIntro()==IN_BAR);fakeNow+=3600;settle();tap(80,90);CHECK(touchIntro()==IN_RINGS);tap(5,5);CHECK(on("Animation"));   // the touch only skips it
 tap(240,50);shot("46-animation-1");
 // Each clip plays for its own length; two of them end on the logo; a missing one is not offered.
 for(int c=0;c<INTRO_CLIPS;c++){
  clipAsked=-1;tap(c%2?240:80,84+c/2*34);CHECK(touchIntro()==IN_DRL+c);frame();CHECK(clipAsked==c&&clipAt<200);
  fakeNow+=2900+c*100-clipAt;clipAsked=-1;frame();CHECK(clipAsked==c);fakeNow+=700;clipAsked=-1;frame();CHECK(clipAsked==-1);
  if(IN_DRL+c==IN_FRONT||IN_DRL+c==IN_LIGHTTUNNEL){shot("46-clip-logo");fakeNow+=1500;frame();}
  tap(1,239);CHECK(on("Animation"));                              // nothing left to skip
 }
 haveClips=false;frame();tap(80,84);CHECK(touchIntro()==IN_SCAN);clipAsked=-1;touchUiIntro(fakeNow,0);frame();CHECK(clipAsked==-1&&touchClips()==0);fakeNow+=3600;settle();haveClips=true;CHECK(touchClips()==INTRO_CLIPS);
 {TouchIntro all;uint32_t seen=0,at;for(uint32_t s=0;s<14;s++){all.start(0,IN_SHUFFLE,s,clipMs);const int c=all.showing(0,at);seen|=c>=0?1u<<c:1u<<30;}CHECK(seen==((1u<<30)|((1u<<INTRO_CLIPS)-1)));}
 tap(80,50);tap(80,90);CHECK(touchIntro()==IN_RINGS);tap(5,5);tap(20,20);CHECK(on("Startup"));tap(20,20);
 tap(240,215);CHECK(on("Tools"));shot("47-tools");tap(80,60);CHECK(on("Connection"));shot("48-connection");tap(20,20);tap(80,215);CHECK(on("Reset"));shot("49-reset");tap(80,195);CHECK(on("Tools")&&touchPulls().last().have);
 tap(240,215);CHECK(on("About"));shot("50-about");f.crashes=2;shot("50-about-crash");f.crashes=0;tap(20,20);
 tap(240,110);CHECK(on("Test"));shot("51-test");slide(40,66,200,150,false);shot("51-test-dot");lift(200,150);tap(20,20);CHECK(on("Tools"));
 tap(80,110);CHECK(on("Tools"));                                     // no alert yet
 tap(240,160);CHECK(on("Clean"));shot("52-clean");tap(20,20);tap(160,120);CHECK(on("Clean"));fakeNow+=20100;frame();CHECK(on("Tools"));
 // Layouts: presets with undo, the owner's own kept, and editing by tap or drag.
 {
  uint8_t mine[6];auto slots=[&](uint8_t *o){for(int i=0;i<6;i++)o[i]=i<2?config.panels[0].ids[i]:config.panels[1].ids[i-2];};
  settings();tap(80,110);CHECK(on("Layout"));shot("53-layouts");tap(240,50);shot("53-readings");tap(80,128);uint8_t now[6];slots(now);CHECK(now[0]==SIG_ENGINE_SPEED&&now[2]==SIG_PEDAL_D);shot("53-layouts-boost");tap(290,20);slots(now);CHECK(now[2]!=SIG_PEDAL_D);fakeNow+=4000;frame();
  tap(290,20);CHECK(on("Edit"));shot("54-edit");slots(mine);tap(40,170);shot("54-edit-picked");tap(200,170);slide(200,110,40,170,false);shot("54-edit-drag");lift(40,170);
  slots(now);CHECK(!memcmp(now,mine,6));tap(160,20);tap(160,20);tap(290,20);CHECK(on("Drive"));slots(now);CHECK(memcmp(now,mine,6)!=0);shot("54-edit-saved");tap(290,20);slots(now);CHECK(!memcmp(now,mine,6));fakeNow+=4000;run(1);
  settings();tap(80,110);tap(290,20);tap(40,170);tap(160,220);CHECK(on("Replace"));tap(160,60);CHECK(on("Edit"));tap(50,20);CHECK(on("Layout"));slots(now);CHECK(!memcmp(now,mine,6));
  tap(80,50);
  for(int face=1;face<FACES;face++){tap(float(face%5*64+30),float(face/5*63+90));CHECK(touchSettingValue(23)==face);tap(20,20);tap(290,20);CHECK(on("Drive"));run(1);char n[24];snprintf(n,sizeof(n),"55-face-%d",face);shot(n);
   tap(200,170);tap(20,20);tap(200,18);CHECK(on("Rewind"));tap(240,220);snprintf(n,sizeof(n),"55-rewind-%d",face);shot(n);settings();tap(80,110);tap(290,215);snprintf(n,sizeof(n),"55-bar-%d",face);tap(20,20);tap(290,20);CHECK(on("Drive")&&touchSettingValue(25)==1);shot(n);settings();tap(80,110);tap(210,215);CHECK(touchSettingValue(25)==0);tap(290,20);snprintf(n,sizeof(n),"55-edit-%d",face);shot(n);tap(20,20);}
  tap(30,90);tap(240,50);tap(240,215);CHECK(on("Layout"));tap(80,50);fakeNow+=4000;tap(20,20);tap(290,20);config=defaultConfig();
 }
 // Full screen: every page and style, with the RPM bar and without; a warning brings the top line back.
 {
  auto wait=[&]{fakeNow+=100;run(10.5f);frame();};char n[32];const uint16_t tabInk=glass[TW*198+20];(void)tabInk;
  auto tabs=[&]{gfxForget();frame();return glass[TW*198+20]!=0&&glass[TW*198+316]!=0;};
  CHECK(touchSetSetting("full",1));tap(32,220);run(9);frame();CHECK(tabs());run(2);CHECK(!tabs());
  // The first touch only wakes it, wherever it lands and however long it is.
  touchUiEvent(ev(TE_DOWN,240,120),fakeNow);frame();CHECK(tabs());touchUiEvent(ev(TE_HOLD,240,120),fakeNow);frame();lift(240,120);CHECK(on("Drive"));tap(240,120);CHECK(on("Detail"));tap(20,20);
  wait();tap(288,220);CHECK(on("Drive")&&tabs());wait();swipe(TE_LEFT);CHECK(on("Power")&&tabs());
  for(int page=0;page<4;page++){tap(float(page*64+32),220);run(25);wait();CHECK(!tabs());snprintf(n,sizeof(n),"70-full-page-%d",page);shot(n);tap(160,120);}
  tap(288,220);wait();CHECK(tabs());                                  // More keeps its buttons
  tap(32,220);tap(240,120);CHECK(on("Detail"));wait();shot("71-full-detail");tap(160,100);CHECK(on("Detail"));shot("71-detail-awake");tap(20,20);
  for(int face=0;face<FACES;face++){
   CHECK(touchSetSetting("face",face));
   for(int bar=0;bar<2;bar++){CHECK(touchSetSetting("bar",bar));tap(20,120);if(!on("Drive"))tap(20,20);snprintf(n,sizeof(n),"72-face-%d-%d-a",face,bar);shot(n);wait();CHECK(!tabs());snprintf(n,sizeof(n),"72-face-%d-%d-full",face,bar);shot(n);tap(160,120);}
   CHECK(touchSetSetting("bar",face==0));
  }
  car.cool=112;run(1);wait();if(glass[TW*5+5]==rgb(0xd92a20))tap(5,5);snprintf(n,sizeof(n),"73-full-warning");CHECK(touchSetSetting("face",0));wait();shot(n);car={};run(3);tap(160,120);
  car.rpm=6600;wait();shot("73-full-shift");car={};run(3);tap(160,120);
  car.cool=117;wait();CHECK(glass[TW*5+5]==rgb(0xd92a20));tap(5,5);CHECK(glass[TW*5+5]==0&&tabs());car={};run(20);tap(160,120);if(!on("Drive"))tap(20,20);
  f.car=false;f.preview=true;wait();shot("73-full-simulation");f.preview=false;f.car=true;run(1);tap(160,120);if(!on("Drive"))tap(20,20);
  f.car=false;wait();CHECK(tabs());f.car=true;run(1);                 // no data: the page that says why, with its buttons
  CHECK(touchSetSetting("full",0));frame();fakeNow+=4000;
 }
 // Calculated readings: right numbers, blank when a part is missing, and drawn everywhere.
 {
  const auto keep=config;wobble=0;car={};car.chg=45;car.amb=20;car.lam=.98f;run(3);float v=0,lo,hi,mean;
  CHECK(touchValue(SLOT_OVER,v)&&fabsf(v-25)<.01f&&touchValue(SLOT_TRIM_1,v)&&fabsf(v-7.6f)<.01f&&touchValue(SLOT_TRIM_2,v)&&fabsf(v-2.5f)<.01f&&touchValue(SLOT_MIXTURE,v)&&fabsf(v+2)<.01f);
  CHECK(touchValue(SLOT_CLOCK,v)&&v==462&&touchValue(SLOT_DISTANCE,v)&&v==f.rec.km&&touchValue(SLOT_DRIVE_TIME,v)&&touchValue(SLOT_AVERAGE_SPEED,v));
  CHECK(!touchValue(SLOT_RAIL_GAP,v)&&!touchValue(SLOT_FAN_AVERAGE,v)&&!touchValue(239,v)&&!touchValue(SLOT_EMPTY,v));
  auto more=[](float){store.set(SIG_RAIL_PRESSURE_TARGET,8950,VALID,fakeNow,fakeNow);store.set(SIG_FAN_1_ACTIVATION,40,VALID,fakeNow,fakeNow);store.set(SIG_FAN_2_ACTIVATION,20,VALID,fakeNow,fakeNow);};
  run(20,more);CHECK(touchValue(SLOT_RAIL_GAP,v)&&fabsf(v+350)<.01f&&touchValue(SLOT_FAN_AVERAGE,v)&&v==30);
  CHECK(fabsf(touchBack(SLOT_OVER,2)-25)<.1f&&touchSpan(SLOT_TRIM_1,15,lo,hi,mean)&&fabsf(mean-7.6f)<.1f);
  car.lam=2;run(2,more);CHECK(!touchValue(SLOT_MIXTURE,v));car.lam=1;run(5,more);
  f.trip=false;CHECK(!touchValue(SLOT_DISTANCE,v));f.trip=true;
  const uint8_t sets[2][6]={{SIG_LAMBDA_B1S1,SLOT_MIXTURE,SLOT_TRIM_1,SLOT_TRIM_2,SLOT_OVER,SLOT_RAIL_GAP},{SLOT_CLOCK,SLOT_DISTANCE,SLOT_DRIVE_TIME,SLOT_AVERAGE_SPEED,SLOT_FAN_AVERAGE,SIG_FUEL_SYSTEM_STATUS}};
  for(int k=0;k<2;k++){
   GaugeConfig g=config;for(int i=0;i<6;i++)(i<2?g.panels[0].ids[i]:g.panels[1].ids[i-2])=sets[k][i];CHECK(screenApplyConfig(g));
   uint8_t ids[GAUGE_VISIBLE_CAPACITY];const uint8_t c=touchUiVisible(ids,sizeof(ids));for(uint8_t i=0;i<c;i++)CHECK(ids[i]<SIG_COUNT);if(!k)CHECK(std::find(ids,ids+c,SIG_RAIL_PRESSURE_TARGET)!=ids+c&&std::find(ids,ids+c,SIG_ENGINE_SPEED)!=ids+c);
   for(int face=0;face<FACES;face++){CHECK(touchSetSetting("face",face));tap(32,220);run(1,more);char n[24];snprintf(n,sizeof(n),"74-calc-%d-%d",k,face);shot(n);}
   CHECK(touchSetSetting("face",0));
   tap(240,120);CHECK(on("Detail"));run(1,more);shot(k?"75-detail-distance":"75-detail-mixture");tap(20,20);tap(200,18);CHECK(on("Rewind"));tap(20,20);if(!on("Drive"))tap(290,20);
   hold(288,220);lift(288,220);tap(160,160);CHECK(on("Snapshot"));tap(290,20);car.chg=52;car.lt1=9;run(2,more);shot(k?"75-snap-trip":"75-snap-fuel");car={};tap(20,20);if(!on("Drive"))tap(32,220);
  }
  fakeNow+=60000;viewsTick(fakeNow);frame();tap(40,120);shot("75-detail-blank");tap(20,20);config=keep;wobble=1;run(20);
 }
 // The clip file: read back as written, refused when any of it is wrong.
 {
  std::vector<uint32_t> w(4+4+4);uint8_t *b=reinterpret_cast<uint8_t *>(w.data());std::vector<uint8_t> d;
  const uint32_t tables[]={0,uint32_t(2|66u<<16),2,uint32_t(1|50u<<16),48,58,68,75};memcpy(b+16,tables,32);
  memcpy(b,"AOBC",4);const uint16_t vc[2]={1,2};memcpy(b+4,vc,4);const uint32_t bytes=75;memcpy(b+8,&bytes,4);const uint32_t sum=ClipFile::crc(b+16,32);memcpy(b+12,&sum,4);
  std::vector<uint32_t> room(32);memcpy(room.data(),b,48);uint8_t *r=reinterpret_cast<uint8_t *>(room.data());ClipFile c;size_t n=0;
  CHECK(c.open(r,128)&&c.clips()==2&&c.ms(0)==132&&c.ms(1)==50&&c.ms(2)==0&&c.at(0,0)==0&&c.at(0,66)==1&&c.at(0,132)==-1&&c.at(1,49)==2);
  CHECK(c.picture(2,n)==r+68&&n==7);CHECK(!c.open(r,74)&&!c.clips()&&c.at(0,0)==-1);r[20]^=1;CHECK(!c.open(r,128));r[20]^=1;r[4]=2;CHECK(!c.open(r,128));CHECK(!c.open(nullptr,0));
 }
 // The later readings: words, signs, a likely mark, over range, and graphs from shared memory.
 {
  const auto keep=config;wobble=0;static bool over=false;static float drag;drag=20;
  auto more=[](float){auto put=[](uint8_t id,float v,uint8_t q=VALID){store.set(id,v,q,fakeNow,fakeNow);};
   put(SIG_GEAR_UDS,10);put(SIG_DID_39C1,149);put(SIG_DID_437C,-31);put(SIG_TIMING_RETARD_CYL1,-3.75f);put(SIG_DID_29D1,over?327.67f:189,over?OUT_OF_RANGE:VALID);put(SIG_DI_COUNT,6320781);
   put(SIG_DID_2025,511);put(SIG_DID_5122,0,NOT_AVAILABLE);put(SIG_DID_296F,534);put(SIG_TCU_DID_2131,-12);put(SIG_DID_4190,327.67f,OUT_OF_RANGE);put(SIG_OIL_PRESSURE_UDS,drag);};
  const uint8_t sets[3][6]={{SIG_GEAR_UDS,SIG_DID_39C1,SIG_TIMING_RETARD_CYL1,SIG_DID_437C,SIG_DID_29D1,SIG_DI_COUNT},{SIG_TIMING_RETARD_CYL1,SIG_DID_29D1,SIG_DID_2025,SIG_DID_296F,SIG_DID_5122,SIG_GEAR_UDS},{SIG_DID_437C,SIG_DI_COUNT,SIG_TCU_DID_2131,SIG_DID_4190,SIG_OIL_PRESSURE_UDS,SIG_DID_39C1}};
  float v,lo,hi;
  for(int k=0;k<3;k++){
   GaugeConfig g=config;for(int i=0;i<6;i++)(i<2?g.panels[0].ids[i]:g.panels[1].ids[i-2])=sets[k][i];CHECK(screenApplyConfig(g));over=k==1;
   for(int face=0;face<FACES;face++){CHECK(touchSetSetting("face",face));tap(32,220);run(face?1:20,more);char n[24];snprintf(n,sizeof(n),"76-new-%d-%d",k,face);shot(n);}
   CHECK(touchSetSetting("face",0));
   if(!k){CHECK(touchValue(SIG_DID_39C1,v)&&fabsf(v-50)<.01f&&touchRange(SIG_DID_437C,lo,hi)&&lo==-31&&isfinite(touchBack(SIG_TIMING_RETARD_CYL1,10)));CHECK(touchValue(SIG_DID_29D1,v)&&v==189);}
   if(k==1){CHECK(!touchValue(SIG_DID_29D1,v)&&!touchValue(SIG_DID_5122,v));}
   if(k==2){CHECK(!touchValue(SIG_DID_4190,v));drag=35;run(1,more);drag=10;run(2,more);CHECK(viewPeak(SIG_OIL_PRESSURE_UDS,v)&&v==35&&viewPeak(SIG_GEAR_UDS,v)&&v==10&&!viewPeak(SIG_DID_4190,v));}
   tap(60,120);CHECK(on("Detail"));run(1,more);char n[24];snprintf(n,sizeof(n),"76-detail-%d-0",k);shot(n);tap(20,20);tap(240,120);CHECK(on("Detail"));run(1,more);snprintf(n,sizeof(n),"76-detail-%d-1",k);shot(n);tap(20,20);
   for(int i=2;i<6;i++){tap(float(40+(i-2)*80),170);if(on("Detail")){run(1,more);snprintf(n,sizeof(n),"76-detail-%d-%d",k,i);shot(n);tap(20,20);}}
  }
  config=keep;wobble=1;car={};run(20);viewsResetPeaks();CHECK(!viewPeak(SIG_OIL_PRESSURE_UDS,v));
 }
 // Rewind, focus, dragging a graph, snapshot, shortcuts.
 run(20);tap(200,18);CHECK(on("Rewind"));shot("56-rewind");slide(300,130,120,130);shot("56-rewind-back");tap(80,220);tap(240,220);shot("56-rewind-dash");tap(290,20);CHECK(on("Drive"));
 tap(240,120);tap(60,70);CHECK(on("Focus"));shot("57-focus");tap(160,100);CHECK(on("Detail"));slide(280,120,150,120,false);shot("57-detail-drag");lift(150,120);CHECK(on("Detail"));tap(20,20);
 hold(288,220);CHECK(on("Shortcuts"));shot("58-shortcuts");lift(288,220);tap(160,160);CHECK(on("Snapshot"));shot("59-snapshot-empty");tap(290,20);car.oil=104;car.chg=52;car.boost=20;run(3);shot("59-snapshot");car={};tap(20,20);CHECK(on("Drive"));run(3);
 // Hold to replace; a reading already shown swaps places.
 tap(32,220);hold(40,170);CHECK(on("Replace"));shot("18-replace");tap(50,110);CHECK(on("Drive")&&config.panels[1].ids[0]==SIG_BOOST_ACTUAL_A&&config.panels[0].ids[1]==SIG_OIL_TEMP);
 hold(200,120);tap(50,110);hold(40,170);tap(300,220);frame();shot("19-replace-2");tap(20,20);CHECK(on("Drive"));
 // Every page of the choice, the group list, and a page back.
 hold(40,170);for(int k=0;k<TOUCH_PAGES.count;k++){char n[24];snprintf(n,sizeof(n),"19-pick-%02d",k);run(1);frame();shot(n);tap(300,220);}CHECK(on("Replace"));
 tap(20,220);tap(160,220);CHECK(on("Groups"));frame();shot("19-groups");tap(240,90);CHECK(on("Replace"));frame();shot("19-groups-chosen");tap(20,20);CHECK(on("Drive"));
 for(int i=0;i<TOUCH_LABELS;i++){touchUiEvent(ev(TE_HOLD,40,170),fakeNow);frame();int page=0;while(TOUCH_PAGES.first[page+1]<=i)page++;const int at=i-TOUCH_PAGES.first[page];for(int k=0;k<page;k++)tap(300,220);tap(float(at%3*107+50),float(36+at/3*53+20));CHECK(on("Drive"));CHECK(config.panels[1].ids[0]==TOUCH_LABEL[i].id||config.panels[0].ids[0]==TOUCH_LABEL[i].id);frame();tap(40,170);CHECK(on("Detail"));frame();if(i%5==0){tap(160,160);if(!on("Detail"))tap(20,20);}tap(20,20);CHECK(on("Drive"));}
 config=defaultConfig();f.saveFails=true;hold(40,170);tap(50,120);CHECK(on("Replace"));f.saveFails=false;tap(20,20);fakeNow+=4000;run(1);
 tap(240,120);CHECK(on("Detail"));run(20);shot("20-detail-boost");tap(20,20);tap(200,170);shot("21-detail");tap(20,20);
 // Marks: undo, sent after the undo time, answered by the phone.
 const TouchMark *m;tap(290,18);CHECK(touchMarks(m)==1);shot("22-marked");CHECK(!touchMarkDue(m[0],fakeNow));tap(290,18);CHECK(touchMarks(m)==0);
 tap(290,18);run(5);CHECK(touchMarks(m)==1&&touchMarkDue(m[0],fakeNow));touchMarkAnswer(m[0].id,true);CHECK(!touchMarkDue(m[0],fakeNow));
 f.phone=false;tap(290,18);CHECK(touchMarks(m)==1);shot("23-no-phone");f.phone=true;fakeNow+=4000;run(1);tap(290,18);run(5);touchMarkAnswer(m[1].id,false);shot("24-mark-lost");fakeNow+=4000;run(1);
 // Shift light and alarms.
 car.rpm=6600;run(1);shot("25-shift");car={};run(3);
 car.cool=117;run(1);shot("26-alarm");tap(160,200);shot("27-alarm-dismissed");run(2);frame();car.cool=100;run(1);frame();car.cool=117;run(1);frame();CHECK(glass[TW*5+5]==0);car.cool=100;run(16);frame();car.cool=117;run(1);gfxForget();frame();CHECK(glass[TW*5+5]==rgb(0xd92a20));tap(5,5);CHECK(glass[TW*5+5]==0);
 config.options.alertsOn=0;car.cool=100;run(1);frame();car.cool=117;run(1);frame();CHECK(glass[TW*5+5]==0);config.options.alertsOn=1;car={};run(3);
 // Voltage: only once the engine has settled, and only when it stays low.
 const auto red=[&]{frame();return glass[TW*5+5]==rgb(0xd92a20);};
 car.volts=12.2f;run(1);CHECK(!red());car.volts=14.1f;run(1);CHECK(!red());car.volts=12.2f;run(.2f);CHECK(!red());run(2);CHECK(!red());run(2);CHECK(red());shot("28-volts");tap(5,5);car={};run(16);
 wobble=0;car.rpm=0;car.volts=11.8f;for(int i=0;i<4;i++){run(1);CHECK(!red());}                                   // key on
 for(auto s:{std::pair<float,float>{224,9.4f},{810,11.4f},{1345,11},{1813,10.9f},{2089,11}}){car.rpm=s.first;car.volts=s.second;run(.2f);CHECK(!red());}   // the start of Dec 26
 car.volts=13.8f;for(int i=0;i<8;i++){run(1);CHECK(!red());}
 car.rpm=0;run(1);CHECK(!red());car.rpm=900;car.volts=11.9f;for(int i=0;i<7;i++){run(1);CHECK(!red());}for(int i=0;i<4;i++){run(1);red();}CHECK(red());tap(5,5);wobble=1;car={};run(16);   // no charge: still told
 car.volts=12.2f;run(4);frame();tap(5,5);car.rpm=0;wobble=0;run(1);frame();CHECK(glass[TW*5+5]==0);wobble=1;car={};run(3);
 car.chg=62;car.amb=17;run(1);shot("29-soak");tap(5,5);CHECK(glass[TW*5+5]==0);car={};run(3);
 // Cold start: oil climbing 6 C a minute.
 car.oil=40;car.cool=60;car.atf=30;car.chg=12;car.iat=9;car.amb=4;car.rpm=1120;car.boost=-57;run(65,[](float t){car.oil=44+t*.1f;car.cool=62+t*.12f;});tap(160,220);shot("30-cold");car={};run(3);
 // No car: every reason, and nothing stale.
 f.car=false;f.adapter=false;tap(32,220);fakeNow+=60000;viewsTick(fakeNow);
 shot("31-connecting");f.fail=LF_NO_ANSWER;f.failures=3;
 f.bonded=false;fakeNow+=3000;shot("32-first-time");f.adapter=true;shot("33-waiting-car");
 tap(290,18);CHECK(touchMarks(m)==2);tap(288,220);CHECK(on("More"));shot("34-more-offline");tap(80,90);shot("35-last-drive");tap(20,20);tap(32,220);
 f.dbm=-104;f.adapter=false;fakeNow+=3000;shot("36-out-of-range");tap(100,170);CHECK(on("Connection"));shot("36-connection-far");tap(20,20);f.dbm=-71;f.adapter=true;
 // Simulation: refused with car data, scenes, the pedal, and Stop on the page.
 f.car=true;f.trip=true;run(1);settings();tap(80,60);CHECK(on("Simulation"));shot("60-sim-refused");tap(290,60);CHECK(!f.preview&&on("Simulation"));fakeNow+=6000;f.car=false;frame();shot("60-sim-off");tap(290,60);CHECK(f.preview&&on("Drive"));run(20);shot("61-sim-drive");
 settings();shot("61-settings-sim");tap(80,60);shot("60-sim-on");tap(120,105);CHECK(f.scene==SCENE_COLD);tap(160,160);CHECK(on("Pedal")&&f.hand);shot("62-pedal");slide(20,210,240,210);CHECK(fabsf(f.pedal-76)<3);tap(80,155);CHECK(f.hot);shot("62-pedal-set");tap(290,20);CHECK(on("Simulation")&&!f.hand);
 tap(20,20);tap(290,20);for(int i=0;i<5;i++){frame();char n[24];snprintf(n,sizeof(n),"63-sim-page-%d",i);shot(n);swipe(TE_LEFT);}
 tap(32,220);tap(285,18);CHECK(!f.preview);f.replay=f.preview=true;run(1);shot("64-replay");f.replay=f.preview=false;
 // From a cold start Temps shows until the oil is warm, unless a page was chosen.
 CHECK(touchSettingValue(24)==0);CHECK(touchSetSetting("warm",1)&&!touchSetSetting("warm",2)&&!touchSetSetting("",1)&&!touchSetSetting("no such",1)&&touchSetSetting("start",1));
 f.car=true;car.oil=40;touchUiBegin();run(1);frame();CHECK(on("Temps"));car.oil=81;run(1);frame();CHECK(on("Power"));car.oil=40;run(1);frame();CHECK(on("Power"));
 touchUiBegin();run(1);settle();CHECK(on("Temps"));tap(32,220);car.oil=90;run(1);frame();CHECK(on("Drive"));car={};
 CHECK(touchSetSetting("warm",0)&&touchSetSetting("back",1)&&touchSetSetting("start",0));tap(96,220);fakeNow+=14000;frame();CHECK(on("Power"));fakeNow+=2000;frame();CHECK(on("Drive"));CHECK(touchSetSetting("back",0));
 // The moments before an alarm are kept.
 run(20);car.cool=117;run(1);frame();run(2);tap(5,5);car={};run(3);settings();tap(240,215);shot("65-tools-alert");tap(80,110);CHECK(on("Rewind"));shot("65-last-alert");tap(20,20);
 // Alignment. The new one is saved only after a tap lands on Keep.
 tap(240,60);CHECK(on("Align"));shot("37-align");
 const float px[4][2]={{24,24},{296,24},{296,216},{24,216}};const auto &c=TOUCH_CAL;const float d=c.ax*c.by-c.bx*c.ay;
 for(auto &q:px){const float u=q[0]-c.cx,v=q[1]-c.cy;touchUiEvent({TE_TAP,0,0,(u*c.by-c.bx*v)/d,(c.ax*v-u*c.ay)/d},fakeNow);frame();}
 CHECK(on("Test"));shot("37-align-keep");tap(290,20);CHECK(on("Tools"));CHECK(fabsf(touchUiCal().bx-TOUCH_CAL.bx)<1e-4f);
 tap(240,60);for(auto &q:px){const float u=q[0]-9-c.cx,v=q[1]-c.cy;touchUiEvent({TE_TAP,0,0,(u*c.by-c.bx*v)/d,(c.ax*v-u*c.ay)/d},fakeNow);frame();}
 CHECK(on("Test")&&fabsf(touchUiCal().cx-TOUCH_CAL.cx)>5);fakeNow+=21000;frame();CHECK(on("Tools")&&fabsf(touchUiCal().cx-TOUCH_CAL.cx)<.1f);fakeNow+=4000;
 touchUiBegin();settle();CHECK(fabsf(touchUiCal().bx-TOUCH_CAL.bx)<1e-4f);
 // Old layouts are fitted, not refused.
 GaugeConfig g=config;g.panels[0]={4,{SIG_FUEL_LEVEL,1,2,3},VIEW_QUAD};
 g.panels[0].ids[0]=SIG_VEHICLE_SPEED;g.panels[1]={1,{SIG_FUEL_LEVEL,SLOT_EMPTY,SLOT_EMPTY,SLOT_EMPTY},VIEW_BIG};
 CHECK(!configValid(g));CHECK(screenApplyConfig(g));CHECK(config.panels[0].count==2&&config.panels[0].ids[0]==SIG_VEHICLE_SPEED&&config.panels[1].ids[0]==SIG_FUEL_LEVEL&&config.panels[1].ids[1]==SIG_COOLANT_TEMP);
 // Hot: a slot emptied by the phone still draws.
 g=config;g.panels[1].ids[2]=SLOT_EMPTY;CHECK(screenApplyConfig(g));tap(32,220);shot("38-empty-slot");
 // A new phone is allowed on the glass: never by a tap meant for the page before, or over an alarm.
 car={};f.car=true;run(1);tap(32,220);answered=-1;asker="Test phone";frame();shot("80-phone");
 tap(240,195);CHECK(answered==-1&&!asker.empty());fakeNow+=900;feed();frame();tap(160,60);CHECK(answered==-1);
 tap(240,195);CHECK(answered==1&&asker.empty()&&on("Drive"));
 answered=-1;asker="Other";frame();tap(80,195);CHECK(answered==0&&on("Drive"));                 // no is taken at once
 answered=-1;asker="Again";frame();CHECK(touchSetNight(true));shot("80-phone-night");CHECK(touchSetNight(false));fakeNow+=900;feed();frame();asker.clear();frame();tap(240,195);CHECK(answered==-1);tap(32,220);
 car.cool=117;run(1);asker="Alarm";frame();shot("80-phone-alarm");fakeNow+=900;feed();tap(240,195);CHECK(answered==-1);asker.clear();car={};run(3);frame();
 // Settings > Tools > Connection > Phones.
 phones=2;settings();tap(240,215);tap(80,60);CHECK(on("Connection"));shot("81-connection");tap(290,20);CHECK(on("Phones"));shot("81-phones");
 tap(80,195);CHECK(on("Connection")&&phones==2);tap(290,20);tap(240,195);CHECK(on("Connection")&&phones==0);tap(290,20);CHECK(on("Tools"));tap(20,20);   // no phones, no page for them
 // A clip that has just arrived is chosen at the next start. One the gauge does not have is refused.
 clipArrived=4;touchUiBegin();CHECK(touchStartup()==36&&touchIntro()==IN_DRL+4);touchUiBegin();CHECK(touchStartup()==36);
 CHECK(touchSetStartup(IN_RINGS)&&touchStartup()==IN_RINGS&&!touchSetStartup(IN_DRL)&&!touchSetStartup(31)&&!touchSetStartup(32+UP_CLIPS)&&!touchSetStartup(255));
 haveClips=false;CHECK(!touchSetStartup(33)&&touchStartup()==IN_RINGS);haveClips=true;CHECK(touchSetStartup(33)&&touchIntro()==IN_DRL+1);
 puts("touch: ok");return 0;
}
