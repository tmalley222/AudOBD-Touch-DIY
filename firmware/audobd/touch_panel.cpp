#include "hardware.h"
#if AUDOBD_TOUCH
#include "touch_panel.h"
#include <Arduino.h>
#include <SPI.h>
#include <algorithm>
#include <initializer_list>
#include "disp.h"
#include "standby_feed.h"
#include "startup.h"
#include "touch_gfx.h"
#include "touch_ui.h"

namespace {
constexpr int8_t MISO_PIN=12,MOSI_PIN=13,CLK_PIN=14,CS_PIN=15,DC_PIN=2,LIGHT_PIN=21;
constexpr int8_t T_CLK=25,T_MOSI=32,T_CS=33,T_MISO=39;
SPIClass tft(HSPI);
const SPISettings FAST(40000000,MSBFIRST,SPI_MODE0);
TouchTracker tracker;TouchEvent queue_[6];uint8_t queued=0;uint32_t readAt=0;

void command(uint8_t c,std::initializer_list<uint8_t> d={}){
 digitalWrite(DC_PIN,LOW);tft.write(c);digitalWrite(DC_PIN,HIGH);for(uint8_t v:d)tft.write(v);
}
uint16_t ask(uint8_t c){
 uint16_t v=0;
 for(int i=7;i>=0;i--){digitalWrite(T_MOSI,c>>i&1);digitalWrite(T_CLK,HIGH);delayMicroseconds(1);digitalWrite(T_CLK,LOW);delayMicroseconds(1);}
 for(int i=0;i<16;i++){digitalWrite(T_CLK,HIGH);delayMicroseconds(1);v=uint16_t(v<<1|digitalRead(T_MISO));digitalWrite(T_CLK,LOW);delayMicroseconds(1);}
 return (v>>3)&0xFFF;
}
// A slow frame may miss some movement but never the end of a press.
void event(const TouchEvent &e){
 if(e.kind==TE_NONE)return;
 const bool moving=queued&&queue_[queued-1].kind==TE_MOVE;
 if(moving&&(e.kind==TE_MOVE||queued==6)){queue_[queued-1]=e;return;}
 if(queued==6){if(e.kind==TE_MOVE||e.kind==TE_DOWN)return;queued--;}
 queue_[queued++]=e;
}
}

void panelBegin(){
 pinMode(CS_PIN,OUTPUT);digitalWrite(CS_PIN,HIGH);pinMode(DC_PIN,OUTPUT);
 ledcAttach(LIGHT_PIN,5000,8);ledcWrite(LIGHT_PIN,0);
 pinMode(T_CLK,OUTPUT);pinMode(T_MOSI,OUTPUT);pinMode(T_CS,OUTPUT);digitalWrite(T_CS,HIGH);digitalWrite(T_CLK,LOW);pinMode(T_MISO,INPUT);
 tft.begin(CLK_PIN,MISO_PIN,MOSI_PIN,-1);
 tft.beginTransaction(FAST);digitalWrite(CS_PIN,LOW);
 command(0x01);delay(150);command(0x11);delay(120);command(0x3A,{0x55});command(0x36,{0x28});command(0x20);
 digitalWrite(CS_PIN,HIGH);tft.endTransaction();
 static const uint16_t black[TBAND]={};
 for(int y=0;y<TH;y+=TBAND)for(int x=0;x<TW;x+=TBAND)panelPush(x,y,TBAND,TBAND,black,0);
 tft.beginTransaction(FAST);digitalWrite(CS_PIN,LOW);command(0x29);digitalWrite(CS_PIN,HIGH);tft.endTransaction();
}
void panelPush(int x,int y,int w,int h,const uint16_t *px,int stride){
 const int a=x+w-1,b=y+h-1;
 tft.beginTransaction(FAST);digitalWrite(CS_PIN,LOW);
 command(0x2A,{uint8_t(x>>8),uint8_t(x),uint8_t(a>>8),uint8_t(a)});command(0x2B,{uint8_t(y>>8),uint8_t(y),uint8_t(b>>8),uint8_t(b)});command(0x2C);
 if(stride==w)tft.writePixels(px,uint32_t(w)*h*2);
 else for(int j=0;j<h;j++)tft.writePixels(px+j*stride,uint32_t(w)*2);
 digitalWrite(CS_PIN,HIGH);tft.endTransaction();
}
void panelTouchPoll(){
 const uint32_t now=millis();if(now-readAt<8)return;readAt=now;
 digitalWrite(T_CS,LOW);const int z1=ask(0xB0),z2=ask(0xC0),z=z1+4095-z2;
 bool down=z1>60&&z>350;int x[5]={},y[5]={};
 if(down){
  ask(0xD0);for(int i=0;i<5;i++){x[i]=ask(0xD0);y[i]=ask(0x90);}
  std::sort(x,x+5);std::sort(y,y+5);down=x[4]-x[0]<250&&y[4]-y[0]<250;
 }
 ask(0x80);digitalWrite(T_CS,HIGH);
#if AUDOBD_TOUCH_BENCH
 static bool was=false;static uint32_t presses=0;
 if(down!=was){was=down;Serial.printf("glass: %lu %s %lu z1=%d z2=%d x=%d y=%d\n",(unsigned long)now,down?"down":"up",(unsigned long)(presses+=down),z1,z2,x[2],y[2]);}
#endif
 event(tracker.sample(down,x[2],y[2],now));
}
bool panelTouchEvent(TouchEvent &e){if(!queued)return false;e=queue_[0];queued--;for(uint8_t i=0;i<queued;i++)queue_[i]=queue_[i+1];return true;}
void panelTouchCal(const TouchCal &c,uint16_t holdMs){tracker.cal=c;tracker.holdMs=holdMs;}

// What the shared settings and phone code ask of a display.
void dispBrightness(uint8_t level){ledcWrite(LIGHT_PIN,level);}
void dispRotation(uint8_t,uint8_t){}
// The phone's standby pages belong to the OLED models. They are accepted, so
// an older app does not report an error, and not drawn.
void startupReplay(uint32_t now){touchUiIntro(now,esp_random());}
bool standbySetPhonePages(const StandbyPage *,uint8_t count){return count<=STANDBY_PHONE_PAGES;}
uint8_t standbyPhonePageCount(){return 0;}

#if AUDOBD_TOUCH_BENCH
bool previewBench(bool on);  // preview.cpp
namespace {
// Runs of equal pixels as "count,colour" in hex, one line per block sent.
void shotPush(int x,int y,int w,int h,const uint16_t *px,int stride){
 panelPush(x,y,w,h,px,stride);Serial.printf("@%d,%d,%d,%d:",x,y,w,h);
 uint32_t run=0;uint16_t c=0;
 for(int j=0;j<h;j++)for(int i=0;i<w;i++){const uint16_t v=px[j*stride+i];if(run&&v==c){run++;continue;}if(run)Serial.printf("%x,%x ",(unsigned)run,c);c=v;run=1;}
 Serial.printf("%x,%x\n",(unsigned)run,c);
}
}
void benchSerial(){
 static char line[40];static uint8_t n=0;
 while(Serial.available()){
  const char c=char(Serial.read());if(c!='\n'){if(n<sizeof(line)-1&&c!='\r')line[n++]=c;continue;}
  line[n]=0;n=0;int x=0,y=0;
  if(sscanf(line,"tap %d %d",&x,&y)==2)event({TE_TAP,float(x),float(y),0,0});
  else if(sscanf(line,"hold %d %d",&x,&y)==2)event({TE_HOLD,float(x),float(y),0,0});
  else if(sscanf(line,"down %d %d",&x,&y)==2)event({TE_DOWN,float(x),float(y),0,0});
  else if(sscanf(line,"move %d %d",&x,&y)==2)event({TE_MOVE,float(x),float(y),0,0});
  else if(sscanf(line,"up %d %d",&x,&y)==2)event({TE_UP,float(x),float(y),0,0});
  else if(!strcmp(line,"left"))event({TE_LEFT,0,0,0,0});else if(!strcmp(line,"right"))event({TE_RIGHT,0,0,0,0});
  else if(sscanf(line,"demo %d",&x)==1)previewBench(x);
  else if(!strcmp(line,"shot")){gfxForget();Serial.println("shot");gfxPaint(shotPush);Serial.println("end");}
  Serial.printf("bench: %s page=%s\n",line,touchUiPage());
 }
}
#endif
#endif
