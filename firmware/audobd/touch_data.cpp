#include "hardware.h"
#if AUDOBD_TOUCH
#include "touch_data.h"
#include <Arduino.h>
#include <math.h>
#include <stdlib.h>
#include "carlog.h"
#include "config.h"
#include "gauge_signal.h"
#include "display_rules.h"
#include "obd.h"
#include "phone.h"
#include "preview.h"
#include "screens.h"
#include "store.h"
#include "touch_history.h"
#include "views.h"

namespace {
constexpr uint8_t QUICK[]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_PEDAL_D,SIG_IGNITION_TIMING,
 SIG_LAMBDA_B1S1,SIG_LAMBDA_COMMANDED,SIG_LOAD_CALCULATED,SIG_FUEL_RAIL_PRESSURE,SIG_VEHICLE_SPEED};
// Keep bank comparisons, throttle and pressure pairs on the same time grid.
// The shared slots cover the six knock traces and other user-chosen graphs.
constexpr uint8_t DETAIL[]={SIG_LAMBDA_B2S1,SIG_STFT_B1,SIG_STFT_B2,SIG_LTFT_B1,SIG_LTFT_B2,
 SIG_THROTTLE_POSITION,SIG_THROTTLE_COMMANDED,SIG_RAIL_PRESSURE_TARGET};
constexpr uint8_t QUICKS=sizeof(QUICK);
constexpr uint16_t QUICK_N=241,SLOW_N=61;          // a minute at 4 and 1 a second
constexpr uint8_t channels(){uint8_t n=0;for(uint16_t i=0;i<SIG_COUNT;i++)if(SIGNALS[i].gaugeOk&&!SIG_EXTRA[i])n++;return n;}
// The six on Drive and two more, for the readings that have no graph of their own.
constexpr uint8_t OWN=channels(),SHARED=8,CH=OWN+SHARED;
uint8_t slotOf[SIG_COUNT],idOf[CH];ExtraPool<SHARED> shared;float extraPeak[SIG_EXTRAS];
struct Channel{EvenTrace trace;MinuteRange range;uint32_t seq;float peak,low,high;uint16_t good,before;bool quick,havePeak,haveRange;};   // good answers in this and the last 5 s
Channel *ch=nullptr;
uint32_t quickAt=0,slowAt=0,block=0;bool started=false;
#if AUDOBD_MONITOR
// Each quarter-second retains its highest fresh sample, even where the
// ordinary evenly spaced trace would miss a brief excursion.
struct BoostWindow{
 uint16_t point[241];unsigned head=0;uint32_t tick=0;bool ready=false;
 void advance(uint32_t now){
  if(!ready||now-tick>=60250){
   for(auto &p:point)p=halfPack(NAN);
   head=0;tick=now;ready=true;
  }
  while(now-tick>=250){tick+=250;head=(head+1)%241;point[head]=halfPack(NAN);}
 }
 void add(float v){if(!(halfUnpack(point[head])>=v))point[head]=halfPack(v);}
} boostWindow;
#endif
PullMeter pulls;TripTrace trip;PullResult pinned;HeatMap heat;Recovery recovery;uint16_t pullsSeen=0;
TouchMark marks[TOUCH_MARKS];uint8_t markCount=0;uint16_t markId=0;
constexpr uint32_t UNDO_MS=4000;
void forget(Channel &c){c.range.clear();c.seq=0;c.havePeak=c.haveRange=false;c.good=c.before=0;}
Channel *look(uint8_t id){return ch&&id<SIG_COUNT&&slotOf[id]!=255?&ch[slotOf[id]]:nullptr;}
// Asking for a reading's graph keeps it going.
Channel *of(uint8_t id){
 if(!ch||id>=SIG_COUNT||!SIG_EXTRA[id])return look(id);
 bool fresh;const uint8_t at=OWN+shared.claim(id,millis(),fresh);
 if(fresh){
  if(idOf[at]!=255)slotOf[idOf[at]]=255;
  idOf[at]=id;slotOf[id]=at;forget(ch[at]);ch[at].trace.begin(ch[at].trace.at,ch[at].trace.size);
 }
 return &ch[at];
}
uint16_t rate(const Channel &c){return c.quick?4:1;}
void clearPulls(){pulls.clear();pinned=PullResult();heat.clear();recovery.clear();pullsSeen=0;}
// A reading no older than `limit` ms, in display-base units.
bool recent(uint8_t id,uint32_t now,uint32_t limit,float &v){
 float raw=0;uint32_t at=0;const char *why;
 return displayStore().lastGood(id,raw,at)&&sampleAge(now,at)<=limit&&displayBase(displayStore(),id,raw,v,why,now,screenAgeLimit(SIG_BARO_PRESSURE));
}
// Each new charge-air sample, with the outside air, speed and load of the same moment.
void feedHeat(float charge,uint32_t at){
 float outside=0,rpm=0,load=0;if(!recent(SIG_AMBIENT_TEMP,at,30000,outside))return;
 const float over=charge-outside;recovery.sample(over,pulls.active(),at);
 if(recent(SIG_ENGINE_SPEED,at,1500,rpm)&&recent(SIG_LOAD_CALCULATED,at,2500,load))heat.add(rpm,load,over);
}

void feedPulls(uint8_t id,const Sample &s){
 if(id==SIG_ENGINE_SPEED){pulls.rpm(s.value,s.atMs);return;}
 float v=0;const char *why;
 if(!displayBase(displayStore(),id,s.value,v,why,s.atMs,screenAgeLimit(SIG_BARO_PRESSURE)))return;
 switch(id){
  case SIG_PEDAL_D:pulls.pedal(v,s.atMs);break;
  case SIG_BOOST_ACTUAL_A:pulls.boost(v,s.atMs);break;
  case SIG_IGNITION_TIMING:pulls.timing(v);break;
  case SIG_CHARGE_AIR_TEMP_B1S1:pulls.chargeAir(v);break;
 }
}
}

void viewsBegin(){
 uint8_t n=0;
 for(uint16_t i=0;i<SIG_COUNT;i++){slotOf[i]=255;if(SIGNALS[i].gaugeOk&&!SIG_EXTRA[i]){slotOf[i]=n;idOf[n++]=uint8_t(i);}}
 for(;n<CH;n++)idOf[n]=255;
 shared.clear();for(float &p:extraPeak)p=NAN;
 if(!ch){
  constexpr uint32_t POINTS=QUICKS*QUICK_N+(CH-QUICKS)*SLOW_N;
  ch=static_cast<Channel*>(calloc(CH,sizeof(Channel)));
  constexpr uint32_t EXTRA=(SHARED+sizeof(DETAIL))*(QUICK_N-SLOW_N);
  auto *points=static_cast<uint16_t*>(malloc((POINTS+EXTRA)*sizeof(uint16_t)));
  const bool detail=points!=nullptr;
  if(!points)points=static_cast<uint16_t*>(malloc(POINTS*sizeof(uint16_t)));
  if(!ch||!points){free(ch);free(points);ch=nullptr;Serial.println("touch: no memory for graphs");return;}
  for(uint8_t i=0;i<CH;i++){
   for(uint8_t q:QUICK)if(q==idOf[i])ch[i].quick=true;
   if(detail){
    if(i>=OWN)ch[i].quick=true;
    for(uint8_t q:DETAIL)if(q==idOf[i])ch[i].quick=true;
   }
   const uint16_t size=ch[i].quick?QUICK_N:SLOW_N;ch[i].trace.begin(points,size);points+=size;
  }
 }else for(uint8_t i=0;i<CH;i++)ch[i].trace.begin(ch[i].trace.at,ch[i].trace.size);
 for(uint8_t i=0;i<CH;i++)forget(ch[i]);
 started=false;clearPulls();
#if AUDOBD_MONITOR
 boostWindow.ready=false;
#endif
}
void viewsResetPeaks(){
 if(ch)for(uint8_t i=0;i<CH;i++){ch[i].havePeak=ch[i].haveRange=false;ch[i].range.clear();}
 for(float &p:extraPeak)p=NAN;
#if AUDOBD_MONITOR
 boostWindow.ready=false;
#endif
 clearPulls();
}
void touchKeep(uint8_t id){if(id<SIG_COUNT&&SIG_EXTRA[id])of(id);}
#if AUDOBD_MONITOR
bool touchBoostPeak(float seconds,float &value,float &age){
 if(!boostWindow.ready)return false;
 value=-INFINITY;age=0;
 for(unsigned i=0;i<=240&&i*.25f<=seconds;i++){
  float v=halfUnpack(boostWindow.point[(boostWindow.head+241-i)%241]);
  if(v>value){value=v;age=i*.25f;}
 }
 return isfinite(value);
}
#endif
void viewsTick(uint32_t now){
#if AUDOBD_MONITOR
 boostWindow.advance(now);
#endif
 if(!ch)return;
 if(!started){started=true;quickAt=slowAt=now;block=now/5000;}
 // Bound the catch-up work after sleep and across a millis() rollover.
 if(now/5000-block>=13){
  block=now/5000;
  for(uint8_t i=0;i<CH;i++){ch[i].range.clear();ch[i].good=ch[i].before=0;}
 }
 for(;block!=now/5000;block++)for(uint8_t i=0;i<CH;i++){
  ch[i].range.open(block+1);ch[i].before=ch[i].good;ch[i].good=0;
 }
 // Pressure first: boost is measured from it.
 for(int k=-1;k<int(CH);k++){
  const uint8_t id=k<0?uint8_t(SIG_BARO_PRESSURE):idOf[k];if(id==255||(k>=0&&id==SIG_BARO_PRESSURE))continue;
  Channel &c=ch[slotOf[id]];Sample s;
  if(!displayStore().get(id,s)||s.seq==c.seq)continue;
  c.seq=s.seq;if(s.validity!=VALID)continue;
  if(c.good<1000)c.good++;
  feedPulls(id,s);
  if(decodeCeiling(id,s.value))continue;
  if(!c.havePeak||s.value>c.peak){c.peak=s.value;c.havePeak=true;}
  float v=0;const char *why;
  if(!displayBase(displayStore(),id,s.value,v,why,s.atMs,screenAgeLimit(SIG_BARO_PRESSURE)))continue;
#if AUDOBD_MONITOR
  if(id==SIG_BOOST_ACTUAL_A)boostWindow.add(v);
#endif
  c.range.add(block,v);if(id==SIG_CHARGE_AIR_TEMP_B1S1)feedHeat(v,s.atMs);
  if(!c.haveRange){c.low=c.high=v;c.haveRange=true;}else{c.low=fminf(c.low,v);c.high=fmaxf(c.high,v);}
 }
 for(uint16_t i=0;i<SIG_COUNT;i++)if(SIG_EXTRA[i]){
  Sample s;float &p=extraPeak[SIG_EXTRA[i]-1];
  if(displayStore().get(uint8_t(i),s)&&s.validity==VALID&&!(p>=s.value))p=s.value;
 }
 pulls.tick(now);
 if(pulls.count()!=pullsSeen){pullsSeen=pulls.count();recovery.pulled(now);}else if(!pulls.active())recovery.idle();
 if(recovery.have&&!recovery.done)recovery.tick(touchOver(),now);
 // Graph points are the value on screen at even steps, so the newest point
 // and the number always agree.
 if(now-quickAt>65000)quickAt=now-65000;if(now-slowAt>65000)slowAt=now-65000;
 for(;now-quickAt>=250;quickAt+=250)for(uint8_t i=0;i<CH;i++)if(ch[i].quick){float v;ch[i].trace.push(touchValue(idOf[i],v)?v:NAN);}
 for(;now-slowAt>=1000;slowAt+=1000)for(uint8_t i=0;i<CH;i++)if(!ch[i].quick&&idOf[i]!=255){float v;ch[i].trace.push(touchValue(idOf[i],v)?v:NAN);}
 bool live=false;const TripRecord *t=carlogTrip(live);
 if(live&&t){float v;trip.add(t->seconds,touchValue(SIG_VEHICLE_SPEED,v)?v:-1);}
}
uint8_t viewHistory(uint8_t,float *,uint32_t *,uint8_t){return 0;}
bool viewExtremes(uint8_t id,float &lo,float &hi){const auto *c=look(id);if(!c||!c->haveRange)return false;lo=c->low;hi=c->high;return true;}
// The phone asks for these. Peaks of simulated readings are nobody's peaks.
bool viewPeak(uint8_t id,float &v){
 if(previewActive())return false;
 if(id<SIG_COUNT&&SIG_EXTRA[id]){v=extraPeak[SIG_EXTRA[id]-1];return isfinite(v);}
 const auto *c=look(id);if(!c||!c->havePeak)return false;v=c->peak;return true;
}

bool touchParts(uint8_t id,uint8_t &a,uint8_t &b){
 switch(id){
  case SLOT_OVER:a=SIG_CHARGE_AIR_TEMP_B1S1;b=SIG_AMBIENT_TEMP;return true;
  case SLOT_TRIM_1:a=SIG_LTFT_B1;b=SIG_STFT_B1;return true;
  case SLOT_TRIM_2:a=SIG_LTFT_B2;b=SIG_STFT_B2;return true;
  case SLOT_MIXTURE:a=SIG_LAMBDA_B1S1;b=SIG_LAMBDA_COMMANDED;return true;
  case SLOT_RAIL_GAP:a=SIG_FUEL_RAIL_PRESSURE;b=SIG_RAIL_PRESSURE_TARGET;return true;
  case SLOT_FAN_AVERAGE:a=SIG_FAN_1_ACTIVATION;b=SIG_FAN_2_ACTIVATION;return true;
  default:return false;
 }
}
// Both parts must be there. Going into fuel cut the sensor runs up to its limit,
// which is not a mixture: more than 30% off target is left out.
static float join(uint8_t id,float a,float b){
 switch(id){
  case SLOT_OVER:case SLOT_RAIL_GAP:return a-b;
  case SLOT_TRIM_1:case SLOT_TRIM_2:return a+b;
  case SLOT_MIXTURE:{const float v=b>.5f?(a/b-1)*100:NAN;return fabsf(v)<=30?v:NAN;}
  default:return (a+b)/2;
 }
}
static bool calculated(uint8_t id,float &v){
 uint8_t a,b;if(touchParts(id,a,b)){float x,y;if(!touchValue(a,x)||!touchValue(b,y))return false;v=join(id,x,y);return isfinite(v);}
 if(id==SLOT_CLOCK){char s[12];unsigned h,m;if(!screenClockText(s,sizeof(s))||sscanf(s,"%u:%u",&h,&m)!=2)return false;v=float(h*60+m);return true;}
 // Made-up drive for the simulation; a replayed one has its own times, not known here.
 if(previewReplaying())return false;
 bool live=false;const TripRecord *t=carlogTrip(live);float s,km;
 if(previewActive()){s=1500+millis()/1000;km=s*.0172f;}
 else if(live&&t){s=t->seconds;km=t->km;}
 else return false;
 if(id==SLOT_DRIVE_TIME)v=s;else if(id==SLOT_DISTANCE)v=km;else if(id==SLOT_AVERAGE_SPEED&&s>=30)v=km/(s/3600);else return false;
 return true;
}
bool touchValue(uint8_t id,float &base){
 if(id>=SIG_COUNT)return calcSlot(id)&&calculated(id,base);
 const uint32_t now=millis();float raw=0;const char *why;
 return gaugeValue(displayStore(),id,now,screenAgeLimit(id),raw,why)&&
        displayBase(displayStore(),id,raw,base,why,now,screenAgeLimit(SIG_BARO_PRESSURE));
}
float touchBack(uint8_t id,float seconds){
 uint8_t a,b;if(touchParts(id,a,b))return join(id,touchBack(a,seconds),touchBack(b,seconds));
 const auto *c=of(id);if(!c||seconds<0)return NAN;
 // The points stand still between steps; slide them so the graph moves evenly.
 const uint32_t since=millis()-(c->quick?quickAt:slowAt);
 float at=(seconds-since/1000.f)*rate(*c);if(at<0)at=0;
 return traceSmooth([c](int i){return c->trace.back(uint16_t(i));},at);
}
#if AUDOBD_MONITOR
void TouchSeries::read(uint8_t id,float seconds){
 last=-1;
 uint8_t a=id,b=0;const bool pair=touchParts(id,a,b);
 auto *x=of(a),*y=pair?of(b):nullptr;
 if(!x||(pair&&!y))return;
 const int hz=rate(*x)==4||(y&&rate(*y)==4)?4:1;
 last=int(fminf(60,fmaxf(0,seconds))*hz);
 for(int i=0;i<=last;i++){
  float sample=x->trace.back(i*rate(*x)/hz);
  value[i]=pair?join(id,sample,y->trace.back(i*rate(*y)/hz)):sample;
 }
 // Keep the right edge aligned with the number, including a stale reading.
 float current;value[0]=touchValue(id,current)?current:NAN;
}
float TouchSeries::at(float index)const{
 if(!(index>=0&&index<=last))return NAN;
 int i=int(index);float f=index-i;
 if(!f||i==last)return value[i];
 return value[i]+(value[i+1]-value[i])*f;
}
#endif
bool touchRange(uint8_t id,float &lo,float &hi){
 float mean;if(calcSlot(id))return touchSpan(id,60,lo,hi,mean);
 const auto *c=of(id);return c&&c->range.get(lo,hi);}
float touchAverage(uint8_t id){
 if(calcSlot(id)){float lo,hi,mean;return touchSpan(id,60,lo,hi,mean)?mean:NAN;}
 const auto *c=of(id);if(!c)return NAN;double sum=0;uint16_t n=0;
 for(uint16_t i=0;i<c->trace.size;i++){const float v=c->trace.back(i);if(isfinite(v)){sum+=v;n++;}}
 return n?float(sum/n):NAN;
}
float touchSlope(uint8_t id){const auto *c=of(id);return c?tracePerMinute(c->trace,rate(*c)):0;}
const PullMeter &touchPulls(){return pulls;}
bool touchSpan(uint8_t id,float seconds,float &lo,float &hi,float &mean){
 lo=INFINITY;hi=-INFINITY;double sum=0;int got=0;uint8_t a,b;
 if(touchParts(id,a,b)){
  for(float s=0;s<=seconds;s+=.25f){const float v=touchBack(id,s);if(!isfinite(v))continue;lo=fminf(lo,v);hi=fmaxf(hi,v);sum+=v;got++;}
  mean=got?float(sum/got):NAN;return got>0;
 }
 const auto *c=of(id);if(!c)return false;
 int n=int(seconds*rate(*c))+1;if(n>c->trace.size)n=c->trace.size;
 for(int i=0;i<n;i++){const float v=c->trace.back(uint16_t(i));if(!isfinite(v))continue;lo=fminf(lo,v);hi=fmaxf(hi,v);sum+=v;got++;}
 mean=got?float(sum/got):NAN;return got>0;
}
const PullResult &touchPinned(){return pinned;}
void touchPin(bool on){pinned=on?pulls.last():PullResult();}
float touchOver(){
 float a=0,b=0;const uint32_t now=millis();
 return recent(SIG_CHARGE_AIR_TEMP_B1S1,now,8000,a)&&recent(SIG_AMBIENT_TEMP,now,30000,b)?a-b:NAN;
}
const HeatMap &touchHeat(){return heat;}
const Recovery &touchRecovery(){return recovery;}
TouchFlow touchFlow(uint8_t id){
 TouchFlow f={false,0,0,NEVER_SAMPLED};if(id>=SIG_COUNT)return f;const auto *c=of(id);
 float v=0;uint32_t at=0;f.have=displayStore().lastGood(id,v,at);if(f.have)f.age=sampleAge(millis(),at)/1000.f;
 f.perSecond=c?c->before/5.f:0;Sample s;if(displayStore().get(id,s))f.state=s.validity;return f;
}
float TouchMoment::back(uint8_t id,float seconds)const{
 const int r=row(id);if(!have||r<0||seconds<0||seconds>SPAN)return NAN;
 if(seconds*4==int(seconds*4))return halfUnpack(v[r][int(seconds*4)]);
 return traceSmooth([this,r](int i){return i<N?halfUnpack(v[r][i]):NAN;},seconds*4);
}
void touchCapture(TouchMoment &m,const uint8_t *ids,uint8_t count,uint32_t now){
 m.count=0;
 for(uint8_t i=0;i<count&&m.count<TouchMoment::MAX;i++){
  if((ids[i]>=SIG_COUNT&&!calcSlot(ids[i]))||m.row(ids[i])>=0)continue;
  const uint8_t r=m.count;m.ids[r]=ids[i];
  for(uint8_t k=0;k<TouchMoment::N;k++)m.v[r][k]=halfPack(touchBack(ids[i],k*.25f));
#if AUDOBD_MONITOR
  float latest;m.v[r][0]=halfPack(touchValue(ids[i],latest)?latest:NAN);
#endif
  m.count++;
 }
 bool live=false;const TripRecord *t=carlogTrip(live);m.tripSecond=t?t->seconds:0;m.atMs=now;m.have=true;
}
const TripTrace &touchTrip(){return trip;}

MarkResult touchMark(uint32_t now){
 if(!obdLinkReady()||previewActive())return MR_NO_DATA;
 if(!phoneConnected())return MR_NO_PHONE;
 if(markCount==TOUCH_MARKS){
  // Make room by forgetting the oldest answered one.
  uint8_t i=0;while(i<markCount&&marks[i].state==MARK_WAITING)i++;
  if(i==markCount)return MR_FULL;
  for(;i+1<markCount;i++)marks[i]=marks[i+1];markCount--;
 }
 bool live=false;const TripRecord *t=carlogTrip(live);
 marks[markCount++]={++markId,now,t?t->seconds:0,MARK_WAITING};return MR_ADDED;
}
bool touchUnmark(){
 if(!markCount||marks[markCount-1].state!=MARK_WAITING||touchMarkDue(marks[markCount-1],millis()))return false;
 markCount--;return true;
}
uint8_t touchMarks(const TouchMark *&list){list=marks;return markCount;}
bool touchMarkDue(const TouchMark &m,uint32_t now){return m.state==MARK_WAITING&&now-m.atMs>=UNDO_MS;}
void touchMarkAnswer(uint16_t id,bool saved){for(uint8_t i=0;i<markCount;i++)if(marks[i].id==id&&marks[i].state==MARK_WAITING)marks[i].state=saved?MARK_SAVED:MARK_LOST;}
#endif
