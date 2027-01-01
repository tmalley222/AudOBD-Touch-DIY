// Turns raw readings of the resistive touch layer into taps, holds and swipes.
//
// Measured on the bench: the last sample or two of a press can land far off
// the glass as the finger lifts, so a press ends where it was three samples
// earlier. Pure and host-testable: no Arduino.
#pragma once
#include <math.h>
#include <stdint.h>

struct TouchCal{float ax,bx,cx,ay,by,cy;};
// Four-corner calibration of the first 2.8" ELEGOO board, 2026-12-26.
constexpr TouchCal TOUCH_CAL={0.00428f,0.08989f,-23.8f,0.06647f,0.00074f,-22.5f};
inline bool touchCalValid(const TouchCal &c){
 const float d=c.ax*c.by-c.bx*c.ay;
 if(!isfinite(d)||!isfinite(c.cx)||!isfinite(c.cy)||fabsf(d)<1e-4f)return false;
 // The middle of the sensor must land somewhere near the middle of the glass.
 const float x=c.ax*2048+c.bx*2048+c.cx,y=c.ay*2048+c.by*2048+c.cy;
 return x>80&&x<240&&y>50&&y<190;
}
// Least squares through the four corner targets.
inline bool touchSolve(const float raw[4][2],const float px[4][2],TouchCal &out){
 double S[3][3]={},R[2][3]={};
 for(int i=0;i<4;i++){const double v[3]={raw[i][0],raw[i][1],1};
  for(int r=0;r<3;r++){for(int c=0;c<3;c++)S[r][c]+=v[r]*v[c];for(int k=0;k<2;k++)R[k][r]+=v[r]*px[i][k];}}
 auto det=[](const double m[3][3]){return m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1])-m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])+m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);};
 const double D=det(S);if(fabs(D)<1)return false;
 float o[2][3];
 for(int k=0;k<2;k++)for(int c=0;c<3;c++){double m[3][3];for(int a=0;a<3;a++)for(int b=0;b<3;b++)m[a][b]=b==c?R[k][a]:S[a][b];o[k][c]=float(det(m)/D);}
 out={o[0][0],o[0][1],o[0][2],o[1][0],o[1][1],o[1][2]};
 for(int i=0;i<4;i++){
  const float x=out.ax*raw[i][0]+out.bx*raw[i][1]+out.cx,y=out.ay*raw[i][0]+out.by*raw[i][1]+out.cy;
  if(hypotf(x-px[i][0],y-px[i][1])>12)return false;
 }
 return touchCalValid(out);
}

// A press sends DOWN once its start is known, MOVE while the finger travels, and
// ends with exactly one of TAP, LEFT, RIGHT or UP. HOLD can come in between.
// x, y: the start of the press for all but MOVE and UP, which say where it is.
enum TouchKind:uint8_t{TE_NONE,TE_TAP,TE_HOLD,TE_LEFT,TE_RIGHT,TE_DOWN,TE_MOVE,TE_UP};
struct TouchEvent{TouchKind kind;float x,y,rawX,rawY;};
class TouchTracker{
 public:
 TouchCal cal=TOUCH_CAL;uint16_t holdMs=500;
 TouchEvent sample(bool pressed,int rx,int ry,uint32_t now){
  if(pressed){
   const float x=cal.ax*rx+cal.bx*ry+cal.cx,y=cal.ay*rx+cal.by*ry+cal.cy;
   if(!down_){down_=true;held_=moved_=false;n_=0;at_=now;sx_=sy_=srx_=sry_=0;}
   last_=now;
   for(int i=2;i>0;i--){px_[i]=px_[i-1];py_[i]=py_[i-1];}
   px_[0]=x;py_[0]=y;if(n_<250)n_++;
   // The start is the mean of the second to fourth samples: the first is often off.
   if(n_>=2&&n_<=4){const float k=n_-1.f;sx_+=(x-sx_)/k;sy_+=(y-sy_)/k;srx_+=(rx-srx_)/k;sry_+=(ry-sry_)/k;}
   if(n_>=6&&hypotf(px_[2]-sx_,py_[2]-sy_)>20)moved_=true;
   if(!held_&&!moved_&&n_>=6&&now-at_>=holdMs){held_=true;return {TE_HOLD,sx_,sy_,srx_,sry_};}
   if(n_==4){mx_=sx_;my_=sy_;return {TE_DOWN,sx_,sy_,srx_,sry_};}
   // Three samples back, like the end of a press: the newest may be the stray one.
   if(n_>=7&&hypotf(px_[2]-mx_,py_[2]-my_)>=1.5f){mx_=px_[2];my_=py_[2];return {TE_MOVE,mx_,my_,0,0};}
   return none();
  }
  if(!down_||now-last_<40)return none();
  down_=false;if(n_<3)return none();
  const TouchEvent up=n_>=4?TouchEvent{TE_UP,px_[2],py_[2],0,0}:none();if(held_)return up;
  if(moved_){
   const float dx=px_[2]-sx_,dy=py_[2]-sy_;
   if(fabsf(dx)>50&&fabsf(dx)>1.5f*fabsf(dy))return {dx<0?TE_LEFT:TE_RIGHT,sx_,sy_,srx_,sry_};
   return up;
  }
  return {TE_TAP,sx_,sy_,srx_,sry_};
 }
 bool down()const{return down_;}
 private:
 static TouchEvent none(){return {TE_NONE,0,0,0,0};}
 bool down_=false,held_=false,moved_=false;uint8_t n_=0;
 uint32_t at_=0,last_=0;float sx_=0,sy_=0,srx_=0,sry_=0,mx_=0,my_=0,px_[3]={},py_[3]={};
};
