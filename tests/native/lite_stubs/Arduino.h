#pragma once
#include <stdint.h>
#include <stdio.h>
inline uint32_t fakeMicros=0;
inline uint32_t micros(){return ++fakeMicros;}
inline uint32_t fakeMillis=0;
inline uint32_t millis(){return fakeMillis;}
inline char *dtostrf(double v,signed char width,unsigned char precision,char *out){sprintf(out,"%*.*f",width,precision,v);return out;}
struct SerialStub {template<class... T> void printf(const char*,T...){} };
inline SerialStub Serial;

#include "Wire.h"
#define HIGH 1
#define LOW 0
#define OUTPUT_OPEN_DRAIN 3
inline bool softClockHeld=false;
inline bool softDataConfigured=false,softClockConfigured=false,softRecoveryRequired=false;
inline unsigned softRecoveryClocks=0;
inline int softData=HIGH,softClock=HIGH,softBits=0,softByte=0,softCol=0,softPage=0;
inline bool softTransfer=false,softBad=false;
inline std::vector<uint8_t> softPacket;
inline void pinMode(uint8_t pin,int){if(pin==18)softDataConfigured=true;if(pin==19){softClockConfigured=true;begins[2]++;sda[2]=18;scl[2]=19;}}
inline void delayMicroseconds(unsigned us){fakeMicros+=us;}
inline void digitalWrite(uint8_t pin,int value){
 if(pin==18){
  if(!softDataConfigured)return;
  if(softClock==HIGH&&softData!=value){
   if(value==LOW){softTransfer=true;softBad=false;softBits=softByte=0;softPacket.clear();}
   else if(softTransfer){
    softTransfer=false;
    if(!softBad&&softPacket.size()>1&&softPacket[0]==0x78){
     writes[2]+=softPacket.size();
     if(softPacket.size()==10&&softPacket[1]==0&&softPacket[2]==0x20&&softPacket[4]==0x21&&softPacket[7]==0x22){softCol=softPacket[5];softPage=softPacket[8];}
     if(softPacket[1]==0x40)for(size_t i=2;i<softPacket.size();i++){glass[2][softPage*128+softCol]=softPacket[i];softCol=(softCol+1)%128;dataBytes[2]++;}
    }
   }
  }
  softData=value;
 }else if(pin==19){
  if(!softClockConfigured)return;
  if(softClock==LOW&&value==HIGH&&softData==HIGH&&softRecoveryRequired){
   if(++softRecoveryClocks>=9)softRecoveryRequired=false;
  }
  if(softClock==LOW&&value==HIGH&&softTransfer){
   softBits++;
   if(softBits<=8){softByte=(softByte<<1)|softData;if(softBits==8){softPacket.push_back(softByte);softByte=0;}}
  }
  if(value==LOW&&softBits==9)softBits=0;
  softClock=value;
 }
}
inline int digitalRead(uint8_t pin){
 if(pin==19)return softClockHeld?LOW:softClock;
 if(pin==18&&softRecoveryRequired)return LOW;
 if(pin==18&&softTransfer&&softBits==9){if(failNext[2]){failNext[2]--;softBad=true;return HIGH;}return LOW;}
 return softData;
}
