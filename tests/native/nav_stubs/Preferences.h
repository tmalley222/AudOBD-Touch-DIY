#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "config.h"
// NVS as a map of named blobs, kept across screensBegin() calls like flash.
inline std::map<std::string,std::vector<uint8_t>> savedBlobs;
struct Preferences {
 bool begin(const char*,bool){return true;}
 size_t putBytes(const char *key,const void *data,size_t n){
  const uint8_t *p=(const uint8_t*)data;savedBlobs[key].assign(p,p+n);return n;
 }
 size_t getBytes(const char *key,void *data,size_t n){
  auto it=savedBlobs.find(key);
  if(it==savedBlobs.end()||it->second.size()!=n)return 0;
  memcpy(data,it->second.data(),n);return n;
 }
 size_t getBytesLength(const char *key){auto it=savedBlobs.find(key);return it==savedBlobs.end()?0:it->second.size();}
};
