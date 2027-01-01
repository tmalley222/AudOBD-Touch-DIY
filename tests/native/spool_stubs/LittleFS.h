#pragma once
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <stdint.h>
#include <string.h>

inline int mountCalls=0;
struct FakeFS;
struct FileState {std::string path;size_t pos=0,index=0;bool directory=false,write=false,open=true;};
class File {
 public:
 std::shared_ptr<FileState> state;
 File()=default;
 explicit File(std::shared_ptr<FileState> s):state(s){}
 explicit operator bool()const{return state&&state->open;}
 size_t size()const;
 size_t write(const uint8_t *bytes,size_t n);
 size_t read(uint8_t *bytes,size_t n);
 bool seek(uint32_t at);
 void flush(){}
 void close(){if(state)state->open=false;state.reset();}
 const char *name()const{return state?state->path.c_str():"";}
 File openNextFile();
};
struct FakeFS {
 std::map<std::string,std::vector<uint8_t>> files;
 bool mountOkay=true;
 bool formatted=false;
 uint32_t capacity=0x1d0000;
 int writeLimit=-1;
 bool begin(bool format){mountCalls++;formatted|=format;return mountOkay;}
 uint32_t totalBytes()const{return capacity;}
 uint32_t usedBytes()const{uint32_t n=0;for(const auto &p:files)n+=uint32_t(p.second.size());return n;}
 bool exists(const char *name)const{return files.count(name)!=0;}
 File open(const char *name,const char *mode="r"){
  if(!strcmp(name,"/")){auto s=std::make_shared<FileState>();s->directory=true;s->path="/";return File(s);}
  if(*mode=='r'&&!exists(name))return {};
  if(*mode=='w')files[name]={};
  auto s=std::make_shared<FileState>();s->path=name;s->write=*mode!='r';
  return File(s);
 }
 bool rename(const char *from,const char *to){
  if(!exists(from)||exists(to))return false;
  files[to]=std::move(files[from]);files.erase(from);return true;
 }
 bool remove(const char *path){return files.erase(path)!=0;}
};
inline FakeFS LittleFS;
inline size_t File::size()const{return state&&!state->directory?LittleFS.files[state->path].size():0;}
inline size_t File::write(const uint8_t *bytes,size_t n){
 if(!state||!state->write)return 0;
 auto &v=LittleFS.files[state->path];
 if(LittleFS.writeLimit>=0)n=std::min(n,size_t(LittleFS.writeLimit));
 v.insert(v.end(),bytes,bytes+n);state->pos=v.size();return n;
}
inline size_t File::read(uint8_t *bytes,size_t n){
 if(!state||state->directory)return 0;
 auto &v=LittleFS.files[state->path];
 n=std::min(n,v.size()-std::min(state->pos,v.size()));
 memcpy(bytes,v.data()+state->pos,n);state->pos+=n;return n;
}
inline bool File::seek(uint32_t at){
 if(!state||state->directory||at>size())return false;state->pos=at;return true;
}
inline File File::openNextFile(){
 if(!state||!state->directory||state->index>=LittleFS.files.size())return {};
 auto it=LittleFS.files.begin();std::advance(it,state->index++);
 auto s=std::make_shared<FileState>();s->path=it->first;return File(s);
}
