#include "update.h"
#if AUDOBD_TOUCH
#include <Arduino.h>
#include <atomic>
#include <memory>
#include <new>
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <freertos/stream_buffer.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecp.h>
#include <mbedtls/sha256.h>
#include "phone.h"
#include "phone_keys.h"
#include "touch_clip.h"
#include "touch_gfx.h"
#include "touch_input.h"
#include "touch_ui.h"
// Local USB builds have no OTA trust root or signed distribution package.
#define AUDOBD_SIGNED_DISTRIBUTION 0
#if AUDOBD_SIGNED_DISTRIBUTION
#include "update_key.h"
#endif
#include "update_package.h"

// The library would accept a new program as soon as it starts.
extern "C" bool verifyRollbackLater(){return true;}

namespace{
struct Note{uint32_t what,check;char phone[20];};
RTC_NOINIT_ATTR Note note;                    // survives a restart, not a power cut
constexpr uint32_t ASK=0x55504D44,AFTER=0x55504146;   // go into update mode / this start follows one
constexpr uint32_t RETURN=45000;              // how long that phone is waited for afterwards
char owner[17]="";
constexpr size_t BLOCK=4096,PIPE=20480;       // the phone keeps at most 16 KB on the way
constexpr uint32_t PATIENCE=180000;
bool mode=false;uint32_t restartAt=0,heard=0;
StreamBufferHandle_t line_=nullptr;
// Update mode is a separate boot. Driving never needs a flash staging block.
std::unique_ptr<uint8_t[]> block;
UpdateInfo info={};UpdateFlow flow;
std::atomic<bool> taking{false},gap{false};
std::atomic<uint32_t> next{0};
uint32_t written=0;bool done=false;
const esp_partition_t *place=nullptr;esp_ota_handle_t ota=0;bool otaOpen=false;
mbedtls_sha256_context sum;

void leave(uint32_t what,const char *phone){strlcpy(note.phone,phone,sizeof(note.phone));note.what=what;note.check=~what;}
void restartSoon(uint32_t after=800){restartAt=millis()+after;if(!restartAt)restartAt=1;}
bool signedByUs(const uint8_t *head){
 #if AUDOBD_SIGNED_DISTRIBUTION
 uint8_t hash[32];mbedtls_sha256(head,UP_SIGNED,hash,0);
 mbedtls_ecp_group g;mbedtls_ecp_point q;mbedtls_mpi r,s;
 mbedtls_ecp_group_init(&g);mbedtls_ecp_point_init(&q);mbedtls_mpi_init(&r);mbedtls_mpi_init(&s);
 const bool ok=!mbedtls_ecp_group_load(&g,MBEDTLS_ECP_DP_SECP256R1)&&!mbedtls_ecp_point_read_binary(&g,&q,UPDATE_KEY,sizeof(UPDATE_KEY))&&
  !mbedtls_mpi_read_binary(&r,head+UP_SIGNED,32)&&!mbedtls_mpi_read_binary(&s,head+UP_SIGNED+32,32)&&!mbedtls_ecdsa_verify(&g,hash,sizeof(hash),&q,&r,&s);
 mbedtls_mpi_free(&s);mbedtls_mpi_free(&r);mbedtls_ecp_point_free(&q);mbedtls_ecp_group_free(&g);return ok;
 #else
 (void)head;return false;
 #endif
}
void drop(){taking=false;if(otaOpen){esp_ota_abort(ota);otaOpen=false;}}
// One block from the pipe to flash. A block is only short at the end of the file.
bool store(){
 const size_t want=info.size-written<BLOCK?info.size-written:BLOCK;
 if(!want||xStreamBufferBytesAvailable(line_)<want)return false;
 if(xStreamBufferReceive(line_,block.get(),want,0)!=want)return false;
 mbedtls_sha256_update(&sum,block.get(),want);
 const esp_err_t e=info.kind==UP_SOFTWARE?esp_ota_write(ota,block.get(),want):clipWrite(written,block.get(),want);
 if(e!=ESP_OK){Serial.printf("update: write failed at %lu, %d\n",(unsigned long)written,(int)e);drop();phoneProgress(2,written);return false;}
 written+=want;phoneProgress(0,written);return true;
}
}

void updateBoot(){
 const bool good=note.check==~note.what;mode=good&&note.what==ASK;note.phone[16]=0;
 if(good&&(mode||note.what==AFTER)&&PhoneKeys::goodId(note.phone))strcpy(owner,note.phone);
 note.what=note.check=0;
 const esp_partition_t *at=esp_ota_get_running_partition();
 Serial.printf("update: mode=%d program=%s\n",mode,at?at->label:"?");
}
bool updateMode(){return mode;}
bool updatePossible(){static const bool can=AUDOBD_SIGNED_DISTRIBUTION && esp_ota_get_next_update_partition(nullptr)!=nullptr;return can;}
void updateEnter(const char *phone){if(!updatePossible())return;leave(ASK,phone);restartSoon();}
bool updateAllows(const char *phone){
 if(!mode&&millis()>=RETURN)owner[0]=0;
 return !owner[0]||!strcmp(owner,phone);
}
void updateCancel(){drop();if(mode)restartSoon();}
bool updateBegin(){
 block.reset(new(std::nothrow) uint8_t[BLOCK]);
 if(block)line_=xStreamBufferCreate(PIPE,1);
 mbedtls_sha256_init(&sum);heard=millis();
 if(!line_){
  block.reset();
  Serial.println("update: no memory");restartSoon();return false;
 }
 return true;
}
const char *updateStart(const uint8_t *head,size_t n){
 UpdateInfo u;heard=millis();
 if(!line_)return "The gauge has too little memory free";
 if(!updateParse(head,n,u))return "This is not an AudOBD update";
 if(!signedByUs(head))return "This update is not signed for AudOBD";
 if(strcmp(u.model,GAUGE_MODEL))return "This update is for another gauge";
 if(done)return "The gauge is restarting";
 // The same file after a lost connection goes on where it stopped.
 if(taking&&u.kind==info.kind&&!memcmp(u.sha,info.sha,32)){flow.again();gap=false;return nullptr;}
 drop();
 if(u.kind==UP_SOFTWARE){
  place=esp_ota_get_next_update_partition(nullptr);
  if(!place||u.size>place->size)return "This update does not fit the gauge";
  if(esp_ota_begin(place,OTA_WITH_SEQUENTIAL_WRITES,&ota)!=ESP_OK)return "The gauge could not start the update";
  otaOpen=true;
 }else if(!clipClear(u.size))return "This clip does not fit the gauge";
 xStreamBufferReset(line_);mbedtls_sha256_free(&sum);mbedtls_sha256_init(&sum);mbedtls_sha256_starts(&sum,0);
 info=u;written=0;next=0;gap=false;flow.start(u.size);taking=true;
 Serial.printf("update: %s %s, %lu bytes, heap=%u\n",u.kind==UP_CLIP?"clip":"program",u.version,(unsigned long)u.size,(unsigned)ESP.getFreeHeap());
 return nullptr;
}
void updateData(const uint8_t *data,size_t n){
 if(!taking||n<5)return;
 uint32_t at;memcpy(&at,data,4);data+=4;n-=4;size_t skip;
 const auto t=flow.packet(at,n,xStreamBufferSpacesAvailable(line_),skip);
 if(t==UpdateFlow::GAP)gap=true;
 if(t!=UpdateFlow::TAKE)return;
 xStreamBufferSend(line_,data+skip,n-skip,0);next=flow.next();
}
const char *updateFinish(){
 heard=millis();if(done)return nullptr;
 if(!taking)return "Nothing to finish";
 while(store());
 if(!taking)return "The gauge could not save the update";
 if(written!=info.size)return "The update is not complete";
 taking=false;uint8_t hash[32];mbedtls_sha256_finish(&sum,hash);
 if(memcmp(hash,info.sha,32)){drop();return "The update arrived damaged. Try again.";}
 if(info.kind==UP_SOFTWARE){
  otaOpen=false;
  if(esp_ota_end(ota)!=ESP_OK)return "The gauge refused this update";
  if(esp_ota_set_boot_partition(place)!=ESP_OK)return "The gauge could not switch to the update";
 }else if(!clipKeep(info.clip,info.size))return "The gauge could not read this clip";
 Serial.println("update: complete");done=true;restartSoon(1500);return nullptr;
}
UpdateState updateState(){return {uint8_t(taking||done?info.kind:UP_NONE),next.load(),info.size,info.version};}
void updateConfirm(){
 owner[0]=0;
 static bool once=false;if(once)return;once=true;
 esp_ota_img_states_t s;
 if(esp_ota_get_state_partition(esp_ota_get_running_partition(),&s)==ESP_OK&&s==ESP_OTA_IMG_PENDING_VERIFY)
  Serial.printf("update: kept, %d\n",(int)esp_ota_mark_app_valid_cancel_rollback());
}
void updateTick(uint32_t now){
 if(restartAt&&int32_t(now-restartAt)>=0){if(mode)leave(AFTER,owner);esp_restart();}
 if(!mode||restartAt)return;
 if(taking){
  if(gap.exchange(false))phoneProgress(1,next);
  if(store())heard=now;
 }
 if(now-heard>=PATIENCE){Serial.println("update: gave up waiting");updateCancel();}
}
void updateTouch(const TouchEvent &e){
 if((e.kind==TE_TAP||e.kind==TE_HOLD)&&updateCancelAt(e.x,e.y)&&!done&&!restartAt){phoneProgress(3,0);updateCancel();}   // 3: stopped here, do not start again
}
void updateDraw(uint32_t){
 const bool night=touchNight();const uint16_t ink=night?rgb(0xff8f6e):rgb(0xfafbfc),mute=night?rgb(0xb3634b):rgb(0xbec4ca),rail=night?rgb(0x33170f):rgb(0x373c41),acc=night?rgb(0xff6f47):rgb(0x93cbea);
 const bool any=taking||done;const float part=any&&info.size?float(written)/info.size:0;
 const char *title=done?"Restarting":restartAt?"Update canceled":!any?"Ready to update":info.kind==UP_CLIP?"Loading startup clip":"Updating software";
 gfxBegin();gfxText(title,160,78,B20,ink,AL_CENTER);
 if(any){
  gfxRect(30,108,260,8,rail,4);if(part>.03f)gfxRect(30,108,260*part,8,acc,4);
  char s[8];snprintf(s,sizeof(s),"%d%%",int(part*100));gfxText(s,160,148,B17,ink,AL_CENTER);
 }else gfxText(phoneConnected()?"Phone connected":"Waiting for the phone",160,112,T15,mute,AL_CENTER);
 if(!done&&!restartAt){gfxText("Keep the app open and the power on",160,176,T14,mute,AL_CENTER);gfxRect(100,194,120,36,rail,6);gfxText("Cancel",160,217,B16,ink,AL_CENTER);}
}
#endif
