// The OBD task. Owns the car link entirely, and runs pinned to core 0 with
// the BLE stack.
//
// This is the structural change the whole rebuild exists for. The old firmware
// called obd.poll() from the render loop, between panel pushes, so an 18.3 ms
// panel push set the request cadence: round trips quantised at ~20 ms against
// the laptop's 15 ms, and the achieved data rate varied with what was on
// screen. A fix in 2026-09-08 serviced the link between the two pushes and
// HALVED the quantum without removing it, because it reduced the coupling
// instead of eliminating it. Only separation removes it.
#pragma once

#include <stdint.h>

#include "schedule.h"
#include "smart_capture.h"
#include "fault_monitor.h"
#include "polling_priority.h"
#include "logging_plan.h"
#include "hardware.h"

struct LinkStats {
  uint32_t requests;
  uint32_t replies;        // parsed as DATA
  uint32_t timeouts;
  uint32_t truncated;      // the tell for a wrong CAN frame count
  uint32_t adapterErrors;
  uint32_t values;         // signals stored VALID
  float reqPerS;
  float valuesPerS;
  uint32_t latencyP50Ms;
  uint32_t latencyMaxMs;
};

void obdStart(uint8_t presetIndex);
void obdSetPreset(uint8_t presetIndex);
void obdSetPollingPriority(const PollingPriority &priority,uint32_t revision,const LoggingPlan &logging={});
void obdPollingApplied(PollingPriority &priority,uint32_t &revision);
uint8_t obdPreset();
void obdStats(LinkStats &out);
// Unused bytes left on the OBD task's 8 KB stack at its deepest so far
// (FreeRTOS high-water mark); 0 when the task was never started (Lite).
uint32_t obdStackFree();
const Schedule &obdSchedule();
bool obdLinkReady();
constexpr uint8_t VISIBLE_REPORT=GAUGE_VISIBLE_CAPACITY+PHONE_VISIBLE_CAPACITY+4;  // and Lite's four
struct SmartCaptureSnapshot {
  uint8_t mode; // 0 offline, 1 collecting
  CheckSnapshot checks[CHECK_COUNT];
  float hz[SIG_COUNT];
  uint32_t gapMs[VISIBLE_REPORT];
  uint32_t ageMs[VISIBLE_REPORT];
  bool hasValid[VISIBLE_REPORT];
  uint8_t visibleCount;
  uint8_t visible[VISIBLE_REPORT];
  uint8_t displayCount; // glass and Live, excluding the separate Lite relay
  bool grouped;
  uint8_t recordingPhase;
  float screenShare; // link time the screen lane used, recent seconds
  uint8_t backgroundStatus; // 0 Off, 1 Waiting, 2 Reduced, 3 Active
};
void obdSmartSnapshot(SmartCaptureSnapshot &out);
float obdScreenShare();  // link time the on-screen readings used, 0-1
void obdFaultSnapshot(FaultModuleSnapshot *out);
void obdSetGlassVisible(const uint8_t *ids,uint8_t count);
bool obdSetPhoneVisible(const uint8_t *ids,uint8_t count,bool active);
bool obdSetLiteDesired(const uint8_t *ids,uint8_t count,bool active);

// The car adapter, as the phone sees it. All BLE work runs on the OBD task;
// these only queue a request or copy the last result.
#include "link.h"
const uint8_t ADAPTER_SEEN_MAX = 10;
struct AdapterReport {
  char address[18];
  bool connected;        // BLE link up (car data may still be waiting)
  bool bonded;
  uint8_t fail;          // LinkFail of the last failed attempt
  int authReason;
  uint32_t failures;
  uint32_t noPrompt;     // local reconnects after missed adapter replies
  uint32_t failAgoMs;    // 0 when there has been no failure
  uint8_t scan;          // 0 never, 1 running, 2 done
  uint32_t scanAgoMs;
  uint8_t seenCount;
  AdapterSeen seen[ADAPTER_SEEN_MAX];
};
void obdAdapterReport(AdapterReport &out);
void obdAdapterScan();
// Store a new adapter and dial it. False (with why) when the address is not
// usable.
bool obdAdapterSelect(const char *address, const char *&why);
// Forget this gauge's pairing with the adapter and dial again.
void obdAdapterPairAgain();
