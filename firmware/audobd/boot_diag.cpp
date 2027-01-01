#include "boot_diag.h"
#include <Arduino.h>
#include <esp_system.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <string.h>
namespace {
struct Retained {uint32_t magic,check;BootHistory history;uint32_t crashMark;CrashRecord crash;};
static_assert(std::is_trivial<Retained>::value,"RTC storage must not be initialized at boot");
RTC_NOINIT_ATTR Retained retained;
BootHistory previous;
CrashRecord crash;uint32_t crashes=0;
constexpr uint32_t MAGIC=0x41554444,CRASHED=0x43525348;
// The allocator can call us on either core in a low-memory situation.
// Store only the most recent failed size. No logging or heap use here.
void IRAM_ATTR onAllocationFailure(size_t size,uint32_t,const char *){
 __atomic_store_n(&retained.history.failedBytes,uint32_t(size),__ATOMIC_RELAXED);
}
void onPanic(arduino_panic_info_t *info,void *){
 auto &c=retained.crash;memset(&c,0,sizeof(c));
 c.core=(uint32_t)info->core;c.pc=(uint32_t)(uintptr_t)info->pc;c.uptime=retained.history.uptime;
 for(unsigned i=0;i<6&&i<info->backtrace_len;i++)c.trace[i]=info->backtrace[i];
 if(info->reason)strncpy(c.reason,info->reason,sizeof(c.reason)-1);
 retained.crashMark=CRASHED;
}
void loadCrash(bool fresh){
 Preferences p;if(!p.begin("boot",false))return;
 crashes=p.getUInt("crashes",0);
 if(fresh){crash=retained.crash;crash.reason[sizeof(crash.reason)-1]=0;crashes++;p.putBytes("crash",&crash,sizeof(crash));p.putUInt("crashes",crashes);}
 else if(p.getBytesLength("crash")!=sizeof(crash)||p.getBytes("crash",&crash,sizeof(crash))!=sizeof(crash))crash={};
 p.end();
 if(!crashes)return;
 Serial.printf("last crash%s: \"%s\" core=%lu pc=0x%08lx uptime=%lu ms, %lu so far, trace",fresh?" (just now)":"",crash.reason,(unsigned long)crash.core,
   (unsigned long)crash.pc,(unsigned long)crash.uptime,(unsigned long)crashes);
 for(uint32_t t:crash.trace)Serial.printf(" 0x%08lx",(unsigned long)t);
 Serial.printf("\n");
}
}
void bootDiagnosticsBegin(){
 // RTC history is useful across software/watchdog resets, not power loss.
 const bool kept=esp_reset_reason()!=ESP_RST_POWERON&&retained.magic==MAGIC&&retained.check==~MAGIC;
 previous=kept?retained.history:BootHistory{};
 loadCrash(kept&&retained.crashMark==CRASHED);
 set_arduino_panic_handler(onPanic,nullptr);
 retained.crashMark=0;retained.magic=MAGIC;retained.check=~MAGIC;retained.history={};
 heap_caps_register_failed_alloc_callback(onAllocationFailure);
 Serial.printf("previous boot: uptime=%lu heapMin=%lu main=%lu obd=%lu storage=%lu\n",
   (unsigned long)previous.uptime,(unsigned long)previous.minimumHeap,(unsigned long)previous.mainStage,
   (unsigned long)previous.obdStage,(unsigned long)previous.storageStage);
}
void bootDiagnosticsTick(){retained.history.uptime=millis();retained.history.minimumHeap=ESP.getMinFreeHeap();}
void bootMainStage(uint32_t stage){retained.history.mainStage=stage;}
void bootObdStage(uint32_t stage){retained.history.obdStage=stage;}
void bootStorageStage(uint32_t stage){retained.history.storageStage=stage;}
const BootHistory &bootPrevious(){return previous;}
uint32_t bootFailedBytes(){return __atomic_load_n(&retained.history.failedBytes,__ATOMIC_RELAXED);}
const CrashRecord *bootLastCrash(){return crashes?&crash:nullptr;}
uint32_t bootCrashes(){return crashes;}
