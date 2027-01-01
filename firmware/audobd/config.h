#pragma once
#include <stdint.h>
#include <string.h>
#include "hardware.h"
#include "signals.inc"
#include "settings.inc"
#include "polling_priority.h"
#include "logging_plan.h"
#include "gauge_signal.h"

// A slot that shows nothing.
#ifndef SLOT_EMPTY
#define SLOT_EMPTY 0xFF
#endif

// How many readings each view shows; 0 for a retired view, which is never
// valid in saved settings. faces.cpp draws the eight that are not retired.
inline uint8_t viewSlots(uint8_t v){
 return v==VIEW_BIG||v==VIEW_TREND||v==VIEW_DIAL||v==VIEW_BAR?1:
        v==VIEW_DUAL||v==VIEW_DUALTREND?2:v==VIEW_QUAD||v==VIEW_PEAKS?4:0;
}

// POD representation persisted atomically as one NVS blob.
struct PanelConfig {
  uint8_t count;
  uint8_t ids[4];
  uint8_t view = VIEW_QUAD;
};
struct GaugeConfigV3 {
  uint32_t schema;
  uint32_t catalogue;
  uint32_t revision;
  uint8_t profile;
  uint8_t units; // 0 metric, 1 US
  uint8_t brightness;
  uint8_t reserved;
  PanelConfig panels[2];
};
struct GaugeConfigV4 : GaugeConfigV3 { GaugeOptionsLegacy options; };
// Schema 5 appends one style per slot. Kept at the END so the schema 3/4
// prefixes stay byte-identical and migrate by copy. Styles are no longer
// drawn (the eight views replaced them); the bytes stay so saved settings
// keep loading.
struct GaugeConfigV5 : GaugeConfigV4 { uint8_t styles[2][4]; };
struct GaugeConfigV6 : GaugeConfigV5 { PollingPriority polling; };
#if AUDOBD_TRI
struct PreviousGaugeConfig {
 uint32_t schema,catalogue,revision;
 uint8_t profile,units,brightness,reserved;
 PanelConfig panels[3];
 GaugeOptions options;
 uint8_t styles[3][4];
 PollingPriority polling;
};
#else
using PreviousGaugeConfig = GaugeConfigV6;
#endif
struct GaugeConfig : PreviousGaugeConfig { LoggingPlan logging; };
constexpr uint32_t GAUGE_CONFIG_SCHEMA=AUDOBD_TRI?9:8;
static_assert(sizeof(GaugeConfig)>sizeof(PreviousGaugeConfig),"recognise old settings by size");
inline uint8_t panelRotation(const GaugeOptions &o,uint8_t panel){
#if AUDOBD_TRI
 if(panel==2)return uint8_t(o.rotationC);
#endif
 return uint8_t(panel==1?o.rotationB:o.rotationA);
}
inline uint8_t panelContent(const GaugeOptions &o,uint8_t panel){
#if AUDOBD_TRI
 if(panel==2)return uint8_t(o.displayC);
#endif
 return uint8_t(panel==1?o.displayB:o.displayA);
}
// The stored blob's size is how a saved schema is recognised at boot.
static_assert(sizeof(GaugeConfig)!=sizeof(GaugeConfigV5)&&sizeof(GaugeConfigV5)!=sizeof(GaugeConfigV4)&&sizeof(GaugeConfigV4)!=sizeof(GaugeConfigV3),
              "settings schemas must differ in size");
inline bool baseConfigValid(const GaugeConfigV3 &c) {
  if (c.schema != 3 || c.catalogue != CATALOGUE_HASH || c.profile >= PRESET_COUNT ||
      c.units > 1 || c.brightness < 8) return false;
  for (const auto &p : c.panels) {
    const uint8_t count=viewSlots(p.view);
    if(!count||p.count!=count)return false;
    // A slot may be blank (the end of a list that does not fill the last
    // page), but not the first: a screen always shows something.
    for (uint8_t i=0;i<p.count;i++) {
      if (i && p.ids[i]==SLOT_EMPTY) continue;
      if (!gaugeSlotEligible(p.ids[i])) return false;
    }
  }
  return true;
}
inline bool stylesValid(const GaugeConfig &c){
 for(const auto &panel:c.styles)for(uint8_t s:panel)if(s>=STYLE_COUNT)return false;
 return true;
}
inline bool configValid(const GaugeConfig &c) {
 if(c.schema!=GAUGE_CONFIG_SCHEMA||c.catalogue!=CATALOGUE_HASH||c.profile>=PRESET_COUNT||c.units>1||c.brightness<8)return false;
 for(const auto &p:c.panels){
  if(!viewSlots(p.view)||p.count!=viewSlots(p.view))return false;
  for(uint8_t i=0;i<p.count;i++)if(!(i&&p.ids[i]==SLOT_EMPTY)&&!gaugeSlotEligible(p.ids[i]))return false;
 }
 if(AUDOBD_TOUCH&&(c.panels[0].view!=VIEW_DUAL||c.panels[1].view!=VIEW_QUAD))return false;
 return optionsValid(c.options)&&stylesValid(c)&&pollingPriorityValid(c.polling)&&c.logging.valid();
}
inline bool migrateConfig(const PreviousGaugeConfig &old,GaugeConfig &out){
 if(old.schema!=(AUDOBD_TRI?7u:6u))return false;
 out={};
 static_cast<PreviousGaugeConfig&>(out)=old;
 out.schema=GAUGE_CONFIG_SCHEMA;
 if(out.catalogue==472126319u)out.catalogue=CATALOGUE_HASH;
 return configValid(out);
}
// Shared Touch fields live in groups of two and four. A layout meant for
// another gauge keeps the readings it names; the rest stay as they were.
inline void fitTouchPanels(GaugeConfig &next,const GaugeConfig &now){
 for(uint8_t i=0;i<2;i++){
  auto &p=next.panels[i];const uint8_t view=i?VIEW_QUAD:VIEW_DUAL,count=viewSlots(view);
  if(p.view==view&&p.count==count)continue;
  for(uint8_t k=p.count<count?p.count:count;k<count;k++)p.ids[k]=now.panels[i].ids[k];
  p.view=view;p.count=count;
 }
}
inline void copyLegacyBase(const GaugeConfigV3 &old,GaugeConfig &out){
 out={};out.schema=GAUGE_CONFIG_SCHEMA;out.catalogue=old.catalogue;out.revision=old.revision;
 out.profile=old.profile;out.units=old.units;out.brightness=old.brightness;out.reserved=old.reserved;
 out.panels[0]=old.panels[0];out.panels[1]=old.panels[1];
 out.options=defaultOptions();out.polling=defaultPollingPriority();
#if AUDOBD_TRI
 out.panels[2]={4,{SIG_INTAKE_AIR_TEMP_B1S1,SIG_COOLANT_TEMP,SLOT_FAN_AVERAGE,SIG_CONTROL_MODULE_VOLTAGE},VIEW_QUAD};
#endif
}
inline bool migrateConfig(const GaugeConfigV3 &old,GaugeConfig &out){
 if(!baseConfigValid(old))return false;
 copyLegacyBase(old,out);
 out.options.tempUnit=old.units;out.options.speedUnit=old.units;out.options.pressureUnit=old.units;return true;
}
inline bool migrateConfig(const GaugeConfigV4 &old,GaugeConfig &out){
 auto base=static_cast<const GaugeConfigV3 &>(old);base.schema=3;
 if(old.schema!=4||!baseConfigValid(base)||!optionsValid(expandLegacyOptions(old.options)))return false;
 copyLegacyBase(base,out);out.options=expandLegacyOptions(old.options);return true;
}
inline bool migrateConfig(const GaugeConfigV5 &old,GaugeConfig &out){
 auto base=static_cast<const GaugeConfigV3 &>(old);base.schema=3;
 if(old.schema!=5||!baseConfigValid(base)||!optionsValid(expandLegacyOptions(old.options)))return false;
 copyLegacyBase(base,out);out.options=expandLegacyOptions(old.options);
 memcpy(out.styles,old.styles,sizeof(old.styles));return stylesValid(out);
}
// Layout names on the wire. "single" is Big; the rest are the view names.
inline const char *layoutName(uint8_t view) {
  return view==VIEW_BIG?"single":view<VIEW_COUNT&&viewSlots(view)?VIEWS[view].name:"quad";
}
inline uint8_t layoutFromName(const char *name) {
  if(!strcmp(name,"single"))return VIEW_BIG;
  for(uint8_t v=0;v<VIEW_COUNT;v++)if(viewSlots(v)&&v!=VIEW_BIG&&!strcmp(VIEWS[v].name,name))return v;
  return VIEW_COUNT;
}
inline GaugeConfig defaultConfig() {
  GaugeConfig c={};
  c.schema=GAUGE_CONFIG_SCHEMA;c.options=defaultOptions();c.polling=defaultPollingPriority();c.catalogue=CATALOGUE_HASH;c.revision=1;c.brightness=180;
  // A starts on the first page of the knob's list; B on the everyday vitals.
  c.panels[0]={4,{KNOB_ORDER[0],KNOB_ORDER[1],KNOB_ORDER[2],KNOB_ORDER[3]}};
  c.panels[1]={4,{SIG_COOLANT_TEMP,SIG_CONTROL_MODULE_VOLTAGE,SIG_INTAKE_AIR_TEMP_B1S1,SIG_VEHICLE_SPEED}};
#if AUDOBD_TOUCH
  c.panels[0]={2,{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SLOT_EMPTY,SLOT_EMPTY},VIEW_DUAL};
  c.panels[1]={4,{SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE},VIEW_QUAD};
  c.units=1;c.options.tempUnit=c.options.speedUnit=c.options.pressureUnit=1;
  c.options.shiftOn=c.options.alertsOn=c.options.gaugeStates=1;
#endif
#if AUDOBD_TRI
  c.panels[0]={1,{SIG_ENGINE_SPEED,SLOT_EMPTY,SLOT_EMPTY,SLOT_EMPTY},VIEW_BIG};
  c.panels[1]={2,{SIG_LAMBDA_COMMANDED,SIG_LAMBDA_B1S1,SLOT_EMPTY,SLOT_EMPTY},VIEW_DUALTREND};
  c.panels[2]={4,{SIG_INTAKE_AIR_TEMP_B1S1,SIG_COOLANT_TEMP,SLOT_FAN_AVERAGE,SIG_CONTROL_MODULE_VOLTAGE},VIEW_QUAD};
#endif
  return c;
}
const GaugeConfig &screenConfig();
bool screenApplyConfig(const GaugeConfig &candidate);
void screenRender(uint8_t panel,uint32_t now);
// What screenRender draws, into the current target without clearing it, so
// the startup handoff can wipe the gauges in under a clip window.
void screenDraw(uint8_t panel,uint32_t now);
