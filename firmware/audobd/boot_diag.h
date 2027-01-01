#pragma once
#include <stdint.h>
#include <type_traits>
// RTC_NOINIT must have no constructor: default member initializers silently
// zero the retained history before setup can read it after a panic.
// Keep the size of the earlier RTC record. The next object in RTC memory
// hands the approved phone's identity across the firmware update reboot.
struct BootHistory {
 uint32_t uptime,minimumHeap;
 uint16_t mainStage,obdStage;
 uint32_t storageStage,failedBytes;
};
static_assert(sizeof(BootHistory)==20,"Preserve the update handoff address");
static_assert(std::is_trivial<BootHistory>::value,"RTC history must survive C++ startup");
// Why the gauge last restarted by itself: written while it goes down.
struct CrashRecord {uint32_t core,pc,uptime,trace[6];char reason[40];};
static_assert(std::is_trivial<CrashRecord>::value,"RTC history must survive C++ startup");
void bootDiagnosticsBegin();
void bootDiagnosticsTick();
void bootMainStage(uint32_t stage);
void bootObdStage(uint32_t stage);
void bootStorageStage(uint32_t stage);
const BootHistory &bootPrevious();
uint32_t bootFailedBytes();
// The last crash, kept through a power cycle, and how many there have been.
const CrashRecord *bootLastCrash();
uint32_t bootCrashes();
