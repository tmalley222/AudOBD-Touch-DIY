#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Bounded UDS 19/02 parser, independent of the small live-data reply buffer.
// status 40/50 means incomplete tests, NOT a list of active faults.
struct FaultRecord { uint32_t code; uint8_t status; };
struct FaultScan {
  FaultRecord records[128] = {};
  uint16_t count = 0;
  uint8_t availableMask = 0;
  bool complete = false;
};
inline bool faultPresent(uint8_t status) { return (status & 0xAFu) != 0; }
inline int faultHex(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='A'&&c<='F')return c-'A'+10;
  if(c>='a'&&c<='f')return c-'a'+10;
  return -1;
}
inline bool parseFaultReply(const char *text, FaultScan &out) {
  out.complete=false;out.count=0;out.availableMask=0;
  if(!text)return false;
  uint8_t bytes[518]={};size_t used=0;int declared=-1;unsigned nextLine=0;
  bool finalSeen=false;
  for(const char *p=text;*p;){
    while(*p==' '||*p=='\r'||*p=='\n'||*p=='>')++p;
    if(!*p)break;
    char line[1037];size_t n=0;
    while(*p&&*p!='\r'&&*p!='\n'&&*p!='>'){
      if(*p!=' '&&*p!='\t'){
        if(n>=sizeof(line)-1)return false;
        line[n++]=*p;
      }
      ++p;
    }
    line[n]=0;
    if(!n)continue;
    if(!strncmp(line,"SEARCHING",9)&&!used&&declared<0)continue;
    // Pending belongs to this service and is separate from the final message.
    if(!strcmp(line,"7F1978")&&!used&&declared<0)continue;
    if(n==3&&declared<0&&!used){
      int a=faultHex(line[0]),b=faultHex(line[1]),c=faultHex(line[2]);
      if(a<0||b<0||c<0)return false;
      declared=(a<<8)|(b<<4)|c;
      if(declared<3||declared>512)return false;
      continue;
    }
    size_t start=0;
    if(n>1&&line[1]==':'){
      if(declared<0||faultHex(line[0])!=(int)(nextLine++&15u))return false;
      start=2;
    }else if(declared>=0||finalSeen)return false;
    if((n-start)%2)return false;
    for(size_t i=start;i<n;i+=2){
      int a=faultHex(line[i]),b=faultHex(line[i+1]);
      if(a<0||b<0||used>=sizeof(bytes))return false;
      bytes[used++]=(uint8_t)((a<<4)|b);
    }
    finalSeen=true;
  }
  if(declared>=0){
    if(used<(size_t)declared||used-(size_t)declared>=7)return false;
    used=(size_t)declared;
  }
  if(used<3||bytes[0]!=0x59||bytes[1]!=0x02||(used-3)%4)return false;
  size_t count=(used-3)/4;
  if(count>128)return false;
  for(size_t i=0;i<count;i++){
    size_t at=3+4*i;
    uint32_t code=((uint32_t)bytes[at]<<16)|((uint32_t)bytes[at+1]<<8)|bytes[at+2];
    for(size_t j=0;j<i;j++)if(out.records[j].code==code)return false;
    out.records[i]={code,bytes[at+3]};
  }
  out.count=(uint16_t)count;out.availableMask=bytes[2];out.complete=true;
  return true;
}
