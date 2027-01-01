#include "hardware.h"
#if AUDOBD_TOUCH
#include "touch_ui.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "boot_diag.h"
#include "carlog.h"
#include "config.h"
#include "display_rules.h"
#include "link.h"
#include "obd.h"
#include "phone.h"
#include "phone_lock.h"
#include "preview.h"
#include "release_stamp.h"
#include "screens.h"
#include "touch_data.h"
#include "touch_work.h"
#include "needle.h"
#include "touch_history.h"
#include "touch_gfx.h"
#include "touch_clip.h"
#include "touch_intro.h"
#include "touch_labels.h"
#include "touch_prefs.h"
#include "views.h"

#define DEG "\xC2\xB0"
#define MINUS "\xE2\x88\x92"
#define DOTS "\xE2\x80\xA6"
#define DASH "\xE2\x80\x93"

namespace {
struct Palette{uint16_t ink,mute,dim,line,up,acc,cold,warn,bad,alarm,ref,red;};
constexpr Palette DAY={rgb(0xf5f7f9),rgb(0x9aa1a9),rgb(0x5d646c),rgb(0x262a2f),rgb(0x1a1d21),rgb(0xaae1ff),rgb(0x5b9bff),rgb(0xffb02e),rgb(0xff5a4f),rgb(0xd92a20),rgb(0x7d858e),rgb(0xa5352d)};
constexpr Palette NIGHT={rgb(0xff8f6e),rgb(0xb3634b),rgb(0x7a4030),rgb(0x33170f),rgb(0x1e0e0a),rgb(0xff6f47),rgb(0x7f8fc4),rgb(0xffb02e),rgb(0xff5a4f),rgb(0xd92a20),rgb(0x8a4a38),rgb(0x8a3526)};
constexpr uint16_t WHITE=0xFFFF,BLACK=0;
constexpr const char *ACCENT_NAME[4]={"Ice","Mint","Violet","White"};
constexpr uint16_t ACCENT[4]={rgb(0xaae1ff),rgb(0x9fe8c4),rgb(0xcdbcff),rgb(0xf5f7f9)};
Palette paint=DAY;const Palette *P=&paint;

enum View:uint8_t{V_PAGE,V_DETAIL,V_PICK,V_HEALTH,V_CODE,V_PULLS,V_TRIP,V_ALIGN,V_SETTINGS,V_SIM,V_LAYOUT,V_LOOK,V_UNITS,V_SHIFT,V_TOUCH,V_START,V_TOOLS,
 V_LINK,V_ABOUT,V_CONFIRM,V_TEST,V_CLEAN,V_QUICK,V_EDIT,V_REWIND,V_COMPARE,V_FOCUS,V_TRIO,V_SOAK,V_HEAT,V_BANKS,V_PEDAL,V_SNAP,V_GROUPS,V_INTRO,VM_LAYOUT,VM_CONFIG,VM_ANALYSIS,VM_ZONES,VM_LIMITS,VM_KEY,VM_NUMBERS,VM_TRACES,VM_CUSTOM,VM_TRACE_EDIT,VM_PRESETS,VM_PREVIEW,VM_BANK_PICK,VM_INFO,VM_DELTA,V_PHONES,V_CX,V_CX_LIST,V_CX_CONFIRM,VIEWS};
constexpr const char *VIEW_NAME[VIEWS]={"","Detail","Replace","Health","Code","Pulls","Trip","Align","Settings","Simulation","Layout","Appearance","Units","Shift","Touch","Startup","Tools",
 "Connection","About","Reset","Test","Clean","Shortcuts","Edit","Rewind","Compare","Focus","Trio","Charge air","Heat map","Banks","Pedal","Snapshot","Groups","Animation","Layouts","Drive layout","Analysis","Temp zones","Limits","Zone key","Drive numbers","Trace review","Custom traces","Edit traces","Presets","Preview","Bank pair","Info","Changes","Phones","Car adapter","Choose your CX","Confirm CX"};
enum Page:uint8_t{PG_DRIVE,PG_POWER,PG_TEMPS,PG_FUEL,PG_MORE,PAGES};
constexpr const char *PAGE_NAME[PAGES]={"Drive","Power","Temps","Fuel","More"};
enum Act:uint8_t{A_NONE,A_PAGE,A_OPEN,A_SWAP,A_MARK,A_UNDO,A_BACK,A_HOME,A_VIEW,A_NEXT,A_CHOOSE,A_BRIGHT,A_PEAKS,A_HUSH,A_CODE,A_ALIGN,A_SET,A_LAYOUT,
 A_EDIT,A_EDITCANCEL,A_EDITUNDO,A_EDITDONE,A_DRAG,A_LOCKED,A_SHIFTRPM,A_TEST,A_EVENT,A_CLEAN,A_KEEPCAL,A_OLDCAL,A_REWIND,A_REWINDDASH,A_REWINDPEAK,
 A_PIN,A_GAP,A_TRIO,A_CELL,A_HANDHOT,A_HANDBARO,A_PEDAL,A_AUTO,A_SNAP,A_TRIPMORE,A_FACE,A_LAYTAB,A_PREV,A_GROUP,A_INTRO,A_INTROTAB,AM_LAYOUT,AM_SHEET,AM_STYLE,AM_RPM,AM_FIELD,AM_TRACE,AM_BANK,AM_PRESET,AM_APPLY,AM_PLAY,AM_HIDDEN,AM_INTROTAB,AM_BOOT,AM_A,A_PHONE,A_FORGET,AM_RESTORE,
 A_CX_SCAN,A_CX_NEXT,A_CX_PICK,A_CX_REPAIR,A_CX_CONFIRM};
// What a finger is dragging. The first touch decides; nothing else gets the press.
enum Drag:uint8_t{D_NONE,D_TILE,D_DOT,D_TIME,D_RPM,D_PEDAL,D_GRAPH,D_TRIP};
enum Undo:uint8_t{UNDO_NONE,UNDO_MARK,UNDO_LAYOUT};
enum Setting:uint8_t{S_ALL,S_TEMP,S_SPEED,S_PRESS,S_ACCENT,S_NIGHT,S_BRIGHT,S_MAX60,S_QUIET,S_HOLD,S_LOCK,S_BACK,S_REACH,S_GRAPH,
 S_START,S_WARM,S_INTRO,S_SHIFT,S_SHIFTLOOK,S_ALERTS,S_SIM,S_SCENE,S_HAND,S_FACE,S_FULL,S_BAR,SETTINGS};
static_assert(SETTINGS<=32,"a choice is sent as five bits and three");
constexpr uint8_t SIM_OFF=S_SIM<<3;
constexpr uint8_t PICKS=9,PICK_PAGES=TOUCH_PAGES.count;
constexpr uint8_t TEMPS[5]={SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_ATF_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_INTAKE_AIR_TEMP_B1S1};

TouchIntro intro;
View view=V_PAGE;uint8_t page=PG_DRIVE,sel=SIG_BOOST_ACTUAL_A,swapSlot=0,pick=0,codeModule=0,codeAt=0,hushed=0;
struct Zone{int16_t x,y,w,h;uint8_t tap,arg,hold,holdArg;};
constexpr uint8_t ZONES=40;Zone zones[ZONES];uint8_t zoneCount=0;
char toast[40]="";uint32_t toastUntil=0;uint8_t toastUndo=UNDO_NONE;
uint32_t frameNow=0;

TouchPrefs prefs=touchDefaults();
// Where Back leads: the views opened on the way here, newest last.
struct Step{uint8_t view,sel;};Step trail[6];uint8_t trailCount=0;
// Layout editing works on a copy.
bool editing=false,editCanUndo=false;uint8_t editIds[6],editUndo[6],undoIds[6],undoFace=0;int8_t editSel=-1;
// Dragging: where the finger is, and the strip on screen it moves along.
uint8_t dragging=D_NONE;bool swallow=false;float dragX=0,dragY=0,dragX0=8,dragW=304,downX=0,downY=0;
float graphAt=-1,tripAt=-1;bool tripMore=false;
bool testDown=false,oldCalKept=false;float testX=0,testY=0;TouchCal oldCal=TOUCH_CAL;uint32_t calUntil=0;
// Moments: held is the one being looked at, event the one around the last alarm.
TouchMoment held,event;const TouchMoment *moment=&held,*review=nullptr;float reviewAt=0;bool rewindDash=false;char eventTitle[32]="";
int gapBin=-1,heatA=-1,heatB=-1;uint8_t trio=0;
struct Snap{bool have;uint32_t at;uint8_t ids[6];float v[6];}snap={};
uint32_t cleanUntil=0,testUntil=0,lastTouch=0;
// The warm-up page: 0 not yet, 1 showing Temps, 2 done. Any choice of page ends it.
bool handsOff=true;uint8_t warmStep=0;
// Where a page may draw: between the top line and the tabs, or nearly the whole glass.
struct Area{float t,b;};constexpr Area NORMAL={36,196};Area area=NORMAL;
bool full=false,waking=false;uint32_t warnedAt=0;uint8_t layTab=0,introTab=0;
struct Plot{float x,w,y,h;};constexpr Plot PLOT={26,176,48,98};Plot plot=PLOT;
bool savePrefs();void home();void open(uint8_t v);void back();const char *layoutTitle();void whyBlank(uint8_t id,char *out,size_t n);
Preferences store_;
uint8_t alignStep=0;float alignRaw[4][2];
constexpr float ALIGN[4][2]={{24,24},{296,24},{296,216},{24,216}};

const GaugeConfig &cfg(){return screenConfig();}
const GaugeOptions &opt(){return cfg().options;}
void say(const char *text,uint8_t undo=UNDO_NONE){snprintf(toast,sizeof(toast),"%s",text);toastUntil=frameNow+3500;toastUndo=undo;}
bool saveWith(const GaugeConfig &next){if(screenApplyConfig(next))return true;say("Save failed");return false;}

// ---- readings
struct Shown{bool ok;float v;};
Shown get(uint8_t id){
 Shown s={false,0};if(review){s.v=review->back(id,reviewAt);s.ok=isfinite(s.v);return s;}
 s.ok=touchValue(id,s.v);return s;
}
// Where its pointer stands. Looking back shows the reading itself.
Needles needles;
float glide(uint8_t id,Shown s){return review||dragging!=D_NONE?s.v:needles.at(id,s.v,frameNow);}
const char *nameOf(uint8_t id){const auto *l=touchLabel(id);return l?l->name:id<SIG_COUNT?SIGNALS[id].shortLabel:"Empty";}
const char *titleOf(uint8_t id){const auto *l=touchLabel(id);return l?l->title:nameOf(id);}
struct Text{char s[20];const char *unit;};
bool known(uint8_t id){return id<SIG_COUNT||calcSlot(id);}
// A reading with no scale to draw it on: words, times, the drive's totals, and a
// count too large for the graph memory.
bool flat(uint8_t id){return id<SIG_COUNT?SIG_DISPLAY[id].kind==DK_ENUM||SIG_DISPLAY[id].kind==DK_DURATION||id==SIG_DI_COUNT:(id>=SLOT_DRIVE_TIME&&id<SLOT_CALC_END)||!known(id);}
// A calculated value is written like the reading it comes from; differences carry their sign.
void calcText(uint8_t id,float v,char *s,size_t n,const char *&u){
 char t[18];const auto &o=opt();u="%";bool sign=true;
 switch(id){
  case SLOT_OVER:snprintf(t,sizeof(t),"%.0f",double(v*(o.tempUnit?1.8f:1)));u=o.tempUnit?"F":"C";sign=false;break;
  case SLOT_RAIL_GAP:formatBase(SIG_FUEL_RAIL_PRESSURE,v,o,t,sizeof(t),u);break;
  case SLOT_FAN_AVERAGE:snprintf(t,sizeof(t),"%.0f",double(v));sign=false;break;
  case SLOT_DRIVE_TIME:{const int s=v>0?int(v):0;if(s>=3600)snprintf(t,sizeof(t),"%d:%02d:%02d",s/3600,s/60%60,s%60);else snprintf(t,sizeof(t),"%d:%02d",s/60,s%60);u="";sign=false;break;}
  case SLOT_DISTANCE:snprintf(t,sizeof(t),"%.1f",double(v*(o.speedUnit?.621371f:1)));u=o.speedUnit?"mi":"km";sign=false;break;
  case SLOT_AVERAGE_SPEED:formatBase(SIG_VEHICLE_SPEED,v,o,t,sizeof(t),u);sign=false;break;
  case SLOT_CLOCK:{const int h=int(v)/60;snprintf(t,sizeof(t),"%d:%02d",o.speedUnit?(h+11)%12+1:h,int(v)%60);u="";sign=false;break;}
  default:snprintf(t,sizeof(t),"%.1f",double(v));
 }
 if(!strcmp(t,"-0")||!strcmp(t,"-0.0"))memmove(t,t+1,strlen(t));
 snprintf(s,n,"%s%s",sign&&t[0]!='-'&&strspn(t,"0.")!=strlen(t)?"+":"",t);
}
const char *unitOf(uint8_t id){
 if(!known(id))return "";if(id==SIG_DI_COUNT)return "k";
 char t[20];const char *u="";if(id<SIG_COUNT)formatBase(id,0,opt(),t,sizeof(t),u);else calcText(id,0,t,sizeof(t),u);
 if(!strcmp(u,"F"))return DEG "F";if(!strcmp(u,"C"))return DEG "C";if(!strcmp(u,"deg"))return DEG;
 return !strcmp(u,"lam")||!strcmp(u,"rpm")?"":u;
}
bool tooHigh(uint8_t id){return !review&&!previewActive()&&id<SIG_COUNT&&overRange(displayStore(),id,millis(),screenAgeLimit(id));}
Text write(uint8_t id,Shown r){
 Text t={"--",unitOf(id)};if(!known(id))return t;if(!r.ok){if(!isnan(r.v)&&tooHigh(id))strcpy(t.s,"327+");return t;}
 float v=r.v;if(id==SIG_ENGINE_SPEED)v=roundf(v/10)*10;
 if(id==SIG_DI_COUNT)v/=1000;
 char s[18];const char *u;
 if(id>=SIG_COUNT)calcText(id,v,s,sizeof(s),u);
 else if(!strcmp(SIGNALS[id].unit,"lambda"))snprintf(s,sizeof(s),"%.2f",double(v));
 else{formatBase(id,v,opt(),s,sizeof(s),u);if(SIG_DISPLAY[id].kind==DK_DURATION)t.unit=u;}
 // A real minus sign, and a comma in thousands. The wide figures have no comma, so none beside them.
 const char *p=s;char *o=t.s;
 if(*p=='-'&&p[1]>='0'&&p[1]<='9'){strcpy(o,MINUS);o+=3;p++;}
 const size_t whole=strspn(p,"0123456789");
 for(size_t i=0;p[i]&&o<t.s+sizeof(t.s)-2;i++){if(!AUDOBD_MONITOR&&i&&i<whole&&(whole-i)%3==0)*o++=',';*o++=p[i];}
 *o=0;return t;
}
Text write(uint8_t id,float v){return write(id,Shown{isfinite(v)!=0,v});}
void tempText(char *out,size_t n,float c){const Text t=write(SIG_COOLANT_TEMP,c);snprintf(out,n,"%s %s",t.s,t.unit);}
// holding: the car has answered, but the first page waits a moment (warmUp).
bool holding=false;
bool live(){return (obdLinkReady()&&!holding)||previewActive();}
// How far the pointers and bars have come up as a page opens, 0 to 1.
float grown=1;
bool running(){const Shown r=get(SIG_ENGINE_SPEED);return r.ok&&r.v>=400;}
// Cranking pulls the battery down to 9-11 V, and it was still at 11 V with the
// engine already at 2,000 rpm. The voltage counts once
// the engine has run this long.
constexpr uint32_t VOLTS_SETTLE_MS=5000,VOLTS_LAST_MS=3000;
uint32_t runningSince=0;                       // 0 = not running
void watchEngine(){
 float rpm=0;
 // A late reading is not a stopped engine; only a reading below 400 is.
 if(touchValue(SIG_ENGINE_SPEED,rpm)){if(rpm<400)runningSince=0;else if(!runningSince)runningSince=frameNow?frameNow:1;}
 else if(!live())runningSince=0;
}
bool voltsCount(){return running()&&(review||(runningSince&&frameNow-runningSince>=VOLTS_SETTLE_MS));}
// 2 alarm, 1 warning, -1 still cold.
int level(uint8_t id,Shown r){
 if(!r.ok)return 0;const auto &o=opt();
 switch(id){
  case SIG_COOLANT_TEMP:{const int l=thresholdLevel(r.v,o.coolantWarn,o.coolantAlarm);return l?l:r.v<82?-1:0;}
  case SIG_CHARGE_AIR_TEMP_B1S1:{
   int l=thresholdLevel(r.v,o.iatWarn,o.iatAlarm);const Shown out=get(SIG_AMBIENT_TEMP);
   if(out.ok){const int over=thresholdLevel(r.v-out.v,o.overWarn,o.overAlarm);if(over>l)l=over;}
   return l;}
  case SIG_OIL_TEMP:return r.v<80?-1:r.v>130?1:0;
  case SIG_ATF_TEMP:return r.v<65?-1:r.v>112?1:0;
  case SIG_CONTROL_MODULE_VOLTAGE:return voltsCount()?voltageLevel(r.v,o):0;
  case SLOT_OVER:return thresholdLevel(r.v,o.overWarn,o.overAlarm);
  case SLOT_MIXTURE:return fabsf(r.v)>5?1:0;
  case SLOT_TRIM_1:case SLOT_TRIM_2:case SIG_LTFT_B1:case SIG_LTFT_B2:return fabsf(r.v)>10?1:0;
  default:return 0;
 }
}
uint16_t tone(int l){return l==2?P->bad:l==1?P->warn:l<0?P->cold:P->ink;}
// Every reading's normal band lands on the same place, so healthy dots line up.
float lane(const TouchLabel &l,float v){
 auto q=[&](float a,float z){const float f=(v-a)/(z-a);return f<0?0.f:f>1?1.f:f;};
 return v<l.bandLo?.32f*q(l.lo,l.bandLo):v<=l.bandHi?.32f+.42f*q(l.bandLo,l.bandHi):.74f+.26f*q(l.bandHi,l.hi);
}
bool banded(const TouchLabel *l){return l&&isfinite(l->bandLo);}

// ---- drawing helpers
void rule(float x,float y,float w){gfxRect(x,y,w,1,P->line);}
void post(float x,float y,float h){gfxRect(x,y,1,h,P->line);}
void zone(float x,float y,float w,float h,uint8_t tap,uint8_t arg=0,uint8_t hold=A_NONE,uint8_t holdArg=0){
 if(zoneCount<ZONES)zones[zoneCount++]={int16_t(x),int16_t(y),int16_t(w),int16_t(h),tap,arg,hold,holdArg};
}
bool isWord(uint8_t id){return id<SIG_COUNT&&SIG_DISPLAY[id].kind==DK_ENUM&&id!=SIG_GEAR_UDS;}   // a gear is a number
// Nothing above zero, like knock retard: the lowest is the one to know.
bool lowCounts(uint8_t id){const auto *l=touchLabel(id);return l&&l->hi<=0;}
constexpr float CAP=.71f;                      // height of a digit, as a share of its size
float capOf(uint8_t font){return TOUCH_FONT[font].size*CAP;}
uint8_t fontFor(float height){uint8_t f=N120;while(f>N20&&capOf(f)>height)f--;return f;}
// The room a reading needs at its longest, so the size never changes with the value.
float widest(uint8_t id,const char *now,uint8_t font){
 float w=gfxWidth(now,font,true);const auto *l=touchLabel(id);
 if(l&&!flat(id))for(float v:{l->lo,l->hi})w=fmaxf(w,gfxWidth(write(id,v).s,font,true));
 return w;
}
// A number in the largest of the sizes down from `font` that fits.
float number(uint8_t id,Shown r,float x,float y,uint8_t font,uint16_t c,TAlign a=AL_LEFT,uint8_t unitFont=T12,float maxWidth=0){
 const Text t=write(id,r);const float room=t.unit[0]?gfxWidth(t.unit,unitFont)+3:0,uw=r.ok?room:0;
 if(isWord(id)&&r.ok)return gfxText(t.s,x,y,font>=N30?B24:font>=N24?B17:T15,c,a,maxWidth);
 while(maxWidth>0&&font>N20&&widest(id,t.s,font)+room>maxWidth)font--;
 if(a==AL_RIGHT){if(uw>0)gfxText(t.unit,x,y,unitFont,P->mute,AL_RIGHT);return gfxDigits(t.s,x-uw,y,font,c,AL_RIGHT)+uw;}
 const float w=gfxDigits(t.s,x,y,font,c);if(uw>0)gfxText(t.unit,x+w+3,y,unitFont,P->mute);return w+uw;
}
float wrap(const char *s,float x,float y,float w,uint8_t font,uint16_t c,float lh,TAlign a=AL_LEFT){
 char line[72]="";
 while(*s){
  const char *end=strchr(s,' ');const size_t n=end?size_t(end-s):strlen(s);
  char next[72];snprintf(next,sizeof(next),"%s%s%.*s",line,line[0]?" ":"",int(n),s);
  if(line[0]&&gfxWidth(next,font)>w){gfxText(line,x,y,font,c,a);y+=lh;snprintf(line,sizeof(line),"%.*s",int(n),s);}
  else memcpy(line,next,sizeof(line));
  s+=n;while(*s==' ')s++;
 }
 if(line[0])gfxText(line,x,y,font,c,a);return y;
}
void chevron(float x,float y,float z,uint16_t c,bool right=false,float w=1.9f){
 const float k=z/24,a=right?9.5f:14.5f,b=right?16.5f:7.5f;
 gfxLine(x+a*k,y+5*k,x+b*k,y+12*k,w,c);gfxLine(x+b*k,y+12*k,x+a*k,y+19*k,w,c);
}
void flag(float x,float y,float z,uint16_t c,float w=1.6f){
 const float k=z/24;static const float p[6][2]={{6.5f,21},{6.5f,4},{18,4},{15,8.5f},{18,13},{6.5f,13}};
 for(int i=0;i<5;i++)gfxLine(x+p[i][0]*k,y+p[i][1]*k,x+p[i+1][0]*k,y+p[i+1][1]*k,w,c);
}
float back(uint8_t id,float s){return review?review->back(id,s+reviewAt):touchBack(id,s);}
float clampTo(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}
// The last `span` seconds of a reading, oldest on the left.
void history(uint8_t id,int x,float y,int w,float h,float span,float lo,float hi,uint16_t c,float width,bool fill){
 int16_t *out=gfxCurve(x,w,width,c,fill?5:0,int(y+h));if(!out)return;
 for(int i=0;i<=w;i++){
  const float v=back(id,span*(1-float(i)/w));
  if(isfinite(v))out[i]=int16_t(lrintf((y+h-h*clampTo((v-lo)/(hi-lo),0,1))*8));
 }
}

// ---- what the top line says, most important first
struct Headline{int level;char text[48];};
struct LinkView{const char *title,*hint,*adapter;uint8_t tone;bool trying=false;
 LinkView(const char *t="",const char *h="",const char *a="",uint8_t n=0,bool y=false):title(t),hint(h),adapter(a),tone(n),trying(y){}};  // tone 0 wait, 1 ok, 2 problem
LinkView linkNow(){
 if(!carLink.adapter())return {"Choose your OBDLink CX","No phone needed","Not set",0};
 static bool bonded=false;static uint32_t looked=0;
 if(!looked||frameNow-looked>2000){looked=frameNow?frameNow:1;bonded=carLink.bonded();}
 const LinkFail why=carLink.lastFail();
 // The car takes a second or two to answer once the adapter is there.
 static uint32_t since=0;if(!carLink.isReady())since=0;else if(!since)since=frameNow?frameNow:1;
 if(since)return frameNow-since<5000?LinkView{"Connecting to car","","Connected",1,true}:LinkView{"No car data","Turn the ignition on","Connected",1};
 if(why==LF_NO_SERVICE||why==LF_REFUSED)return {"Wrong adapter","Choose your CX under Car adapter","Wrong device",2};
 if(why==LF_PAIRING)return {"Pairing refused","Unplug the OBDLink and plug it back in","Refused",2};
 if(why==LF_SETUP)return {"No reply from OBDLink","Unplug it and plug it back in","No reply",2};
 const int dbm=Link::signal();
 if(why==LF_NO_ANSWER&&dbm&&dbm<Link::FAINT)return {"OBDLink out of range","Bring the gauge into the car","Out of range",0};
 if(why==LF_NO_ANSWER&&carLink.failures()>=2)
  return bonded?LinkView{"No reply from OBDLink","Check it is plugged in and no other gauge or app is using it","No reply",2}
               :LinkView{"No reply from OBDLink","Turn off the other gauge, then replug the OBDLink","No reply",2};
 return {bonded?"Connecting to OBDLink":"Pairing with OBDLink",bonded?"":"First time: replug the OBDLink","Connecting",0,true};
}
// While the page waits for its readings, it says what it said before.
LinkView linkView(){static LinkView last;if(!holding)last=linkNow();return last;}
int codeCount(const FaultModuleSnapshot *m,int &pending){
 int n=0;pending=0;
 for(int i=0;i<FAULT_MODULE_COUNT;i++)for(int k=0;k<m[i].count;k++){n++;if(!(m[i].records[k].status&8))pending++;}
 return n;
}
// Said on every page, full screen too: made-up readings, and anything outside its limits.
bool warning(Headline &h){
 if(previewActive()){h.level=1;snprintf(h.text,sizeof(h.text),previewReplaying()?"Replay":"Simulation");return true;}
 const struct{uint8_t id;const char *name;}hot[]={{SIG_COOLANT_TEMP,"Coolant"},{SIG_CHARGE_AIR_TEMP_B1S1,"Charge air"},{SIG_CONTROL_MODULE_VOLTAGE,"Voltage"},{SIG_OIL_TEMP,"Oil"},{SIG_ATF_TEMP,"Gearbox"}};
 int worst=0;const char *name="";uint8_t id=0;
 for(const auto &x:hot){const int l=level(x.id,get(x.id));if(l>worst){worst=l;name=x.name;id=x.id;}}
 if(worst>0){
  h.level=worst;const bool volts=id==SIG_CONTROL_MODULE_VOLTAGE;
  #if AUDOBD_MONITOR
  snprintf(h.text,sizeof(h.text),"%s %s",name,volts?(highVoltage(get(id).v,opt())?"high":"low"):worst==2?"limit":"hot");
#else
  snprintf(h.text,sizeof(h.text),"%s %s",name,volts?(highVoltage(get(id).v,opt())?"high":"low"):worst==2?"too hot":"running hot");
#endif
  return true;
 }
 return false;
}
Headline headline(){
 Headline h={0,""};auto set=[&](int l,const char *t){h.level=l;snprintf(h.text,sizeof(h.text),"%s",t);return h;};
 if(!live()){return set(page==PG_MORE?0:1,page==PG_MORE?"More":"No car data");}
 if(warning(h))return h;
 const Shown oil=get(SIG_OIL_TEMP),pedal=get(SIG_PEDAL_D);const bool cold=level(SIG_OIL_TEMP,oil)<0,busy=pedal.ok&&pedal.v>80;
 switch(page){
  case PG_POWER:{
   if(cold)return set(-1,"Oil still cold");if(touchPulls().active())return set(0,"Timing pull");
   const auto &a=touchPulls().last(),&b=touchPulls().previous();
   if(!a.have)return set(0,"No pulls yet");if(!b.have)return set(0,"1 pull recorded");
   const float d=a.peakBoost-b.peakBoost;if(fabsf(d)<1)return set(0,"Same peak boost");
   const Text t=write(SIG_BOOST_ACTUAL_A,fabsf(d));snprintf(h.text,sizeof(h.text),"Peak boost %s %s %s",d>0?"up":"down",t.s,t.unit);return h;}
  case PG_TEMPS:
   if(cold){
    const float s=touchSlope(SIG_OIL_TEMP),m=s>.1f?(80-oil.v)/s:99;
    if(m>=40)return set(-1,"Oil still cold");
    h.level=-1;snprintf(h.text,sizeof(h.text),"Oil warm in about %d min",m<1?1:int(lrintf(m)));return h;
   }
   return set(0,"Temps normal");
  case PG_FUEL:{
   const Shown lam=get(SIG_LAMBDA_B1S1),cmd=get(SIG_LAMBDA_COMMANDED);
   if(!lam.ok||!cmd.ok||cmd.v<.5f)return set(0,"No lambda reading");
   if(lam.v>=1.9f)return set(0,"Fuel cut");
   if(fabsf(lam.v/cmd.v-1)<=.05f)return set(0,"Mixture on target");
   return set(1,lam.v>cmd.v?"Running lean":"Running rich");}
  case PG_MORE:{
   FaultModuleSnapshot m[FAULT_MODULE_COUNT];obdFaultSnapshot(m);int pending;const int n=codeCount(m,pending);
   if(!m[0].observed&&!m[1].observed)return set(0,"Codes not read");
   if(!n)return set(0,"No fault codes");
   h.level=1;snprintf(h.text,sizeof(h.text),pending==n?"%d pending code%s":"%d fault code%s",n,n==1?"":"s");return h;}
  default:break;
 }
 if(cold)return set(-1,"Oil warming up");if(busy)return set(0,"Full throttle");
 return set(0,running()?"All readings normal":"Engine off");
}
void head(){
 const Headline h=headline();const bool sim=previewActive(),mark=obdLinkReady(),rew=page==PG_DRIVE&&(mark||sim);
 // Mark sits at the edge the driver chose; the status takes the rest.
 const float side=!mark&&!sim?0:74,x=prefs.reach?side:320-side;
 gfxText(h.text,prefs.reach?side+(rew?68:0)+8:8,22,B17,tone(h.level),AL_LEFT,320-side-(rew?68:0)-14);
 if(rew){const float rx=prefs.reach?74:178;gfxText("Rewind",rx+34,21,B15,P->acc,AL_CENTER);zone(rx,0,68,36,A_REWIND);}
 const float bx=prefs.reach?0:x;
 if(sim){gfxText("Stop",bx+37,21,B15,P->acc,AL_CENTER);zone(bx,0,74,36,A_SET,SIM_OFF);}
 else if(mark){flag(bx+11,8,15,P->acc);gfxText("Mark",bx+30,21,B15,P->acc);zone(bx,0,74,36,A_MARK);}
}
void sub(const char *title,const char *right=nullptr,uint8_t act=A_NONE,uint8_t arg=0){
 chevron(4,7,18,P->acc,false,2);const float w=gfxText(title,26,21,B17,P->ink,AL_LEFT,right?(previewActive()?145:178):250);zone(0,0,right?200:320,36,A_BACK);
 if(previewActive())gfxText("SIM",33+w,21,B15,P->warn);
 if(right){gfxText(right,312,21,B15,P->acc,AL_RIGHT);zone(206,0,114,36,act,arg);}
}
void tabs(){
 rule(0,198,320);
 for(int i=0;i<PAGES;i++){
  const float x=i*64.f;const bool on=i==page;if(on)gfxRect(x+8,198,48,2,P->acc);
  gfxText(PAGE_NAME[i],x+32,224,on?B16:T16,on?P->ink:P->mute,AL_CENTER);zone(x,196,64,44,A_PAGE,uint8_t(i),i==PG_MORE?A_VIEW:A_NONE,V_QUICK);
 }
}
uint8_t slotId(uint8_t i){return editing?editIds[i]:i<2?cfg().panels[0].ids[i]:cfg().panels[1].ids[i-2];}

// ---- pages
constexpr int SHIFT_MIN=3000,SHIFT_MAX=7200;
void rpmScale(float y){
 const Shown r=get(SIG_ENGINE_SPEED);const float limit=clampTo(opt().shiftRpm,SHIFT_MIN,SHIFT_MAX);
 auto X=[](float v){return 8+v/SHIFT_MAX*304;};
 for(int v=0;v<=SHIFT_MAX;v+=200){
  const bool big=v%1000==0;const float h=big?11:v%500==0?7:4;
  gfxRect(roundf(X(v))-(v==SHIFT_MAX?1:0),y-h,1,h,v>=limit?P->red:big?P->mute:P->dim);
 }
 gfxRect(8,y,304,2,P->dim);gfxRect(X(limit),y,312-X(limit),2,P->red);
 if(r.ok){const float x=X(clampTo(glide(SIG_ENGINE_SPEED,r),0,SHIFT_MAX)*grown);gfxRect(8,y,x-8,2,P->acc);gfxRect(x-2.5f,y-16,5,20,BLACK);gfxRect(x-1,y-15,2,18,P->ink);}
 for(int k=0;k<=7;k++){const char s[2]={char('0'+k),0};gfxText(s,X(k*1000.f),y+14,T12,P->mute,k?AL_CENTER:AL_LEFT);}
}
float powerX(float rpm){return plot.x+(clampTo(rpm,1000,7000)-1000)/6000*plot.w;}
float powerY(float kpa){return plot.y+plot.h-(clampTo(kpa,-30,100)+30)/130*plot.h;}
void pullCurve(const PullResult &r,uint16_t c,float width,bool dashed){
 int first=-1,last=-1;for(int i=0;i<PullResult::BINS;i++)if(r.boost[i]){if(first<0)first=i;last=i;}
 if(first<0||last==first)return;
 const int x0=int(ceilf(powerX(PullResult::rpmOf(first)))),x1=int(floorf(powerX(PullResult::rpmOf(last))));if(x1<=x0)return;
 int16_t *out=gfxCurve(x0,x1-x0,width,c,0,0,dashed);if(!out)return;
 int a=first,b=first;
 for(int x=x0;x<=x1;x++){
  const float at=((x-plot.x)/plot.w*6000+1000-1950)/100;
  while(b<last&&b<at){a=b;do b++;while(!r.boost[b]);}
  const float f=b==a?0:clampTo((at-a)/(b-a),0,1),v=r.at(a)+(r.at(b)-r.at(a))*f;out[x-x0]=int16_t(lrintf(powerY(v)*8));
 }
}
void seconds(char *out,size_t n,float s){if(isfinite(s))snprintf(out,n,"%.2f",double(s));else snprintf(out,n,"--");}
void boostGrid(){
 const int unit=opt().pressureUnit;
 for(int i=0;i<3;i++){
  const float k=unit==1?i*5/.1450377f:i*40.f;char s[8];
  if(unit==1)snprintf(s,sizeof(s),"%d",i*5);else if(unit==2)snprintf(s,sizeof(s),i?"%.1f":"0",double(i*.4f));else snprintf(s,sizeof(s),"%d",i*40);
  gfxRect(plot.x,powerY(k),plot.w,1,i?P->up:P->line);if(plot.x>=26)gfxText(s,21,powerY(k)+4,T13,P->mute,AL_RIGHT);else gfxText(s,312,powerY(k)-3,T12,P->mute,AL_RIGHT);
 }
}
void powerPage(){
 const auto &m=touchPulls();const float T=area.t,k=(area.b-T)/160;const bool tall=k>1.2f;auto Y=[&](float y){return T+(y-36)*k;};
 plot={PLOT.x,PLOT.w,T+12,area.b-T-62};const float axis=plot.y+plot.h+13;
 gfxText(unitOf(SIG_BOOST_ACTUAL_A),8,T+10,T12,P->mute);
 boostGrid();
 gfxText("2k",powerX(2000),axis,T12,P->mute,AL_CENTER);gfxText("4k",powerX(4000),axis,T12,P->mute,AL_CENTER);gfxText("6k RPM",202,axis,T12,P->mute,AL_RIGHT);
 const auto &now=m.active()?m.current():m.last(),&before=m.active()?m.last():m.previous();
 if(now.have||m.active()){
  pullCurve(before,P->ref,1.4f,true);pullCurve(now,P->acc,2.2f,false);
  if(before.have)gfxText("Previous",powerX(5000),powerY(33),T12,P->ref);
  gfxText(m.active()?"Now":"Last",powerX(5000),powerY(before.have?50:33),B15,P->acc);
 }else{gfxText("Records at 80% pedal",114,Y(92),T14,P->mute,AL_CENTER);gfxText("and up",114,Y(92)+17,T14,P->mute,AL_CENTER);}
 const Shown rpm=get(SIG_ENGINE_SPEED),boost=get(SIG_BOOST_ACTUAL_A);
 if(rpm.ok&&boost.ok&&boost.v>-25&&rpm.v>1000){gfxDisc(powerX(rpm.v),powerY(boost.v),7,P->acc,5);gfxDisc(powerX(rpm.v),powerY(boost.v),3.6f,P->ink);}
 zone(0,T,210,126*k,A_VIEW,V_COMPARE);post(212,T+4,axis-T-1);
 gfxText("Boost",222,T+14,T14,P->mute);number(SIG_BOOST_ACTUAL_A,boost,222,Y(84),N38,P->ink,AL_LEFT,T14,88);zone(212,T,108,54*k,A_OPEN,SIG_BOOST_ACTUAL_A);
 const struct{const char *n;uint8_t id;float y;}rows[]={{"Timing",SIG_IGNITION_TIMING,Y(107)},{"Air",SIG_CHARGE_AIR_TEMP_B1S1,Y(133)},{"Pedal",SIG_PEDAL_D,Y(159)}};
 for(const auto &r:rows){const Shown v=get(r.id);rule(222,r.y-15*k,90);gfxText(r.n,222,r.y,tall?T12:T13,P->mute);number(r.id,v,312,r.y+2,tall?N24:N20,tone(level(r.id,v)),AL_RIGHT);zone(212,r.y-15*k,108,26*k,A_OPEN,r.id);}
 rule(8,area.b-31,304);char s[12];const auto &a=m.last();
 const Text peak=write(SIG_BOOST_ACTUAL_A,a.have?a.peakBoost:NAN),tm=write(SIG_IGNITION_TIMING,a.have?a.minTiming:NAN);seconds(s,sizeof(s),a.have?a.seconds:NAN);
 const struct{const char *n,*v,*u;float x;}sum[]={{"Peak",peak.s,peak.unit,8},{"3" DASH "6k",s,"s",106},{"Min timing",tm.s,DEG,196}};
 for(const auto &q:sum){const float w=gfxText(q.n,q.x,area.b-9,T13,P->mute),z=gfxDigits(q.v,q.x+w+6,area.b-8,N20,P->ink);if(q.v[0]!='-')gfxText(q.u,q.x+w+z+8,area.b-8,T12,P->mute);}
 zone(0,area.b-32,320,32,A_VIEW,V_PULLS);plot=PLOT;
}
void tempsPage(){
 const float x0=78,w=140,top=area.t+15,h=(area.b-top)/5;const bool tall=h>34;
 gfxText("Cold",x0+w*.16f,area.t+10,T12,P->mute,AL_CENTER);gfxText("Normal",x0+w*.53f,area.t+10,T12,P->mute,AL_CENTER);gfxText("Hot",x0+w*.87f,area.t+10,T12,P->mute,AL_CENTER);
 gfxRect(roundf(x0+w*.32f),top,roundf(w*.42f),area.b-top,P->up);
 for(int i=0;i<5;i++){
  const uint8_t id=TEMPS[i];const Shown v=get(id);const int l=level(id,v);const uint16_t c=l?tone(l):P->acc;const float y=top+i*h,mid=y+h/2;
  if(i)rule(8,y,304);gfxText(nameOf(id),8,mid+4.5f,tall?B17:B15,P->ink,AL_LEFT,68);gfxRect(x0,mid-.5f,w,2,P->dim);
  if(v.ok){const float X=x0+w*lane(*touchLabel(id),v.v)*grown;gfxDisc(X,mid+.5f,tall?10:8,BLACK);gfxDisc(X,mid+.5f,tall?8:6,c);}
  number(id,v,288,mid+(tall?11:7.5f),tall?N30:N24,tone(l),AL_RIGHT,T12,68);
  if(v.ok){
   const float s=touchSlope(id),ax=303,ay=mid+.5f;
   if(fabsf(s)<1.2f)gfxLine(ax-5,ay,ax+5,ay,1.8f,P->dim);
   else{const float d=s>0?-1:1;gfxLine(ax,ay-5*d,ax,ay+5*d,1.8f,c);gfxLine(ax-4,ay+d,ax,ay+5*d,1.8f,c);gfxLine(ax+4,ay+d,ax,ay+5*d,1.8f,c);}
  }
  if(id==SIG_CHARGE_AIR_TEMP_B1S1)zone(0,y,320,h,A_VIEW,V_SOAK);else zone(0,y,320,h,A_OPEN,id);
 }
}
void signedTrim(char *out,size_t n,Shown v){if(v.ok)snprintf(out,n,"%s%.1f",v.v<-.05f?MINUS:"+",double(fabsf(v.v)));else snprintf(out,n,"--");}
void fuelPage(){
 // Taller screens give the room to the dot, the graph and the trims, in that order down.
 const float more=area.b-area.t-160,a=more*.18f,g=more*.5f,c=more*.32f,T=area.t;const uint8_t f=more>40?N24:N20;
 const float x0=30,w=260,y=T+30+a*.5f;auto X=[&](float e){return x0+w/2+clampTo(e/.15f,-1,1)*w/2;};
 const Shown lam=get(SIG_LAMBDA_B1S1),cmd=get(SIG_LAMBDA_COMMANDED);
 gfxText("Rich",x0,T+11,T13,P->mute);gfxText("On target",160,T+11,B15,P->ink,AL_CENTER);gfxText("Lean",x0+w,T+11,T13,P->mute,AL_RIGHT);
 gfxRect(X(-.03f),y-12,X(.03f)-X(-.03f),24,P->up,4);gfxRect(x0,y-1,w,2,P->dim);gfxRect(159.5f,y-12,1,24,P->mute);
 if(lam.ok&&cmd.ok&&cmd.v>.5f){const float e=lam.v/cmd.v-1;gfxDisc(X(e),y,9,BLACK);gfxDisc(X(e),y,7,fabsf(e)>.05f&&lam.v<1.9f?P->warn:P->acc);}
 zone(0,T,320,46+a,A_OPEN,SIG_LAMBDA_B1S1);const float r=T+59+a,G=T+65+a;
 gfxText("Measured",8,r,B15,P->acc);gfxDigits(write(SIG_LAMBDA_B1S1,lam).s,74,r+1,f,P->ink);
 gfxText("Target",126,r,T13,P->ref);gfxDigits(write(SIG_LAMBDA_COMMANDED,cmd).s,166,r+1,f,P->mute);gfxText("Last 30 s",312,r,T12,P->mute,AL_RIGHT);
 history(SIG_LAMBDA_COMMANDED,8,G,304,36+g,30,.8f,1.08f,P->ref,1.5f,false);history(SIG_LAMBDA_B1S1,8,G,304,36+g,30,.8f,1.08f,P->acc,1.5f,false);
 zone(0,r-11,320,56+g,A_OPEN,SIG_LAMBDA_B1S1);const float D=T+103+a+g;rule(8,D,304);
 gfxText("Fuel trim",8,D+14,T13,P->mute);gfxText(MINUS "20",92,D+14,T12,P->mute,AL_CENTER);gfxText("0",172,D+14,T12,P->mute,AL_CENTER);gfxText("+20",252,D+14,T12,P->mute,AL_CENTER);
 const uint8_t bank[2][2]={{SIG_LTFT_B1,SIG_STFT_B1},{SIG_LTFT_B2,SIG_STFT_B2}};
 for(int i=0;i<2;i++){
  const float Y=D+27+c*.3f+i*(20+c*.4f),mid=172;auto at=[&](float v){return mid+clampTo(v,-20,20)*4;};
  gfxText(i?"Bank 2":"Bank 1",8,Y+5,B15,P->ink);gfxRect(at(-10),Y-5,80,11,P->up,2);gfxRect(mid,Y-7,1,15,P->mute);
  const Shown a=get(bank[i][0]),b=get(bank[i][1]);
  if(a.ok){
   const Shown sum={true,a.v+(b.ok?b.v:0)};gfxRect(fminf(mid,at(a.v)),Y-3,fabsf(at(a.v)-mid),7,P->acc);gfxDisc(at(sum.v),Y+.5f,3,P->ink);
   char s[12];signedTrim(s,sizeof(s),sum);gfxDigits(s,300,Y+7,N20,fabsf(sum.v)>10?P->warn:P->ink,AL_RIGHT);gfxText("%",313,Y+7,T12,P->mute,AL_RIGHT);
  }else gfxDigits("--",300,Y+7,N20,P->mute,AL_RIGHT);
  zone(0,D+3+i*27.f,320,27,A_VIEW,V_BANKS);
 }
}
void clockText(char *out,size_t n,uint32_t s){if(s>=3600)snprintf(out,n,"%lu:%02lu:%02lu",(unsigned long)(s/3600),(unsigned long)(s/60%60),(unsigned long)(s%60));else snprintf(out,n,"%lu:%02lu",(unsigned long)(s/60),(unsigned long)(s%60));}
const char *brightName(){const int b=cfg().brightness;return b<70?"Low":b<140?"Medium":b<220?"High":"Full";}
void morePage(){
 FaultModuleSnapshot m[FAULT_MODULE_COUNT];obdFaultSnapshot(m);int pending;const int n=codeCount(m,pending);
 char codes[16],drive[16]="--",pull[24]="None yet";bool now=false;const TripRecord *t=carlogTrip(now);
 if(!m[0].observed&&!m[1].observed)snprintf(codes,sizeof(codes),"Not read yet");else if(!n)snprintf(codes,sizeof(codes),"No codes");else snprintf(codes,sizeof(codes),"%d code%s",n,n==1?"":"s");
 if(t)clockText(drive,sizeof(drive),t->seconds);
 if(touchPulls().last().have){const Text p=write(SIG_BOOST_ACTUAL_A,touchPulls().last().peakBoost);snprintf(pull,sizeof(pull),"%s %s",p.s,p.unit);}
 const struct{const char *n,*v;uint8_t a,arg;}L[8]={{"Health check",codes,A_VIEW,V_HEALTH},{now||!t?"Current drive":"Last drive",drive,A_VIEW,V_TRIP},{"Pull results",pull,A_VIEW,V_PULLS},{"Layouts",layoutTitle(),A_VIEW,V_LAYOUT},
  {"Night colors",prefs.night?"On":"Off",A_SET,uint8_t(S_NIGHT<<3|!prefs.night)},{"Brightness",brightName(),A_BRIGHT,0},{"Snapshot",snap.have?"Compare":"Not taken",A_VIEW,V_SNAP},{"Settings",previewActive()?"Simulation on":"All settings",A_VIEW,V_SETTINGS}};
 post(160,36,160);
 for(int i=0;i<8;i++){
  const float x=i>3?160:0,y=36+i%4*40.f;rule(x+8,y,144);gfxText(L[i].n,x+8,y+17,B16,P->ink);
  gfxText(L[i].v,x+8,y+34,T14,!i&&n?P->warn:P->mute);zone(x,y,160,40,L[i].a,L[i].arg);
 }
}
#include "touch_adapter.inc"
void linkPage(){
 if(!carLink.adapter()){
  gfxText("Set up OBDLink CX",160,79,B20,P->ink,AL_CENTER);
  gfxText("Park first. No phone needed.",160,106,T15,P->mute,AL_CENTER);
  cx::button(24,127,272,"Car adapter",A_VIEW,true,V_CX);
  return;
 }
 const LinkView l=linkView();gfxText(l.title,160,78,B20,P->ink,AL_CENTER,304);wrap(l.hint,160,100,250,T15,P->mute,18,AL_CENTER);
 rule(8,142,304);zone(0,142,320,54,A_VIEW,V_LINK);
 // A light runs along the line while the gauge is still trying.
 if(l.trying&&!holding&&grown>=1){const float x=36+124*(1-cosf(frameNow%2800*(6.2831853f/2800)));gfxGlow(8,9);gfxRect(x-28,141.5f,56,2,P->acc,1,24);gfxGlow();}const bool phone=phoneConnected();
 const struct{const char *n,*v;uint8_t tone;}c[3]={{"Phone",phone?"Connected":"Not connected",uint8_t(phone?1:0)},{"OBDLink",l.adapter,l.tone},{"Car",l.tone==1?"No data yet":"--",0}};
 for(int i=0;i<3;i++){
  const float x=8+i*106.f;if(i)post(x-8,149,42);gfxText(c[i].n,x,163,T13,P->mute);
  gfxText(c[i].v,x,183,B15,c[i].tone==2?P->warn:c[i].tone==1?P->ink:P->mute,AL_LEFT,94);
 }
}
// Only show actual thresholds and the current shift-light setting.
void readingLimits(uint8_t id,char *out,size_t n){
 const auto &o=opt();char a[16],b[16];
 switch(id){
  case SIG_ENGINE_SPEED:
   if(o.shiftOn)snprintf(out,n,"Shift light  %s rpm",write(id,float(o.shiftRpm)).s);else snprintf(out,n,"Shift light off");break;
  case SIG_OIL_TEMP:tempText(a,sizeof(a),80);snprintf(out,n,"Warm at %s",a);break;
  case SIG_COOLANT_TEMP:
  case SIG_CHARGE_AIR_TEMP_B1S1:
   tempText(a,sizeof(a),id==SIG_COOLANT_TEMP?o.coolantWarn:o.iatWarn);
   tempText(b,sizeof(b),id==SIG_COOLANT_TEMP?o.coolantAlarm:o.iatAlarm);
   snprintf(out,n,"Warning %s    Alert %s",a,b);break;
  case SIG_CONTROL_MODULE_VOLTAGE:snprintf(out,n,"Normal %.1f " DASH " %.1f V (running)",o.voltsWarn/10.,o.voltsHigh/10.);break;
  default:out[0]=0;
 }
}
struct Trio{const char *link,*title;uint8_t ids[3],from[3];};   // from: the readings whose detail leads here
constexpr Trio TRIO[]={
 {"Fans","Coolant and fans",{SIG_COOLANT_TEMP,SIG_FAN_1_ACTIVATION,SIG_FAN_2_ACTIVATION},{SIG_COOLANT_TEMP,SIG_FAN_1_ACTIVATION,SIG_FAN_2_ACTIVATION}},
 {"Throttle","Pedal and throttle",{SIG_PEDAL_D,SIG_THROTTLE_POSITION,SIG_THROTTLE_COMMANDED},{SIG_PEDAL_D,SIG_THROTTLE_POSITION,SIG_THROTTLE_COMMANDED}},
 {"Fuel pressure","Fuel pressure",{SIG_FUEL_RAIL_PRESSURE,SIG_RAIL_PRESSURE_TARGET,SIG_ENGINE_SPEED},{SIG_FUEL_RAIL_PRESSURE,SIG_RAIL_PRESSURE_TARGET,SLOT_EMPTY}},
 {"Coasting","Coasting",{SIG_PEDAL_D,SIG_LAMBDA_B1S1,SIG_ENGINE_SPEED},{SIG_FUEL_SYSTEM_STATUS,SIG_LAMBDA_COMMANDED,SLOT_EMPTY}}};
int trioFor(uint8_t id){for(uint8_t i=0;i<4;i++)for(uint8_t k:TRIO[i].from)if(k==id)return i;return -1;}
// The views that show a reading with its neighbours.
struct Related{const char *name;uint8_t act,arg;};
Related related(uint8_t id){
 if(id==SIG_CHARGE_AIR_TEMP_B1S1||id==SIG_CHARGE_AIR_TEMP_B2S1||id==SIG_INTAKE_AIR_TEMP_B1S1)return {"Air path",A_VIEW,V_SOAK};
 if(id==SIG_STFT_B1||id==SIG_STFT_B2||id==SIG_LTFT_B1||id==SIG_LTFT_B2||id==SIG_LAMBDA_B1S1||id==SIG_LAMBDA_B2S1)return {"Banks",A_VIEW,V_BANKS};
 const int t=trioFor(id);return t<0?Related{nullptr,A_NONE,0}:Related{TRIO[t].link,A_TRIO,uint8_t(t)};
}
void detailView(){
 const bool scrub=dragging==D_GRAPH&&graphAt>=0;const Shown real=get(sel);Shown v=real;if(scrub){v.v=touchBack(sel,graphAt);v.ok=isfinite(v.v);}
 const int l=level(sel,real);const auto *d=touchLabel(sel);int slot=-1;const float span=touchGraphSeconds(prefs.graph);
 if(page==PG_DRIVE&&!prefs.lock)for(uint8_t i=0;i<6;i++)if(slotId(i)==sel)slot=i;
 sub(titleOf(sel),slot>=0?"Replace":nullptr,A_SWAP,uint8_t(slot<0?0:slot));
 number(sel,v,8,86,N62,scrub?P->ink:tone(l),AL_LEFT,T16,208);zone(0,36,216,58,A_VIEW,V_FOCUS);
 float lo=NAN,hi=NAN,avg=NAN;const bool range=span<60?touchSpan(sel,span,lo,hi,avg):touchRange(sel,lo,hi);if(span>=60)avg=touchAverage(sel);
 if(!flat(sel)&&d){
  const struct{const char *n;float v;}s[]={{"Min",range?lo:NAN},{"Avg",avg},{"Max",range?hi:NAN}};
  for(int i=0;i<3;i++){const float y=52+i*18.f;gfxText(s[i].n,226,y,T13,P->mute);gfxDigits(write(sel,s[i].v).s,312,y,N20,P->ink,AL_RIGHT);}
  if(range){
   const float pad=fmaxf((hi-lo)*.15f,(d->hi-d->lo)*.025f);float a=lo-pad,z=hi+pad;
   if(banded(d)&&l){a=fminf(a,d->bandLo-1);z=fmaxf(z,fminf(d->bandHi,a+(d->bandHi-d->bandLo)*2));}
   auto Y=[&](float u){return 146-46*clampTo((u-a)/(z-a),0,1);};
   if(banded(d)){const float p=Y(d->bandHi),r=Y(d->bandLo);if(r-p>=1)gfxRect(8,p,304,r-p,P->up);if(r-p>14)gfxText("Normal",12,p+12,T12,P->mute);}
   const uint16_t c=l?tone(l):P->acc;history(sel,8,100,304,46,span,a,z,c,1.6f,true);
   if(scrub){const float x=8+304*(1-graphAt/span);gfxRect(x-.5f,98,1,48,P->ink);if(v.ok)gfxDisc(x,Y(v.v),3.2f,P->ink);}
   else if(v.ok)gfxDisc(311,Y(v.v),2.2f,P->ink);
   dragX0=8;dragW=304;zone(0,96,320,50,A_DRAG,D_GRAPH);
  }
 }
 char ago[20];snprintf(ago,sizeof(ago),"%.0f s ago",double(span));
 rule(8,147,304);if(!flat(sel)){gfxText(ago,8,159,T12,P->mute);gfxText("Now",312,159,T12,P->mute,AL_RIGHT);}
 if(scrub){snprintf(ago,sizeof(ago),"%.1f s ago",double(graphAt));gfxText(ago,160,161,B15,P->ink,AL_CENTER);}
 else if(const Related q=related(sel);q.name){const float w=gfxText(q.name,154,161,B15,P->acc,AL_CENTER);chevron(155+w/2,149,14,P->acc,true);zone(90,146,140,30,q.act,q.arg);}
 char info[140];
 if(!real.ok){whyBlank(sel,info,sizeof(info));wrap(info,8,178,304,T14,P->ink,16);tabs();return;}
 readingLimits(sel,info,sizeof(info));
 if(sel<SIG_COUNT&&SIGNALS[sel].likely)gfxText("Unconfirmed",8,177,T14,P->mute);
 else if(*info)gfxText(info,8,177,T14,P->ink,AL_LEFT,304);
 const TouchFlow f=touchFlow(sel);
 if(f.perSecond>0){snprintf(info,sizeof(info),"%.1f Hz",double(f.perSecond));gfxText(info,312,177,T13,P->mute,AL_RIGHT);}
 tabs();
}
#if AUDOBD_MONITOR
uint8_t monitorField();extern uint8_t monPick;
#endif
void pickView(){
 char t[40],r[20];const uint8_t now=
#if AUDOBD_MONITOR
 monPick!=255?monitorField():
#endif
 slotId(swapSlot);
 if(known(now))snprintf(t,sizeof(t),"Replace %s",nameOf(now));else snprintf(t,sizeof(t),"Choose a reading");
 sub(t);const int from=TOUCH_PAGES.first[pick],to=TOUCH_PAGES.first[pick+1],group=touchGroup(TOUCH_LABEL[from].id);bool likely=false;
 for(int i=0;from+i<to;i++){
  const auto &l=TOUCH_LABEL[from+i];if(l.id<SIG_COUNT&&SIGNALS[l.id].likely)likely=true;const float x=i%3*107.f,y=36+i/3*53.f;const bool on=l.id==now;const Shown v=get(l.id);
  gfxRect(x,y,105,51,on?P->acc:P->up,2);gfxText(l.name,x+9,y+18,T14,on?BLACK:P->mute,AL_LEFT,90);
  const Text s=write(l.id,v);
#if AUDOBD_MONITOR
  if(flat(l.id))gfxText("Value only",x+9,y+42,T14,on?BLACK:P->acc,AL_LEFT,88);
  else
#endif
  if(isWord(l.id))gfxText(s.s,x+9,y+42,B17,on?BLACK:P->ink,AL_LEFT,88);
  else{
   const float room=88-(s.unit[0]?gfxWidth(s.unit,T12)+3:0);
   gfxDigits(s.s,x+9,y+42,gfxWidth(s.s,N24,true)>room?N20:N24,on?BLACK:P->ink);gfxText(s.unit,x+97,y+42,T12,on?BLACK:P->mute,AL_RIGHT);
  }
  zone(x,y,106,52,A_CHOOSE,uint8_t(from+i));
 }
 if(likely)gfxText("? = likely",312,21,T13,P->mute,AL_RIGHT);
 // Where the tabs are elsewhere: a page back, the groups, a page on.
 int first=pick,last=pick;while(first&&touchGroup(TOUCH_LABEL[TOUCH_PAGES.first[first-1]].id)==group)first--;
 while(last+1<PICK_PAGES&&touchGroup(TOUCH_LABEL[TOUCH_PAGES.first[last+1]].id)==group)last++;
 rule(0,198,320);chevron(16,207,24,P->acc);zone(0,196,72,44,A_PREV);chevron(280,207,24,P->acc,true);zone(248,196,72,44,A_NEXT);
 if(last>first)snprintf(r,sizeof(r),"%d of %d",pick-first+1,last-first+1);else r[0]=0;
 gfxText(TOUCH_GROUP[group],160,r[0]?217:224,B17,P->acc,AL_CENTER,172);if(r[0])gfxText(r,160,233,T13,P->mute,AL_CENTER);
 zone(72,196,176,44,A_VIEW,V_GROUPS);
}
void groupsView(){
 sub("Groups");const int here=touchGroup(TOUCH_LABEL[TOUCH_PAGES.first[pick]].id);
 for(int i=0;i<TOUCH_GROUPS;i++){
  const float x=i%2*160.f,y=36+i/2*40.f;const bool on=i==here;
  gfxRect(x,y,158,38,on?P->acc:P->up,2);gfxText(TOUCH_GROUP[i],x+10,y+25,B16,on?BLACK:P->ink,AL_LEFT,140);zone(x,y,159,39,A_GROUP,uint8_t(i));
 }
}
void codeName(uint32_t code,char out[8]){const unsigned c=unsigned(code>>8);snprintf(out,8,"%c%04X","PCBU"[c>>14&3],c&0x3FFF);}
const char *codeState(uint8_t s){return s&8?(s&1?"Active":"Stored"):"Pending";}
void healthView(){
 sub("Health check");FaultModuleSnapshot m[FAULT_MODULE_COUNT];obdFaultSnapshot(m);
 for(int i=0;i<5;i++){
  char v[48];const char *state="OK";int l=0;uint8_t act=A_NONE,arg=0;const char *n;
  if(i<2){
   const auto &f=m[i];n=i?"Gearbox":"Engine";
   if(!f.observed){snprintf(v,sizeof(v),f.error?"Read failed":"Reads when parked");state="--";}
   else if(!f.count)snprintf(v,sizeof(v),"No codes");
   else{
    char c[8];codeName(f.records[0].code,c);l=1;state="Check";act=A_CODE;arg=uint8_t(i);
    if(f.count==1&&!f.truncated)snprintf(v,sizeof(v),"%s %s",c,codeState(f.records[0].status)[0]=='P'?"pending":codeState(f.records[0].status)[0]=='A'?"active":"stored");
    else snprintf(v,sizeof(v),"%s and %d more",c,f.count-1);
   }
  }else if(i<4){
   const uint8_t id=i==2?SIG_COOLANT_TEMP:SIG_CONTROL_MODULE_VOLTAGE;n=i==2?"Coolant":"Voltage";const Shown r=get(id);const Text t=write(id,r);
   snprintf(v,sizeof(v),"%s %s",t.s,r.ok?t.unit:"");l=level(id,r);state=!r.ok?"--":l>0?"Check":l<0?"Cold":i==3&&!running()?"Engine off":"OK";act=A_OPEN;arg=id;
  }else{
   n="Fuel trim";const Shown a=get(SIG_LTFT_B1),b=get(SIG_LTFT_B2);char x[12],y[12];signedTrim(x,sizeof(x),a);signedTrim(y,sizeof(y),b);
   snprintf(v,sizeof(v),"Bank 1 %s  Bank 2 %s",x,y);l=level(SIG_LTFT_B1,a)|level(SIG_LTFT_B2,b);state=!a.ok&&!b.ok?"--":l?"Check":"OK";act=A_OPEN;arg=SIG_LTFT_B1;
  }
  const float y=36+i*32.f;rule(8,y,304);gfxText(n,8,y+21,B15,P->ink);gfxText(v,86,y+21,T15,P->mute);gfxText(state,298,y+21,B15,l?tone(l):P->ink,AL_RIGHT);
  if(act){chevron(302,y+10,12,P->dim,true);zone(0,y,320,32,act,arg);}
 }
 tabs();
}
void codeView(){
 FaultModuleSnapshot all[FAULT_MODULE_COUNT];obdFaultSnapshot(all);const auto &m=all[codeModule%FAULT_MODULE_COUNT];
 if(!m.count){sub(codeModule?"Gearbox codes":"Engine codes");gfxText("No codes",160,110,B20,P->ink,AL_CENTER);tabs();return;}
 if(codeAt>=m.count)codeAt=0;
 const auto &r=m.records[codeAt];char next[24];snprintf(next,sizeof(next),"%d of %d",codeAt+1,m.count);
 sub(codeModule?"Gearbox code":"Engine code",m.count>1?next:nullptr,A_NEXT);
 char c[8];codeName(r.code,c);const bool stored=r.status&8;
 gfxDigits(c,9,93,N46,P->ink);
 gfxText(codeState(r.status),311,72,B17,P->warn,AL_RIGHT);
 gfxText(stored?"Confirmed":"Not confirmed",311,93,T15,P->mute,AL_RIGHT);rule(9,112,302);
 const auto *t=codeModule?nullptr:touchCode(r.code);
 if(t)wrap(t->title,9,148,302,B20,P->ink,23);
 tabs();
}
void pullsView(){
 const auto &a=touchPulls().last(),&b=touchPulls().previous();sub("Pull results",a.have?"Compare":nullptr,A_VIEW,V_COMPARE);
 if(!a.have){gfxText("No pulls yet",160,96,B20,P->ink,AL_CENTER);wrap("80% pedal or more, across 1,500 rpm",160,118,260,T15,P->mute,18,AL_CENTER);tabs();return;}
 gfxText("Last",204,49,B15,P->acc,AL_RIGHT);gfxText("Previous",260,49,T13,P->mute,AL_RIGHT);gfxText("Change",312,49,T13,P->mute,AL_RIGHT);
 const auto &o=opt();const float pk=o.pressureUnit==1?.1450377f:o.pressureUnit==2?.01f:1;const float k=o.tempUnit?1.8f:1,z=o.tempUnit?32:0;
 const struct{const char *n,*u;float x,y;int d;}R[]={{"Peak boost",unitOf(SIG_BOOST_ACTUAL_A),a.peakBoost*pk,b.peakBoost*pk,o.pressureUnit==1?1:o.pressureUnit==2?2:0},{"3,000" DASH "6,000 rpm","sec",a.seconds,b.seconds,2},
  {"Minimum timing","deg",a.minTiming,b.minTiming,1},{"Charge air",unitOf(SIG_CHARGE_AIR_TEMP_B1S1),a.chargeAir*k+z,b.chargeAir*k+z,0}};
 for(int i=0;i<4;i++){
  const auto &r=R[i];const float Y=56+i*34.f,w=gfxText(r.n,8,Y+22,B15,P->ink);gfxText(r.u,12+w,Y+22,T13,P->mute);rule(8,Y,304);
  auto put=[&](float v,float x,uint8_t f,uint16_t c,bool sign){char s[16];
   if(!isfinite(v))snprintf(s,sizeof(s),"--");
   else{const float e=.5f*powf(10,float(-r.d));if(fabsf(v)<e)v=0;snprintf(s,sizeof(s),"%s%.*f",v<0?MINUS:sign&&v>0?"+":"",r.d,double(fabsf(v)));}
   gfxDigits(s,x,Y+25,f,c,AL_RIGHT);};
  put(r.x,204,N24,P->ink,false);put(b.have?r.y:NAN,260,N20,P->mute,false);put(b.have?r.x-r.y:NAN,312,N20,P->ink,true);
 }
 tabs();
}
void tripView(){
 bool now=false;const TripRecord *t=carlogTrip(now);sub(now||!t?"Current drive":"Last drive");
 if(!t){gfxText("No drive yet",160,96,B20,P->ink,AL_CENTER);gfxText("Starts with the engine",160,118,T15,P->mute,AL_CENTER);tabs();return;}
 const bool us=opt().speedUnit;const float d=t->km*(us?.621371f:1);char s[24];snprintf(s,sizeof(s),"%.1f",double(d));
 const float w=gfxDigits(s,8,78,N46,P->ink);gfxText(us?"miles":"km",8+w+8,78,T16,P->mute);
 snprintf(s,sizeof(s),"%lu min",(unsigned long)((t->seconds+30)/60));gfxText(s,312,60,B17,P->ink,AL_RIGHT);
 const TouchMark *marks;const uint8_t all=touchMarks(marks);uint8_t kept=0;for(uint8_t i=0;i<all;i++)if(marks[i].state!=MARK_LOST)kept++;
 snprintf(s,sizeof(s),"%d mark%s",kept,kept==1?"":"s");gfxText(s,312,78,T14,P->mute,AL_RIGHT);
 const auto &q=touchTrip();
 if(q.count>=3){
  uint8_t top=60;for(int i=0;i<q.count;i++)if(q.kmh[i]!=255&&q.kmh[i]>top)top=q.kmh[i];
  int16_t *out=gfxCurve(8,304,1.6f,P->acc,5,128);
  if(out)for(int i=0;i<=304;i++){const float at=i*(q.count-1)/304.f;const float v=traceSmooth([&](int k){return k<q.count&&q.kmh[k]!=255?float(q.kmh[k]):NAN;},at);if(isfinite(v))out[i]=int16_t(lrintf((128-v*27.f/top)*8));}
  gfxText("Speed",8,95,T12,P->mute);const float span=float(q.step)*(q.count-1);
  for(uint8_t i=0;i<all;i++)if(marks[i].state!=MARK_LOST&&span>0)flag(clampTo(8+304*marks[i].tripSecond/span-3,4,304),86,12,P->ink,1.5f);
  dragX0=8;dragW=304;zone(0,84,320,46,A_DRAG,D_TRIP);
  if(tripAt>=0){
   const float at=tripAt*(q.count-1),kmh=traceSmooth([&](int k){return k>=0&&k<q.count&&q.kmh[k]!=255?float(q.kmh[k]):NAN;},at),x=8+304*tripAt;
   char c[16],l[40];clockText(c,sizeof(c),uint32_t(at*q.step));const Text v=write(SIG_VEHICLE_SPEED,kmh);snprintf(l,sizeof(l),"%s %s at %s",v.s,v.unit,c);
   gfxRect(x-.5f,98,1,30,P->ink);if(isfinite(kmh))gfxDisc(x,128-kmh*27/top,3.2f,P->ink);
   const float w=gfxWidth(l,B15)+8,lx=clampTo(x-w/2,8,312-w);gfxRect(lx,83,w,15,P->up,3);gfxText(l,lx+4,95,B15,P->ink);
  }
 }
 rule(8,128,304);
 const float avg=t->seconds>=30?t->km/(t->seconds/3600.f):NAN;
 const struct{const char *n;uint8_t id;float v;}R[]={{"Peak boost",SIG_BOOST_ACTUAL_A,t->peakBoostKpa},{"Max coolant",SIG_COOLANT_TEMP,t->peakCoolantC},{"Average speed",SIG_VEHICLE_SPEED,avg},
  {"Max charge air",SIG_CHARGE_AIR_TEMP_B1S1,t->peakChargeAirC},{"Average volts",SIG_CONTROL_MODULE_VOLTAGE,t->runningVolts},{"Top speed",SIG_VEHICLE_SPEED,t->peakSpeedKmh}};
 zone(0,130,320,64,A_TRIPMORE);for(int i=0;i<2;i++)gfxDisc(155+i*10.f,193,2,i==int(tripMore)?P->acc:P->dim);
 for(int k=0;k<3;k++){const int i=k+(tripMore?3:0);const float x=8+k*106.f;if(k)post(x-8,138,50);gfxText(R[i].n,x,150,T13,P->mute);number(R[i].id,Shown{isfinite(R[i].v)!=0,R[i].v},x,182,N30,P->ink,AL_LEFT,T13,96);}
 tabs();
}
void alignView(){
 gfxText("Tap each cross",160,112,B17,P->ink,AL_CENTER);char s[16];snprintf(s,sizeof(s),"%d of 4",alignStep+1);gfxText(s,160,134,T15,P->mute,AL_CENTER);
 const float x=ALIGN[alignStep][0],y=ALIGN[alignStep][1];gfxRect(x-12,y-.5f,25,1,P->acc);gfxRect(x-.5f,y-12,1,25,P->acc);
}

bool shiftEdgesOnly(bool warn){
 // A full-screen layout may use the very top of the screen for its readings.
 return warn||full||view==V_FOCUS||view==V_PEDAL||page==PG_MORE;
}
#include "touch_views.inc"
#if AUDOBD_MONITOR
#include "touch_monitor.inc"
#endif

// ---- alarms
enum Alarm:uint8_t{AL_NONE,AL_COOLANT,AL_AIR,AL_SOAK,AL_VOLTS};
bool alarmOn(Alarm a){
 const auto &o=opt();
 switch(a){
  case AL_COOLANT:{const Shown v=get(SIG_COOLANT_TEMP);return v.ok&&v.v>=o.coolantAlarm;}
  case AL_AIR:{const Shown v=get(SIG_CHARGE_AIR_TEMP_B1S1);return v.ok&&v.v>=o.iatAlarm;}
  case AL_SOAK:{const Shown v=get(SIG_CHARGE_AIR_TEMP_B1S1),w=get(SIG_AMBIENT_TEMP);return v.ok&&w.ok&&v.v-w.v>=o.overAlarm;}
  case AL_VOLTS:{                              // one dip, as when the fans start, is no alarm
   static uint32_t since=0;
   if(level(SIG_CONTROL_MODULE_VOLTAGE,get(SIG_CONTROL_MODULE_VOLTAGE))!=2){since=0;return false;}
   if(!since)since=frameNow?frameNow:1;
   return frameNow-since>=VOLTS_LAST_MS;}
  default:return false;
 }
}
Alarm alarm(){
 if(!opt().alertsOn||!obdLinkReady())return AL_NONE;
 Alarm show=AL_NONE;
 static uint32_t lastOn[AL_VOLTS+1]={};
 for(uint8_t a=AL_COOLANT;a<=AL_VOLTS;a++){
  if(alarmOn(Alarm(a))){lastOn[a]=frameNow;if(!show&&!(hushed&(1<<a)))show=Alarm(a);}
  // Clear for 15 s before it may sound again: a value hovering at the limit
  // or one late reading must not bring a dismissed alarm straight back.
  else if(frameNow-lastOn[a]>=15000)hushed&=uint8_t(~(1<<a));
 }
 // Hot charge air sets both; one dismissal covers them.
 return show;
}
const char *alarmTitle(Alarm a){return a==AL_COOLANT?"Coolant too hot":a==AL_VOLTS?(highVoltage(get(SIG_CONTROL_MODULE_VOLTAGE).v,opt())?"Voltage too high":"Voltage too low"):a==AL_SOAK?"Charge air heat soak":"Charge air too hot";}
void alarmView(Alarm a){
 const uint8_t id=a==AL_COOLANT?SIG_COOLANT_TEMP:a==AL_VOLTS?SIG_CONTROL_MODULE_VOLTAGE:SIG_CHARGE_AIR_TEMP_B1S1;const Shown v=get(id);
 gfxRect(0,0,320,240,P->alarm);
 gfxText(alarmTitle(a),160,34,B24,WHITE,AL_CENTER,304);
 const Text t=a==AL_SOAK?write(SLOT_OVER,v.v-get(SIG_AMBIENT_TEMP).v):write(id,v);
 const float w=gfxDigits(t.s,143,119,N92,WHITE,AL_CENTER);gfxText(t.unit,143+w/2+5,119,B24,WHITE);
 if(a==AL_SOAK){
  const Text limit=write(SLOT_OVER,float(opt().overAlarm)),air=write(id,v);
  char line[64];snprintf(line,sizeof(line),"Above outside   Limit %s %s",limit.s,limit.unit);
  gfxText(line,160,142,B17,WHITE,AL_CENTER,308);
  snprintf(line,sizeof(line),"Charge air %s %s   Ease off",air.s,air.unit);
  gfxText(line,160,166,T16,WHITE,AL_CENTER,308);
 }else
 gfxText(a==AL_VOLTS?"Check battery and alternator":"Ease off",160,150,T16,WHITE,AL_CENTER);
 if(a==AL_COOLANT)gfxText("Still climbing? Pull over, engine off.",160,170,T15,WHITE,AL_CENTER,304);
 gfxRect(60,186,200,44,WHITE,8);gfxText("Dismiss",160,215,B20,P->alarm,AL_CENTER);zone(0,0,320,240,A_HUSH,uint8_t(a));
}
void home(){view=V_PAGE;trailCount=0;editing=false;dragging=D_NONE;}
void go(int step){page=uint8_t((page+step+PAGES)%PAGES);home();}
void open(uint8_t v){
 if(v==view)return;
 if(view==V_PAGE)trailCount=0;
 else if(view!=V_QUICK&&view!=V_ALIGN){               // these two are passed through, not returned to
  if(trailCount==6){for(uint8_t i=1;i<6;i++)trail[i-1]=trail[i];trailCount--;}
  trail[trailCount++]={view,sel};
 }
 view=View(v);
 switch(v){
  case V_COMPARE:gapBin=-1;break;case V_HEAT:heatA=heatB=-1;break;case V_TRIP:tripAt=-1;tripMore=false;break;case V_TEST:testDown=false;break;default:break;
 }
}
void back(){
 if(view==V_EDIT)editing=false;
 if(trailCount){const Step s=trail[--trailCount];view=View(s.view);sel=s.sel;}else view=V_PAGE;
}
uint32_t phoneSince=0;bool phoneShown=false;          // the question about a new phone
bool savePrefs(){if(store_.putBytes("touch-ui3",&prefs,sizeof(prefs))==sizeof(prefs))return true;say("Save failed");return false;}
void oldCalBack(){prefs.cal=oldCal;oldCalKept=false;view=V_TOOLS;trailCount=0;say("Old alignment back");}
void act(uint8_t a,uint8_t arg){
 if(a>=A_CX_SCAN&&a<=A_CX_CONFIRM){toastUntil=0;cx::action(a,arg);return;}
#if AUDOBD_MONITOR
 if(monActionEvent(a,arg))return;
#endif
 GaugeConfig next=cfg();
 switch(a){
  case A_PAGE:page=arg;home();break;
  case A_HOME:home();break;
  case A_OPEN:if(!known(arg))break;if(view==V_DETAIL)sel=arg;else{const uint8_t was=sel;open(V_DETAIL);if(trailCount)trail[trailCount-1].sel=was;sel=arg;}break;
  case A_SWAP:if(prefs.lock&&!editing){say("Layout locked");break;}swapSlot=arg;pick=0;open(V_PICK);break;
  case A_LOCKED:say("Layout locked");break;
  case A_BACK:if(oldCalKept){oldCalBack();break;}back();break;
  case A_VIEW:if(arg==V_INTRO)introTab=prefs.intro>=IN_DRL;open(arg);break;
  case A_CODE:codeModule=arg;codeAt=0;open(V_CODE);break;
  case A_PREV:pick=uint8_t((pick+PICK_PAGES-1)%PICK_PAGES);break;
  case A_GROUP:pick=0;while(pick+1<PICK_PAGES&&touchGroup(TOUCH_LABEL[TOUCH_PAGES.first[pick]].id)!=arg)pick++;back();break;
  case A_NEXT:if(view==V_PICK)pick=uint8_t((pick+1)%PICK_PAGES);else codeAt++;break;
  case A_HUSH:hushed|=uint8_t(1<<arg);if(arg==AL_AIR)hushed|=1<<AL_SOAK;break;
  case A_MARK:{
   const MarkResult r=touchMark(frameNow);
   if(r==MR_ADDED){bool now;const TripRecord *t=carlogTrip(now);char s[32],c[16];clockText(c,sizeof(c),t?t->seconds:0);snprintf(s,sizeof(s),"Marked at %s",c);say(s,UNDO_MARK);}
   else say(r==MR_NO_PHONE?"Not saved. Open the app.":r==MR_FULL?"Not saved. Too many marks.":"Not recording");
   break;}
  case A_UNDO:if(toastUndo==UNDO_LAYOUT)undoLayout();else if(touchUnmark())toastUntil=0;break;
  case A_CHOOSE:{
   const uint8_t id=TOUCH_LABEL[arg].id;auto at=[&](uint8_t i)->uint8_t&{return editing?editIds[i]:i<2?next.panels[0].ids[i]:next.panels[1].ids[i-2];};
   if(editing){memcpy(editUndo,editIds,6);editCanUndo=true;}
   const uint8_t old=at(swapSlot);
   // The first place of each group is never blank, so a blank is not swapped into it.
   const int count=
#if AUDOBD_MONITOR
    monSlots();
#else
    6;
#endif
   for(uint8_t i=0;i<count;i++)if(i!=swapSlot&&at(i)==id&&!(old==SLOT_EMPTY&&(i==0||i==2)))at(i)=old;
   at(swapSlot)=id;
   if(editing){editSel=-1;back();}
#if AUDOBD_MONITOR
   else{
    uint8_t changed[6];for(int i=0;i<6;i++)changed[i]=at(i);
    monCommit(changed,false);
   }
#else
   else if(saveWith(next))home();
#endif
   break;}
  case A_SET:settingSet(arg>>3,arg&7);break;
  case A_FACE:settingSet(S_FACE,arg);break;
  case A_LAYTAB:layTab=arg;break;case A_INTRO:touchSetIntro(arg);break;case A_INTROTAB:introTab=arg;break;
  case A_BRIGHT:settingSet(S_BRIGHT,(lightStep()+1)%4);break;
  case A_LAYOUT:applyLayout(arg);break;
  case A_EDIT:slotsNow(editIds);editing=true;editCanUndo=false;editSel=-1;open(V_EDIT);break;
  case A_EDITCANCEL:back();break;
  case A_EDITUNDO:for(uint8_t i=0;i<6;i++){const uint8_t t=editIds[i];editIds[i]=editUndo[i];editUndo[i]=t;}editSel=-1;break;
  case A_EDITDONE:
   rememberLayout();if(!useSlots(editIds))break;
   if(memcmp(undoIds,editIds,6)){memcpy(prefs.mine,editIds,6);prefs.mineFace=prefs.face;prefs.haveMine=1;savePrefs();say("Layout saved",UNDO_LAYOUT);}
   page=PG_DRIVE;home();break;
  case A_SHIFTRPM:{const int v=int(clampTo(opt().shiftRpm+(arg?100:-100),SHIFT_MIN,SHIFT_MAX));if(v==opt().shiftRpm)break;next.options.shiftRpm=int16_t(v);saveWith(next);break;}
  case A_TEST:testUntil=frameNow+2500;break;
  case A_EVENT:if(!event.have){say("No alarms yet");break;}moment=&event;reviewAt=0;rewindDash=false;open(V_REWIND);break;
  case A_CLEAN:cleanUntil=frameNow+20000;open(V_CLEAN);break;
  case A_ALIGN:alignStep=0;open(V_ALIGN);break;
  case A_KEEPCAL:oldCalKept=false;view=V_TOOLS;trailCount=0;if(savePrefs())say("Touch aligned");break;
  case A_OLDCAL:oldCalBack();break;
  case A_PEAKS:viewsResetPeaks();gapBin=-1;back();say("Peaks and pulls cleared");break;
  case A_REWIND:if(live())openRewind();else say("No car data");break;
  case A_REWINDDASH:rewindDash=!rewindDash;break;
  case A_REWINDPEAK:reviewAt=peakAt(*moment);break;
  case A_PIN:touchPin(!touchPinned().have);gapBin=-1;break;
  case A_GAP:gapBin=biggestGap();break;
  case A_TRIO:trio=arg;open(V_TRIO);break;
  case A_CELL:if(heatA==arg)heatA=heatB=-1;else if(heatB==arg)heatB=-1;else if(heatA<0)heatA=arg;else heatB=arg;break;
  case A_HANDHOT:previewHandHeat(!previewHandHeatOn());break;
  case A_HANDBARO:previewHandBaro(!previewHandBaroOn());break;
  case A_PEDAL:if(settingSet(S_HAND,1))open(V_PEDAL);break;
  case A_AUTO:previewSetByHand(false);back();break;
  case A_SNAP:takeSnap();break;
  case A_TRIPMORE:tripMore=!tripMore;break;
  case A_PHONE:if(!arg||frameNow-phoneSince>=800)phoneAnswer(arg);break;   // a tap meant for the page before allows nobody
  case A_FORGET:back();say(phonesForget()?"Phones removed":"Save failed");break;
  default:break;
 }
}
// The finger moved to dragX, dragY.
void drag(){
 const float f=clampTo((dragX-dragX0)/dragW,0,1);
 switch(dragging){
  case D_TIME:reviewAt=roundf(TouchMoment::SPAN*(1-f)*4)/4;break;
  case D_RPM:{
   const auto &a=touchPulls().last(),&b=reference();const int want=int(lrintf((1000+f*6000-1950)/100));int best=-1;
   for(int i=0;i<PullResult::BINS;i++)if((a.boost[i]||b.boost[i])&&(best<0||abs(i-want)<abs(best-want)))best=i;
   if(best>=0)gapBin=best;break;}
  case D_PEDAL:previewPedal(f*100);break;
  case D_GRAPH:graphAt=touchGraphSeconds(prefs.graph)*(1-f);break;
  case D_TRIP:tripAt=f;break;
  case D_DOT:testDown=true;testX=dragX;testY=dragY;break;
  default:break;
 }
}
void dragDone(){
 if(dragging==D_TILE&&view==V_EDIT){
  const int from=tileAt(downX,downY),to=tileAt(dragX,dragY);
  if(from>=0&&to>=0&&from!=to){swapTiles(from,to);editSel=-1;}
  else if(from>=0&&from==to){if(editSel<0)editSel=int8_t(from);else{if(editSel!=from)swapTiles(editSel,from);editSel=-1;}}
 }
 dragging=D_NONE;graphAt=-1;
}
const Zone *zoneAt(float x,float y){
 for(int i=zoneCount-1;i>=0;i--){const Zone &z=zones[i];if(x>=z.x&&x<z.x+z.w&&y>=z.y&&y<z.y+z.h)return &z;}   // the last drawn is on top
 return nullptr;
}
// Shift light: a banner, both edges filling over the last 1,000 rpm, or both.
void shiftLight(float rpm){
 const auto &o=opt();const float f=clampTo((rpm-(o.shiftRpm-1000))/1000,0,1);const bool at=rpm>=o.shiftRpm;
 Headline h={};
 const bool protect=shiftEdgesOnly(warning(h));
 if(protect||o.shiftStyle==4||o.shiftStyle==0){if(f>0){const float h=240*f;const uint16_t c=at?P->red:P->warn;gfxRect(0,240-h,6,h,c);gfxRect(314,240-h,6,h,c);}}
 if(!protect&&o.shiftStyle!=4&&at){
  gfxRect(0,0,320,34,P->red);gfxText("Shift",160,24,B20,WHITE,AL_CENTER);
  // Remove the entire covered header. A press that started here must not land on a button.
  int kept=0;
  for(int i=0;i<zoneCount;i++)if(zones[i].y>=34)zones[kept++]=zones[i];
  zoneCount=kept;zone(0,0,320,34,A_NONE);
 }
}
// ---- the way onto a page
// A startup ends as a line of light. The line moves to the one the page is built
// on, and the page opens out of it. When the gauge changes the page by itself, the
// old one goes first and the line sets out from where that had its own.
constexpr float ENTRY_OUT=200,ENTRY_END=1060;
struct Entry{bool on,away,hadCar,lit;uint8_t from,view;uint32_t at,began;IntroEnd line;}entry={};
bool met=false;uint32_t readyAt=0;                // met: the car has been on the screen since power-up
struct Seam{float y,h;};
// The middle and thickness of the line that page is built on.
Seam seam(){
 if(view!=V_PAGE)return {36.5f,1};
 if(page!=PG_MORE&&!live())return {142.5f,1};
#if AUDOBD_MONITOR
 if(page==PG_DRIVE&&!mon.layout[0]&&mon.rpm)return {63.5f,7};
 if(page==PG_TEMPS&&!mon.layout[2]){Headline h={};const int top=full?(warning(h)?18:6):38,low=(full?240:200)-(full?56:43);return {top+(low-top)/2+.5f,1};}
 if(page==PG_FUEL&&mon.layout[3]==4&&!full)return {137.5f,1};
 if((page==PG_POWER&&mon.layout[1]<5)||(page==PG_FUEL&&mon.layout[3]!=1&&mon.layout[3]<5))return {148.5f,1};
#endif
 return {full?120.f:36.5f,1};
}
void entryStop(){entry.on=false;grown=1;}
void enter(uint32_t now,const IntroEnd &line,bool lit){entry={true,false,false,lit,page,view,now,now,line};lastTouch=now;}
void turnTo(uint32_t now,uint8_t from,bool hadCar){
 const uint8_t to=page;const bool h=holding;page=from;if(!hadCar)holding=true;const Seam s=seam();page=to;holding=h;
 entry={true,true,hadCar,true,from,view,now,now,{prefs.night?P->acc:LIGHT_RED,s.y,8,312}};lastTouch=now;
}
void entryLine(float t){
 const float in=t-(entry.away?ENTRY_OUT:0);IntroEnd e=entry.line;
 if(in<0){lightLine(e,1+2*(t/ENTRY_OUT),t/ENTRY_OUT);return;}
 const Seam to=seam();float k=clampTo(in/380,0,1);k=k*k*(3-2*k);
 if(!entry.lit)e.x0=e.x1=160;
 e.y+=(to.y-e.y)*k;e.x0+=(8-e.x0)*k;e.x1+=(312-e.x1)*k;
 lightLine(e,3+(to.h-3)*k,1-clampTo((in-400)/320,0,1));
 // While it waits for the oil temperature, a brighter spot runs along it.
 if(!entry.away&&entry.at!=entry.began&&in<160){
  const float w=frameNow-entry.began,x=e.x0+(e.x1-e.x0)*(.5f-.5f*cosf(w*(6.2831853f/1300))),on=fminf(1,w/300)*(1-in/160);
  for(int i=0;i<3;i++){const float r=30-10*i,a=fmaxf(e.x0,x-r),b=fminf(e.x1,x+r);gfxGlow(10,uint8_t(6*on));gfxRect(a,e.y-1.5f,b-a,3,lightMix(e.color,0xFFFF,.7f),1.5f,uint8_t(11*on));}
  gfxGlow();
 }
}
// Shows Temps from a cold start until the oil is warm, then the first page. The
// first page waits up to 2.5 s for the oil, so it does not change under the driver.
bool unknown_=false;
void warmUp(){
 const bool car=obdLinkReady(),first=car&&!met&&!previewActive();
 if(!car)readyAt=0;else if(!readyAt)readyAt=frameNow?frameNow:1;
 const Shown oil=get(SIG_OIL_TEMP);const bool choosing=prefs.warm&&!warmStep&&handsOff&&view==V_PAGE;
 unknown_=first&&choosing&&!oil.ok&&frameNow-readyAt<2500;
 holding=unknown_||(first&&entry.on&&frameNow-entry.at>240);   // let a page that is already opening finish
 if(holding)return;
 const uint8_t was=page;
 if(prefs.warm&&warmStep!=2&&live()){
  if(!handsOff)warmStep=2;
  else if(oil.ok&&view==V_PAGE){
   if(!warmStep){if(oil.v<80){page=PG_TEMPS;warmStep=1;}else warmStep=2;}
   else if(oil.v>=80){page=prefs.start;warmStep=2;}
  }
 }
 if(car)met=true;
 const bool playing=intro.active(frameNow)
#if AUDOBD_MONITOR
  ||monPlaying
#endif
  ;
 // Straight from the animation the page has not been on the screen yet.
 if(view==V_PAGE&&!playing&&!entry.on&&!intro.ending()&&dragging==D_NONE&&(page!=was||(first&&page!=PG_MORE)))turnTo(frameNow,was,!first);
}
// The startup, for as long as it has the glass. Then it hands over its line.
bool opening(uint32_t now){
#if AUDOBD_MONITOR
 if(monPlaying){
  const uint8_t k=mon.boot==2?10:9;const uint32_t t=now-monStart;
  if(t<clipMs(k)){clipShow(k,t);return true;}
  monPlaying=false;enter(now,introEnd(CLIP_LIGHT[k]),clipLit(k));
 }
#endif
 if(intro.active(now)){uint32_t t;const int c=intro.showing(now,t);if(c>=0)clipShow(uint8_t(c),t);else intro.draw(now);return true;}
 if(intro.finished()){const int c=intro.endsOnClip();enter(now,intro.end(),c<0||clipLit(uint8_t(c)));}
 return false;
}
}

#if AUDOBD_MONITOR
#include "touch_monitor_phone.inc"
#endif
void touchUiIntro(uint32_t now,uint32_t seed){
#if AUDOBD_MONITOR
 if(mon.boot&&clipMs(mon.boot==2?10:9)){monStartClip(now);return;}
 monPlaying=false;if(mon.boot){intro.start(now,IN_RINGS,seed,clipMs);return;}
#endif
 intro.start(now,prefs.intro,seed,clipMs);
}
uint8_t touchIntro(){return prefs.intro;}
uint8_t touchClips(){uint8_t n=0;for(uint8_t i=0;i<INTRO_CLIPS;i++)n+=clipMs(i)>0;return n;}
bool touchSetIntro(uint8_t style){
 if(style>=INTRO_COUNT)return false;
#if AUDOBD_MONITOR
 if(mon.boot){mon.boot=0;monPlaying=false;if(!monSave())return false;}
#endif
 if(prefs.intro!=style){prefs.intro=style;if(!savePrefs())return false;}
 touchUiIntro(frameNow,frameNow);return true;
}
uint8_t touchStartup(){
#if AUDOBD_MONITOR
 if(mon.boot){
  const uint8_t id=mon.boot==2?10:9;
  return clipMs(id)?uint8_t(32+id):uint8_t(IN_RINGS);
 }
 if(prefs.intro>=IN_DRL&&!clipMs(prefs.intro-IN_DRL))return IN_RINGS;
#endif
 return prefs.intro>=IN_DRL?uint8_t(32+prefs.intro-IN_DRL):prefs.intro;
}
bool touchSetStartup(uint8_t choice){
 if(choice<IN_DRL)return touchSetIntro(choice);
 if(choice<32||!clipMs(uint8_t(choice-32)))return false;
 const uint8_t clip=uint8_t(choice-32);
 if(clip<INTRO_CLIPS)return touchSetIntro(uint8_t(IN_DRL+clip));
#if AUDOBD_MONITOR
 mon.boot=clip==10?2:1;if(!monSave())return false;
 monStartClip(frameNow);return true;
#else
 return false;
#endif
}
void touchUiBegin(){
 hushed=0;toastUntil=0;handsOff=true;warmStep=0;holding=met=false;readyAt=0;entryStop();intro.stop();oldCalKept=false;snap.have=held.have=event.have=false;home();
 if(store_.begin("audobd",false)){
  TouchPrefs saved={};TouchPrefsV2 two={};TouchPrefsV1 old={};
  if(store_.getBytesLength("touch-ui3")==sizeof(saved)&&store_.getBytes("touch-ui3",&saved,sizeof(saved))==sizeof(saved)&&touchPrefsValid(saved))prefs=saved;
  else if(store_.getBytesLength("touch-ui2")==sizeof(two)&&store_.getBytes("touch-ui2",&two,sizeof(two))==sizeof(two)&&touchPrefsFrom(two,saved))prefs=saved;
  else if(store_.getBytesLength("touch-ui")==sizeof(old)&&store_.getBytes("touch-ui",&old,sizeof(old))==sizeof(old)&&touchPrefsFrom(old,saved))prefs=saved;
 }
#if AUDOBD_MONITOR
 monLoad();monPress.down=false;monLastSource=monSource();monPlaying=false;swallow=false;monFirst=true;monPick=255;editTrace=false;monAt=-1;
#endif
 page=prefs.start;full=waking=false;lastTouch=millis();
 const int arrived=clipNew();if(arrived>=0)touchSetStartup(uint8_t(32+arrived));
}
const TouchCal &touchUiCal(){return prefs.cal;}
uint16_t touchUiHoldMs(){return touchHoldMs(prefs.hold);}
bool touchNight(){return prefs.night;}
bool touchSetNight(bool on){return setNight(on);}
const char *touchUiPage(){return view==V_PAGE?PAGE_NAME[page]:VIEW_NAME[view];}
// The phone changes the same choices by name.
constexpr const char *SETTING_KEY[SETTINGS]={"","","","","accent","night","","max60","quiet","hold","lock","back","reach","graph","start","warm","intro","","","","","scene","hand","face","full","bar"};
const char *touchSettingName(uint8_t i){return i<SETTINGS?SETTING_KEY[i]:nullptr;}
int touchSettingValue(uint8_t i){
#if AUDOBD_MONITOR
 if(i==S_BAR&&!monLegacy(0))return mon.layout[0]==0?mon.rpm:0;
#endif
 return settingGet(i);
}
bool touchSetSetting(const char *name,int value){
#if AUDOBD_MONITOR
 if(!strcmp(name,"face")||!strcmp(name,"bar")||!strcmp(name,"quiet")){
  if(prefs.lock||editing||view==V_PICK||view==VM_PREVIEW)return false;
 }
 if(!strcmp(name,"bar")&&!monLegacy(0)){
  if(mon.layout[0]!=0||value<0||value>1)return false;
  if(mon.rpm==value)return true;
  mon.rpm=value;return monSave();
 }
 if(!strcmp(name,"face")&&value>=0&&value<FACES){
  if(prefs.lock||editing||!settingSet(S_FACE,value))return false;
  return monSetStyle(value);
 }
#endif
 for(uint8_t i=0;i<SETTINGS;i++)if(SETTING_KEY[i][0]&&!strcmp(SETTING_KEY[i],name))return value>=0&&value<=31&&settingSet(i,value);
 return false;
}

uint8_t touchUiVisible(uint8_t *ids,uint8_t max){
 uint8_t n=0;auto one=[&](uint8_t id){if(id>=SIG_COUNT||n>=max)return;for(uint8_t i=0;i<n;i++)if(ids[i]==id)return;ids[n++]=id;};
 if(prefs.warm&&!warmStep&&!met)one(SIG_OIL_TEMP);   // decides the first page
 auto add=[&](uint8_t id){uint8_t a,b;if(touchParts(id,a,b)){one(a);one(b);}else one(id);};
#if AUDOBD_MONITOR
 if(view==VM_CUSTOM||view==VM_TRACE_EDIT)for(auto i:mon.trace)add(i);
 if(view==VM_INFO)add(sel);
 if(view==VM_ZONES||view==VM_LIMITS){for(auto id:TEMPS)add(id);add(SIG_AMBIENT_TEMP);}
#endif
 if(view==V_DETAIL||view==V_FOCUS)add(sel);
 else if(view==V_TRIO)for(uint8_t id:TRIO[trio].ids)add(id);
 else if(view==V_SNAP&&snap.have)for(uint8_t id:snap.ids)add(id);
 else if(view==V_BANKS)for(uint8_t id:{SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1,SIG_STFT_B1,SIG_STFT_B2,SIG_LTFT_B1,SIG_LTFT_B2,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B2S1,SIG_O2_B1S1_CURRENT,SIG_O2_B2S1_CURRENT})add(id);
 else if(view==V_SOAK)for(uint8_t id:{SIG_CHARGE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B2S1,SIG_INTAKE_AIR_TEMP_B1S1,SIG_AMBIENT_TEMP})add(id);
 else if(view==V_HEAT)for(uint8_t id:{SIG_CHARGE_AIR_TEMP_B1S1,SIG_AMBIENT_TEMP,SIG_LOAD_CALCULATED})add(id);
 #if AUDOBD_MONITOR
 else if(view==V_EDIT||view==V_SNAP)for(uint8_t i=0;i<monSlots();i++)add(editing?editIds[i]:monId(0,i));
#else
 else if(view==V_EDIT||view==V_SNAP)for(uint8_t i=0;i<6;i++)add(slotId(i));
#endif
 else if(view==V_PICK){for(uint8_t i=TOUCH_PAGES.first[pick];i<TOUCH_PAGES.first[pick+1];i++)add(TOUCH_LABEL[i].id);return n;}
 else if(view==V_HEALTH){add(SIG_COOLANT_TEMP);add(SIG_CONTROL_MODULE_VOLTAGE);add(SIG_LTFT_B1);add(SIG_LTFT_B2);}
 add(SIG_ENGINE_SPEED);                        // shift light and pulls, everywhere
 if(view!=V_PAGE&&view!=V_QUICK){add(SIG_PEDAL_D);return n;}
#if AUDOBD_MONITOR
 if(page<4){
  for(int j=0;j<monVisible(page);j++)add(monId(page,j));
  if(!page){add(SIG_VEHICLE_SPEED);add(SIG_GEAR_UDS);}
 }
#else
 switch(page){
  case PG_DRIVE:for(uint8_t i=0;i<6;i++)add(slotId(i));break;
  case PG_POWER:add(SIG_BOOST_ACTUAL_A);add(SIG_PEDAL_D);add(SIG_IGNITION_TIMING);add(SIG_CHARGE_AIR_TEMP_B1S1);break;
  case PG_TEMPS:for(uint8_t id:TEMPS)add(id);break;
  case PG_FUEL:add(SIG_LAMBDA_B1S1);add(SIG_LAMBDA_COMMANDED);add(SIG_STFT_B1);add(SIG_LTFT_B1);add(SIG_STFT_B2);add(SIG_LTFT_B2);break;
  default:break;
 }
#endif
 add(SIG_PEDAL_D);return n;
}

void touchUiEvent(const TouchEvent &e,uint32_t now){
 frameNow=now;if(e.kind==TE_NONE)return;
 const bool ends=e.kind==TE_TAP||e.kind==TE_LEFT||e.kind==TE_RIGHT||e.kind==TE_UP;lastTouch=now;
#if AUDOBD_MONITOR
 monFirst=false;
 if(monPlaying){monPlaying=false;monPress.down=false;swallow=!ends;zoneCount=0;return;}
#endif
 if(intro.active(now)){intro.stop();swallow=!ends;return;}
 if(entry.on){const bool over=now-entry.at>=ENTRY_END;entryStop();if(!over){swallow=!ends;return;}}   // the page is there at once
 // Full screen: a touch brings the bars back and does nothing else. A swipe also turns the page.
 if(full||waking){
  full=false;waking=!ends;
  #if !AUDOBD_MONITOR
  if(view==V_PAGE&&(e.kind==TE_LEFT||e.kind==TE_RIGHT)){handsOff=false;go(e.kind==TE_LEFT?1:-1);}
#endif
  return;
 }
 // A press that began as a drag, or on something that is gone, stays with it to the end.
 if(dragging!=D_NONE||swallow){
  if(dragging!=D_NONE){
   if(e.kind==TE_MOVE||e.kind==TE_UP){dragX=e.x;dragY=e.y;drag();}
   if(ends)dragDone();
  }
  if(ends)swallow=false;return;
 }
#if AUDOBD_MONITOR
 if(e.kind==TE_UP)monPress.down=false;
#endif
 if(e.kind==TE_MOVE||e.kind==TE_UP)return;
 const Zone *z=zoneAt(e.x,e.y);const bool alarmUp=zoneCount&&zones[zoneCount-1].tap==A_HUSH;
#if AUDOBD_MONITOR
 // The tracker emits DOWN and later TAP or HOLD at the original coordinates.
 // A new alarm, an expired toast, or a page change must not inherit that tap.
 if(e.kind==TE_DOWN){
  if(view==V_PAGE)handsOff=false;
  monPress.start(z);
 }else if(monPress.down){
  monPress.down=false;
  if(!monPress.matches(z)){swallow=!ends;return;}
  if(e.kind==TE_HOLD)swallow=true;
 }
 if(view==V_CLEAN&&!alarmUp){monPress.down=false;swallow=!ends;return;}
 if(e.kind!=TE_DOWN)zoneCount=0; // the queue can contain two taps before a redraw
#else
 if(view==V_CLEAN&&!alarmUp)return;
#endif
 if(z&&z->tap==A_DRAG&&view!=V_ALIGN&&e.kind!=TE_HOLD){
#if AUDOBD_MONITOR
  monPress.down=false;
#endif
  dragging=z->arg;downX=dragX=e.x;downY=dragY=e.y;drag();if(ends)dragDone();return;   // a very short tap has no DOWN
 }
 if(e.kind==TE_DOWN)return;
 if(view==V_ALIGN&&!alarmUp){
  if(e.kind!=TE_TAP&&e.kind!=TE_HOLD)return;
  if(e.kind==TE_HOLD)swallow=true;                 // the lift belongs to this press
  alignRaw[alignStep][0]=e.rawX;alignRaw[alignStep][1]=e.rawY;
  if(++alignStep<4)return;
  TouchCal c;alignStep=0;
  if(!touchSolve(alignRaw,ALIGN,c)){say("Taps were off. Try again.");return;}
  // Not saved until the new alignment has proved it can hit Keep.
  oldCal=prefs.cal;prefs.cal=c;oldCalKept=true;calUntil=now+20000;testDown=false;view=V_TEST;return;
 }
 if(view==V_PAGE)handsOff=false;
 if(e.kind==TE_LEFT||e.kind==TE_RIGHT){
  const int d=e.kind==TE_LEFT?1:-1;if(alarmUp)return;
#if AUDOBD_MONITOR
  if(view==VM_LAYOUT&&!monPage){monSheet=!monSheet;return;}
#endif
  if(view==V_PAGE)go(d);else if(view==V_LAYOUT)layTab=d>0;else if(view==V_INTRO)introTab=d>0;else if(view==V_PICK)pick=uint8_t((pick+d+PICK_PAGES)%PICK_PAGES);return;
 }
 if(!z)return;
 if(e.kind==TE_HOLD&&z->hold)act(z->hold,z->holdArg);else act(z->tap,z->arg);
}

// Pages of readings fill the glass when nobody has touched it for a while.
bool fills(uint32_t now){
#if AUDOBD_MONITOR
 if(view!=V_PAGE||page>=4||!live()||dragging!=D_NONE||editing)return false;
 if(monPress.down)return false;
 if(mon.hidden&&monFirst)return true;
#endif
 const uint32_t after=touchFullMs(prefs.full);
 if(!after||now-lastTouch<after||dragging!=D_NONE||editing||!live())return false;
 return view==V_PAGE?page!=PG_MORE:view==V_DETAIL&&get(sel).ok;
}
// Full screen has no top line. One appears for a warning or made-up readings, and
// stays a few seconds after, so a value at its limit does not move the page about.
float topLine(uint32_t now){
 Headline h={0,""};if(warning(h)){warnedAt=now?now:1;gfxText(h.text,8,15,B15,tone(h.level),AL_LEFT,304);}
 if(warnedAt&&now-warnedAt>=5000)warnedAt=0;
 return warnedAt?20:4;
}

void touchUiDraw(uint32_t now){
 frameNow=now;area=NORMAL;full=false;paint=prefs.night?NIGHT:DAY;if(!prefs.night)paint.acc=ACCENT[prefs.accent];zoneCount=0;review=nullptr;gfxBegin();
#if AUDOBD_MONITOR
 monCheckSource();
#endif
 keepLight();warmUp();
 watchEngine();
#if AUDOBD_MONITOR
 if(!prefs.night){paint.ink=rgb(0xfafbfc);paint.mute=rgb(0xbec4ca);paint.line=rgb(0x373c41);paint.acc=prefs.accent?ACCENT[prefs.accent]:rgb(0x93cbea);}
 if(page<4)for(int i=0;i<monVisible(page);i++)touchKeep(monId(page,i));
#else
 for(uint8_t i=0;i<6;i++)touchKeep(slotId(i));
#endif
 // A mark the phone could not store must not stay on screen as saved.
 static uint16_t told=0;const TouchMark *m;const uint8_t n=touchMarks(m);
 if(n&&m[n-1].state==MARK_LOST&&m[n-1].id!=told){told=m[n-1].id;say("Mark not saved. Not recording.");}
 const Alarm a=alarm();if(a){intro.stop();entryStop();}
 static Alarm before=AL_NONE;if(a&&a!=before){
#if AUDOBD_MONITOR
  monAlarmSubject=a==AL_COOLANT?SIG_COOLANT_TEMP:a==AL_VOLTS?SIG_CONTROL_MODULE_VOLTAGE:
                   a==AL_SOAK?uint8_t(SLOT_OVER):uint8_t(SIG_CHARGE_AIR_TEMP_B1S1);
#endif
  captureEvent(alarmTitle(a));
 }before=a;
 char who[28];const bool asked=!a&&phoneAsks(who,sizeof(who));if(asked&&!phoneShown)phoneSince=now;phoneShown=asked;
 if(asked){
  intro.stop();entryStop();
#if AUDOBD_MONITOR
  monPlaying=false;
#endif
  if(dragging!=D_NONE){dragging=D_NONE;graphAt=-1;swallow=true;}
  phonePrompt(who);return;
 }
#if AUDOBD_MONITOR
 if(a){
  monPlaying=false;
  if(dragging!=D_NONE){dragging=D_NONE;graphAt=-1;swallow=true;}
 }
#endif
 if(!a&&opening(now))return;
 if(a&&view!=V_ALIGN&&!oldCalKept){alarmView(a);return;}
 if(view==V_CLEAN&&int32_t(now-cleanUntil)>=0)back();
 if(oldCalKept&&int32_t(now-calUntil)>=0)oldCalBack();
 if(view==V_PEDAL&&!previewByHand()&&!previewEnabled())back();
 static constexpr uint16_t AFTER[4]={0,15,30,60};
 if(prefs.back&&view==V_PAGE&&page<PG_MORE&&page!=prefs.start&&dragging==D_NONE&&!editing&&warmStep!=1&&now-lastTouch>=AFTER[prefs.back]*1000u){page=prefs.start;home();}
 // The page as it goes, or as it opens.
 const uint8_t wanted=page;const bool held=holding;bool gone=false;float since=0;
 if(entry.on){
  if(!entry.away&&unknown_&&now-entry.began<1200)entry.at=now;   // the line waits for the oil temperature
  since=float(now-entry.at);if(since>=ENTRY_END||view!=entry.view)entryStop();
 }
 if(entry.on&&entry.away&&since<ENTRY_OUT){gone=true;page=entry.from;if(!entry.hadCar)holding=true;}
 full=fills(now);
 if(gone)gfxReveal(entry.line.y,since,true);
 else if(entry.on){const float in=since-(entry.away?ENTRY_OUT:0);gfxReveal(seam().y,fmaxf(0,in-240));grown=clampTo((in-430)/600,0,1);grown=1-(1-grown)*(1-grown)*(1-grown);}
#if AUDOBD_MONITOR
 if(!monDraw())
#else
 if(full&&view==V_PAGE)area={topLine(now),236};
#endif
 switch(view){
  case V_CX:cx::setup();break;case V_CX_LIST:cx::results();break;case V_CX_CONFIRM:cx::confirm();break;
  case V_DETAIL:if(full)focusView();else detailView();break;case V_PICK:pickView();break;case V_GROUPS:groupsView();break;case V_HEALTH:healthView();break;case V_CODE:codeView();break;
  case V_PULLS:pullsView();break;case V_TRIP:tripView();break;case V_ALIGN:alignView();break;case V_SETTINGS:settingsView();break;
  case V_SIM:simView();break;case V_LAYOUT:layoutView();break;case V_LOOK:lookView();break;case V_UNITS:unitsView();break;case V_SHIFT:shiftView();break;
  case V_TOUCH:touchView();break;case V_START:startView();break;case V_INTRO:introView();break;case V_TOOLS:toolsView();break;case V_LINK:linkDetail();break;case V_ABOUT:aboutView();break;
  case V_CONFIRM:confirmView();break;case V_TEST:testView();break;case V_CLEAN:cleanView();break;case V_EDIT:editView();break;case V_REWIND:rewindView();break;
  case V_COMPARE:compareView();break;case V_FOCUS:focusView();break;case V_TRIO:trioView();break;case V_SOAK:soakView();break;case V_HEAT:heatView();break;
  case V_BANKS:banksView();break;case V_PEDAL:pedalView();break;case V_SNAP:snapView();break;case V_PHONES:phonesView();break;
  default:
   if(!full)head();
   if(page!=PG_MORE&&!live())linkPage();
   else switch(page){case PG_DRIVE:drivePage();break;case PG_POWER:powerPage();break;case PG_TEMPS:tempsPage();break;case PG_FUEL:fuelPage();break;default:morePage();}
   if(!full)tabs();if(view==V_QUICK){zoneCount=0;quickView();}
 }
 gfxReveal();if(entry.on)entryLine(since);if(gone){page=wanted;holding=held;zoneCount=0;}
 if(view==V_PAGE||view==V_FOCUS||view==V_PEDAL||full){const Shown r=get(SIG_ENGINE_SPEED);if(opt().shiftOn&&live()&&r.ok)shiftLight(r.v);}
 if(int32_t(testUntil-now)>0)shiftLight(opt().shiftRpm-1000+(2500-int32_t(testUntil-now))*.7f);
 if(int32_t(toastUntil-now)>0){
  gfxRect(0,0,320,34,P->acc);gfxText(toast,12,22,B17,BLACK,AL_LEFT,240);
#if AUDOBD_MONITOR
  zone(0,0,320,34,A_NONE);
#endif
  if(toastUndo){gfxText("Undo",308,22,B17,BLACK,AL_RIGHT);zone(230,0,90,40,A_UNDO);}
 }
}
#endif
