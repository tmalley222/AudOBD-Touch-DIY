#include "phone_lock.h"
#include "hardware.h"
#if AUDOBD_TOUCH
#include <Arduino.h>
#include <Preferences.h>
#include <atomic>
#include <cJSON.h>
#include <esp_random.h>
#include <mbedtls/md.h>
#include "phone_keys.h"
#include "store.h"
#include "update.h"

namespace{
PhoneKeys keys;
std::atomic<bool> letIn{false},fresh{false};
uint8_t nonce[16];
char askId[17]="",askName[25]="";bool asking=false,allowed=false,refused=false;
uint32_t askAt=0,refusedAt=0,triedAt=0;char who[17]="";
constexpr uint32_t IDLE=60000,SOON=IDLE-2000;  // SOON: sent away in two seconds, once the answer is out

bool save(){Preferences p;if(!p.begin("phones",false))return false;const bool ok=p.putBytes("keys",&keys,sizeof(keys))==sizeof(keys);p.end();return ok;}
void renew(){esp_fill_random(nonce,sizeof(nonce));}
const char *text(const cJSON *o,const char *k){const auto *v=cJSON_GetObjectItemCaseSensitive(o,k);return cJSON_IsString(v)?v->valuestring:nullptr;}
bool proves(const PhoneKey &k,const char *hex){
 uint8_t given[32],right[32];
 return fromHex(hex,given,32)&&!mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),k.secret,sizeof(k.secret),nonce,sizeof(nonce),right)&&sameBytes(given,right,32);
}
}
void phoneLockBegin(){
 Preferences p;PhoneKeys saved;
 if(p.begin("phones",true)){if(p.getBytesLength("keys")==sizeof(saved)&&p.getBytes("keys",&saved,sizeof(saved))==sizeof(saved)&&saved.valid())keys=saved;p.end();}
 renew();
}
void phoneLockReset(){letIn=false;fresh=true;}
bool phoneLockOpen(){return letIn;}
const char *phoneLockWho(){return who;}
bool carMoving(){Sample s={};return store.get(SIG_VEHICLE_SPEED,s)&&s.validity==VALID&&sampleAge(millis(),s.atMs)<=5000&&s.value>0&&s.value<255;}
const char *phoneLockHandle(const cJSON *req,cJSON *res){
 const uint32_t now=millis();triedAt=now;
 if(fresh.exchange(false)){renew();asking=allowed=refused=false;}
 const char *id=text(req,"phone"),*proof=text(req,"proof"),*name=text(req,"name"),*problem=nullptr;
 if(!PhoneKeys::goodId(id))return "Update the app to use this gauge";
 if(!updateAllows(id)){triedAt=now-SOON;cJSON_AddBoolToObject(res,"approved",false);cJSON_AddBoolToObject(res,"busy",true);return "The gauge is updating with another phone";}
 const PhoneKey *known=keys.find(id);
 if(proof){if(known&&proves(*known,proof))letIn=true;renew();}
 else if(!letIn&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(req,"ask"))&&!asking&&!allowed){
  if(carMoving())problem="Stop the car to allow a phone";
  else if(refusedAt&&now-refusedAt<10000)problem="Not allowed on the gauge";
  else{
   strcpy(askId,id);size_t n=0;
   for(const char *c=name?name:"";*c&&n<sizeof(askName)-1;c++)if(*c>=32&&*c<127)askName[n++]=*c;
   askName[n]=0;asking=true;refused=false;askAt=now;
  }
 }
 if(!letIn&&allowed&&!strcmp(id,askId)){
  allowed=false;PhoneKey k={};strcpy(k.id,id);strcpy(k.name,askName);esp_fill_random(k.secret,sizeof(k.secret));
  const PhoneKeys before=keys;keys.add(k);
  if(save()){char hex[33];toHex(k.secret,16,hex);cJSON_AddStringToObject(res,"secret",hex);letIn=true;known=&k;Serial.println("phone: allowed on the gauge");}
  else{keys=before;problem="The gauge could not save that";}
 }
 if(letIn)strcpy(who,id);
 char hex[33];toHex(nonce,16,hex);
 cJSON_AddBoolToObject(res,"approved",letIn);cJSON_AddBoolToObject(res,"known",known!=nullptr);
 cJSON_AddBoolToObject(res,"waiting",asking||allowed);cJSON_AddBoolToObject(res,"refused",refused);cJSON_AddStringToObject(res,"nonce",hex);
 return problem;
}
bool phoneLockIdle(uint32_t now){
 if(letIn){triedAt=now;return false;}
 if(fresh.exchange(false)){renew();asking=allowed=refused=false;triedAt=now;}
 return int32_t(now-triedAt)>=int32_t(IDLE);
}
bool phoneAsks(char *name,size_t n){
 if(asking&&(fresh||carMoving()||millis()-askAt>=60000))asking=false;
 if(asking)snprintf(name,n,"%s",askName[0]?askName:"iPhone");
 return asking;
}
void phoneAnswer(bool allow){if(!asking)return;asking=false;allowed=allow;refused=!allow;if(!allow)refusedAt=millis();}
uint8_t phonesAllowed(){return keys.count;}
bool phonesForget(){const PhoneKeys before=keys;keys=PhoneKeys();if(!save()){keys=before;return false;}letIn=false;triedAt=millis()-SOON;return true;}
#else
#include "store.h"
#include <Arduino.h>
void phoneLockBegin(){}
void phoneLockReset(){}
bool phoneLockOpen(){return true;}
const char *phoneLockWho(){return "";}
const char *phoneLockHandle(const cJSON *,cJSON *){return "Unknown request";}
bool phoneLockIdle(uint32_t){return false;}
bool carMoving(){return false;}
#endif
