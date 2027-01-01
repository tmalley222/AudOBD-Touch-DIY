// The phones that may use this gauge. Bluetooth alone lets anyone nearby pair,
// so a new phone is allowed once on the glass and gets a secret. After that it
// proves on every connection that it has the secret, without sending it.
//
// Pure and host-testable: no Arduino.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct PhoneKey{char id[17],name[25];uint8_t secret[16];};
struct PhoneKeys{
 static constexpr uint8_t MOST=4;
 uint8_t version=1,count=0;PhoneKey key[MOST]={};
 bool valid()const{
  if(version!=1||count>MOST)return false;
  for(uint8_t i=0;i<count;i++)if(!goodId(key[i].id)||key[i].name[sizeof(key[i].name)-1])return false;
  return true;
 }
 static bool goodId(const char *id){
  if(!id)return false;size_t n=0;
  for(;id[n];n++)if(n>=16||!((id[n]>='0'&&id[n]<='9')||(id[n]>='a'&&id[n]<='f')))return false;
  return n==16;
 }
 const PhoneKey *find(const char *id)const{for(uint8_t i=0;i<count;i++)if(!strcmp(key[i].id,id))return &key[i];return nullptr;}
 // A phone allowed again gets a new secret; a fifth replaces the oldest.
 void add(const PhoneKey &k){
  uint8_t at=0;while(at<count&&strcmp(key[at].id,k.id))at++;
  if(at==count&&count==MOST)at=0;
  if(at<count){for(uint8_t i=at+1;i<count;i++)key[i-1]=key[i];count--;}
  key[count++]=k;
 }
};
inline bool sameBytes(const uint8_t *a,const uint8_t *b,size_t n){uint8_t d=0;while(n--)d|=uint8_t(*a++^*b++);return !d;}
inline bool fromHex(const char *s,uint8_t *out,size_t n){
 if(!s||strlen(s)!=n*2)return false;
 auto v=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
 for(size_t i=0;i<n;i++){const int a=v(s[i*2]),b=v(s[i*2+1]);if(a<0||b<0)return false;out[i]=uint8_t(a<<4|b);}
 return true;
}
inline void toHex(const uint8_t *in,size_t n,char *out){for(size_t i=0;i<n;i++){out[i*2]="0123456789abcdef"[in[i]>>4];out[i*2+1]="0123456789abcdef"[in[i]&15];}out[n*2]=0;}
