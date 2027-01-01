#include "spool.h"
#include "spool_format.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <mbedtls/sha256.h>
#include <esp_system.h>
#include <string.h>
namespace {
bool attempted=false,mounted=false;
bool ensureMounted(){
 if(!attempted){attempted=true;mounted=LittleFS.begin(false);}
 return mounted;
}
void pathFor(const char *id,const char *suffix,char *out,size_t n){
 snprintf(out,n,"/audobd-%s.%s",id,suffix);
}
bool parsePath(const char *name,char *id,bool &open){
 const char *base=strrchr(name,'/');base=base?base+1:name;
 if(strlen(base)<23||strncmp(base,"audobd-",7))return false;
 memcpy(id,base+7,12);id[12]=0;
 if(!spoolIdValid(id))return false;
 const char *suffix=base+19;
 if(!strcmp(suffix,".open")){open=true;return true;}
 if(!strcmp(suffix,".bin")){open=false;return true;}
 return false;
}
uint32_t completeLength(File &f,uint32_t &catalogue){
 const uint32_t physical=f.size();uint32_t at=0;catalogue=0;
 uint32_t expectedBoot=0;
 uint8_t frame[60];uint8_t turns=0;
 while(physical-at>=24){
  if(!f.seek(at)||f.read(frame,24)!=24)break;
  const uint8_t length=spoolFrameSize(frame,24);
  if(!length||physical-at<length)break;
  uint32_t hash=0,frameBoot=0;
  memcpy(&hash,frame+4,4);memcpy(&frameBoot,frame+8,4);
  if(at && (hash!=catalogue||frameBoot!=expectedBoot))break;
  if(f.read(frame+24,length-24)!=length-24)break;
  if(!at){catalogue=hash;expectedBoot=frameBoot;}
  at+=length;
  if(++turns==64){delay(1);turns=0;} // let idle/BLE run during archive recovery
 }
 return at;
}
bool digest(File &f,uint32_t size,char hex[65]){
 if(!f.seek(0))return false;
 mbedtls_sha256_context ctx;mbedtls_sha256_init(&ctx);
 if(mbedtls_sha256_starts(&ctx,0)!=0){mbedtls_sha256_free(&ctx);return false;}
 uint8_t block[768],hash[32];uint32_t left=size;uint8_t turns=0;
 while(left){
  const size_t want=min((uint32_t)sizeof(block),left);
  const size_t got=f.read(block,want);
  if(got!=want){mbedtls_sha256_free(&ctx);return false;}
  mbedtls_sha256_update(&ctx,block,got);left-=got;
  if(++turns==8){delay(1);turns=0;}
 }
 mbedtls_sha256_finish(&ctx,hash);mbedtls_sha256_free(&ctx);
 for(int i=0;i<32;i++)sprintf(hex+2*i,"%02x",hash[i]);
 hex[64]=0;return true;
}
bool openFor(const char *id,File &file,char *path){
 if(!ensureMounted()||!spoolIdValid(id))return false;
 pathFor(id,"bin",path,32);
 if(!LittleFS.exists(path)){pathFor(id,"open",path,32);}
 file=LittleFS.open(path,"r");return bool(file);
}
}

uint32_t spoolBegin(){const uint32_t id=esp_random();return id?id:1;}
uint8_t spoolList(SpoolCapture *out,uint8_t cap,bool &more){
 more=false;if(!ensureMounted()||!out)return 0;
 uint8_t count=0;File root=LittleFS.open("/");if(!root)return 0;
 for(File f=root.openNextFile();f;f=root.openNextFile()){
  char id[13];bool open=false;
  if(!parsePath(f.name(),id,open))continue;
  uint32_t catalogue=0;const uint32_t size=completeLength(f,catalogue);
  if(!size)continue;
  if(count>=cap){more=true;break;}
  SpoolCapture &c=out[count];strcpy(c.id,id);c.catalogue=catalogue;c.size=size;
  c.retainedTail=size<f.size();
  if(!digest(f,size,c.sha256))continue;
  count++;
 }
 return count;
}
bool spoolRead(const char *id,uint32_t offset,uint32_t length,uint8_t *out,uint32_t &got,bool &eof){
 got=0;eof=false;if(!out||!length||length>768)return false;
 char path[32];File f;
 if(!openFor(id,f,path))return false;
 uint32_t catalogue=0;const uint32_t size=completeLength(f,catalogue);
 if(!size||offset>size)return false;
 const uint32_t want=min(length,size-offset);
 if(want && (!f.seek(offset)||f.read(out,want)!=want))return false;
 got=want;eof=offset+got==size;return true;
}
bool spoolAck(const char *id,uint32_t size,const char *sha256,bool &retainedTail){
 retainedTail=false;if(!sha256||strlen(sha256)!=64)return false;
 char path[32];File f;
 if(!openFor(id,f,path))return false;
 uint32_t catalogue=0;const uint32_t prefix=completeLength(f,catalogue);
 if(!prefix||size!=prefix)return false;
 char actual[65];if(!digest(f,prefix,actual)||strcmp(actual,sha256))return false;
 const uint32_t physical=f.size();f.close();
 if(physical>prefix){
  char keep[32];pathFor(id,"tail",keep,sizeof(keep));
  if(LittleFS.exists(keep)||!LittleFS.rename(path,keep))return false;
  retainedTail=true;return true;
 }
 if(!LittleFS.remove(path))return false;
 return true;
}
