#pragma once
#include <stdint.h>
#include <stddef.h>
#include <vector>
#include <cstring>
inline int begins[3]={},writes[3]={},dataBytes[3]={},clockHz[3]={},timeouts[3]={},failNext[3]={};
inline int sda[3]={},scl[3]={};
inline uint8_t glass[3][1024]={};
class TwoWire {
 int index;std::vector<uint8_t> packet;uint8_t col=0,page=0;
public:
 explicit TwoWire(int i):index(i){}
 void begin(int a,int b,int hz){begins[index]++;sda[index]=a;scl[index]=b;clockHz[index]=hz;}
 void setTimeOut(unsigned ms){timeouts[index]=ms;}
 void beginTransmission(int){packet.clear();}
 void write(uint8_t b){writes[index]++;packet.push_back(b);}
 void write(const uint8_t *p,size_t n){writes[index]++;packet.insert(packet.end(),p,p+n);}
 int endTransmission(){
  if(failNext[index]){failNext[index]--;return 4;}
  if(packet.size()==9&&packet[0]==0&&packet[1]==0x20&&packet[3]==0x21&&packet[6]==0x22){col=packet[4];page=packet[7];}
  if(packet.size()>1&&packet[0]==0x40){for(size_t i=1;i<packet.size();i++){glass[index][page*128+col]=packet[i];col=(col+1)%128;dataBytes[index]++;}}
  return 0;
 }
};
inline TwoWire Wire(0);
