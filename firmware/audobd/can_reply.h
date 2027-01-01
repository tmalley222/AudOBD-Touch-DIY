#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// ATH1 + ATD0 + STCSEGR0: retain source IDs and assemble only the requested
// ECU's ISO-TP payload. In-place output is shorter than the original lines.
// Never let a reply from a different ECU satisfy a request with the same DID.
inline bool normalizeCanReply(char *text,size_t cap,uint16_t expectedRx){
 auto hex=[](char c)->int{return c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?c-'A'+10:c>='a'&&c<='f'?c-'a'+10:-1;};
 const char *p=text;size_t written=0;uint16_t remaining=0;uint8_t next=1;bool found=false;
 auto emit=[&](uint8_t b){
  if(written+2>=cap)return false;
  const char *digits="0123456789ABCDEF";text[written++]=digits[b>>4];text[written++]=digits[b&15];return true;
 };
 while(*p){
  char line[40];size_t n=0;
  while(*p=='\r'||*p=='\n'||*p=='>'||*p==' ')p++;
  if(!*p)break;
  while(*p&&*p!='\r'&&*p!='\n'&&*p!='>'){
   if(*p!=' '&&*p!='\t'){if(n>=sizeof(line)-1)return false;line[n++]=*p;}p++;
  }
  line[n]=0;
  if(!n)continue;
  if(!strcmp(line,"NODATA")&&!found){if(cap<8)return false;memcpy(text,"NO DATA",8);return true;}
  if(n<5||n>19||(n-3)%2)return false;
  int address=0;for(int i=0;i<3;i++){int v=hex(line[i]);if(v<0)return false;address=(address<<4)|v;}
  uint8_t bytes[8];const size_t count=(n-3)/2;
  for(size_t i=0;i<count;i++){int a=hex(line[3+i*2]),b=hex(line[4+i*2]);if(a<0||b<0)return false;bytes[i]=(uint8_t)((a<<4)|b);}
  if(address!=expectedRx)continue;
  const uint8_t type=bytes[0]>>4;size_t offset=0;
  if(type==0){
   if(remaining||!(bytes[0]&15)||(bytes[0]&15)>7||count<(size_t)(1+(bytes[0]&15)))return false;
   remaining=bytes[0]&15;offset=1;
  }else if(type==1){
   if(remaining||count!=8)return false;
   remaining=(uint16_t)(((bytes[0]&15)<<8)|bytes[1]);if(remaining<=7)return false;
   next=1;offset=2;
  }else if(type==2){
   if(!remaining||(bytes[0]&15)!=(next&15))return false;
   next++;offset=1;
   if(count-1<(remaining<7?remaining:7))return false;
  }else return false;
  found=true;
  for(size_t i=offset;i<count&&remaining;i++,remaining--)if(!emit(bytes[i]))return false;
  if(!remaining){if(written+1>=cap)return false;text[written++]='\r';}
 }
 if(!found||remaining)return false;
 text[written]=0;return true;
}
