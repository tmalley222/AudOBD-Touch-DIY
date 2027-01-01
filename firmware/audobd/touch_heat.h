// How hot the charge air runs above the outside air: by engine speed and load,
// and after a full-throttle pull. Memory only; cleared with the peaks.
//
// Pure and host-testable: no Arduino.
#pragma once
#include <math.h>
#include <stdint.h>

// Mean difference per cell. Each charge-air sample counts once.
struct HeatMap{
 static constexpr uint8_t COLS=5,ROWS=3;          // rows: high load first
 static constexpr uint8_t SPARSE=3;               // fewer samples than this: blank
 float sum[ROWS][COLS];uint16_t n[ROWS][COLS];
 void clear(){for(uint8_t r=0;r<ROWS;r++)for(uint8_t c=0;c<COLS;c++){sum[r][c]=0;n[r][c]=0;}}
 static uint8_t col(float rpm){return rpm<1500?0:rpm<2500?1:rpm<3500?2:rpm<4500?3:4;}
 static uint8_t row(float load){return load>=66?0:load>=33?1:2;}
 void add(float rpm,float load,float over){
  if(!(rpm>=400)||!(load>=0)||!isfinite(over))return;
  const uint8_t r=row(load),c=col(rpm);if(n[r][c]==UINT16_MAX)return;
  sum[r][c]+=over;n[r][c]++;
 }
 float mean(uint8_t r,uint8_t c)const{return n[r][c]<SPARSE?NAN:sum[r][c]/n[r][c];}
};
// The hottest difference in and just after the last pull, and what was left
// 30 s after the driver lifted.
struct Recovery{
 static constexpr uint32_t LATE=10000,AFTER=30000;  // the sensor keeps climbing after the lift
 bool have=false,done=false;float peak=NAN,after=NAN;uint32_t liftAt=0;
 void clear(){*this=Recovery();running_=false;top_=NAN;}
 void sample(float over,bool pulling,uint32_t now){
  if(pulling){if(!running_){running_=true;top_=NAN;}if(!(over<=top_))top_=over;}
  else if(have&&!done&&now-liftAt<LATE&&!(over<=peak))peak=over;
 }
 void idle(){running_=false;}                       // the attempt was too short to keep
 void pulled(uint32_t now){have=true;done=false;peak=top_;after=NAN;liftAt=now;running_=false;}
 // over: the difference now, NAN when either reading is stale.
 void tick(float over,uint32_t now){if(have&&!done&&now-liftAt>=AFTER){after=over;done=true;}}
 private:
 bool running_=false;float top_=NAN;
};
