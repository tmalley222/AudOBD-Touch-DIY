#pragma once
#include <cstring>
#include <vector>
#include <functional>
inline bool writeFails=false;
inline int flashWrites=0;
inline std::vector<unsigned char> savedLog;
inline std::function<void()> duringWrite;
struct Preferences {
 bool begin(const char*,bool){return true;}
 void end(){}
 size_t getBytesLength(const char*){return savedLog.size();}
 size_t getBytes(const char*,void *out,size_t n){if(n!=savedLog.size())return 0;memcpy(out,savedLog.data(),n);return n;}
 size_t putBytes(const char*,const void *v,size_t n){
  flashWrites++;if(duringWrite)duringWrite();if(writeFails)return 0;
  auto p=(const unsigned char*)v;savedLog.assign(p,p+n);return n;
 }
};
