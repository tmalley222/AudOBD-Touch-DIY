#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Shared by the ESP32 writer and the host-side interoperability fixture.
namespace suite {
inline uint32_t crc(const void* p,size_t n){
 auto b=static_cast<const uint8_t*>(p);uint32_t c=~0u;
 while(n--){c^=*b++;for(int i=0;i<8;i++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);}
 return ~c;
}
inline void u32(uint8_t *p,uint32_t v){for(int i=0;i<4;i++)p[i]=uint8_t(v>>(8*i));}
inline void header(uint8_t *p,uint32_t catalogue,const uint8_t *id,uint32_t number,const char *fw){
 memset(p,0,64);memcpy(p,"AOD1",4);u32(p+4,catalogue);memcpy(p+8,id,16);u32(p+24,number);
 memcpy(p+28,fw,strnlen(fw,23));u32(p+60,crc(p,60));
}
inline void block(uint8_t *p,uint32_t seq,const void* bytes,size_t n,bool end=false){
 memcpy(p,end?"END1":"BLK1",4);u32(p+4,seq);u32(p+8,n);u32(p+12,crc(bytes,n));
}
struct Frame {
 uint8_t n,data[60];
 void set(uint32_t catalogue,uint32_t boot,uint32_t seq,uint32_t tx,uint32_t rx,
          uint8_t count,const uint8_t *ids,const uint8_t *quality,const float *values){
  n=0;if(!count||count>6)return;
  data[0]=165;data[1]=2;data[2]=count;data[3]=0;
  u32(data+4,catalogue);u32(data+8,boot);u32(data+12,seq);u32(data+16,tx);u32(data+20,rx);
  for(uint8_t i=0;i<count;i++){
   uint8_t *s=data+24+6*i;s[0]=ids[i];s[1]=quality[i];memcpy(s+2,&values[i],4);
  }
  n=24+count*6;
 }
 bool rpm(float &v)const{
  for(int i=24;i+5<n;i+=6)if(data[i]==0&&!data[i+1]){memcpy(&v,data+i+2,4);return true;}
  return false;
 }
};
struct Activity{
 uint32_t last=0;uint8_t hits=0;
 bool running(uint32_t now)const{return hits>=2&&uint32_t(now-last)<65000;}
 bool observe(uint32_t now,float rpm){
  if(rpm>400&&rpm<12000){
   if(!running(now)&&uint32_t(now-last)>2500)hits=0;
   last=now;if(hits<2)++hits;
  }else if(hits<2)hits=0;
  return running(now);
 }
};
inline bool validId(const char *s){
 if(!s||strlen(s)!=32)return false;
 for(int n=0;n<32;n++)if(!((s[n]>='0'&&s[n]<='9')||(s[n]>='a'&&s[n]<='f')))return false;
 return true;
}
inline bool decimal(const char* s,uint32_t &v){
 v=0;if(!s||!*s)return false;
 while(*s){if(*s<'0'||*s>'9')return false;unsigned k=*s++-'0';if(v>(0xffffffffu-k)/10)return false;v=v*10+k;}
 return true;
}
inline bool release(const char* s,uint64_t &value){
 if(!s||strlen(s)<13||strlen(s)>20||s[4]!='.'||s[7]!='.'||s[10]!='-'||s[11]!='r')return false;
 uint32_t date=0,revision=0;
 for(int i=0;i<10;i++)if(i!=4&&i!=7){if(s[i]<'0'||s[i]>'9')return false;date=date*10+s[i]-'0';}
 if(!decimal(s+12,revision)||!revision)return false;
 value=(uint64_t(date)<<32)|revision;return true;
}
inline bool later(const char* incoming,const char* running){
 uint64_t a,b;return release(incoming,a)&&release(running,b)&&a>b;
}
}
