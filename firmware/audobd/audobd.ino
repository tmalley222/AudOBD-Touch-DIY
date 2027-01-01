// audobd -- gauge and logger for a 2016 Audi A6 (C7.5) 3.0T.
//
// THE CORE SPLIT IS THE POINT OF THIS FIRMWARE.
//
//   core 0   BLE stack + the OBD task: link, requests, decode, store writes
//   core 1   loop(): the panels and the encoder, reading the store
//
// They meet only at Store, which is a seqlock. Rendering can never delay a
// request and a request can never delay a frame. In the firmware this
// replaces, obd.poll() was called from the render loop between panel pushes,
// so an 18.3 ms panel push set the request cadence: round trips quantised at
// ~20 ms where the laptop saw 15 ms, and the achieved data rate depended on
// which view was on screen. Measured here on this board: a panel push is
// 17.5 ms (A) and 18.8 ms (B), which is exactly the old quantum.
//
// NAVIGATION, one-handed without looking. The knob drives screen A only:
//   rotate        A's next page of readings (the driver's list, in order)
//   single click  view mode: rotating now changes A's view; click again,
//                 or leave it six seconds, to go back to readings
//   hold          pins what A is showing onto screen B
//   double click  opens settings
//
// Build: tools/build_firmware.py. The sketch ships its own partitions.csv
// matching the table read off the chip.

#include <Arduino.h>
#include <esp_system.h>

#include "disp.h"
#include "input.h"
#include "link.h"
#include "obd.h"
#include "release_stamp.h"
#include "screens.h"
#include "hardware.h"
#include "config.h"
#include "startup.h"
#include "phone.h"
#include "signals.inc"
#include "store.h"
#include "views.h"
#include "preview.h"
#include "carlog.h"
#include "standby_feed.h"
#include "spool.h"
#include "boot_diag.h"
#include "display_cadence.h"
#if AUDOBD_TOUCH
#include "touch_clip.h"
#include "touch_gfx.h"
#include "touch_panel.h"
#include "touch_ui.h"
#include "update.h"
static uint32_t cellsSent=0;
#endif

Store store;

// The screen state lives in screens.cpp so the encoder, the phone and the
// renderer all read the SAME copy. It used to live here while the app kept its
// own, which is why the app showed a layout the gauge was not using.
static DisplayCadence displayCadence;
static uint32_t frameWorkUs=0,frameWorkMaxUs=0;
static uint32_t lastReport = 0;

#if !AUDOBD_TOUCH  // the OLED models' knob and settings menu
// Views are chosen with a click and a turn, and B by pinning, so neither
// has a row here any more.
enum SettingsRow : uint8_t {
  ROW_ROT_A = 0,ROW_ROT_B,ROW_REPLAY,ROW_BURN,ROW_BRIGHT,ROW_SHIFT,ROW_ALERTS,
  ROW_RESET_PEAKS,
  ROW_EXIT,
  ROW_COUNT
};

static const char *rowLabel(uint8_t row) {
  switch (row) {
    case ROW_ROT_A:return "Rotate A";case ROW_ROT_B:return "Rotate B";
    case ROW_REPLAY:return "Replay intro";case ROW_BURN:return "Pixel shift";
    case ROW_BRIGHT:return "Brightness";case ROW_SHIFT:return "Shift light";
    case ROW_ALERTS:return "Alerts";
    case ROW_RESET_PEAKS: return "Reset peaks";
    default: return "Exit";
  }
}

static const char *rowValue(uint8_t row) {
  static char value[14];const auto &o=screenConfig().options;
  // A percentage, not the stored number: brightness 191 told the driver nothing.
  int n=-1;switch(row){case ROW_ROT_A:n=o.rotationA*90;break;case ROW_ROT_B:n=o.rotationB*90;break;
  case ROW_BRIGHT:snprintf(value,sizeof(value),"%d%%",(screenConfig().brightness*100+127)/255);return value;
  case ROW_BURN:return o.burnIn?"On":"Off";case ROW_SHIFT:return o.shiftOn?"On":"Off";case ROW_ALERTS:return o.alertsOn?"On":"Off";case ROW_REPLAY:return "Press";}
  if(n>=0){snprintf(value,sizeof(value),"%d",n);return value;}
  switch (row) {
    case ROW_RESET_PEAKS: return "press";
    default: return "";
  }
}

static void applyRow() {
  GaugeConfig next=screenConfig();auto &o=next.options;bool save=true;
  switch(screenSettingsRow()){
  case ROW_ROT_A:o.rotationA=(o.rotationA+1)%4;break;case ROW_ROT_B:o.rotationB=(o.rotationB+1)%4;break;
  case ROW_BURN:o.burnIn=!o.burnIn;break;case ROW_BRIGHT:next.brightness=next.brightness>223?8:next.brightness+32;break;
  case ROW_SHIFT:o.shiftOn=!o.shiftOn;break;case ROW_ALERTS:o.alertsOn=!o.alertsOn;break;default:save=false;}
  if(save){screenApplyConfig(next);return;}
  switch (screenSettingsRow()) {
    case ROW_REPLAY:screenSetSettings(false);startupReplay(millis());break;
    case ROW_RESET_PEAKS: viewsResetPeaks(); break;
    case ROW_EXIT: screenSetSettings(false); break;
    default: break;
  }
}

static void handleInput() {
  const InputEvent ev = inputPoll();
  if (ev == INPUT_NONE) return;
  if(startupActive(millis())){startupSkip();return;}

  if (screenSettingsOpen()) {
    const uint8_t row = screenSettingsRow();
    switch (ev) {
      case INPUT_NEXT: screenSetSettingsRow((uint8_t)((row + 1) % ROW_COUNT)); break;
      case INPUT_PREV: screenSetSettingsRow((uint8_t)((row + ROW_COUNT - 1) % ROW_COUNT)); break;
      case INPUT_PRESS: applyRow(); break;
      case INPUT_DOUBLE:
      case INPUT_LONG_PRESS: screenSetSettings(false); break;
      default: break;
    }
    return;
  }

  const uint32_t now = millis();
  const bool choosing = screenViewMode(now);
  switch (ev) {
    case INPUT_NEXT: if (choosing) screenCycleView(1); else screenStep(1); break;
    case INPUT_PREV: if (choosing) screenCycleView(-1); else screenStep(-1); break;
    case INPUT_PRESS: screenSetViewMode(!choosing, now); break;
    case INPUT_LONG_PRESS:
      // Pin what you are looking at onto the other screen, then carry on
      // browsing A. This is the whole point of having two panels.
      screenPin();
      break;
    case INPUT_DOUBLE:
      screenSetSettings(true);
      screenSetSettingsRow(0);
      Serial.println(F("input: settings"));
      break;
    default: break;
  }
}

static void renderSettings() {
  dispTarget(0);
  dispClear();
  dispText(0, 8, "SETTINGS", 0);
  const bool portrait=dispW()<dispH();const int step=portrait?20:10;
  dispLine(0,11,dispW()-1,11);const int visible=(dispH()-14)/step;
  const int first=screenSettingsRow()/visible*visible;
  for(int i=first;i<ROW_COUNT&&i<first+visible;i++){
    const int y=21+(i-first)*step;
    if(i==screenSettingsRow())dispText(0,y,">",0);
    char value[24];snprintf(value,sizeof(value),"%s",rowValue(i));
    const int valueX=portrait?7:76;
    while(strlen(value)>1&&dispTextWidth(value,0)>dispW()-valueX)value[strlen(value)-1]=0;
    dispText(7,y,rowLabel(i),0);dispText(valueX,y+(portrait?9:0),value,0);
  }
  dispPush(0);
}

static void renderPinned() {
  dispTarget(1);
  dispClear();
  dispText(2, 28, "PINNED", 1);
  dispText(2, 44, "A -> B", 0);
  dispPush(1);
}

#endif

static void reportPhase0() {
  Serial.printf("memory: free=%u largest=%u min=%u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                (unsigned)ESP.getMinFreeHeap());
  LinkStats st;
  obdStats(st);
  Serial.printf(
      "phase0: conn_int=%u (%.2f ms) status=%u mtu=%u | "
      "service gap p50=%luus max=%luus n=%lu | "
      "req/s=%.1f values/s=%.0f screen=%u%% | "
      "lat p50=%ums max=%ums | reqs=%lu replies=%lu t/o=%lu trunc=%lu err=%lu\n",
      (unsigned)Link::grantedIntervalRaw(), Link::grantedIntervalMs(),
      (unsigned)Link::lastConnParamStatus(), (unsigned)Link::negotiatedMtu(),
      (unsigned long)carLink.serviceGapP50Micros(),
      (unsigned long)carLink.serviceGapMaxMicros(),
      (unsigned long)carLink.serviceCount(), st.reqPerS, st.valuesPerS,
      (unsigned)(obdScreenShare() * 100 + 0.5f), (unsigned)st.latencyP50Ms,
      (unsigned)st.latencyMaxMs, (unsigned long)st.requests,
      (unsigned long)st.replies, (unsigned long)st.timeouts,
      (unsigned long)st.truncated, (unsigned long)st.adapterErrors);
#if !AUDOBD_TOUCH
  Serial.printf("display: panelA=%luus panelB=%luus\n",(unsigned long)dispLastPushMicros(0),(unsigned long)dispLastPushMicros(1));
  Serial.printf("display: busErrors A=%lu B=%lu\n",(unsigned long)dispBusErrors(0),(unsigned long)dispBusErrors(1));
#endif
  Serial.printf("display: work=%luus max=%luus skipped=%lu\n",(unsigned long)frameWorkUs,
                (unsigned long)frameWorkMaxUs,(unsigned long)displayCadence.skipped());
  // Phone link state every 5 s. "the encoder does nothing" taught the lesson:
  // a symptom with no counter behind it is a guess, not a diagnosis.
  Serial.printf("phone: %s connects=%lu drops=%lu writes=%lu reqs=%lu "
                "frames=%lu dropped=%lu loopStackFree=%u obdStackFree=%lu stateMax=%u oversize=%lu txWaits=%lu txBusy=%lu txResent=%lu txGiveUps=%lu heap=%u heapMin=%u largest=%u stateTree=%lu\n",
                phoneConnected() ? "CONNECTED" : phoneVisible() ? "visible" : "HIDDEN",
                (unsigned long)phoneConnectCount(),
                (unsigned long)phoneDropCount(),
                (unsigned long)phoneWritesSeen(),
                (unsigned long)phoneRequestsHandled(),
                (unsigned long)phoneFramesSent(),
                (unsigned long)phoneFramesDropped(),
                (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                (unsigned long)obdStackFree(),
                (unsigned)phoneStateBytesMax(), (unsigned long)phoneOversizeReplies(),
                (unsigned long)phoneTxWaits(), (unsigned long)phoneTxBusy(),
                (unsigned long)phoneTxResent(), (unsigned long)phoneTxGiveUps(),
                // The 2026-09-29 Bluetooth assert (host_recv_pkt_cb) was the stack
                // failing to allocate an inbound packet; heapMin is the low-water mark.
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                (unsigned)ESP.getMaxAllocHeap(), (unsigned long)phoneStateTreeMax());
#if AUDOBD_TOUCH
  Serial.printf("signal: adapter=%d dBm crashes=%lu drops=%lu reason=%u failedBytes=%lu previousFailed=%lu\n",
                Link::signal(),(unsigned long)bootCrashes(),(unsigned long)Link::drops(),
                (unsigned)Link::dropReason(),(unsigned long)bootFailedBytes(),(unsigned long)bootPrevious().failedBytes);
  Serial.printf("ui: page=%s night=%d cells=%lu overflow=%d brightness=%u\n",touchUiPage(),touchNight(),(unsigned long)cellsSent,gfxOverflow(),screenConfig().brightness);
  cellsSent=0;frameWorkMaxUs=0;
#else
  Serial.printf("ui: A=%s/%s  B=%s/%s  edges=%lu detents=%lu%s\n",
                screenPageLabel(0), VIEWS[screenConfig().panels[0].view].label,
                screenPageLabel(1), VIEWS[screenConfig().panels[1].view].label,
                (unsigned long)inputEdgeCount(),
                (unsigned long)inputDetentCount(),
                screenSettingsOpen() ? "  [settings]" : "");
#if AUDOBD_TRI
  Serial.printf("ui: C=%s/%s push=%luus errors=%lu\n",screenPageLabel(2),VIEWS[screenConfig().panels[2].view].label,
                (unsigned long)dispLastPushMicros(2),(unsigned long)dispBusErrors(2));
#endif
  Serial.printf("input: sw edges=%lu press=%lu double=%lu long=%lu\n",
                (unsigned long)inputSwitchEdges(), (unsigned long)inputPressCount(),
                (unsigned long)inputDoubleCount(), (unsigned long)inputLongCount());
#endif
}

void setup() {
  Serial.begin(115200);
  delay(200);
#if AUDOBD_TOUCH
  updateBoot();
#endif
  bootDiagnosticsBegin();bootMainStage(1);
  Serial.printf("reset: reason=%u heap=%u minimum=%u largest=%u\n",
                (unsigned)esp_reset_reason(), (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  Serial.printf("\n%s screens=%u encoder=%u\n",GAUGE_NAME,GAUGE_SCREEN_COUNT,GAUGE_HAS_ENCODER);
  Serial.printf("release=%s design=%s firmwareSource=%s\n",
                AUDOBD_RELEASE_VERSION,AUDOBD_RELEASE_DESIGN,AUDOBD_FIRMWARE_SOURCE);
  Serial.printf("signals=%u presets=%u batches=%u views=%u\n",
                (unsigned)SIG_COUNT, (unsigned)PRESET_COUNT,
                (unsigned)BATCH_COUNT, (unsigned)VIEW_COUNT);

  store.begin();
#if AUDOBD_TOUCH
  // Update mode never samples or draws traces. Keep that contiguous memory
  // available when Bluedroid starts and the phone rediscovers the service.
  if (!updateMode()) {
    const uint32_t before=ESP.getFreeHeap();
    viewsBegin();
    Serial.printf("touch: graph memory=%u\n",unsigned(before-ESP.getFreeHeap()));
  }
  panelBegin();
#else
  viewsBegin();
  dispBegin();
  if(GAUGE_HAS_ENCODER)inputBegin();
#endif

  // Everything about the car link now lives on core 0 and is never touched
  // from here again.
  screensBegin();
#if AUDOBD_TOUCH
  clipBegin();
  touchUiBegin();
  panelTouchCal(touchUiCal(),touchUiHoldMs());
#else
  standbyFeedBegin();
#endif
#if AUDOBD_TOUCH
  if (updateMode()) {
    // Only the screen and the phone link; see update.h.
    phoneCaptureBegin();
    if (!updateBegin()) return;
    if (!carLink.begin()) {
      Serial.println("update: Bluetooth init failed");
      updateCancel();
    }
    return;
  }
#endif
  previewBegin();
  carlogBegin();
  phoneCaptureBegin(); // boot identity only; no flash mount or recording worker
  if (AUDOBD_LITE) {
    // Lite is a phone-fed display. Initialize Bluetooth for the phone server,
    // but never create an OBD task or connect to the single-client CX.
    if (!carLink.begin()) Serial.println("lite: Bluetooth init failed");
  } else {
    obdSetPollingPriority(screenConfig().polling,screenConfig().revision,screenConfig().logging);
    obdStart(screenConfig().profile);
  }
  startupReplay(millis());

  // Link::begin starts the phone server after installing the shared Bluetooth
  // callbacks. Core 1 services it once setup has completed.
}

#if AUDOBD_TOUCH
// Runs between the 16-pixel strips of a repaint, so a full redraw (35 ms)
// neither misses a tap nor holds up the phone.
static void betweenBands(){panelTouchPoll();bootMainStage(4);phoneServiceTx();bootMainStage(6);}
static void updateLoop(){
  static uint32_t drawn=0;
  bootDiagnosticsTick();panelTouchPoll();phoneTick();
  TouchEvent e;while(panelTouchEvent(e))updateTouch(e);
  const uint32_t now=millis();updateTick(now);
  static uint32_t reported=0;
  if(now-reported>=5000){
    reported=now;
    Serial.printf("update: phone=%d received=%u free=%u min=%u largest=%u failedBytes=%u\n",
                  phoneConnected(),unsigned(updateState().next),unsigned(ESP.getFreeHeap()),
                  unsigned(ESP.getMinFreeHeap()),unsigned(ESP.getMaxAllocHeap()),unsigned(bootFailedBytes()));
  }
  if(now-drawn>=200){drawn=now;updateDraw(now);bootMainStage(6);gfxPaint(panelPush,betweenBands);}
  bootMainStage(4);phoneServiceTx();bootMainStage(0);delay(1);
}
void loop() {
  if(updateMode()){bootMainStage(8);updateLoop();return;}
  bootDiagnosticsTick();bootMainStage(2);
  panelTouchPoll();updateTick(millis());
#if AUDOBD_TOUCH_BENCH
  benchSerial();
#endif
  screensService(millis());
  phoneTick();
  bootMainStage(3);
  const uint32_t now=millis();
  if(displayCadence.due(now)){
    const uint32_t frameStarted=micros();
    TouchEvent e;
    while(panelTouchEvent(e)){touchUiEvent(e,now);panelTouchCal(touchUiCal(),touchUiHoldMs());}
    screenPublishVisible();
    previewTick(now);  // before viewsTick, so history samples the right store
    viewsTick(now);
    carlogTick(now);
    bootMainStage(5);
    touchUiDraw(now);
    bootMainStage(6);
    const int film=clipPaint(panelPush,betweenBands);cellsSent+=film>=0?film:gfxPaint(panelPush,betweenBands);
    bootMainStage(4);phoneServiceTx();
    frameWorkUs=micros()-frameStarted;
    if(frameWorkUs>frameWorkMaxUs)frameWorkMaxUs=frameWorkUs;
  }
  if((uint32_t)(now-lastReport)>=5000){bootMainStage(7);lastReport=now;reportPhase0();Link::pollSignal();}
  bootMainStage(0);
  delay(2);
}
#else
void loop() {
  bootDiagnosticsTick();bootMainStage(2);

  // Polled every pass so a detent is never missed between frames.
  if(GAUGE_HAS_ENCODER)handleInput();
  screensService(millis());
  phoneTick();
  bootMainStage(3);
  // Phone settings can take time. Timestamp the frame after that work, so
  // histories and animations use the current clock rather than an old one.
  const uint32_t now=millis();

  // 25 ms: pushes send only changed regions (dispPush), so a fast
  // reading on screen reaches the glass up to 40 times a second. At 50 ms a
  // new value waited 25 ms on average just for the next frame to start.
  if (displayCadence.due(now)) {
    const uint32_t frameStarted=micros();
    if (!AUDOBD_LITE) {
      screenPublishVisible();
      previewTick(now);  // before viewsTick, so history samples the right store
      viewsTick(now);
      carlogTick(now);
    }

    if (screenSettingsOpen()) {
      renderSettings();
    } else {
      if(!startupRender(0,now))screenRender(0, now);
      dispPush(0);
    }
    phoneServiceTx();

#if AUDOBD_TRI
    for(uint8_t panel=1;panel<GAUGE_SCREEN_COUNT;panel++){
      if(!startupRender(panel,now))screenRender(panel,now);
      dispPush(panel);phoneServiceTx();
    }
#else
    // Both normal-gauge panels retain their existing cadence.
    if(GAUGE_SCREEN_COUNT>1) {
      if (screenPinFlashing(now)) {
        renderPinned();
      } else {
        if(!startupRender(1,now))screenRender(1, now);
        dispPush(1);
      }
    }
    phoneServiceTx();
#endif
    frameWorkUs=micros()-frameStarted;
    if(frameWorkUs>frameWorkMaxUs)frameWorkMaxUs=frameWorkUs;
  }

  if ((uint32_t)(now - lastReport) >= 5000) {
    lastReport = now;
    reportPhase0();
  }

  delay(2);
  bootMainStage(0);
}
#endif
