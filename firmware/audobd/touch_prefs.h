// The Touch's own choices, saved on the gauge apart from the settings all
// gauges share. Pure and host-testable: no Arduino.
#pragma once
#include <stdint.h>
#include <string.h>
#include "touch_input.h"
#include "touch_intro.h"

enum Face:uint8_t{FACE_CLASSIC,FACE_TWIN,FACE_SPOTLIGHT,FACE_STRIPS,FACE_CORNERS,FACE_DIAL,FACE_DUO,FACE_GRID,FACE_LIST,FACES};
inline constexpr const char *FACE_NAME[FACES]={"Classic","Twin","Spotlight","Strips","Corners","Dial","Duo","Grid","List"};

// First Touch firmware, record "touch-ui". Left in place, so going back to it
// keeps its calibration.
struct TouchPrefsV1{uint8_t version,night,intro,spare;TouchCal cal;};
// The record "touch-ui2", kept for the same reason.
struct TouchPrefsV2{
 uint8_t version,night,intro,start,accent,hold,lock,graph,max60,quiet,back,reach,warm,face,dayLight,nightLight,haveMine,mineFace,mine[6];
 TouchCal cal;
};
struct TouchPrefs{                         // record "touch-ui3"
 uint8_t version,night,intro,start;      // start: page after power-up, 0-3
 uint8_t accent,hold,lock,graph;         // hold: 0.5, 0.8, 1.2 s; graph: 15, 30, 60 s
 uint8_t max60,quiet,back,reach;         // back: Off, 15, 30, 60 s; reach: 1 = Mark on the left
 uint8_t warm,face,dayLight,nightLight;  // lights: backlight level, 0 = not chosen yet
 uint8_t haveMine,mineFace,mine[6];      // the owner's layout, kept when a preset replaces it
 uint8_t full,spare;                     // full screen after: Off, 10, 20, 30 s
 uint16_t bars;                          // styles with the RPM bar, a bit each
 TouchCal cal;
};
static_assert(FACES<=16,"one bit each");
inline TouchPrefs touchDefaults(){
 TouchPrefs p={};p.version=3;p.graph=2;p.max60=1;p.full=1;p.bars=1<<FACE_CLASSIC;p.cal=TOUCH_CAL;return p;
}
inline bool touchPrefsValid(const TouchPrefs &p){
 return p.version==3&&p.night<=1&&p.intro<INTRO_COUNT&&p.start<=3&&p.accent<=3&&p.hold<=2&&p.lock<=1&&p.graph<=2&&
  p.max60<=1&&p.quiet<=1&&p.back<=3&&p.reach<=1&&p.warm<=1&&p.face<FACES&&p.mineFace<FACES&&p.haveMine<=1&&p.full<=3&&p.bars<1u<<FACES&&touchCalValid(p.cal);
}
inline bool touchPrefsFrom(const TouchPrefsV1 &old,TouchPrefs &p){
 if(old.version!=1||old.night>1||old.intro>=INTRO_COUNT||!touchCalValid(old.cal))return false;
 p=touchDefaults();p.night=old.night;p.intro=old.intro;p.cal=old.cal;return true;
}
inline bool touchPrefsFrom(const TouchPrefsV2 &o,TouchPrefs &p){
 if(o.version!=2)return false;
 p=touchDefaults();p.night=o.night;p.intro=o.intro;p.start=o.start;p.accent=o.accent;p.hold=o.hold;p.lock=o.lock;p.graph=o.graph;
 p.max60=o.max60;p.quiet=o.quiet;p.back=o.back;p.reach=o.reach;p.warm=o.warm;p.face=o.face;p.dayLight=o.dayLight;p.nightLight=o.nightLight;
 p.haveMine=o.haveMine;p.mineFace=o.mineFace;memcpy(p.mine,o.mine,6);p.cal=o.cal;return touchPrefsValid(p);
}
inline uint16_t touchHoldMs(uint8_t hold){return hold==2?1200:hold==1?800:500;}
inline uint32_t touchFullMs(uint8_t full){return full*10000u;}   // 0: never
inline float touchGraphSeconds(uint8_t graph){return graph==0?15.f:graph==1?30.f:60.f;}
