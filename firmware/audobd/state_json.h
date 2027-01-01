#pragma once
// Parts of the /api/state reply printed straight into the reply buffer
// instead of built as cJSON nodes. Each cJSON value is a small allocation in
// the heap Bluetooth needs, on every state poll.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Bounded, allocation-free JSON output. Keys and values are escaped, including
// request IDs supplied by the phone. Overflow is sticky: never send partial JSON.
class StateJSON {
 public:
  StateJSON(char *out,size_t cap):out_(out),cap_(cap){if(cap_)out_[0]=0;else ok_=false;}
  void object(const char *key=nullptr){begin(key,'{');}
  void array(const char *key=nullptr){begin(key,'[');}
  void end(){if(!depth_){ok_=false;return;}put(close_[--depth_]);}
  void string(const char *key,const char *value){prefix(key);quoted(value?value:"");}
  void number(const char *key,double value){
    prefix(key);char b[32];
    if(!isfinite(value)){raw("null");return;}
    snprintf(b,sizeof(b),"%.17g",value);raw(b);
  }
  // A measured value for the screen: two decimals, no trailing zeros. In full a
  // float takes up to 19 characters, and a page of them outgrew the reply.
  void decimal(const char *key,float value){
    prefix(key);char b[48];
    if(!isfinite(value)){raw("null");return;}
    snprintf(b,sizeof(b),"%.2f",(double)value);
    char *e=b+strlen(b);while(e[-1]=='0')*--e=0;if(e[-1]=='.')*--e=0;
    raw(strcmp(b,"-0")?b:"0");
  }
  void boolean(const char *key,bool value){prefix(key);raw(value?"true":"false");}
  void null(const char *key=nullptr){prefix(key);raw("null");}
  bool good()const{return ok_&&depth_==0;}
 private:
  void put(char c){if(!ok_)return;if(n_+1>=cap_){ok_=false;return;}out_[n_++]=c;out_[n_]=0;}
  void raw(const char *s){while(*s&&ok_)put(*s++);}
  void quoted(const char *s){
    put('"');for(;*s&&ok_;s++){
      const unsigned char c=(unsigned char)*s;
      if(c=='"'||c=='\\'){put('\\');put((char)c);}
      else if(c<32){char b[7];snprintf(b,sizeof(b),"\\u%04x",(unsigned)c);raw(b);}
      else put((char)c);
    }put('"');
  }
  void prefix(const char *key){
    if(depth_){if(comma_[depth_-1])put(',');comma_[depth_-1]=true;}
    if(key){quoted(key);put(':');}
  }
  void begin(const char *key,char c){
    if(depth_>=12){ok_=false;return;}prefix(key);put(c);
    comma_[depth_]=false;close_[depth_++]=c=='{'?'}':']';
  }
  char *out_;size_t cap_,n_=0;uint8_t depth_=0;
  bool ok_=true,comma_[12]={};char close_[12]={};
};

// Close the printed object `out` with ,"peaks":[...]} -- one entry per
// catalogue signal, in catalogue order, null where there is no peak, as the
// app expects. As cJSON nodes these were ~205 allocations (~11 KB) per poll.
// On false `out` is unusable and the caller answers with an error instead.
inline bool appendPeaksJSON(char *out,size_t cap,uint16_t count,bool (*peak)(uint8_t,float &)) {
  size_t n=strlen(out);
  if(n<2||out[n-1]!='}')return false;
  n--;
  auto put=[&](const char *s){
    const size_t len=strlen(s);
    if(n+len>=cap)return false;
    memcpy(out+n,s,len);n+=len;out[n]=0;return true;
  };
  if(!put(",\"peaks\":["))return false;
  for(uint16_t i=0;i<count;i++){
    float value=0;char item[24];
    if(peak((uint8_t)i,value)&&isfinite(value))snprintf(item,sizeof(item),"%s%.9g",i?",":"",(double)value);
    else snprintf(item,sizeof(item),"%snull",i?",":"");
    if(!put(item))return false;
  }
  return put("]}");
}
