#include "boot_diag.h"
#include <Arduino.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <cassert>
#include <cstdio>
#include <cstring>
int main(){
 bootDiagnosticsBegin();assert(bootPrevious().uptime==0);
 fakeNow=12345;fakeMinimum=17000;bootDiagnosticsTick();
 bootMainStage(2);bootObdStage(3);bootStorageStage(1);
 assert(fakeFailure&&bootFailedBytes()==0);
 fakeFailure(4096,0,"malloc");assert(bootFailedBytes()==4096);
 fakeReason=4;bootDiagnosticsBegin();const auto &p=bootPrevious();
 assert(p.uptime==12345&&p.minimumHeap==17000&&p.mainStage==2&&p.obdStage==3&&p.storageStage==1);
 assert(p.failedBytes==4096&&bootFailedBytes()==0);
 fakeNow=99;fakeMinimum=22000;bootDiagnosticsTick();bootDiagnosticsBegin();
 assert(bootPrevious().uptime==99&&bootPrevious().storageStage==0);
 // A crash is written while going down, and is still there after the power was cut.
 assert(!bootLastCrash()&&!bootCrashes());
 fakeNow=23000;bootDiagnosticsTick();
 arduino_panic_info_t i={};i.core=0;i.reason="a reason much longer than the forty characters kept for it";i.pc=(void*)0x4008a1b2;i.backtrace_len=2;i.backtrace[0]=1;i.backtrace[1]=2;
 fakePanic(&i,nullptr);bootDiagnosticsBegin();
 const auto *c=bootLastCrash();assert(c&&bootCrashes()==1&&c->uptime==23000&&c->pc==0x4008a1b2&&c->trace[1]==2&&!c->trace[2]&&strlen(c->reason)==39);
 bootDiagnosticsBegin();assert(bootCrashes()==1);          // a normal restart is not another crash
 fakeReason=ESP_RST_POWERON;bootDiagnosticsBegin();assert(bootCrashes()==1&&bootLastCrash()->uptime==23000);
 assert(bootPrevious().uptime==0&&bootPrevious().failedBytes==0);
 puts("boot retention: PASS");
}
