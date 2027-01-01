#include "screens.h"
#include "config.h"
#include "disp.h"
#include "faces.h"
#include "obd.h"
#include "store.h"
#include "preview.h"
#include "phone.h"
#include "views.h"
#include "startup.h"
#include "display_rules.h"
#include "navigation.h"
#include "link.h"
#include "standby_feed.h"
#if AUDOBD_TOUCH
#include "touch_ui.h"
#else
#include <U8g2lib.h>
#endif
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

namespace {
GaugeConfig cfg=defaultConfig();
DataOrder order=defaultDataOrder();
bool settingsOpen=false;
uint8_t settingsRow=0;
uint32_t pinFlashUntil=0;
// View mode ends by itself after a quiet spell, so a gauge left in it does
// not turn the next detent into a view change the driver did not expect.
const uint32_t VIEW_MODE_MS=6000;
uint32_t viewModeUntil=0;
bool viewMode=false;
// The page position shows along the bottom for a moment after each detent.
uint32_t stepShownUntil=0;
Preferences preferences;
// Knob navigation is saved once the knob has been still this long. Every
// detent used to write the settings blob and read it back, and a flash write
// stalls both cores -- the OBD task included -- so spinning the knob paused
// the car link once per click. Power lost inside the window only forgets
// which page A was on.
const uint32_t KNOB_SAVE_QUIET_MS=2000;
bool savePending=false;
uint32_t saveDueAt=0;
bool persist(const GaugeConfig &c){
  if(preferences.putBytes(GAUGE_CONFIG_KEY,&c,sizeof(c))!=sizeof(c))return false;
  GaugeConfig verify={};
  return preferences.getBytes(GAUGE_CONFIG_KEY,&verify,sizeof(verify))==sizeof(verify)&&
         !memcmp(&c,&verify,sizeof(c));
}
bool commitConfig(const GaugeConfig &candidate,bool deferSave);
// Wall clock. Set by the phone on every connect (/api/time), or by applying
// clock settings. Not persisted: the gauge loses power with the car, so a
// saved time plus uptime was wrong after every restart.
int32_t clockSecond=-1;
uint32_t clockSyncAt=0;
// The phone's local date at that moment: days since 1970 and its short name.
int32_t clockDay=-1;
char clockDayName[10]="";
uint32_t relayAt=0;
PanelConfig relayPanel={4,{SIG_CHARGE_AIR_TEMP_B1S1,SIG_COOLANT_TEMP,SIG_OIL_TEMP,SIG_ATF_TEMP},VIEW_QUAD};
uint32_t ageLimit(uint8_t id) {
  if(id==SIG_BARO_PRESSURE||id==SLOT_FAN_AVERAGE)return 12000;
  if(id>=SIG_COUNT)return 5000;
  const uint8_t tier=SIGNALS[id].screenTier;
  return tier==T_FAST?5000:tier==T_MEDIUM?7000:tier==T_SLOW?12000:30000;
}
uint32_t relayAgeLimit(uint8_t id){
 if(id>=SIG_COUNT)return 1000;
 const uint8_t tier=SIGNALS[id].screenTier;
 return tier==T_FAST?1000:tier==T_MEDIUM?3500:12000;
}
// Panel A shows `page` of the list in its current view.
bool showPage(uint8_t page){
  GaugeConfig next=cfg;auto &p=next.panels[0];
  navFill(order,page,p.count,p.ids);
  return commitConfig(next,true);
}
}
const GaugeConfig &screenConfig(){return cfg;}
uint32_t screenAgeLimit(uint8_t id){return ageLimit(id);}
bool screenRelaySample(uint8_t id,float value,uint8_t quality,uint32_t ageMs){
 if(!AUDOBD_LITE||quality>NEVER_SAMPLED||ageMs>30000||!isfinite(value))return false;
 bool allowed=false;
 const auto &p=relayPanel;
 for(uint8_t i=0;i<p.count;i++)if(p.ids[i]==id)allowed=true;
 if(!allowed)return false;
 const uint32_t now=millis();
 store.set(id,value,quality,now-ageMs,now-ageMs);
 if(quality==VALID&&ageMs<=relayAgeLimit(id))relayAt=now;
 return true;
}
bool screenRelaySetPanel(const PanelConfig &panel){
 if(!AUDOBD_LITE||panel.count!=viewSlots(panel.view)||panel.view==VIEW_PEAKS)return false;
 for(uint8_t i=0;i<panel.count;i++){
  const uint8_t id=panel.ids[i];
  if(i&&id==SLOT_EMPTY)continue;
  if(id>=SIG_COUNT||!SIGNALS[id].gaugeOk)return false;
 }
 relayPanel=panel;
 relayAt=0;
 return true;
}
bool screenRelayActive(uint32_t nowMs){
 return AUDOBD_LITE&&phoneConnected()&&relayAt&&sampleAge(nowMs,relayAt)<=5000;
}
void screenRelayReset(){if(AUDOBD_LITE)relayAt=0;}
void screenSetClock(uint32_t secondOfDay){clockSecond=(int32_t)(secondOfDay%86400);clockSyncAt=millis();}
void screenSetDate(int32_t day,const char *name){clockDay=day;snprintf(clockDayName,sizeof(clockDayName),"%s",name?name:"");}
// Midnight while the gauge runs moves the day on; the name is then unknown.
int32_t screenDay(){
 if(clockDay<0||clockSecond<0)return -1;
 return clockDay+(int32_t)(((uint32_t)clockSecond+(millis()-clockSyncAt)/1000)/86400);
}
const char *screenDayName(){return screenDay()==clockDay?clockDayName:"";}
bool screenClockText(char *out,size_t n){
 if(clockSecond<0)return false;
 const uint32_t minutes=((uint32_t)clockSecond+(millis()-clockSyncAt)/1000)/60%1440;
 snprintf(out,n,"%u:%02u",(unsigned)(minutes/60),(unsigned)(minutes%60));return true;
}
void screenPublishVisible(){
  uint8_t ids[GAUGE_VISIBLE_CAPACITY];uint8_t count=0;
#if AUDOBD_TOUCH
  count=touchUiVisible(ids,GAUGE_VISIBLE_CAPACITY);
#else
  auto add=[&](uint8_t id){
    if(id>=SIG_COUNT)return;
    for(uint8_t j=0;j<count;j++)if(ids[j]==id)return;
    if(count<GAUGE_VISIBLE_CAPACITY)ids[count++]=id;
  };
  for(uint8_t panel=0;panel<GAUGE_SCREEN_COUNT;panel++){
    if(panel==0&&settingsOpen)continue;
    if(panelContent(cfg.options,panel)!=0)continue;
    const auto &p=cfg.panels[panel];
    if(p.view==VIEW_PEAKS)continue;
    for(uint8_t i=0;i<p.count;i++){
      const uint8_t id=p.ids[i];
      if(AUDOBD_TRI&&id==SLOT_FAN_AVERAGE){add(SIG_FAN_1_ACTIVATION);add(SIG_FAN_2_ACTIVATION);}
      else add(id);
    }
  }
#endif
  obdSetGlassVisible(ids,count);
}
namespace {
bool commitConfig(const GaugeConfig &candidate,bool deferSave) {
  GaugeConfig next=candidate;if(AUDOBD_TOUCH)fitTouchPanels(next,cfg);
  if(!configValid(next))return false;
  next.revision=cfg.revision+1;
  if(deferSave){savePending=true;saveDueAt=millis()+KNOB_SAVE_QUIET_MS;}
  else if(!persist(next))return false;
  else savePending=false;  // the saved blob now includes any knob change
  const bool captureChanged=cfg.profile!=next.profile;
  if(cfg.options.clockHour!=next.options.clockHour||cfg.options.clockMinute!=next.options.clockMinute)
    screenSetClock((uint32_t)(next.options.clockHour*60+next.options.clockMinute)*60);
  cfg=next;
  dispBrightness(cfg.brightness);
  for(uint8_t panel=0;panel<GAUGE_SCREEN_COUNT;panel++)dispRotation(panel,panelRotation(cfg.options,panel));
  if(captureChanged)obdSetPreset(cfg.profile);
  obdSetPollingPriority(cfg.polling,cfg.revision,cfg.logging);
  return true;
}
}
bool screenApplyConfig(const GaugeConfig &candidate){return commitConfig(candidate,false);}
void screensService(uint32_t now){
  if(!savePending||(int32_t)(now-saveDueAt)<0)return;
  if(persist(cfg)){savePending=false;return;}
  saveDueAt=now+KNOB_SAVE_QUIET_MS;
  Serial.println("settings: knob position could not be saved; retrying");
}
void screensBegin() {
  savePending=false;
  if(preferences.begin("audobd",false)){
    GaugeConfig stored={};
    const size_t n=preferences.getBytesLength(GAUGE_CONFIG_KEY);
    if(n==sizeof(stored)&&preferences.getBytes(GAUGE_CONFIG_KEY,&stored,n)==n){
      if(configValid(stored))cfg=stored;
      else if(stored.schema==GAUGE_CONFIG_SCHEMA&&stored.catalogue==472126319u){
        // The previous catalogue's first 45 IDs are unchanged. Migrate only
        // this known fingerprint, then validate every saved display ID.
        stored.catalogue=CATALOGUE_HASH;
        if(configValid(stored)){
          stored.revision++;
          cfg=stored;preferences.putBytes(GAUGE_CONFIG_KEY,&cfg,sizeof(cfg));
          Serial.println("settings: migrated known 2026-09 catalogue; display layout retained");
        }
      }
    }
    // Leave the old blob intact until the first save, including on rollback.
    else if(n==sizeof(PreviousGaugeConfig)){
      PreviousGaugeConfig old={};
      if(preferences.getBytes(GAUGE_CONFIG_KEY,&old,n)==n&&migrateConfig(old,stored))cfg=stored;
    }
    // Tri reads only its own `tri-config` key and starts from its approved
    // defaults; it never adopts a Pro's schema-6 `config` blob.
    else if(n==sizeof(GaugeConfigV5)){
      GaugeConfigV5 old={};
      if(preferences.getBytes(GAUGE_CONFIG_KEY,&old,n)==n){
        if(old.catalogue==472126319u)old.catalogue=CATALOGUE_HASH;
      }
      if(migrateConfig(old,stored)){
        cfg=stored;preferences.putBytes(GAUGE_CONFIG_KEY,&cfg,sizeof(cfg));
        Serial.println("settings: migrated schema 5; saved layout retained");
      }
    }
    else if(n==sizeof(GaugeConfigV4)){
      GaugeConfigV4 old={};
      if(preferences.getBytes(GAUGE_CONFIG_KEY,&old,n)==n){
        if(old.catalogue==472126319u)old.catalogue=CATALOGUE_HASH;
      }
      if(migrateConfig(old,stored)){
        cfg=stored;preferences.putBytes(GAUGE_CONFIG_KEY,&cfg,sizeof(cfg));
        Serial.println("settings: migrated schema 4; saved layout retained");
      }
    }
    else if(n==sizeof(GaugeConfigV3)){
      GaugeConfigV3 old={};
      if(preferences.getBytes(GAUGE_CONFIG_KEY,&old,n)==n){
        if(old.catalogue==472126319u)old.catalogue=CATALOGUE_HASH;
      }
      if(migrateConfig(old,stored)){
        cfg=stored;preferences.putBytes(GAUGE_CONFIG_KEY,&cfg,sizeof(cfg));
        Serial.println("settings: migrated schema 3; saved layout retained");
      }
    }
    // The knob's list: a count and that many ids. Anything else (absent, or
    // saved against another catalogue) falls back to the default order.
    DataOrder saved={};
    const size_t m=preferences.getBytesLength("order");
    if(m>=2&&m<=sizeof(saved.ids)+1){
      uint8_t raw[sizeof(saved.ids)+1];
      if(preferences.getBytes("order",raw,m)==m&&raw[0]==m-1){
        saved.count=raw[0];memcpy(saved.ids,raw+1,saved.count);
        if(dataOrderValid(saved))order=saved;
      }
    }
  }
  Serial.printf("settings: schema=%lu revision=%lu rotation=%d/%d brightness=%u order=%u\n",(unsigned long)cfg.schema,(unsigned long)cfg.revision,cfg.options.rotationA,cfg.options.rotationB,cfg.brightness,(unsigned)order.count);
  dispBrightness(cfg.brightness);
  for(uint8_t panel=0;panel<GAUGE_SCREEN_COUNT;panel++)dispRotation(panel,panelRotation(cfg.options,panel));
}
const DataOrder &screenDataOrder(){return order;}
bool screenSetDataOrder(const DataOrder &next){
  if(!dataOrderValid(next))return false;
  uint8_t raw[sizeof(next.ids)+1];raw[0]=next.count;memcpy(raw+1,next.ids,next.count);
  if(preferences.putBytes("order",raw,next.count+1)!=(size_t)next.count+1)return false;
  order=next;
  return true;
}
void screenStep(int8_t direction){
  const auto &p=cfg.panels[0];
  if(showPage(navStep(order,p.ids,p.count,direction>=0)))stepShownUntil=millis()+1500;
}
#if !AUDOBD_TOUCH
void screenCycleView(int8_t direction){
  uint8_t at=0;
  for(uint8_t i=0;i<FACE_VIEW_COUNT;i++)if(FACE_VIEWS[i]==cfg.panels[0].view)at=i;
  at=(uint8_t)((at+FACE_VIEW_COUNT+(direction>=0?1:-1))%FACE_VIEW_COUNT);
  GaugeConfig next=cfg;auto &p=next.panels[0];
  const uint8_t view=FACE_VIEWS[at],slots=viewSlots(view);
  // Same number of readings: keep them, even hand-picked ones. Otherwise
  // show the page of the list that holds the current first reading.
  if(slots!=p.count){
    const uint8_t page=navPageOf(order,p.ids,slots);
    navFill(order,page,slots,p.ids);
  }
  p.view=view;p.count=slots;
  commitConfig(next,true);
  viewModeUntil=millis()+VIEW_MODE_MS;
}
#endif
bool screenViewMode(uint32_t now){
  if(viewMode&&(int32_t)(now-viewModeUntil)>=0)viewMode=false;
  return viewMode;
}
void screenSetViewMode(bool on,uint32_t now){viewMode=on;viewModeUntil=now+VIEW_MODE_MS;}
void screenPin(){GaugeConfig next=cfg;next.panels[1]=cfg.panels[0];memcpy(next.styles[1],cfg.styles[0],sizeof(next.styles[1]));if(screenApplyConfig(next))pinFlashUntil=millis()+900;}
bool screenPinFlashing(uint32_t now){return (int32_t)(now-pinFlashUntil)<0;}
bool screenSettingsOpen(){return settingsOpen;}
void screenSetSettings(bool open){settingsOpen=open;if(open)viewMode=false;}
uint8_t screenSettingsRow(){return settingsRow;}
void screenSetSettingsRow(uint8_t row){settingsRow=row;}
#if !AUDOBD_TOUCH  // the OLED faces; touch_ui.cpp draws the touch pages
namespace {
bool fresh(uint8_t id,uint32_t now,float &value){
 const char *why;return shownValue(displayStore(),id,now,ageLimit(id),value,why);
}
uint8_t level(uint8_t id,float value){
 const auto &o=cfg.options;
 if(id==SIG_COOLANT_TEMP)return thresholdLevel(value,o.coolantWarn,o.coolantAlarm);
 if(id==SIG_CHARGE_AIR_TEMP_B1S1)return thresholdLevel(value,o.iatWarn,o.iatAlarm);
 if(id==SIG_CONTROL_MODULE_VOLTAGE)return voltageLevel(value,o);
 return 0;
}
bool alertOverlay(uint32_t now){
 const auto &o=cfg.options;if(!o.alertsOn)return false;
 float v=0,ambient=0;const char *label=nullptr;
 if(fresh(SIG_COOLANT_TEMP,now,v)&&level(SIG_COOLANT_TEMP,v)==2)label="COOLANT";
 else if(fresh(SIG_CHARGE_AIR_TEMP_B1S1,now,v)&&level(SIG_CHARGE_AIR_TEMP_B1S1,v)==2)label="CHARGE AIR";
 else if(fresh(SIG_CHARGE_AIR_TEMP_B1S1,now,v)&&fresh(SIG_AMBIENT_TEMP,now,ambient)&&v-ambient>=o.overAlarm)label="HEAT SOAK";
 else if(fresh(SIG_CONTROL_MODULE_VOLTAGE,now,v)&&level(SIG_CONTROL_MODULE_VOLTAGE,v)==2)label="VOLTAGE";
 if(!label)return false;
 dispFrame(1,1,dispW()-2,dispH()-2);
 auto &d=dispCanvas();d.setDrawColor(0);d.drawBox(0,0,dispW(),12);d.setDrawColor(1);
 dispText(2,9,label,0);return true;
}
void shiftOverlay(uint32_t now){
 const auto &o=cfg.options;float rpm=0;if(!o.shiftOn||!fresh(SIG_ENGINE_SPEED,now,rpm))return;
 const float amount=constrain((rpm-(o.shiftRpm-1800))/1800.f,0.f,1.f);
 if(amount<=0)return;const int w=dispW(),h=dispH();const bool at=rpm>=o.shiftRpm,flash=at&&((now/120)&1);
 auto &d=dispCanvas();
 if(o.shiftStyle<=1){for(int i=0;i<12;i++)if(amount*12>=i+1)dispBox(i*w/12,h-4,w/12-1,3);}
 if((o.shiftStyle==1||o.shiftStyle==2)&&flash){d.setDrawColor(2);d.drawBox(0,0,w,h);d.setDrawColor(1);}
 if(o.shiftStyle==3&&at){d.setDrawColor(0);d.drawBox(0,h/2-13,w,22);d.setDrawColor(1);if(!flash)dispText((w-dispTextWidth("SHIFT",1))/2,h/2+3,"SHIFT",1);}
 if(o.shiftStyle==4&&(!at||!flash)){for(int i=0;i<1+(int)(amount*3);i++)dispFrame(i,i,w-2*i,h-2*i);}
 if(o.shiftStyle==5){int n=2+(int)(amount*10);dispBox(w-n-1,1,n,n);}
}
// View mode: the view's name in an inverted strip along the bottom, with
// arrows saying the knob now turns through views.
void viewModeOverlay(){
 const int W=dispW(),H=dispH(),h=13,y=H-h;
 char text[32];uint8_t at=0;
 for(uint8_t i=0;i<FACE_VIEW_COUNT;i++)if(FACE_VIEWS[i]==cfg.panels[0].view)at=i;
 snprintf(text,sizeof(text),"%s  %u/%u",faceName(cfg.panels[0].view),(unsigned)(at+1),(unsigned)FACE_VIEW_COUNT);
 if(dispTextWidth(text,FONT_LABEL)>W-20)snprintf(text,sizeof(text),"%s",faceName(cfg.panels[0].view));
 dispColor(0);dispBox(0,y-1,W,h+1);dispColor(1);
 dispBox(0,y,W,h);dispColor(0);
 dispText((W-dispTextWidth(text,FONT_LABEL))/2,y+10,text,FONT_LABEL);
 dispTriangle(2,y+6,6,y+2,6,y+10);dispTriangle(W-3,y+6,W-7,y+2,W-7,y+10);
 dispColor(1);
}
// Where A's page sits in the list: a short bar along the bottom edge.
void pageOverlay(){
 const auto &p=cfg.panels[0];const uint8_t pages=navPages(order,p.count);
 if(pages<2)return;
 const int W=dispW(),H=dispH(),page=navPageOf(order,p.ids,p.count);
 dispColor(0);dispBox(0,H-4,W,4);dispColor(1);
 for(int x=0;x<W;x+=2)dispPixel(x,H-1);
 dispBox(page*W/pages,H-3,(page+1)*W/pages-page*W/pages,3);
}
}
// "PREVIEW DATA" as an inverted strip along the top every few seconds, and
// "ECU CONNECTED" as an inverted box across the middle when car data arrives.
static bool previewOverlay(uint32_t now){
 bool connected=false;const char *text=previewBanner(now,connected);
 if(!text)return false;
 const int W=dispW(),H=dispH();
 if(connected){
  if(dispTextWidth(text,1)<=W-8){
   const int h=22,y=(H-h)/2;dispBox(2,y,W-4,h);dispColor(0);
   dispText((W-dispTextWidth(text,1))/2,y+16,text,1);dispColor(1);
  }else{  // portrait: two short lines
   const int h=24,y=(H-h)/2;dispBox(2,y,W-4,h);dispColor(0);
   dispText((W-dispTextWidth("ECU",0))/2,y+10,"ECU",0);
   dispText((W-dispTextWidth("CONNECTED",0))/2,y+20,"CONNECTED",0);dispColor(1);
  }
 }else{
  dispBox(0,0,W,11);dispColor(0);dispText((W-dispTextWidth(text,0))/2,8,text,0);dispColor(1);
 }
 return true;
}
void screenRender(uint8_t panel,uint32_t now) {
  dispTarget(panel);dispClear();screenDraw(panel,now);
}
void screenDraw(uint8_t panel,uint32_t now) {
  const int W=dispW(),H=dispH();const auto &o=cfg.options;
  const uint8_t content=panelContent(o,panel);
  if(content){
    if(content==6){
      SmartCaptureSnapshot snap={};obdSmartSnapshot(snap);
      const uint8_t index=(now/5000)%CHECK_COUNT;
      const CheckSnapshot &check=snap.checks[index];
      char line[32];
      dispText(2,9,"CHECKS",0);
      snprintf(line,sizeof(line),"%u/%u",(unsigned)(index+1),(unsigned)CHECK_COUNT);
      dispText(W-dispTextWidth(line,0)-2,9,line,0);
      dispLine(1,12,W-2,12);
      dispText(2,24,checkLabel(check.kind),0);
      if(!snap.mode)snprintf(line,sizeof(line),"OFFLINE");
      else if(check.state==CHECK_IN_PROGRESS)
        snprintf(line,sizeof(line),"IN PROGRESS %u/%u",(unsigned)check.acquired,(unsigned)check.required);
      else if(check.state==CHECK_COMPLETE)snprintf(line,sizeof(line),"COMPLETE");
      else if(check.state==CHECK_INTERRUPTED)snprintf(line,sizeof(line),"INTERRUPTED");
      else snprintf(line,sizeof(line),"WAITING FOR CAR");
      dispText(2,37,line,0);
      if(check.lastCompletedMs){
        const uint32_t mins=sampleAge(now,check.lastCompletedMs)/60000;
        if(mins<1)snprintf(line,sizeof(line),"LAST: <1 MIN AGO");
        else snprintf(line,sizeof(line),"LAST: %lu MIN AGO",(unsigned long)mins);
      }else snprintf(line,sizeof(line),"LAST: NONE THIS BOOT");
      dispText(2,51,line,0);
      return;
    }
    if(content==1){
      char text[8]="--:--";const char *caption="PHONE SETS TIME";
      if(clockSecond>=0){
        const uint32_t minutes=((uint32_t)clockSecond+(uint32_t)(now-clockSyncAt)/1000)/60%1440;
        snprintf(text,sizeof(text),"%02u:%02u",(unsigned)(minutes/60),(unsigned)(minutes%60));caption="LOCAL TIME";
      }
      dispShift(o.burnIn,now);dispText((W-dispTextWidth(text,1))/2,H/2,text,1);
      dispText((W-dispTextWidth(caption,0))/2,H/2+14,caption,0);
    }else if(content<5){drawBootScene(content==2?BS_RINGS:content==3?BS_S_BADGE:BS_QUATTRO,255);if(o.burnIn)dispShiftImage(now);}
    if(content<5){if(!alertOverlay(now))shiftOverlay(now);}return;
  }
  dispShift(o.burnIn,now);
  const auto &p=AUDOBD_LITE?relayPanel:cfg.panels[panel];
  const bool choosing=!panel&&screenViewMode(now);
  if(!(AUDOBD_LITE?screenRelayActive(now):obdLinkReady())&&!previewActive()&&p.view!=VIEW_PEAKS&&!choosing){
    // Say WHY there is no data (the status line), then what the gauge and
    // the phone know about the car while it waits. standby_feed.cpp.
    standbyRender(panel,now);return;
  }
  // One FaceSlot per reading: its text, unit, validity and warning level.
  FaceSlot slots[4]={};
  char text[4][18];
  FaceContext ctx={&o,now,{3500,3500,3500,3500}};
  const bool peaks=p.view==VIEW_PEAKS;
  for(uint8_t i=0;i<p.count&&i<4;i++){
    FaceSlot &s=slots[i];s.id=p.ids[i];
    if(s.id==SLOT_EMPTY||!gaugeSlotEligible(s.id)){s.id=SLOT_EMPTY;continue;}
    ctx.maxGap[i]=AUDOBD_LITE?relayAgeLimit(s.id):ageLimit(s.id);
    float value=0,base=0;const char *why="wait";
    bool valid=false;
    if(AUDOBD_TRI&&s.id==SLOT_FAN_AVERAGE){FanAverageReading fan;valid=fanAverageReading(displayStore(),now,fan);value=fan.value;}
    else valid=gaugeValue(displayStore(),s.id,now,ctx.maxGap[i],value,why);
    uint8_t warning=valid?level(s.id,value):0;float ambient=0;
    if(valid&&s.id==SIG_CHARGE_AIR_TEMP_B1S1&&fresh(SIG_AMBIENT_TEMP,now,ambient))
      warning=max(warning,thresholdLevel(value-ambient,o.overWarn,o.overAlarm));
    const uint8_t shown=gaugeScaleId(peaks?peakDisplayId(s.id):s.id);
    if(peaks){valid=viewPeak(s.id,value);warning=0;if(!valid)why="none";}
    const char *unit=SIGNALS[shown].unit;
    valid=valid&&displayBase(displayStore(),shown,value,base,why,now,ageLimit(SIG_BARO_PRESSURE));
    if(valid)formatBase(shown,base,o,text[i],sizeof(text[i]),unit);
    else snprintf(text[i],sizeof(text[i]),"%s",why);
    s.label=AUDOBD_TRI&&s.id==SLOT_FAN_AVERAGE?"FAN AVG":peaks?peakShortLabel(s.id):SIGNALS[s.id].shortLabel;
    s.unit=unit;s.text=text[i];s.valid=valid;s.numeric=SIG_DISPLAY[shown].kind!=DK_ENUM;
    s.base=base;s.warning=warning;
  }
  drawFace(p.view,slots,p.count,ctx);
  if(choosing){viewModeOverlay();return;}
  if(!panel&&(int32_t)(now-stepShownUntil)<0)pageOverlay();
  if(previewOverlay(now))return;
  if(previewActive())shiftOverlay(now);
  else if(!alertOverlay(now))shiftOverlay(now);
}
#endif

const char *screenPageLabel(uint8_t panel){
 const auto &p=cfg.panels[panel];
 const uint8_t page=navPageOf(order,p.ids,p.count);
 if(!navIsPage(order,p.ids,p.count,page))return "custom";
 static char label[GAUGE_CONFIG_PANEL_COUNT][12];
 char *out=label[panel];
 snprintf(out,12,"%u/%u",(unsigned)(page+1),(unsigned)navPages(order,p.count));
 return out;
}
