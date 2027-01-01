// Full-throttle pulls: boost against engine speed for the pull in progress
// and the last two, with what is worth comparing. Memory only.
//
// A pull starts at 80 % pedal and ends when the driver lifts, the engine
// speed drops (a gear change) or readings stop. Only a pull that covers
// 1500 rpm in at least a second is kept.
//
// Pure and host-testable: no Arduino.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

struct PullResult{
 static constexpr uint8_t BINS=52;           // 100 rpm each from 1900
 uint8_t boost[BINS]={};                     // gauge kPa + 101; 0 = not covered
 float peakBoost=NAN,minTiming=NAN,chargeAir=NAN,seconds=NAN;  // seconds: 3000 to 6000 rpm
 bool have=false;
 static int bin(float rpm){return int(floorf((rpm-1900)/100));}
 static float rpmOf(int i){return 1950+100.f*i;}
 float at(int i)const{return i<0||i>=BINS||!boost[i]?NAN:boost[i]-101.f;}
};
class PullMeter{
 public:
 void rpm(float v,uint32_t at){
  if(haveRpm_&&at==rpmAt_)return;
  if(active_){
   if(v<top_-250){finish();}
   else{
    cross(v,at,3000,t3_,have3_);cross(v,at,6000,t6_,have6_);
    if(v>top_)top_=v;
   }
  }
  lastRpm_=v;rpmAt_=at;haveRpm_=true;
  if(pedal_&&!active_&&int32_t(at-pedalAt_)<1500&&v>1200)start(v,at);
 }
 void pedal(float percent,uint32_t at){
  const bool down=percent>=(active_?60:80);
  if(active_&&!down)finish();
  pedal_=down;pedalAt_=at;
 }
 void boost(float kpa,uint32_t at){
  if(!active_||int32_t(at-rpmAt_)>400)return;
  if(!(kpa<=now_.peakBoost))now_.peakBoost=kpa;
  const int i=PullResult::bin(lastRpm_);
  if(i>=0&&i<PullResult::BINS){const float s=kpa+101;now_.boost[i]=uint8_t(s<1?1:s>255?255:lrintf(s));}
 }
 void timing(float deg){if(active_&&lastRpm_>=2500&&!(deg>=now_.minTiming))now_.minTiming=deg;}
 void chargeAir(float c){if(active_&&!(c<=now_.chargeAir))now_.chargeAir=c;}
 void tick(uint32_t now){if(active_&&int32_t(now-rpmAt_)>1500)finish();}
 bool active()const{return active_;}
 const PullResult &current()const{return now_;}
 const PullResult &last()const{return last_;}
 const PullResult &previous()const{return prev_;}
 uint16_t count()const{return count_;}
 void clear(){*this=PullMeter();}
 private:
 void start(float v,uint32_t at){
  now_=PullResult();active_=true;from_=top_=v;startAt_=at;have3_=have6_=false;
  if(fabsf(v-3000)<1){t3_=0;have3_=true;}
 }
 void cross(float v,uint32_t at,float mark,float &t,bool &have){
  if(have||!haveRpm_||!(lastRpm_<mark&&v>=mark))return;
  t=float(at-startAt_)-float(at-rpmAt_)*(v-mark)/(v-lastRpm_);have=true;
 }
 void finish(){
  active_=false;
  if(top_-from_<1500||rpmAt_-startAt_<1000||!isfinite(now_.peakBoost))return;
  if(have3_&&have6_)now_.seconds=(t6_-t3_)/1000;
  now_.have=true;prev_=last_;last_=now_;count_++;
 }
 PullResult now_,last_,prev_;
 bool active_=false,pedal_=false,haveRpm_=false,have3_=false,have6_=false;
 float lastRpm_=0,from_=0,top_=0,t3_=0,t6_=0;
 uint32_t rpmAt_=0,pedalAt_=0,startAt_=0;uint16_t count_=0;
};
