// Geometric start screen. Keep legacy setting indices for compatibility.
#pragma once
#include <math.h>
#include <stdint.h>
#include "touch_gfx.h"

// The saved number is the position here, so only ever add at the end.
enum IntroStyle:uint8_t{IN_RINGS,IN_REDLINE,IN_BAR,IN_EMBERS,IN_TUNNEL,IN_SHUFFLE,IN_OFF,
 IN_DRL,IN_TAILLIGHTS,IN_SIGNAL,IN_FRONT,IN_METAL,IN_LIGHTTUNNEL,IN_LEAVE,IN_BRAKES,IN_SCAN,INTRO_COUNT};
constexpr const char *INTRO_NAME[INTRO_COUNT]={"Sweep","Redline","Light bar","Embers","Tunnel","Shuffle","Off",
 "DRL","Taillights","Turn signal","Front end","Metal rings","Light tunnel","Pull away","Hot brakes","Side light"};
constexpr uint8_t INTRO_CLIPS=INTRO_COUNT-IN_DRL;   // the clips in the file, in this order

// How an animation leaves the glass: a line of light from x0 to x1.
struct IntroEnd{uint16_t color;float y,x0,x1;};
constexpr uint16_t LIGHT_RED=rgb(0xff2f24),LIGHT_WHITE=rgb(0xdcecff);
// What colour each clip leaves, numbered as in touch_clip.h.
constexpr uint16_t CLIP_LIGHT[11]={LIGHT_WHITE,LIGHT_RED,LIGHT_RED,LIGHT_RED,LIGHT_RED,LIGHT_RED,LIGHT_RED,LIGHT_RED,LIGHT_WHITE,LIGHT_WHITE,LIGHT_RED};
constexpr IntroEnd introEnd(uint16_t c){return {c,120,60,260};}
inline uint16_t lightMix(uint16_t a,uint16_t b,float k){
 const int t=int((k<0?0:k>1?1:k)*32+.5f);auto ch=[&](int s,int n){const int x=a>>s&n,y=b>>s&n;return (x+(y-x)*t/32)<<s;};
 return uint16_t(ch(11,31)|ch(5,63)|ch(0,31));
}
// The line itself, k bright: a hot core in a coloured bar in its own glow.
// tools/pack_startup.swift draws the same one at the end of a clip.
inline void lightLine(const IntroEnd &e,float h,float k){
 if(k<=0||e.x1-e.x0<1)return;if(k>1)k=1;
 gfxGlow(11,uint8_t(15*k));gfxRect(e.x0,e.y-h/2,e.x1-e.x0,h,e.color,h/2,uint8_t(32*k));gfxGlow();
 if(h>2)gfxRect(e.x0+2,e.y-.5f,e.x1-e.x0-4,1,lightMix(e.color,0xFFFF,.6f),.5f,uint8_t(32*k));
}

class TouchIntro{
public:
 static constexpr uint32_t LENGTH=3500,LOGO=1500;
 // clipMs: how long each rendered clip runs, 0 for one the gauge does not have.
 void start(uint32_t now,uint8_t style,uint32_t seed,uint32_t (*clipMs)(uint8_t)=nullptr){
  on=style!=IN_OFF&&style<INTRO_COUNT;ran=false;began=now;kind=style;clip=0;length=LENGTH;
  if(style==IN_SHUFFLE){
   uint8_t have[IN_SHUFFLE+INTRO_CLIPS],n=0;for(uint8_t i=0;i<IN_SHUFFLE;i++)have[n++]=i;
   for(uint8_t i=0;clipMs&&i<INTRO_CLIPS;i++)if(clipMs(i))have[n++]=uint8_t(IN_DRL+i);
   kind=have[seed%n];
  }
  if(kind>=IN_DRL){
   clip=clipMs?clipMs(uint8_t(kind-IN_DRL)):0;
   if(!clip)kind=IN_RINGS;else length=clip+(kind==IN_FRONT||kind==IN_LIGHTTUNNEL?LOGO:0);
  }
 }
 void stop(){on=ran=false;}
 bool active(uint32_t now){if(on&&now-began>=length){on=false;ran=true;}return on;}
 // True once, after it has played to its end.
 bool finished(){const bool r=ran;ran=false;return r;}
 bool ending()const{return ran;}
 // Where its line of light is by then. A clip draws its own, or none (touch_clip.h).
 IntroEnd end()const{return kind==IN_REDLINE?IntroEnd{LIGHT_RED,TACH+1,8,312}:introEnd(kind>=IN_DRL?CLIP_LIGHT[kind-IN_DRL]:LIGHT_RED);}
 int endsOnClip()const{return kind>=IN_DRL&&length==clip?kind-IN_DRL:-1;}
 // The clip to show now, or -1 when draw() has the picture.
 int showing(uint32_t now,uint32_t &t)const{t=now-began;return kind>=IN_DRL&&t<clip?kind-IN_DRL:-1;}
 void draw(uint32_t now)const{
  const float t=float(now-began);
  const float elapsed = kind >= IN_DRL ? t - clip : t;
  const float duration = float(length - clip);
  const float progress = ease(elapsed / (duration - 520));
  const float fade = 1 - ease((elapsed - duration + 670) / 320);
  const IntroEnd line = end();
  for (int i = 0; i < 24; ++i) {
   const float h = 12 + 1.4f * i;
   const uint16_t color = i < progress * 24 ? (i < 19 ? 0xdf1f : LIGHT_RED) : 0x2104;
   gfxRect(42 + 10 * i, 129 - h * .5f, 6, h, lightMix(0, color, fade), 2);
  }
  lightLine(line, 3, ease((elapsed-duration+520)/470));
  gfxClip();
 }
private:
 static constexpr float TACH=196;
 uint32_t began=0,clip=0,length=LENGTH;uint8_t kind=0;bool on=false,ran=false;
 static float ease(float x){x=x<0?0:x>1?1:x;return x*x*(3-2*x);}
};
