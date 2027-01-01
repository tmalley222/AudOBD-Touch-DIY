#include <atomic>
#include "config.h"
#include "hardware.h"
#include "touch_work.h"
#include "screens.h"
#include "obd.h"
#include "state_json.h"
#include "release_stamp.h"
#include "boot_diag.h"
const BootHistory &bootPrevious(){static BootHistory h={183081,11492,6,14,0,12345};return h;}
uint32_t bootFailedBytes(){return 65535;}
uint32_t bootCrashes(){return 42;}
const CrashRecord *bootLastCrash(){
 static const CrashRecord c={1,0x4008a1b2,183081,{},"123456789012345678901234567890123456789"};
 return &c;
}
uint32_t Link::drops(){return 12;}
uint16_t Link::dropReason(){return 256;}
int Link::signal(){return -95;}
uint8_t lastReject=143;
char reply[AUDOBD_TOUCH?7424:6144];
uint32_t bootID=123,txWaits=0,txBusy=0,txResent=0,txGiveUps=0;
uint16_t stateBytesMax=0;
uint32_t spoolMaxUs=0;
uint32_t spoolWriteMaxUs(){return spoolMaxUs;}
std::atomic<uint32_t> dropped{0};
struct TestESP {
 uint32_t getFreeHeap(){return 40000;}uint32_t getMinFreeHeap(){return 20000;}
 uint32_t getMaxAllocHeap(){return 25000;}
} ESP;
int esp_reset_reason(){return 4;}
bool previewEnabled(){return false;}bool previewActive(){return false;}
bool spoolAvailable(){return true;}uint32_t spoolLostFrames(){return 0;}uint32_t spoolPendingFrames(){return 2;}
bool obdLinkReady(){return true;}
void obdStats(LinkStats &s){s={};s.requests=100;s.replies=99;s.reqPerS=12.5f;}
GaugeConfig config=defaultConfig();DataOrder order=defaultDataOrder();
const GaugeConfig &screenConfig(){return config;}
const DataOrder &screenDataOrder(){return order;}
float Link::grantedIntervalMs(){return 15;}
void obdPollingApplied(PollingPriority &p,uint32_t &r){p=config.polling;r=config.revision;}
void obdSmartSnapshot(SmartCaptureSnapshot &s){
 s={};s.mode=1;s.backgroundStatus=2;s.visibleCount=AUDOBD_TRI?19:10;
 for(uint8_t i=0;i<s.visibleCount;i++){s.visible[i]=i;s.hasValid[i]=i%2==0;s.hz[i]=10.5f;s.ageMs[i]=25;s.gapMs[i]=180;}
 for(uint8_t i=0;i<CHECK_COUNT;i++){s.checks[i]={};s.checks[i].kind=i;s.checks[i].state=CHECK_COMPLETE;s.checks[i].lastCompletedMs=500;}
}
void obdFaultSnapshot(FaultModuleSnapshot *m){
 for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++){
  m[i]={};m[i].tx=0x7e0+i;m[i].rx=0x7e8+i;m[i].observed=true;m[i].attempted=true;
  m[i].observedMs=600;m[i].attemptMs=600;m[i].complete=true;m[i].count=FAULT_VISIBLE_MAX;m[i].recordCount=FAULT_VISIBLE_MAX;
  for(uint8_t n=0;n<FAULT_VISIBLE_MAX;n++){m[i].records[n].code=0x123456+n;m[i].records[n].status=8;}
 }
}
void obdAdapterReport(AdapterReport &r){r={};strcpy(r.address,"02:00:00:00:00:cd");r.connected=r.bonded=true;}
const char *failName(uint8_t){return "none";}
bool fixturePeak(uint8_t,float &v){v=12.5f;return true;}
bool appendPeaks(char *out,size_t n){return appendPeaksJSON(out,n,SIG_COUNT,fixturePeak);}

#if AUDOBD_TRI
bool viewPeak(uint8_t id,float &v){return fixturePeak(id,v);}
#endif
