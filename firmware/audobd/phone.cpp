#include "phone.h"
#include "disp.h"
#include <esp_gatt_common_api.h>
#include "preview.h"
#include "config.h"
#include "startup.h"
#include "screens.h"
#include "link.h"
#include "obd.h"
#include "store.h"
#include "views.h"
#include "spool.h"
#include "release_stamp.h"
#include "state_json.h"
#include "phone_tx.h"
#include "live_queue.h"
#include "offline_policy.h"
#include "boot_diag.h"
#include "standby_feed.h"
#if AUDOBD_TOUCH
#include "touch_data.h"
#include "touch_work.h"
#include <esp_heap_caps.h>
#include "touch_ui.h"
#include "touch_clip.h"
#include "update.h"
#endif
#include "phone_lock.h"
#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <cJSON.h>
#include <mbedtls/base64.h>
#include <atomic>
#include <mutex>
#include <new>
#include <esp_system.h>
#include <math.h>

namespace {
const char *SVC="5a9c0001-8f3d-4b7a-9c21-1d5e7f2a6b10";
const char *PHONE_RX="5a9c0002-8f3d-4b7a-9c21-1d5e7f2a6b10";
const char *PHONE_TX="5a9c0003-8f3d-4b7a-9c21-1d5e7f2a6b10";
const char *STREAM="5a9c0004-8f3d-4b7a-9c21-1d5e7f2a6b10";
#if AUDOBD_TOUCH
const char *UPDATE="5a9c0005-8f3d-4b7a-9c21-1d5e7f2a6b10";
#endif
BLEServer *server=nullptr;
BLECharacteristic *tx=nullptr,*stream=nullptr;
BLE2902 *txCccd=nullptr,*streamCccd=nullptr;
std::atomic<bool> started{false},connected{false},encrypted{false},advertise{false};
enum OfferState : uint8_t { OFF, STARTING, VISIBLE, STOPPING };
std::atomic<OfferState> offerState{OFF};
std::atomic<uint32_t> offerSince{0};
std::atomic<uint32_t> joinedAt{0};
std::atomic<bool> congested{false};
std::atomic<bool> streamReady{false};
std::atomic<uint32_t> connects{0},drops{0},sent{0},dropped{0},writes{0},handled{0},sequence{0};
std::atomic<uint16_t> connID{0};
std::atomic<bool> resetTx{false};
uint32_t earlyWrites=0;  // writes that beat the auth-complete event
uint8_t peer[6]={};
uint32_t bootID=0;
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
// The Touch can have 29 readings live and 16 stored codes to report: about
// 7 KB with logging settings. The app refuses a reply of 8,192 bytes or more.
char request[1536],reply[AUDOBD_TOUCH?7424:6144];
size_t requestAt=0;
bool ready=false,overflow=false;
// About six seconds of readings. 64 frames were under four: one weak moment
// lost 182 of them. A phone that comes back soon gets what
// it missed; later than that is a new start.
// Taken once at the start: the fixed memory is nearly full.
using LiveReadings=LiveQueue<10240>;
LiveReadings *live=nullptr;
constexpr uint32_t LIVE_HOLD_MS=15000,LIVE_AGAIN_MS=1500;
bool liveHeld=false;uint32_t liveHeldAt=0;
uint8_t progress[8];bool progressReady=false;
// One completed request is enough for the serialized native transport.
// Cached response makes a repeated mutation idempotent.
// reply[] itself retains the last serialized response until the next request.
char lastID[40]="";
// Largest /api/state reply so far, and replies that did not fit reply[].
uint16_t stateBytesMax=0;uint32_t oversize=0;
// Retained diagnostic for older readers: status serialization no longer
// allocates a cJSON tree. The request parser still uses a small temporary tree.
uint32_t stateTreeMax=0;
bool appendPeaks(char *out,size_t cap){return appendPeaksJSON(out,cap,SIG_COUNT,viewPeak);}

bool fastLink(){
#if AUDOBD_TOUCH
 return updateMode();
#else
 return false;
#endif
}
class ServerCB:public BLEServerCallbacks {
 void onConnect(BLEServer *srv,esp_ble_gatts_cb_param_t *p) override {
  // The stack reports every link here, the one this gauge dialled included. That
  // is the car adapter; taking it for the phone turned the real phone away.
  if(p->connect.link_role==0)return;
  if(connected){srv->disconnect(p->connect.conn_id);return;}
  if(AUDOBD_LITE)screenRelayReset();
  portENTER_CRITICAL(&mux);
  if(live&&liveHeld&&millis()-liveHeldAt<LIVE_HOLD_MS)live->goBack(LIVE_AGAIN_MS);else{if(live)live->clear();liveHeld=false;}
  progressReady=false;
  memcpy(peer,p->connect.remote_bda,6);connID=p->connect.conn_id;
  encrypted=false;streamReady=false;requestAt=0;ready=false;overflow=false;
  phoneLockReset();congested=false;resetTx=true;joinedAt=millis();connected=true;offerState=OFF;
  portEXIT_CRITICAL(&mux);
  connects++;
  esp_ble_set_encryption(p->connect.remote_bda,ESP_BLE_SEC_ENCRYPT);
  esp_ble_conn_update_params_t cp={};memcpy(cp.bda,peer,6);
  cp.min_int=12;cp.max_int=fastLink()?12:24;cp.timeout=600;esp_ble_gap_update_conn_params(&cp);  // 15-30 ms: the fastest pair Apple accepts
 }
 void onDisconnect(BLEServer*,esp_ble_gatts_cb_param_t *p) override {
  if(!connected||p->disconnect.conn_id!=connID||memcmp(peer,p->disconnect.remote_bda,6))return;
  portENTER_CRITICAL(&mux);
  if(streamReady){liveHeld=true;liveHeldAt=millis();}
  connected=false;encrypted=false;streamReady=false;requestAt=0;ready=false;overflow=false;
  portEXIT_CRITICAL(&mux);
  if(AUDOBD_LITE)screenRelayReset();
  else {obdSetLiteDesired(nullptr,0,false);obdSetPhoneVisible(nullptr,0,false);}
  resetTx=true;drops++;advertise=true;phoneLockReset();
 }
};
class RxCB:public BLECharacteristicCallbacks {
 void onWrite(BLECharacteristic *chr) override {
  if(!connected)return;
  // RX is ESP_GATT_PERM_WRITE_ENCRYPTED: Bluedroid only delivers this write
  // on an encrypted link. The GAP auth-complete event that sets `encrypted`
  // can arrive AFTER it, and the request used to be dropped here while the
  // phone, told the write succeeded, waited 10 s to retry (the Lite lost
  // almost every first /api/state after connecting).
  if(!encrypted){encrypted=true;earlyWrites++;Serial.println("phone: write before auth event; link is encrypted, accepting");}
  const uint8_t *bytes=chr->getData();const size_t length=chr->getLength();writes++;
  portENTER_CRITICAL(&mux);
  if(!ready)for(size_t i=0;i<length;i++){
    const char c=bytes[i];
    if(c=='\n'){request[requestAt]=0;ready=true;break;}
    if(c=='\r')continue;
    if(requestAt<sizeof(request)-1)request[requestAt++]=c;else overflow=true;
  }
  portEXIT_CRITICAL(&mux);
 }
};
#if AUDOBD_TOUCH
class UpdateCB:public BLECharacteristicCallbacks {
 void onWrite(BLECharacteristic *chr) override {if(connected&&phoneLockOpen()&&updateMode())updateData(chr->getData(),chr->getLength());}
};
UpdateCB updateCB;
#endif
ServerCB serverCB;RxCB rxCB;
// Announcing to the phone is started here and held off by the car task.
std::mutex offerLock;
bool offerHeld=false;
bool stopOffer(){
 offerSince=millis();
 if(BLEDevice::getAdvertising()->stop())return true;
 phoneOfferStopped(false);return false;
}
void offer(){
 std::lock_guard<std::mutex> guard(offerLock);
 static uint32_t triedAt=0;const uint32_t now=millis();
 if(offerHeld||connected)return;
 // A failed asynchronous configuration can finish without any START event.
 // Ask for an explicit stop to recover, never infer a stop from a timeout.
 OfferState state=offerState;
 if(state==STARTING||state==STOPPING){
  if(now-offerSince.load()>=4000&&offerState.compare_exchange_strong(state,STOPPING))stopOffer();
  return;
 }
 if(state!=OFF)return;
 // The stack may refuse, and says so later. Asked once, the gauge stayed invisible.
 if(!advertise.exchange(false)&&now-triedAt<3000)return;
 triedAt=now;offerSince=now;offerState=STARTING;
 if(!BLEDevice::getAdvertising()->start())offerState=OFF;
}
const cJSON *get(const cJSON *doc,const char *key){return cJSON_GetObjectItemCaseSensitive(doc,key);}
const char *text(const cJSON *doc,const char *key){const auto *v=get(doc,key);return cJSON_IsString(v)?v->valuestring:nullptr;}
bool number(const cJSON *doc,const char *key,uint32_t &out){
 const auto *v=get(doc,key);
 if(!cJSON_IsNumber(v)||v->valuedouble<0||v->valuedouble>4294967295.0||
    v->valuedouble!=(double)(uint32_t)v->valuedouble)return false;
 out=(uint32_t)v->valuedouble;return true;
}
bool offlineQuiet(){
 Sample rpm={};
 const bool fresh=store.get(SIG_ENGINE_SPEED,rpm)&&rpm.validity==VALID&&sampleAge(millis(),rpm.atMs)<=5000;
 return allowOfflineTransfer(millis(),carLink.state()==LINK_CONNECTING||carLink.state()==LINK_SCANNING,
                             carLink.isReady(),fresh,rpm.value);
}
// Only one phone packet is queued at a time. Completion is serviced by the
// next loop iteration, so Bluetooth backpressure never blocks the OLED loop.
uint32_t txWaits=0,txBusy=0,txGiveUps=0,txResent=0;
uint8_t lastReject=0;
std::atomic<uint8_t> gattsIf{ESP_GATT_IF_NONE};
std::atomic<uint32_t> confCount{0};
std::atomic<uint8_t> confStatus{0};
std::atomic<uint16_t> flightHandle{0};
PhonePacket packet;
PhonePace pace;
bool replyPending=false,livePending=false,txSuspended=false;
size_t replyAt=0,replySize=0,liveAt=0;
uint8_t livePacket[244];size_t liveSize=0;bool liveIsProgress=false;
void gattsEvent(esp_gatts_cb_event_t event,esp_gatt_if_t interface,esp_ble_gatts_cb_param_t *param){
 if(interface!=ESP_GATT_IF_NONE)gattsIf=interface;
 if(event==ESP_GATTS_CONGEST_EVT&&connected&&param->congest.conn_id==connID)
  congested=param->congest.congested;
 if(event==ESP_GATTS_CONF_EVT&&param->conf.conn_id==connID&&param->conf.handle==flightHandle){
  confStatus=param->conf.status;confCount++;
 }
}
void sendText(const char *s){
 if(!txCccd||!txCccd->getNotifications())return;
 // All callers use reply[], which is kept unchanged until this reply drains.
 replyAt=0;replySize=strlen(s);replyPending=true;
}
// Readings that did not go out are offered again; the phone sorts out doubles.
void abandonPacket(){
 if(live&&livePending&&!liveIsProgress){portENTER_CRITICAL(&mux);live->retry();portEXIT_CRITICAL(&mux);}
 replyPending=livePending=false;packet.clear();flightHandle=0;
}
void pumpPhoneTx(){
 if(resetTx.exchange(false)){abandonPacket();pace=PhonePace{};txSuspended=false;lastID[0]=0;return;}
 if(!connected||!encrypted){abandonPacket();return;}
 if(txSuspended)return;
 const uint16_t session=connID;
 // A reconnect may still have CCCD flags and unconfirmed frames from the
 // previous session. The approval handshake must get the first reply.
 if(!replyPending&&!phoneLockOpen()){if(livePending)abandonPacket();return;}
 if(!replyPending&&!livePending){
  if(!streamCccd||!streamCccd->getNotifications())return;
  portENTER_CRITICAL(&mux);
  const bool haveData=progressReady||(live&&!live->empty());
  portEXIT_CRITICAL(&mux);
  if(!haveData)return;
  const uint16_t peerMTU=server->getPeerMTU(session);
  portENTER_CRITICAL(&mux);
  // Several short frames share a packet. The progress of an update goes alone.
  liveIsProgress=progressReady;
  if(progressReady){memcpy(livePacket,progress,sizeof(progress));liveSize=sizeof(progress);progressReady=false;}
  else liveSize=!live?0:live->take(livePacket,sizeof(livePacket),peerMTU>23?peerMTU-3:20,CATALOGUE_HASH,bootID);
  portEXIT_CRITICAL(&mux);
  if(!liveSize)return;
  livePending=true;liveAt=0;
 }
 BLECharacteristic *chr=livePending?stream:tx;
 BLE2902 *cccd=livePending?streamCccd:txCccd;
 if(!chr||!cccd||!cccd->getNotifications()){abandonPacket();return;}
 const uint32_t now=millis();
 if(packet.completed(confCount.load())){
  const uint8_t status=confStatus;
  if(status==ESP_GATT_OK||status==ESP_GATT_CONGESTED){
   pace.accepted();
   if(livePending){
    liveAt+=packet.bytes();
    if(liveAt>=liveSize){
     livePending=false;
     if(!liveIsProgress){portENTER_CRITICAL(&mux);const uint16_t n=live->confirm();portEXIT_CRITICAL(&mux);sent+=n;}
    }
   }else{
    replyAt+=packet.bytes();
    if(replyAt>replySize)replyPending=false; // newline accepted too
   }
   packet.clear();flightHandle=0;return;
  }
  lastReject=status;txResent++;packet.retry();pace.rejected(now);
 }
 if(packet.expired(now)){
  txGiveUps++;
  // A missing completion cannot be paired with the next packet: recover the
  // phone link before sending again. Screen rendering and car polling continue.
  const bool unknown=packet.waiting()||(replyPending&&replyAt)||(livePending&&liveAt);
  abandonPacket();
  if(unknown&&!resetTx&&connected&&session==connID){txSuspended=true;server->disconnect(session);}
  return;
 }
 if(packet.waiting())return;
 if(!packet.active())packet.start(now);
 if(!pace.ready(now))return;
 if(congested||gattsIf==ESP_GATT_IF_NONE||esp_ble_get_cur_sendable_packets_num(session)==0){
  txWaits++;pace.rejected(now);return;
 }
 const uint16_t mtu=server->getPeerMTU(session);
 if(resetTx||!connected||!encrypted||session!=connID){abandonPacket();return;}
 const size_t chunk=mtu>23?mtu-3:20;
 const uint8_t *data=livePending?livePacket+liveAt:
   replyAt<replySize?(const uint8_t*)reply+replyAt:(const uint8_t*)"\n";
 const size_t remaining=livePending?liveSize-liveAt:replyAt<replySize?replySize-replyAt:1;
 const size_t n=min(chunk,remaining);
 flightHandle=chr->getHandle();const uint32_t before=confCount;
 // ESP_OK queues; only CONF_EVT proves acceptance by L2CAP.
 if(esp_ble_gatts_send_indicate(gattsIf,session,chr->getHandle(),n,(uint8_t*)data,false)==ESP_OK){
  packet.queued(before,n);pace.queued(now,fastLink());
 }else {txBusy++;pace.rejected(now);}
}
// "sweep,number,dial,numtrace": one style name per slot. Absent means an
// older app that knows nothing of styles: keep what the gauge has.
bool parseStyles(const char *names,uint8_t count,uint8_t out[4]){
 if(!names)return true;
 const char *at=names;
 for(uint8_t i=0;i<count;i++){
  const char *end=strchr(at,',');const size_t n=end?(size_t)(end-at):strlen(at);
  bool found=false;
  for(uint8_t s=0;s<STYLE_COUNT;s++)if(strlen(STYLES[s].name)==n&&!strncmp(STYLES[s].name,at,n)){out[i]=s;found=true;break;}
  if(!found)return false;
  if(i+1<count){if(!end)return false;at=end+1;}else if(end)return false;
 }
 return true;
}
const char *failName(uint8_t f){
 switch(f){case LF_NO_ANSWER:return "no-answer";case LF_PAIRING:return "pairing";
  case LF_NO_SERVICE:return "no-service";case LF_SETUP:return "setup";case LF_REFUSED:return "refused";
  default:return "none";}
}
cJSON *adapterJSON(bool withSeen){
 AdapterReport r;obdAdapterReport(r);
 auto *a=cJSON_CreateObject();
 cJSON_AddStringToObject(a,"address",r.address);
 cJSON_AddBoolToObject(a,"connected",r.connected);
 cJSON_AddBoolToObject(a,"carData",obdLinkReady());
 cJSON_AddBoolToObject(a,"bonded",r.bonded);
 cJSON_AddStringToObject(a,"lastFailure",failName(r.fail));
 cJSON_AddNumberToObject(a,"authReason",r.authReason);
 cJSON_AddNumberToObject(a,"failures",r.failures);
 cJSON_AddNumberToObject(a,"failureAgoMs",r.failAgoMs);
 cJSON_AddStringToObject(a,"scan",r.scan==1?"running":r.scan==2?"done":"never");
 cJSON_AddNumberToObject(a,"scanAgoMs",r.scanAgoMs);
 if(withSeen){
  auto *list=cJSON_AddArrayToObject(a,"seen");
  for(uint8_t i=0;i<r.seenCount;i++){
   auto *d=cJSON_CreateObject();cJSON_AddItemToArray(list,d);
   cJSON_AddStringToObject(d,"address",r.seen[i].address);
   cJSON_AddStringToObject(d,"name",r.seen[i].name);
   cJSON_AddNumberToObject(d,"rssi",r.seen[i].rssi);
   cJSON_AddBoolToObject(d,"adapter",r.seen[i].obd);
  }
 }
 return a;
}

// A settings acknowledgement includes the whole signal order. Use the
// status serializer here too, keeping hundreds of nodes out of the BLE heap.
void writeConfig(StateJSON &w,bool includeMonitor){
 const auto &c=screenConfig();w.object("config");w.number("catalogue",CATALOGUE_HASH);w.number("revision",c.revision);
#if AUDOBD_MONITOR
 if(includeMonitor){w.string("monitor",touchMonitorProfile());w.number("monitorToken",touchMonitorToken());}
#else
 (void)includeMonitor;
#endif
 w.string("units",c.units?"us":"metric");w.number("brightness",c.brightness);w.string("captureProfile",PRESETS[c.profile].name);
 w.object("pollingPriority");
#define STATE_PRIORITY(name) w.number(#name,c.polling.name)
 STATE_PRIORITY(mode);STATE_PRIORITY(gauges);STATE_PRIORITY(phone);STATE_PRIORITY(background);
 STATE_PRIORITY(checks);STATE_PRIORITY(health);STATE_PRIORITY(faults);
#undef STATE_PRIORITY
 w.end();
 if(!AUDOBD_LITE){
  w.array("logging");w.number(nullptr,1);w.number(nullptr,c.logging.mode);w.number(nullptr,c.logging.targetMs);
  for(uint8_t i=0;i<c.logging.count;i++)w.number(nullptr,c.logging.ids[i]);
  w.end();
 }
 w.object("options");
#define STATE_OPTION(key,lo,hi,value) w.number(#key,c.options.key);
 GAUGE_OPTIONS(STATE_OPTION)
#undef STATE_OPTION
 w.end();w.array("panels");
 for(uint8_t p=0;p<GAUGE_SCREEN_COUNT;p++){
  const auto &panel=c.panels[p];w.object();w.string("layout",layoutName(panel.view));w.array("signals");
  for(uint8_t i=0;i<panel.count;i++){if(panel.ids[i]==SLOT_EMPTY)w.null();else w.number(nullptr,panel.ids[i]);}
  w.end();w.end();
 }w.end();w.array("order");
 const auto &order=screenDataOrder();for(uint8_t i=0;i<order.count;i++)w.number(nullptr,order.ids[i]);w.end();w.end();
}
bool writeConfigReply(const char *id){
 StateJSON w(reply,sizeof(reply));w.object();w.string("id",id);w.boolean("ok",true);
 writeConfig(w,true);w.end();return w.good();
}
#if AUDOBD_TOUCH
// Sample on the main task only. Retain the low points across reconnects
// so the next phone status can report them even after the adapter drops.
struct DualHeap {
 uint32_t minimum=UINT32_MAX,largestMinimum=UINT32_MAX;
 void sample(uint32_t freeBytes,uint32_t largest){
  if(freeBytes<minimum)minimum=freeBytes;
  if(largest<largestMinimum)largestMinimum=largest;
 }
} dualHeap;
#endif
// The frequent status request must not construct a ~19 KB cJSON tree in the
// same heap as the two live Bluetooth links. Write directly into reply[].
// `lean` leaves out how old each reading is and its longest gap, for when the
// whole does not fit: the app can do without those, not without the settings.
bool writeState(const char *id,bool compact=false,bool lean=false){
 StateJSON w(reply,sizeof(reply));w.object();w.string("id",id);w.boolean("ok",true);
 w.number("statusVersion",1);w.boolean("partial",compact);w.number("configRevision",screenConfig().revision);
 LinkStats st;obdStats(st);
 w.string("releaseVersion",AUDOBD_RELEASE_VERSION);
 w.object("device");w.string("model",GAUGE_MODEL);w.string("name",GAUGE_NAME);
 w.number("screenCount",GAUGE_SCREEN_COUNT);w.boolean("hasEncoder",GAUGE_HAS_ENCODER);w.end();
#if AUDOBD_TOUCH
 // Marks made on the glass, until the phone answers for each. Four at a time.
 {w.object("touch");w.boolean("night",touchNight());w.number("intro",touchIntro());w.number("clips",touchClips());w.number("startup",touchStartup());w.number("clip",clipHeld());w.number("clipSize",clipSize());w.boolean("updates",updatePossible());w.number("liveReadings",PHONE_VISIBLE_CAPACITY);w.object("prefs");
 for(uint8_t i=0;const char *name=touchSettingName(i);i++)if(name[0])w.number(name,touchSettingValue(i));
 w.end();w.object("drive");float v=0;if(touchValue(SLOT_DRIVE_TIME,v))w.decimal("seconds",v);if(touchValue(SLOT_DISTANCE,v))w.decimal("km",v);w.end();
 #if AUDOBD_MONITOR
 w.string("monitor",touchMonitorProfile());w.number("monitorToken",touchMonitorToken());
#endif
 w.boolean("replay",previewReplaying());w.array("marks");
 const TouchMark *m;const uint8_t n=touchMarks(m);const uint32_t at=millis();uint8_t listed=0;
 for(uint8_t i=0;i<n&&listed<4;i++)if(touchMarkDue(m[i],at)){listed++;w.object();w.number("id",m[i].id);w.number("ageMs",at-m[i].atMs);w.end();}
 w.end();w.end();}
#endif
 w.object("preview");w.boolean("enabled",previewEnabled());w.boolean("active",previewActive());w.end();
 w.string("releaseDesign",AUDOBD_RELEASE_DESIGN);w.string("firmwareSource",AUDOBD_FIRMWARE_SOURCE);
 w.boolean("linkReady",obdLinkReady());w.string("preset",PRESETS[screenConfig().profile].name);
 w.number("boot",bootID);w.number("streamVersion",2);w.decimal("connIntervalMs",Link::grantedIntervalMs());
 w.number("framesDropped",dropped.load());w.boolean("offlineCapture",false);w.string("recordingStorage","phone");
 w.number("offlineLostFrames",0);w.number("offlinePendingFrames",0);
 w.object("phoneTx");w.number("waits",txWaits);w.number("busy",txBusy);w.number("resent",txResent);
 w.number("giveUps",txGiveUps);w.number("stateMax",stateBytesMax);w.number("reject",lastReject);w.end();
 w.object("memory");w.number("free",ESP.getFreeHeap());w.number("minimum",ESP.getMinFreeHeap());
 w.number("largest",ESP.getMaxAllocHeap());w.number("resetReason",esp_reset_reason());
 w.number("spoolMaxUs",0);
 const auto &previous=bootPrevious();w.number("previousUptime",previous.uptime);w.number("previousMinimum",previous.minimumHeap);
 w.number("previousMain",previous.mainStage);w.number("previousObd",previous.obdStage);w.number("previousStorage",previous.storageStage);
#if AUDOBD_TOUCH
 w.number("failedBytes",bootFailedBytes());w.number("previousFailed",previous.failedBytes);
 if(dualHeap.minimum!=UINT32_MAX){
  w.number("dualMin",dualHeap.minimum);w.number("dualBlock",dualHeap.largestMinimum);
 }
 w.number("crashes",bootCrashes());
 if(const auto *c=bootLastCrash()){
  w.number("pc",c->pc);w.number("core",c->core);w.string("panic",c->reason);
 }
#endif
 w.end();
 w.object("stats");
#define STATE_STAT(name) w.number(#name,st.name)
 STATE_STAT(requests);STATE_STAT(replies);STATE_STAT(values);STATE_STAT(timeouts);
 STATE_STAT(truncated);STATE_STAT(adapterErrors);w.decimal("reqPerS",st.reqPerS);w.decimal("valuesPerS",st.valuesPerS);
 STATE_STAT(latencyP50Ms);STATE_STAT(latencyMaxMs);
#undef STATE_STAT
 w.end();
#if AUDOBD_TOUCH
 auto &capture=touchWork<SmartCaptureSnapshot>();
#else
 static SmartCaptureSnapshot capture;
#endif
 obdSmartSnapshot(capture);
 PollingPriority applied={};uint32_t revision=0;obdPollingApplied(applied,revision);
 const uint32_t now=millis();
 w.object("smartCapture");w.number("pollingAppliedRevision",revision);w.number("pollingAppliedMode",applied.mode);
 if(!AUDOBD_LITE){
  w.boolean("grouped",capture.grouped);
  w.number("phase",capture.recordingPhase);
  const auto &logging=screenConfig().logging;
  if(logging.mode>=LOG_SELECTED){
   w.array("focusHz");
   for(uint8_t i=0;i<logging.count;i++)w.decimal(nullptr,capture.hz[logging.ids[i]]);
   w.end();
  }
  w.array("displayIds");
  for(uint8_t i=0;i<capture.displayCount&&i<sizeof(capture.visible);i++)w.number(nullptr,capture.visible[i]);
  w.end();
 }
 w.string("backgroundStatus",capture.backgroundStatus==0?"Off":capture.backgroundStatus==1?"Waiting":capture.backgroundStatus==2?"Reduced":"Active");
 w.string("mode",capture.mode?"automatic":"offline");w.array("checks");
 for(uint8_t i=0;i<CHECK_COUNT;i++){
  const auto &c=capture.checks[i];w.object();w.string("id",checkId(c.kind));w.string("label",checkLabel(c.kind));
  w.string("state",checkStateName(c.state));w.number("progress",c.acquired);w.number("required",c.required);
  w.number("completions",c.completions);
  if(c.lastCompletedMs)w.number("lastCompletedAgoMs",sampleAge(now,c.lastCompletedMs));else w.null("lastCompletedAgoMs");w.end();
 }w.end();
 for(uint8_t field=0;field<(lean?1:3);field++){
  w.object(field==0?"rates":field==1?"longestGapMs":"ageMs");
  for(uint8_t i=0;i<capture.visibleCount&&i<sizeof(capture.visible);i++){
   const uint8_t sid=capture.visible[i];if(sid>=SIG_COUNT)continue;
   if(field==0)w.decimal(SIGNALS[sid].name,capture.hz[sid]);
   else if(!capture.hasValid[i])w.null(SIGNALS[sid].name);
   else w.number(SIGNALS[sid].name,field==1?capture.gapMs[i]:capture.ageMs[i]);
  }w.end();
 }w.end();
 FaultModuleSnapshot modules[FAULT_MODULE_COUNT];obdFaultSnapshot(modules);
 w.object("faults");w.array("modules");
 for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++){
  const auto &m=modules[i];char label[12];snprintf(label,sizeof(label),"%03X/%03X",(unsigned)m.tx,(unsigned)m.rx);
  w.object();w.string("module",label);
  if(m.observed)w.number("ageMs",sampleAge(now,m.observedMs));else w.null("ageMs");
  if(m.attempted)w.number("lastAttemptAgeMs",sampleAge(now,m.attemptMs));else w.null("lastAttemptAgeMs");
  w.boolean("complete",m.complete);
  if(m.error)w.string("error",m.error==1?"Read unavailable":"Reply unverified");else w.null("error");
  w.number("recordCount",m.recordCount);w.boolean("truncated",m.truncated);w.array("records");
  for(uint8_t j=0;j<m.count&&j<FAULT_VISIBLE_MAX;j++){
   char code[8];snprintf(code,sizeof(code),"%06lX",(unsigned long)m.records[j].code);
   w.object();w.string("code",code);w.number("status",m.records[j].status);w.end();
  }w.end();w.end();
 }w.end();w.end();
 if(!compact)writeConfig(w,false);  // status already has the monitor under touch
 AdapterReport a;obdAdapterReport(a);w.object("adapter");w.string("address",a.address);
 w.boolean("connected",a.connected);w.boolean("carData",obdLinkReady());w.boolean("bonded",a.bonded);
 w.string("lastFailure",failName(a.fail));w.number("authReason",a.authReason);w.number("failures",a.failures);
 w.number("failureAgoMs",a.failAgoMs);w.string("scan",a.scan==1?"running":a.scan==2?"done":"never");
 w.number("scanAgoMs",a.scanAgoMs);
#if AUDOBD_TOUCH
 w.number("drops",Link::drops());w.number("reason",Link::dropReason());w.number("noPrompt",a.noPrompt);
 w.number("rssi",Link::signal());
#endif
 w.end();
#if AUDOBD_TRI
 float derivedPeak=0;w.object("derivedPeaks");
 if(viewPeak(SLOT_FAN_AVERAGE,derivedPeak))w.number("fan_average",derivedPeak);else w.null("fan_average");
 w.end();
#endif
 w.end();
 return w.good()&&(compact||appendPeaks(reply,sizeof(reply)));
}
// "12,4,-,-": one reading id per slot; "-" is a blank slot (never the first).
bool parsePanel(const char *ids,const char *layout,PanelConfig &p){
 if(!ids||!layout)return false;
 p.view=layoutFromName(layout);
 p.count=p.view<VIEW_COUNT?viewSlots(p.view):0;
 if(!p.count)return false;
 const char *at=ids;
 for(uint8_t i=0;i<p.count;i++){
  if(i&&*at=='-'&&(at[1]==','||!at[1])){
   p.ids[i]=SLOT_EMPTY;const char *end=at+1;
   if(i+1<p.count){if(*end!=',')return false;at=end+1;}else if(*end)return false;
   continue;
  }
  if(*at<'0'||*at>'9')return false;
  char *end=nullptr;long n=strtol(at,&end,10);
  if(n<0||n>255||!gaugeSlotEligible((uint16_t)n))return false;
  p.ids[i]=(uint8_t)n;
  if(i+1<p.count){if(*end!=',')return false;at=end+1;}else if(*end)return false;
 }
 return true;
}
bool parseOptions(cJSON *req,GaugeConfig &next){
 auto *o=cJSON_GetObjectItemCaseSensitive(req,"options");
 if(!o){ // An older phone may change common units, but cannot reset new controls.
   if(next.units!=screenConfig().units){next.options.tempUnit=next.units;next.options.speedUnit=next.units;next.options.pressureUnit=next.units;}
   return true;
 }
 if(!cJSON_IsObject(o))return false;
#define OPTION_PARSE(key,lo,hi,value) {uint32_t n=0;if(!number(o,#key,n)||n<lo||n>hi)return false;next.options.key=n;}
 GAUGE_OPTIONS(OPTION_PARSE)
#undef OPTION_PARSE
 return optionsValid(next.options);
}
bool parseLogging(cJSON *req,GaugeConfig &next){
 const auto *a=get(req,"logging");
 if(!a)return true; // A layout edit from an older app preserves this choice.
 if(AUDOBD_LITE||!cJSON_IsArray(a))return false;
 const int n=cJSON_GetArraySize(a);
 if(n<3||n>3+LOG_PICKS)return false;
 LoggingPlan plan;plan.count=uint8_t(n-3);
 for(int i=0;i<n;i++){
  const auto *v=cJSON_GetArrayItem(a,i);
  if(!cJSON_IsNumber(v)||!(v->valuedouble>=0&&v->valuedouble<=(i==2?1000:255))||
     v->valuedouble!=v->valueint)return false;
  if(i==0){if(v->valueint!=1)return false;}
  else if(i==1)plan.mode=uint8_t(v->valueint);
  else if(i==2)plan.targetMs=uint16_t(v->valueint);
  else plan.ids[i-3]=uint8_t(v->valueint);
 }
 if(!plan.valid())return false;
 next.logging=plan;return true;
}
bool parsePollingPriority(cJSON *req,GaugeConfig &next){
 auto *o=cJSON_GetObjectItemCaseSensitive(req,"pollingPriority");
 if(!o)return true; // Older app: retain the gauge's chosen policy.
 if(!cJSON_IsObject(o))return false;
 uint32_t mode=0,gauges=0,phone=0,background=0,checks=0,health=0,faults=0;
 if(!number(o,"mode",mode)||!number(o,"gauges",gauges)||!number(o,"phone",phone)||
    !number(o,"background",background)||!number(o,"checks",checks)||
    !number(o,"health",health)||!number(o,"faults",faults))return false;
 next.polling={(uint8_t)mode,(uint8_t)gauges,(uint8_t)phone,(uint8_t)background,
               (uint8_t)checks,(uint8_t)health,(uint8_t)faults,1};
 return mode<=255&&gauges<=255&&phone<=255&&background<=255&&checks<=255&&
   health<=255&&faults<=255&&pollingPriorityValid(next.polling);
}
// Printable ASCII only (tabs too, in row lines): the panel font draws bytes,
// so anything else would show as a wrong glyph rather than fail.
void cleanCopy(char *dst,size_t n,const char *src,bool tabs){
 size_t i=0;
 for(;src&&*src&&i+1<n;src++){const char c=*src;dst[i++]=(c>=0x20&&c<0x7f)||(tabs&&c=='	')?c:'?';}
 dst[i]=0;
}
// One page of /api/standby: {"k":"stat"|"rows","a":true,"t":"FUEL TRIM","v":"+6.8",
// "u":"%","l":["LTFT B1 cruise","..."],"s":[5.9,6.2,...]}.
bool parseStandbyPage(const cJSON *o,StandbyPage &p){
 if(!cJSON_IsObject(o))return false;
 p={};const char *kind=text(o,"k"),*title=text(o,"t");
 if(!kind||!title)return false;
 if(!strcmp(kind,"stat"))p.kind=SK_STAT;else if(!strcmp(kind,"rows"))p.kind=SK_ROWS;else return false;
 p.alert=cJSON_IsTrue(get(o,"a"))?1:0;
 cleanCopy(p.title,sizeof(p.title),title,false);
 cleanCopy(p.value,sizeof(p.value),text(o,"v"),false);
 cleanCopy(p.unit,sizeof(p.unit),text(o,"u"),false);
 const cJSON *lines=get(o,"l"),*spark=get(o,"s");
 if(lines&&!cJSON_IsArray(lines))return false;
 uint8_t i=0;const cJSON *item=nullptr;
 cJSON_ArrayForEach(item,lines){if(i>=STANDBY_ROWS||!cJSON_IsString(item))return false;cleanCopy(p.lines[i++],STANDBY_LINE,item->valuestring,true);}
 if(spark&&!cJSON_IsArray(spark))return false;
 cJSON_ArrayForEach(item,spark){
  if(p.sparkCount>=STANDBY_SPARK)return false;
  p.spark[p.sparkCount++]=cJSON_IsNumber(item)?(float)item->valuedouble:NAN;
 }
 return true;
}
void handle(const char *line,bool tooLong){
 // cJSON owns the parsed strings. Touch can reuse the line after this call.
 auto *req=cJSON_ParseWithOpts(line,nullptr,true);
 const char *id=req?text(req,"id"):nullptr,*path=req?text(req,"path"):nullptr;
 if(!id||strlen(id)>36||!path||tooLong){cJSON_Delete(req);return;}
 if(!strcmp(id,lastID)){sendText(reply);cJSON_Delete(req);return;}
 const bool open=phoneLockOpen();
#if AUDOBD_TOUCH
 const bool state=open&&!updateMode()&&(!strcmp(path,"/api/state")||!strcmp(path,"/api/status"));
#else
 const bool state=!strcmp(path,"/api/state")||!strcmp(path,"/api/status");
#endif
 if(state){
  handled++;
  const bool compact=!strcmp(path,"/api/status");
  if(!writeState(id,compact)&&!writeState(id,compact,true)){
   oversize++;StateJSON w(reply,sizeof(reply));w.object();w.string("id",id);
   w.boolean("ok",false);w.string("error","Gauge reply too large");w.end();
  }else {const size_t n=strlen(reply);if(n>stateBytesMax)stateBytesMax=(uint16_t)n;}
  snprintf(lastID,sizeof(lastID),"%s",id);cJSON_Delete(req);sendText(reply);
#if AUDOBD_TOUCH
  updateConfirm();
#endif
  return;
 }
 auto *res=cJSON_CreateObject();
 if(!res){cJSON_Delete(req);return;}
 cJSON_AddStringToObject(res,"id",id);
 bool sendConfig=false;
 const char *error=nullptr;handled++;
#if AUDOBD_TOUCH
 if(!strcmp(path,"/api/lock"))error=phoneLockHandle(req,res);
 else if(!open)error="Allow this phone on the gauge";
 else if(!strncmp(path,"/api/update/",12)){
  const char *step=path+12;
  if(!strcmp(step,"enter")){
   if(!updatePossible())error="Update this gauge by USB. Phone updates are disabled.";
   else if(carMoving())error="Stop the car to update";
   else if(!updateMode())updateEnter(phoneLockWho());
  }else if(!strcmp(step,"find")){
   // An iPhone keeps the list of a paired gauge, and may not know UPDATE yet.
   if(esp_ble_gatts_send_service_change_indication(gattsIf,peer)!=ESP_OK)error="The gauge is busy. Try again.";
  }else if(!updateMode())error="The gauge is not in update mode";
  else if(!strcmp(step,"begin")){
   auto &head=touchWork<TouchArray<uint8_t,256>>().data;
   size_t n=0;const char *b=text(req,"head");
   if(!b||mbedtls_base64_decode(head,sizeof(head),&n,reinterpret_cast<const unsigned char *>(b),strlen(b)))error="This is not an AudOBD update";
   else error=updateStart(head,n);
  }else if(!strcmp(step,"finish"))error=updateFinish();
  else if(!strcmp(step,"cancel"))updateCancel();
  else if(strcmp(step,"status"))error="Unknown request";
  if(updateMode()){const UpdateState u=updateState();auto *o=cJSON_AddObjectToObject(res,"update");
   cJSON_AddNumberToObject(o,"kind",u.kind);cJSON_AddNumberToObject(o,"next",u.next);cJSON_AddNumberToObject(o,"size",u.size);cJSON_AddStringToObject(o,"version",u.version);}
 }else if(updateMode())error="The gauge is in update mode";
 else
#endif
 if(AUDOBD_LITE&&!strcmp(path,"/api/relay/hello")){
   cJSON_AddStringToObject(res,"model",GAUGE_MODEL);
   cJSON_AddNumberToObject(res,"catalogue",CATALOGUE_HASH);
 }else if(AUDOBD_LITE&&!strcmp(path,"/api/relay/clear")){
   screenRelayReset();
 }else if(AUDOBD_LITE&&!strcmp(path,"/api/relay")){
   uint32_t hash=0;
   const cJSON *samples=get(req,"samples");
   PanelConfig panel={};
   if(!number(req,"catalogue",hash)||hash!=CATALOGUE_HASH||
      !cJSON_IsArray(samples)||cJSON_GetArraySize(samples)>4)
     error="Relay catalogue or samples are invalid";
   else if(!parsePanel(text(req,"ids"),text(req,"layout"),panel)||
           !screenRelaySetPanel(panel))error="Invalid Lite screen";
   else {
     uint8_t accepted=0;
     const cJSON *item=nullptr;
     cJSON_ArrayForEach(item,samples){
       if(!cJSON_IsArray(item)||cJSON_GetArraySize(item)!=3){error="Invalid relay sample";break;}
       const cJSON *sid=cJSON_GetArrayItem(item,0),*val=cJSON_GetArrayItem(item,1),*age=cJSON_GetArrayItem(item,2);
       if(!cJSON_IsNumber(sid)||sid->valuedouble<0||sid->valuedouble>=SIG_COUNT||
          sid->valuedouble!=(double)(uint8_t)sid->valuedouble||!cJSON_IsNumber(val)||
          !isfinite(val->valuedouble)||!cJSON_IsNumber(age)||age->valuedouble<0||
          age->valuedouble>30000||age->valuedouble!=(double)(uint32_t)age->valuedouble||
          !screenRelaySample((uint8_t)sid->valuedouble,(float)val->valuedouble,VALID,(uint32_t)age->valuedouble)){
         error="Invalid relay sample";break;
       }
       accepted++;
     }
     if(!error)cJSON_AddNumberToObject(res,"accepted",accepted);
   }
 }else if(!strcmp(path,"/api/config")){
  GaugeConfig next=screenConfig();uint32_t revision=0,hash=0,bright=0;
  const char *units=text(req,"units"),*profile=text(req,"profile");
  if(!number(req,"revision",revision)||revision!=next.revision)error="Settings changed on the gauge. Reload them before applying.";
  else if(!number(req,"catalogue",hash)||hash!=CATALOGUE_HASH)error="App and gauge signal catalogues do not match";
  else if(!number(req,"brightness",bright)||bright<8||bright>255||!units||
     (strcmp(units,"metric")&&strcmp(units,"us"))||!profile)error="Invalid display preference";
  else if(!parsePanel(text(req,"a"),text(req,"layoutA"),next.panels[0])||
          (GAUGE_SCREEN_COUNT>1&&!parsePanel(text(req,"b"),text(req,"layoutB"),next.panels[1]))
#if AUDOBD_TRI
          ||!parsePanel(text(req,"c"),text(req,"layoutC"),next.panels[2])
#endif
          )error="Invalid panel readings";
  else if(!parseStyles(text(req,"stylesA"),next.panels[0].count,next.styles[0])||
          (GAUGE_SCREEN_COUNT>1&&!parseStyles(text(req,"stylesB"),next.panels[1].count,next.styles[1]))
#if AUDOBD_TRI
          ||!parseStyles(text(req,"stylesC"),next.panels[2].count,next.styles[2])
#endif
          )error="Unknown gauge style";
  else {
    bool found=false;for(uint8_t i=0;i<PRESET_COUNT;i++)if(!strcmp(PRESETS[i].name,profile)){next.profile=i;found=true;break;}
    next.brightness=(uint8_t)bright;next.units=!strcmp(units,"us");
    if(!found)error="Unknown capture profile";
    else if(!parseOptions(req,next))error="Invalid display or alert settings";
    else if(!parsePollingPriority(req,next))error="Invalid polling priority";
    else if(!parseLogging(req,next))error="Invalid logging plan";
    #if AUDOBD_MONITOR
    else{
     uint32_t token=0;const char *profileData=text(req,"monitor");
     if(get(req,"monitor")&&(!profileData||!number(req,"monitorToken",token)))error="Invalid monitor settings";
     else if(!(error=touchPhoneConfig(next,profileData,token)))sendConfig=true;
    }
#else
    else if(!screenApplyConfig(next))error="Gauge settings could not be saved";
    else sendConfig=true;
#endif
  }
 }else if(!strcmp(path,"/api/order")){
   // {"order":"16,0,10,6,..."}: the knob's list. Missing readings are hidden.
   const char *list=text(req,"order");DataOrder next={};
   for(const char *at=list;at&&*at;){
    char *end=nullptr;const long n=strtol(at,&end,10);
    if(end==at||n<0||n>=SIG_COUNT||next.count>=SIG_COUNT){next.count=0;break;}
    next.ids[next.count++]=(uint8_t)n;
    if(*end==',')at=end+1;else if(!*end)break;else{next.count=0;break;}
   }
   if(!list||!screenSetDataOrder(next))error="Invalid reading order";
   else sendConfig=true;
 }else if(!strcmp(path,"/api/capture/visible")){
   uint32_t hash=0;const auto *on=get(req,"active");const char *list=text(req,"ids");
   uint8_t ids[PHONE_VISIBLE_CAPACITY]={};uint8_t count=0;bool valid=true;
   if(!number(req,"catalogue",hash)||hash!=CATALOGUE_HASH)error="App and gauge signal catalogues do not match";
   else if(!cJSON_IsBool(on))error="Visible capture state is required";
   else if(cJSON_IsTrue(on)){
     if(!list||!*list)valid=false;
     for(const char *at=list;valid&&at&&*at;){
       char *end=nullptr;const long value=strtol(at,&end,10);
       if(end==at||value<0||value>=SIG_COUNT||count>=PHONE_VISIBLE_CAPACITY){valid=false;break;}
       ids[count++]=(uint8_t)value;
       if(*end==','&&end[1])at=end+1;else if(!*end)break;else valid=false;
     }
     if(!valid||!obdSetPhoneVisible(ids,count,true))error="Too many readings";
   }else obdSetPhoneVisible(ids,0,false);
 }else if(!strcmp(path,"/api/capture/lite")){
   uint32_t hash=0;const auto *on=get(req,"active");const char *list=text(req,"ids");
   uint8_t ids[4]={};uint8_t count=0;bool valid=true;
   if(AUDOBD_LITE)error="Connect to the Pro for Lite readings";
   else if(!number(req,"catalogue",hash)||hash!=CATALOGUE_HASH)error="App and gauge signal catalogues do not match";
   else if(!cJSON_IsBool(on))error="Lite capture state is required";
   else if(cJSON_IsTrue(on)){
     if(!list||!*list)valid=false;
     for(const char *at=list;valid&&at&&*at;){
       char *end=nullptr;const long value=strtol(at,&end,10);
       if(end==at||value<0||value>=SIG_COUNT||count>=4){valid=false;break;}
       ids[count++]=(uint8_t)value;
       if(*end==','&&end[1])at=end+1;else if(!*end)break;else valid=false;
     }
     if(!valid||!obdSetLiteDesired(ids,count,true))error="Choose up to four supported Lite readings";
   }else obdSetLiteDesired(ids,0,false);
 }else if(!strcmp(path,"/api/adapter")){cJSON_AddItemToObject(res,"adapter",adapterJSON(true));
 }else if(!strcmp(path,"/api/adapter/scan")){obdAdapterScan();cJSON_AddItemToObject(res,"adapter",adapterJSON(true));
 }else if(!strcmp(path,"/api/adapter/select")){
   const char *why=nullptr;
   if(!obdAdapterSelect(text(req,"address"),why))error=why;
   else cJSON_AddItemToObject(res,"adapter",adapterJSON(true));
 }else if(!strcmp(path,"/api/adapter/pair")){obdAdapterPairAgain();cJSON_AddItemToObject(res,"adapter",adapterJSON(true));
 }else if(!strcmp(path,"/api/time")){
   uint32_t second=0;
   uint32_t day=0;const char *dayName=text(req,"dayName");
   if(!number(req,"secondOfDay",second)||second>=86400)error="Invalid time of day";
   else {
    screenSetClock(second);
    // Newer phones also send the date, so the standby card can say when.
    if(number(req,"day",day)&&day<1000000){char name[10];cleanCopy(name,sizeof(name),dayName,false);screenSetDate((int32_t)day,name);}
   }
 }else if(!strcmp(path,"/api/standby")){
   // History pages for the standby screens, computed by the phone.
   // Touch validates legacy pages but never stores or displays them.
   const cJSON *list=get(req,"pages");uint8_t n=0;
#if AUDOBD_TOUCH
   auto &pages=touchWork<TouchArray<StandbyPage,1>>().data;
#else
   static StandbyPage pages[STANDBY_PHONE_PAGES];
#endif
   bool ok=cJSON_IsArray(list)&&cJSON_GetArraySize(list)<=STANDBY_PHONE_PAGES;
   const cJSON *item=nullptr;
   if(ok)cJSON_ArrayForEach(item,list){if(!parseStandbyPage(item,pages[AUDOBD_TOUCH?0:n])){ok=false;break;}n++;}
   if(!ok)error="Invalid standby pages";
   else if(!AUDOBD_TOUCH&&!standbySetPhonePages(pages,n))error="The gauge could not save that";
   else cJSON_AddNumberToObject(res,"standbyPages",standbyPhonePageCount());
 }else if(!strcmp(path,"/api/preview")){
   const cJSON *on=cJSON_GetObjectItemCaseSensitive(req,"enable");
   if(!cJSON_IsBool(on))error="Say whether preview data is on";
   else if(!previewSetEnabled(cJSON_IsTrue(on)))error="The gauge could not save that";
   else {auto *preview=cJSON_AddObjectToObject(res,"preview");
    cJSON_AddBoolToObject(preview,"enabled",previewEnabled());cJSON_AddBoolToObject(preview,"active",previewActive());}
#if AUDOBD_TOUCH
 }else if(!strcmp(path,"/api/touch")){
   // {"name":"hold","value":1}, {"night":true}, {"intro":2} or {"mark":3,"saved":true}: the mark is in the phone's
   // recording (or there was no recording to put it in).
   const auto *night=get(req,"night"),*saved=get(req,"saved"),*name=get(req,"name");uint32_t mark=0;
   if(name){if(!cJSON_IsString(name)||!number(req,"value",mark)||mark>31||!touchSetSetting(name->valuestring,int(mark)))error="The gauge could not save that";}
   else if(night&&!cJSON_IsBool(night))error="Night colors must be on or off";
   else if(night&&!touchSetNight(cJSON_IsTrue(night)))error="The gauge could not save that";
   else if(number(req,"mark",mark)&&mark<=UINT16_MAX&&cJSON_IsBool(saved))touchMarkAnswer((uint16_t)mark,cJSON_IsTrue(saved));
   else if(number(req,"startup",mark)){if(mark>255||!touchSetStartup((uint8_t)mark))error="The gauge does not have that clip";}
   else if(number(req,"intro",mark)){if(mark>255||!touchSetIntro((uint8_t)mark))error="The gauge could not save that";}
   else if(!night)error="Nothing to change";
 }else if(!strcmp(path,"/api/replay")){
   // A past drive played by the phone: {"start":"name"}, then {"values":[[id,value],...]}
   // a few times a second, then {"stop":true}. Raw units, as recorded. Screen only.
   const auto *start=get(req,"start"),*values=get(req,"values");
   if(cJSON_IsString(start)){if(!previewReplayStart(start->valuestring))error=obdLinkReady()?"The car is connected":"The gauge has too little memory free";}
   else if(cJSON_IsTrue(get(req,"stop")))previewReplayStop();
   else if(!cJSON_IsArray(values)||cJSON_GetArraySize(values)>32)error="Nothing to show";
   else if(!previewReplaying())error="Replay ended on the gauge";
   else{
    const cJSON *v=nullptr;
    cJSON_ArrayForEach(v,values){
     const auto *id=cJSON_GetArrayItem(v,0),*x=cJSON_GetArrayItem(v,1);
     if(cJSON_IsNumber(id)&&cJSON_IsNumber(x)&&id->valueint>=0&&id->valueint<SIG_COUNT)previewReplayValue((uint8_t)id->valueint,(float)x->valuedouble);
    }
   }
#endif
 }else if(!strcmp(path,"/api/startup")){startupReplay(millis());
 }else if(!strcmp(path,"/api/peaks/reset")){viewsResetPeaks();
 }else if(!strcmp(path,"/api/offline/list")){
  if(!offlineQuiet())error="Car is active; retry after engine off";
  else {
   SpoolCapture captures[8]={};bool more=false;
   const uint8_t count=spoolList(captures,8,more);
   if(!count&&more)error="Storage busy; retry shortly";
   auto *items=cJSON_AddArrayToObject(res,"captures");
   for(uint8_t i=0;i<count;i++){
    auto *item=cJSON_CreateObject();cJSON_AddItemToArray(items,item);
    cJSON_AddStringToObject(item,"spoolId",captures[i].id);
    cJSON_AddNumberToObject(item,"catalogue",captures[i].catalogue);
    cJSON_AddNumberToObject(item,"size",captures[i].size);
    cJSON_AddStringToObject(item,"sha256",captures[i].sha256);
    cJSON_AddBoolToObject(item,"sealed",true);
    cJSON_AddBoolToObject(item,"truncatedTail",captures[i].retainedTail);
   }
   cJSON_AddBoolToObject(res,"more",more);
  }
 }else if(!strcmp(path,"/api/offline/read")){
  uint32_t offset=0,length=0,got=0;bool eof=false;
  const char *spoolId=text(req,"spoolId");
  if(!offlineQuiet())error="Car is active; retry after engine off";
  else if(!spoolId||!number(req,"offset",offset)||!number(req,"length",length)||length<1||length>768)
   error="Invalid offline read range";
  else {
   // Only a new request reaches here. cJSON copies the encoded text before
   // the new response is printed, so the idle reply buffer can stage both.
   static_assert(sizeof(reply)>=768+1028);
   auto *raw=reinterpret_cast<uint8_t *>(reply);auto *encoded=raw+768;size_t encodedLen=0;
   if(!spoolRead(spoolId,offset,length,raw,got,eof)||
      mbedtls_base64_encode(encoded,sizeof(reply)-768-1,&encodedLen,raw,got)!=0)
    error="Offline capture is unavailable";
   else {
    encoded[encodedLen]=0;
    cJSON_AddStringToObject(res,"spoolId",spoolId);
    cJSON_AddNumberToObject(res,"offset",offset);
    cJSON_AddStringToObject(res,"data",(char*)encoded);
    cJSON_AddBoolToObject(res,"eof",eof);
   }
  }
 }else if(!strcmp(path,"/api/offline/ack")){
  uint32_t size=0;bool retained=false;
  const char *spoolId=text(req,"spoolId"),*sha=text(req,"sha256");
  if(!offlineQuiet())error="Car is active; retry after engine off";
  else if(!spoolId||!number(req,"size",size)||!sha)error="Invalid offline receipt";
  else if(!spoolAck(spoolId,size,sha,retained))error="Offline receipt did not match; capture retained";
  else cJSON_AddBoolToObject(res,"retainedTail",retained);
 }else error="Unknown request";
 cJSON_AddBoolToObject(res,"ok",error==nullptr);
 if(error)cJSON_AddStringToObject(res,"error",error);
 // A reply that does not fit used to be dropped silently, which the phone
 // could only report as a timeout. Answer with a short error instead.
 if(!(sendConfig?writeConfigReply(id):cJSON_PrintPreallocated(res,reply,sizeof(reply),false))){
  oversize++;StateJSON w(reply,sizeof(reply));w.object();w.string("id",id);
  w.boolean("ok",false);w.string("error","Gauge reply too large");w.end();
 }
 snprintf(lastID,sizeof(lastID),"%s",id);
 // Release the JSON tree before Bluetooth queues notification packets.
 cJSON_Delete(res);cJSON_Delete(req);sendText(reply);
}

}
bool phoneHold(bool on){
 {
  std::lock_guard<std::mutex> guard(offerLock);
  if(!on){if(offerHeld&&!connected)advertise=true;offerHeld=false;return true;}
  offerHeld=true;
 }
 // start() can still be configuring scan response data. Stopping it before
 // START_COMPLETE lets that callback turn advertising back on mid-dial.
 // Wait here, never on the Bluetooth callback task or under offerLock.
 const uint32_t start=millis();bool stopAsked=false;
 while(millis()-start<4000){
  OfferState expected=VISIBLE;
  if(!connected&&!stopAsked&&offerState.compare_exchange_strong(expected,STOPPING)){
   stopAsked=true;
   if(!stopOffer())return false;
  }
  if(offerState==OFF){
   // Drain an incoming connection already accepted by the controller.
   vTaskDelay(pdMS_TO_TICKS(60));
   if(offerState==OFF&&(!connected||(encrypted&&millis()-joinedAt.load()>=500)))return true;
  }else if(stopAsked&&offerState==VISIBLE)return false;
  vTaskDelay(pdMS_TO_TICKS(10));
 }
 return false;
}
void phoneSecurityEvent(const uint8_t *address,bool success){
 if(connected&&!memcmp(address,peer,6))encrypted=success;
}
void phoneBegin(){
 if(started||!BLEDevice::getInitialized())return;
 BLEDevice::setCustomGattsHandler(gattsEvent);  // before the server registers
 server=BLEDevice::createServer();if(!server)return;
 server->setCallbacks(&serverCB);
 auto *svc=server->createService(SVC);if(!svc)return;
 auto *rx=svc->createCharacteristic(PHONE_RX,BLECharacteristic::PROPERTY_WRITE);
 rx->setAccessPermissions(ESP_GATT_PERM_WRITE_ENCRYPTED);rx->setCallbacks(&rxCB);
 tx=svc->createCharacteristic(PHONE_TX,BLECharacteristic::PROPERTY_NOTIFY);
 txCccd=new BLE2902();txCccd->setAccessPermissions(ESP_GATT_PERM_READ|ESP_GATT_PERM_WRITE_ENCRYPTED);tx->addDescriptor(txCccd);
 stream=svc->createCharacteristic(STREAM,BLECharacteristic::PROPERTY_NOTIFY);
 streamCccd=new BLE2902();streamCccd->setAccessPermissions(ESP_GATT_PERM_READ|ESP_GATT_PERM_WRITE_ENCRYPTED);stream->addDescriptor(streamCccd);
#if AUDOBD_TOUCH
 // Never add to or change this list: an iPhone keeps it for a paired gauge, and
 // does not look again until the gauge is forgotten in its Settings.
 auto *up=svc->createCharacteristic(UPDATE,BLECharacteristic::PROPERTY_WRITE_NR);
 up->setAccessPermissions(ESP_GATT_PERM_WRITE_ENCRYPTED);up->setCallbacks(&updateCB);
#endif
 svc->start();auto *adv=BLEDevice::getAdvertising();adv->addServiceUUID(SVC);
 adv->setScanResponse(true);adv->setMinInterval(320);adv->setMaxInterval(480);advertise=true;started=true;offer();
}
void phoneCaptureBegin(){
 // Update boots carry only progress packets. Leave the queue's 10 KB for flash I/O.
 if(!fastLink()&&!live)live=new(std::nothrow) LiveReadings();
 if(!live&&!fastLink())Serial.println("phone: no memory for live queue");
 bootID=spoolBegin();phoneLockBegin();
}
// How far an update has come, where the readings go otherwise: 0xA6, status
// (0 saved to here, 1 send again from here, 2 failed), two zeros, the place.
void phoneProgress(uint8_t status,uint32_t at){
 // Only the newest place matters, but a warning must not be replaced by one.
 portENTER_CRITICAL(&mux);
 if(!progressReady||status||!progress[1]){memset(progress,0,sizeof(progress));progress[0]=0xA6;progress[1]=status;memcpy(progress+4,&at,4);progressReady=true;}
 portEXIT_CRITICAL(&mux);
}
void phoneServiceTx(){if(started)pumpPhoneTx();}
void phoneTick(){
 if(!started)return;
#if AUDOBD_TOUCH
 static uint32_t sampled=0;
 const uint32_t now=millis();
 if(now-sampled>=500){
  sampled=now;
  if(phoneConnected()&&carLink.isReady()){
   // Exclude 32-bit-only RAM. Bluetooth packets need byte-addressable memory.
   constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
   dualHeap.sample(heap_caps_get_free_size(caps),heap_caps_get_largest_free_block(caps));
  }
 }
#endif
 if(resetTx)pumpPhoneTx();  // clear the old connection before taking the first request
 offer();
 // One that never pairs is sent away too: the gauge has room for one phone.
 if(connected&&phoneLockIdle(millis())){phoneLockReset();server->disconnect(connID);}
 streamReady=connected&&encrypted&&phoneLockOpen()&&streamCccd&&streamCccd->getNotifications();
 // Handle a waiting command at the boundary between live frames. Pumping first
 // immediately starts the next queued frame and can starve Lite renewals while
 // the car is streaming, letting their six-second lease expire.
 if(phoneCommandReady(connected,encrypted,txSuspended,replyPending,livePending,packet.active())){
#if AUDOBD_TOUCH
  auto &line=touchWork<TouchArray<char,sizeof(request)>>().data;
#else
  static char line[sizeof(request)];
#endif
  bool have=false,tooLong=false;
  portENTER_CRITICAL(&mux);
  if(ready){memcpy(line,request,sizeof(line));have=true;tooLong=overflow;requestAt=0;ready=false;overflow=false;}
  portEXIT_CRITICAL(&mux);
  if(have)handle(line,tooLong);
 }
 pumpPhoneTx();
}
void phonePublishBatch(const uint8_t *ids,uint8_t count,uint32_t atMs){
 const uint32_t seq=++sequence;
 if(!count){dropped++;return;}
 uint8_t quality[6];float values[6];uint32_t txMs=0;
 if(count>6)count=6;
 for(uint8_t i=0;i<count;i++){
  Sample s={};s.validity=NEVER_SAMPLED;store.get(ids[i],s);
  if(!i)txMs=s.txMs;
  quality[i]=s.validity;values[i]=s.value;
 }
 portENTER_CRITICAL(&mux);
 if(streamReady||(liveHeld&&millis()-liveHeldAt>=LIVE_HOLD_MS))liveHeld=false;
 if(live&&(streamReady||liveHeld))dropped+=live->push(seq,txMs,atMs,count,ids,quality,values);
 else if(connected)dropped++;
 portEXIT_CRITICAL(&mux);
}
bool phoneConnected(){return connected&&encrypted;}
void phoneOffered(bool on){
 // Arduino may retry a failed start inside its GAP handler. A failure is
 // not evidence that the controller is quiet. Let the retry or stop finish.
 if(on&&!connected&&offerState!=STOPPING)offerState=VISIBLE;
}
void phoneOfferStopped(bool ok){
 // The library also asks for a stop when constructing its advertiser.
 // Its old completion cannot acknowledge a start that is still in flight.
 OfferState expected=STOPPING;
 offerState.compare_exchange_strong(expected,ok||connected?OFF:STARTING);
}
bool phoneVisible(){return offerState==VISIBLE;}
bool phoneStreamReady(){return streamReady.load();}
uint32_t phoneConnectCount(){return connects;}
uint32_t phoneDropCount(){return drops;}
uint32_t phoneFramesSent(){return sent;}
uint32_t phoneFramesDropped(){return dropped;}
uint16_t phoneStateBytesMax(){return stateBytesMax;}
uint32_t phoneStateTreeMax(){return stateTreeMax;}
uint32_t phoneOversizeReplies(){return oversize;}
uint32_t phoneTxWaits(){return txWaits;}
uint32_t phoneTxBusy(){return txBusy;}
uint32_t phoneTxResent(){return txResent;}
uint32_t phoneTxGiveUps(){return txGiveUps;}
uint32_t phoneWritesSeen(){return writes;}
uint32_t phoneRequestsHandled(){return handled;}
