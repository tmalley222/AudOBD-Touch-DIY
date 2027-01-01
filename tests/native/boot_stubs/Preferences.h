#pragma once
#include <stdint.h>
#include <string.h>
#include <map>
#include <string>
inline std::map<std::string,std::string> fakeNvs;   // survives a pretend restart
class Preferences{
public:
 bool begin(const char*,bool){return true;}
 void end(){}
 uint32_t getUInt(const char *k,uint32_t d){auto i=fakeNvs.find(k);if(i==fakeNvs.end())return d;uint32_t v;memcpy(&v,i->second.data(),4);return v;}
 size_t putUInt(const char *k,uint32_t v){fakeNvs[k]=std::string((char*)&v,4);return 4;}
 size_t getBytesLength(const char *k){auto i=fakeNvs.find(k);return i==fakeNvs.end()?0:i->second.size();}
 size_t getBytes(const char *k,void *o,size_t n){auto i=fakeNvs.find(k);if(i==fakeNvs.end()||i->second.size()>n)return 0;memcpy(o,i->second.data(),i->second.size());return i->second.size();}
 size_t putBytes(const char *k,const void *v,size_t n){fakeNvs[k]=std::string((const char*)v,n);return n;}
};
