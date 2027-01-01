// Views opened from the pages: settings, layouts, and the tools you drag on.
// Included by touch_ui.cpp inside its namespace; not a header of its own.

// ---- choices
uint8_t faceNow(){return prefs.face<FACES?prefs.face:uint8_t(FACE_CLASSIC);}
constexpr uint8_t LIGHTS[4]={40,100,180,255};
int lightStep(){const int b=cfg().brightness;return b<70?0:b<140?1:b<220?2:3;}
uint8_t *prefOf(uint8_t s,uint8_t &count){
 switch(s){
  case S_ACCENT:count=4;return &prefs.accent;case S_MAX60:count=2;return &prefs.max60;case S_QUIET:count=2;return &prefs.quiet;
  case S_HOLD:count=3;return &prefs.hold;case S_LOCK:count=2;return &prefs.lock;case S_BACK:count=4;return &prefs.back;
  case S_REACH:count=2;return &prefs.reach;case S_GRAPH:count=3;return &prefs.graph;case S_START:count=4;return &prefs.start;
  case S_WARM:count=2;return &prefs.warm;case S_FACE:count=FACES;return &prefs.face;case S_FULL:count=4;return &prefs.full;default:count=0;return nullptr;
 }
}
int settingGet(uint8_t s){
 const auto &o=opt();uint8_t n;if(const uint8_t *p=prefOf(s,n))return *p;
 switch(s){
  case S_ALL:return o.tempUnit&&o.speedUnit&&o.pressureUnit==1?0:!o.tempUnit&&!o.speedUnit&&o.pressureUnit==2?1:-1;
  case S_TEMP:return o.tempUnit;case S_SPEED:return o.speedUnit;case S_PRESS:return o.pressureUnit;
  case S_NIGHT:return prefs.night;case S_BRIGHT:return lightStep();case S_INTRO:return prefs.intro;
  case S_SHIFT:return o.shiftOn;case S_SHIFTLOOK:return o.shiftStyle==4?1:o.shiftStyle==0?2:0;case S_ALERTS:return o.alertsOn;
  case S_SIM:return previewEnabled();case S_SCENE:return previewByHand()||previewReplaying()?-1:previewScene();case S_HAND:return previewByHand();
  case S_BAR:return prefs.bars>>faceNow()&1;
  default:return -1;
 }
}
// Night and day each keep their own backlight level. The level in use is the
// shared setting, so the phone's slider changes only the active one.
void keepLight(){
 uint8_t &mine=prefs.night?prefs.nightLight:prefs.dayLight,&other=prefs.night?prefs.dayLight:prefs.nightLight;
 if(mine==cfg().brightness)return;
 mine=cfg().brightness;if(!other)other=mine;savePrefs();
}
bool setNight(bool on){
 if(bool(prefs.night)==on)return true;
 prefs.night=on;if(!savePrefs()){prefs.night=!on;return false;}
 const uint8_t light=on?prefs.nightLight:prefs.dayLight;
 if(light&&light!=cfg().brightness){GaugeConfig next=cfg();next.brightness=light;saveWith(next);}
 return true;
}
bool settingSet(uint8_t s,int v){
 if(v<0)return false;
#if AUDOBD_MONITOR
 if(prefs.lock&&(s==S_FACE||s==S_BAR||s==S_QUIET)){say("Layout locked");return false;}
#endif
 uint8_t n;if(uint8_t *p=prefOf(s,n)){
  if(v>=n)return false;if(*p==v)return true;
  const uint8_t was=*p;*p=uint8_t(v);if(savePrefs())return true;*p=was;return false;
 }
 GaugeConfig next=cfg();auto &o=next.options;
 switch(s){
  case S_ALL:if(v>1)return false;next.units=!v;o.tempUnit=o.speedUnit=!v;o.pressureUnit=v?2:1;break;
  case S_TEMP:o.tempUnit=int16_t(v);break;case S_SPEED:o.speedUnit=int16_t(v);break;case S_PRESS:o.pressureUnit=int16_t(v);break;
  case S_BRIGHT:if(v>3)return false;next.brightness=LIGHTS[v];break;
  case S_SHIFT:o.shiftOn=int16_t(v);break;case S_SHIFTLOOK:o.shiftStyle=v==1?4:v==2?0:3;break;case S_ALERTS:o.alertsOn=int16_t(v);break;
  case S_NIGHT:return v<=1&&setNight(v);
  case S_BAR:{
   if(v>1)return false;const uint16_t was=prefs.bars,bit=uint16_t(1u<<faceNow());prefs.bars=uint16_t(v?was|bit:was&~bit);
   if(prefs.bars==was||savePrefs())return true;prefs.bars=was;return false;}
  case S_INTRO:return v<INTRO_COUNT&&touchSetIntro(uint8_t(v));
  case S_SIM:
   if(bool(v)==previewEnabled())return true;
   if(previewSetEnabled(v)){home();if(v){page=PG_DRIVE;handsOff=true;warmStep=0;}return true;}
   say(obdLinkReady()?"Car is connected":"Out of memory. Restart the gauge.");return false;
  case S_SCENE:if(!previewSetScene(uint8_t(v)))return false;handsOff=true;warmStep=0;return true;
  case S_HAND:if(!previewEnabled()&&v&&!settingSet(S_SIM,1))return false;previewSetByHand(v);return true;
  default:return false;
 }
 return saveWith(next);
}
// One line of choices: every choice shown, the active one underlined.
void choices(float y,float h,const char *name,uint8_t set,const char *const *names,uint8_t n,uint8_t first=0,float x0=104){
 rule(8,y,304);if(name)gfxText(name,8,y+h/2+5,B15,P->ink,AL_LEFT,x0-14);
 const float w=(316-x0)/n;const int now=settingGet(set);
 for(uint8_t i=0;i<n;i++){
  const bool on=now==first+i;const uint8_t f=on?B15:T15;const float c=x0+w*(i+.5f);
  float tw=gfxWidth(names[i],f);if(tw>w-4)tw=w-4;
  gfxText(names[i],c-tw/2,y+h/2+5,f,on?P->ink:P->mute,AL_LEFT,w-4);if(on)gfxRect(c-tw/2,y+h/2+10,tw,2,P->acc);
  zone(x0+w*i,y,w,h,A_SET,uint8_t(set<<3|(first+i)));
 }
}
constexpr const char *OFF_ON[2]={"Off","On"};
struct Item{const char *n,*v;uint8_t act,arg;bool warn;};
void grid(const Item *L,int count,float y0,float h){
 post(160,y0,h*((count+1)/2));
 for(int i=0;i<count;i++){
  const int rows=(count+1)/2;const float x=i>=rows?160:0,y=y0+i%rows*h;rule(x+8,y,144);
  gfxText(L[i].n,x+8,y+h/2-3,B16,P->ink,AL_LEFT,146);gfxText(L[i].v,x+8,y+h/2+14,T14,L[i].warn?P->warn:P->mute,AL_LEFT,146);
  zone(x,y,160,h,L[i].act,L[i].arg);
 }
}

// ---- layouts
struct Preset{const char *name;uint8_t ids[6];};
constexpr Preset PRESET[]={
 {"Everyday",{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE}},
 {"Warm-up",{SIG_OIL_TEMP,SIG_ATF_TEMP,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_AMBIENT_TEMP,SIG_CONTROL_MODULE_VOLTAGE}},
 {"Boost",{SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_PEDAL_D,SIG_IGNITION_TIMING,SIG_CHARGE_AIR_TEMP_B1S1,SIG_LAMBDA_B1S1}},
 {"Highway",{SIG_VEHICLE_SPEED,SIG_ENGINE_SPEED,SIG_FUEL_LEVEL,SIG_AMBIENT_TEMP,SIG_COOLANT_TEMP,SIG_OIL_TEMP}},
 {"Cooling",{SIG_CHARGE_AIR_TEMP_B1S1,SLOT_OVER,SIG_COOLANT_TEMP,SIG_OIL_TEMP,SIG_ATF_TEMP,SLOT_FAN_AVERAGE}},
 {"Fueling",{SIG_LAMBDA_B1S1,SLOT_MIXTURE,SLOT_TRIM_1,SLOT_TRIM_2,SIG_FUEL_RAIL_PRESSURE,SLOT_RAIL_GAP}},
 {"Trip",{SIG_VEHICLE_SPEED,SLOT_DISTANCE,SLOT_DRIVE_TIME,SLOT_AVERAGE_SPEED,SLOT_CLOCK,SIG_FUEL_LEVEL}}};
constexpr uint8_t MINE=sizeof(PRESET)/sizeof(PRESET[0]);
void slotsNow(uint8_t ids[6]){for(uint8_t i=0;i<6;i++)ids[i]=i<2?cfg().panels[0].ids[i]:cfg().panels[1].ids[i-2];}
int presetNow(){
 uint8_t ids[6];slotsNow(ids);for(int k=0;k<MINE;k++)if(!memcmp(ids,PRESET[k].ids,6))return k;
 return prefs.haveMine&&!memcmp(ids,prefs.mine,6)?MINE:-1;
}
const char *layoutTitle(){const int k=presetNow();return k<0?"Custom":k==MINE?"My layout":PRESET[k].name;}
bool useSlots(const uint8_t ids[6]){
 GaugeConfig next=cfg();for(uint8_t i=0;i<6;i++)(i<2?next.panels[0].ids[i]:next.panels[1].ids[i-2])=ids[i];
 return saveWith(next);
}
void rememberLayout(){slotsNow(undoIds);undoFace=prefs.face;}
void applyLayout(uint8_t k){
 if(k==MINE&&!prefs.haveMine){say("Nothing saved here yet");return;}
 rememberLayout();
 // The owner's arrangement is not lost to a preset.
 if(k!=MINE&&presetNow()<0){memcpy(prefs.mine,undoIds,6);prefs.mineFace=prefs.face;prefs.haveMine=1;savePrefs();}
 if(!useSlots(k==MINE?prefs.mine:PRESET[k].ids))return;
 if(k==MINE&&prefs.face!=prefs.mineFace){prefs.face=prefs.mineFace;savePrefs();}
 char s[40];snprintf(s,sizeof(s),"%s applied",k==MINE?"My layout":PRESET[k].name);say(s,UNDO_LAYOUT);
}
void undoLayout(){
 if(!useSlots(undoIds))return;
 if(prefs.face!=undoFace){prefs.face=undoFace;savePrefs();}
 say("Layout restored");
}
void names(char *out,size_t n,const uint8_t *ids,int from,int to){
 size_t at=0;out[0]=0;
 for(int i=from;i<to&&at+2<n;i++)at+=size_t(snprintf(out+at,n-at,"%s%s",i>from?", ":"",known(ids[i])?nameOf(ids[i]):"empty"));
}
// A small drawing of each Drive page style.
void faceIcon(uint8_t f,float x,float y,uint16_t c){
 switch(f){
  case FACE_CLASSIC:gfxRect(x,y+3,44,1,c);gfxRect(x,y+8,20,9,c);gfxRect(x+24,y+8,20,9,c);for(int i=0;i<4;i++)gfxRect(x+i*12,y+21,8,5,c);break;
  case FACE_TWIN:for(int i=0;i<2;i++)gfxRing(x+10+i*24,y+10,8,1.2f,.75f,c,0,32,160);for(int i=0;i<4;i++)gfxRect(x+i*12,y+22,8,4,c);break;
  case FACE_SPOTLIGHT:gfxRect(x,y+2,30,12,c);gfxLine(x,y+18,x+14,y+17,1,c);gfxLine(x+14,y+17,x+44,y+15,1,c);gfxRect(x,y+22,20,4,c);gfxRect(x+24,y+22,20,4,c);break;
  case FACE_STRIPS:for(int i=0;i<3;i++){const float Y=y+3+i*9;gfxRect(x,Y,9,5,c);gfxLine(x+13,Y+4,x+26,Y+1,1,c);gfxLine(x+26,Y+1,x+44,Y+3,1,c);}break;
  case FACE_CORNERS:for(int i=0;i<4;i++)gfxRect(x+i%2*24,y+2+i/2*13,20,10,c);break;
  case FACE_DIAL:gfxRing(x+13,y+15,11,1.4f,.75f,c,0,32,160);for(int i=0;i<3;i++)gfxRect(x+30,y+3+i*9,14,5,c);break;
  case FACE_DUO:for(int i=0;i<2;i++){gfxRect(x,y+3+i*13,8,3,c);gfxRect(x+14,y+2+i*13,30,10,c);}break;
  case FACE_GRID:for(int i=0;i<6;i++)gfxRect(x+i%3*16,y+2+i/3*13,12,10,c);break;
  default:for(int i=0;i<5;i++){const float Y=y+2+i*5.5f;gfxRect(x,Y,9,2.5f,c);gfxRect(x+13,Y+.7f,20,1,c);gfxRect(x+36,Y,8,2.5f,c);}
 }
}
void layoutView(){
 sub("Drive layout","Edit",A_EDIT);static constexpr const char *TAB[2]={"Style","Readings"};
 for(uint8_t t=0;t<2;t++){const float x=t*160.f;const bool on=layTab==t;gfxText(TAB[t],x+80,55,on?B16:T16,on?P->ink:P->mute,AL_CENTER);if(on)gfxRect(x+8,62,144,2,P->acc);zone(x,36,160,28,A_LAYTAB,t);}
 rule(0,64,320);
 if(layTab){
  const int now=presetNow();post(160,64,176);
  for(uint8_t k=0;k<=MINE;k++){
   const float x=k%2*160.f,y=64+k/2*44.f;const bool none=k==MINE&&!prefs.haveMine;const uint8_t *ids=k==MINE?prefs.mine:PRESET[k].ids;
   if(k>1)rule(x+8,y,144);gfxText(k==MINE?"My layout":PRESET[k].name,x+8,y+19,B16,none?P->mute:P->ink);if(now==k)gfxDisc(x+146,y+13,4,P->acc);
   char s[64];if(none)snprintf(s,sizeof(s),"Empty");else names(s,sizeof(s),ids,0,3);gfxText(s,x+8,y+35,T13,P->mute,AL_LEFT,144);
   zone(x,y,160,44,A_LAYOUT,k);
  }
  return;
 }
 for(uint8_t f=0;f<FACES;f++){
  const float x=f%5*64.f,y=66+f/5*63.f;const bool on=prefs.face==f;faceIcon(f,x+10,y+7,on?P->acc:P->dim);
  gfxText(FACE_NAME[f],x+32,y+50,on?B15:T14,on?P->ink:P->mute,AL_CENTER,62);if(on)gfxRect(x+10,y+56,44,2,P->acc);
  zone(x,y,64,63,A_FACE,f);
 }
 choices(194,46,"RPM bar",S_BAR,OFF_ON,2,0,180);
}

// ---- Drive page styles. slotBox is where each reading sits, for touch and editing.
struct Box{float x,y,w,h;};
// The RPM bar takes the top of the page: numbered in Classic and full screen, slim elsewhere.
float barHeight(){return !(prefs.bars>>faceNow()&1)?0:faceNow()==FACE_CLASSIC||full?42:20;}
bool slotBox(uint8_t f,uint8_t i,Box &b){
 const float T=area.t+barHeight(),B=area.b,H=B-T,s=full?60:49;   // s: the row of four
 switch(f){
  case FACE_CLASSIC:case FACE_TWIN:
   if(i<2)b={i*160.f,T,160,prefs.quiet?H:H-s};else b={(i-2)*79.f+1,B-s,79,s};return i<(prefs.quiet?2:6);
  case FACE_SPOTLIGHT:{const float h=roundf(H*.69f);if(i==0)b={0,T,320,h};else b={(i-1)*160.f,T+h,160,H-h};return i<3;}
  case FACE_STRIPS:b={0,T+i*(H-7)/3,320,(H-7)/3};return i<3;   // the time line below
  case FACE_CORNERS:b={i%2*160.f,T+i/2*H/2,160,H/2};return i<4;
  case FACE_DIAL:if(i==0)b={0,T,196,H};else b={196,T+(i-1)*H/3,124,H/3};return i<4;
  case FACE_DUO:b={0,T+i*H/2,320,H/2};return i<2;
  case FACE_GRID:b={i%3*106.67f,T+i/3*H/2,106.67f,H/2};return i<6;
  default:b={0,T+i*H/6,320,H/6};return i<6;
 }
}
void slotZone(uint8_t i){
 Box b;if(!slotBox(faceNow(),i,b))return;const uint8_t id=slotId(i);
 zone(b.x,b.y,b.w,b.h,known(id)?A_OPEN:A_SWAP,known(id)?id:i,prefs.lock?A_LOCKED:A_SWAP,i);
}
float share(const TouchLabel &l,float v){return clampTo((v-l.lo)/(l.hi-l.lo),0,1);}
// A 270 degree dial: 7:30 to 4:30.
void arc(float x,float y,float r,float half,float a,float b,uint16_t c){
 if(b<a){const float t=a;a=b;b=t;}if(b-a<.004f)return;
 gfxRing(x,y,r,half,(b-a)*.75f,c,0,32,uint8_t(lrintf(160+a*192)));
}
void dial(uint8_t id,Shown v,float x,float y,float r){
 const auto *l=touchLabel(id);if(!l)return;const int lv=level(id,v);const uint16_t c=lv?tone(lv):P->acc;
 arc(x,y,r,1,0,1,P->dim);
 if(banded(l))arc(x,y,r-5,1,share(*l,l->bandLo),share(*l,l->bandHi),P->mute);
 if(id==SIG_ENGINE_SPEED)arc(x,y,r-5,1.2f,share(*l,opt().shiftRpm),1,P->red);
 auto at=[&](float f,float from,float to,float w,uint16_t k){const float t=(.625f+f*.75f)*6.2831853f,s=sinf(t),q=-cosf(t);gfxLine(x+s*from,y+q*from,x+s*to,y+q*to,w,k);};
 if(flat(id))return;
 float lo,hi;if(!review&&touchRange(id,lo,hi))at(share(*l,lowCounts(id)?lo:hi),r-4,r+4,1.4f,P->mute);   // the last minute's highest
 if(!v.ok)return;
 const float zero=l->lo<0&&l->hi>=0&&!banded(l)?share(*l,0):0,f=zero+(share(*l,glide(id,v))-zero)*grown;
 arc(x,y,r,2.6f,zero,f,c);at(f,r-9,r+5,2.6f,P->ink);
}
// Where a reading sits: a marker against its normal band, or a filled bar.
void scaleBar(uint8_t id,Shown v,float x,float y,float w,float h=3){
 const auto *b=touchLabel(id);gfxRect(x,y,w,h,P->line);if(!b||flat(id))return;const int l=level(id,v);const uint16_t c=l?tone(l):P->acc;
 if(banded(b)){gfxRect(x+w*.32f,y,w*.42f,h,P->dim);if(v.ok)gfxRect(x+(w-1)*lane(*b,glide(id,v))*grown-1.5f,y-2,4,h+4,c,1);return;}
 const float zero=b->lo<0?share(*b,0):0;if(zero>0)gfxRect(x+w*zero,y-1,1,h+2,P->mute);
 if(!v.ok)return;const float f=zero+(share(*b,glide(id,v))-zero)*grown;gfxRect(x+w*fminf(f,zero),y,fmaxf(w*fabsf(f-zero),1.5f),h,c);
}
// One of the four small readings along the bottom.
void small(uint8_t i,const Box &b){
 const uint8_t id=slotId(i);const Shown v=get(id);const float x=b.x+7,foot=b.y+b.h;const bool tall=b.h>55;if(i>2)post(b.x,b.y+5,b.h-9);
 gfxText(nameOf(id),x,b.y+(tall?17:14),T13,P->mute,AL_LEFT,66);if(!known(id))return;
 number(id,v,x,foot-13,tall?N30:N24,tone(level(id,v)),AL_LEFT,T12,69);if(!flat(id))scaleBar(id,v,x,foot-8,64);
}
// The largest size, up to `font`, that holds this reading at its longest.
uint8_t fit(uint8_t id,uint8_t font,uint8_t unit,float w){
 if(!known(id)||isWord(id))return font;const Text t=write(id,get(id));const float u=t.unit[0]?gfxWidth(t.unit,unit)+3:0;
 while(font>N20&&widest(id,t.s,font)+u>w)font--;
 return font;
}
// Boxes that belong together: name on top, the number below, its scale under that.
uint8_t cellUnit(const Box &b){return b.w<120?T12:b.h>=100?T16:T14;}
float cellFoot(bool scale){return scale?20:8;}
uint8_t cellFont(uint8_t from,uint8_t to,bool scale){             // one size for all of them
 Box b;uint8_t f=N120;for(uint8_t i=from;i<to;i++){slotBox(faceNow(),i,b);const uint8_t most=fontFor(b.h-24-cellFoot(scale));f=fit(slotId(i),f<most?f:most,cellUnit(b),b.w-14);}
 return f;
}
void cell(uint8_t i,const Box &b,bool scale,uint8_t f){
 const uint8_t id=slotId(i),unit=cellUnit(b);const Shown v=get(id);const float x=b.x+8,w=b.w-14,room=b.h-24-cellFoot(scale);
 gfxText(nameOf(id),x,b.y+17,b.h>90?T16:T14,P->mute,AL_LEFT,w);if(!known(id))return;
 const float cap=isWord(id)?14:capOf(f);number(id,v,x,b.y+24+(room+cap)/2,f,tone(level(id,v)),AL_LEFT,unit,w);
 if(scale&&!flat(id))scaleBar(id,v,x,b.y+b.h-13,w-2,b.h>90?4:3);
}
// The highest of the last minute, at the right of a box's name.
void max60(uint8_t i,float right,float y){
 const uint8_t id=slotId(i);const Shown v=get(id);float lo,hi;if(!prefs.max60||review||!v.ok||flat(id)||!touchRange(id,lo,hi))return;
 char m[40];const bool low=lowCounts(id);snprintf(m,sizeof(m),"60 s %s %s",low?"min":"max",write(id,low?fminf(lo,v.v):fmaxf(hi,v.v)).s);gfxText(m,right,y,T13,P->mute,AL_RIGHT);
}
// A number in the middle of a dial.
void middle(uint8_t id,Shown v,float x,float y,uint8_t font,float w){
 const Text t=write(id,v);if(isWord(id)){gfxText(t.s,x,y,B17,tone(level(id,v)),AL_CENTER,w);return;}
 while(font>N20&&widest(id,t.s,font)>w)font--;
 gfxDigits(t.s,x,y,font,tone(level(id,v)),AL_CENTER);
}
void trace(uint8_t id,int x,float y,int w,float h,float span,uint16_t c,float width,bool fill){
 float lo=INFINITY,hi=-INFINITY;const auto *l=touchLabel(id);if(!l||flat(id))return;
 for(float s=0;s<=span;s+=span/60){const float v=back(id,s);if(!isfinite(v))continue;lo=fminf(lo,v);hi=fmaxf(hi,v);}
 if(lo>hi)return;
 // At least a tenth of the scale, so a steady reading stays a steady line.
 const float room=(l->hi-l->lo)*.1f;if(hi-lo<room){const float m=(lo+hi)/2;lo=m-room/2;hi=m+room/2;}
 history(id,x,y,w,h,span,lo,hi,c,width,fill);
}
uint8_t stripFont(const uint8_t ids[3],float h){uint8_t f=fontFor(h-33);for(uint8_t i=0;i<3;i++)f=fit(ids[i],f,T12,92);return f;}
void stripRow(uint8_t id,float y,float h,float span,uint8_t font){
 const Shown v=get(id);const int l=level(id,v);gfxText(nameOf(id),8,y+15,h>70?T15:T13,P->mute,AL_LEFT,92);if(!known(id))return;
 number(id,v,8,y+h-13-fmaxf(0,h-50)*.25f,font,tone(l),AL_LEFT,T12,92);
 trace(id,108,y+7,204,h-14,span,l?tone(l):P->acc,1.6f,true);
}
// The same scale as rpmScale() in half the height, without its numbers.
void rpmSlim(float y){
 const Shown r=get(SIG_ENGINE_SPEED);const float limit=clampTo(opt().shiftRpm,SHIFT_MIN,SHIFT_MAX);auto X=[](float v){return 8+v/SHIFT_MAX*304;};
 gfxRect(8,y+5,304,6,P->line);gfxRect(X(limit),y+5,312-X(limit),6,P->red);
 for(int v=0;v<=SHIFT_MAX;v+=1000)gfxRect(roundf(X(v)),y+13,1,4,v>=limit?P->red:P->dim);
 if(r.ok){const float x=X(clampTo(glide(SIG_ENGINE_SPEED,r),0,SHIFT_MAX)*grown);gfxRect(8,y+5,x-8,6,r.v>=limit?P->bad:P->acc);gfxRect(x-2.5f,y+2,5,12,BLACK);gfxRect(x-1,y+3,2,10,P->ink);}
}
void drivePage(){
 const uint8_t f=faceNow();const float bh=barHeight(),T=area.t+bh,B=area.b,H=B-T;Box b;
 if(bh>0){if(bh>30)rpmScale(area.t+26);else rpmSlim(area.t);if(!review)zone(0,area.t,320,bh,A_OPEN,SIG_ENGINE_SPEED);}
 switch(f){
  case FACE_CLASSIC:
   post(160,T+8,(prefs.quiet?H:H-(full?60:49))-15);
   for(uint8_t i=0;i<2;i++){slotBox(f,i,b);const bool scale=b.h>100;cell(i,b,scale,cellFont(i,i+1,scale));max60(i,b.x+(i?152:150),b.y+17);}
   if(!prefs.quiet)rule(8,B-(full?60:49)-1,304);
   for(uint8_t i=2;i<6;i++)if(slotBox(f,i,b))small(i,b);
   break;
  case FACE_TWIN:
   for(uint8_t i=0;i<2;i++){
    slotBox(f,i,b);const uint8_t id=slotId(i);const Shown v=get(id);const float x=b.x+80,r=fminf(74,(b.h-15)/2),y=b.y+10+r+(b.h-15-2*r)/2;dial(id,v,x,y,r);
    if(known(id)){middle(id,v,x,y+r*.21f,fontFor(r*.57f),r*1.58f);gfxText(unitOf(id),x,y+r*.21f+(r>60?20:17),r>60?T14:T12,P->mute,AL_CENTER);}
    gfxText(nameOf(id),x,y+r,r>60?T16:T14,P->mute,AL_CENTER);
   }
   if(!prefs.quiet)rule(8,B-(full?60:49),304);
   for(uint8_t i=2;i<6;i++)if(slotBox(f,i,b))small(i,b);
   break;
  case FACE_SPOTLIGHT:{
   slotBox(f,0,b);const uint8_t id=slotId(0);const Shown v=get(id);const int l=level(id,v);gfxText(nameOf(id),8,b.y+15,T14,P->mute);if(!review)gfxText("Last 15 s",312,b.y+15,T12,P->mute,AL_RIGHT);
   const uint8_t n=fit(id,fontFor(b.h-44),T16,300);const float base=b.y+16+capOf(n),top=base+4+capOf(n)*.15f;if(known(id))number(id,v,8,base,n,tone(l),AL_LEFT,T16,300);
   trace(id,8,top,304,b.y+b.h-3-top,15,l?tone(l):P->acc,1.6f,true);rule(8,b.y+b.h,304);
   for(uint8_t i=1;i<3;i++){
    slotBox(f,i,b);const uint8_t k=slotId(i);const Shown u=get(k);const float mid=b.y+b.h/2;if(i>1)post(160,b.y+5,b.h-9);
    gfxText(nameOf(k),b.x+8,mid+5,T14,P->mute,AL_LEFT,58);if(!known(k))continue;const uint8_t s=fontFor(b.h*.45f),p=fit(slotId(1),s,T12,84),q=fit(slotId(2),s,T12,84),n=p<q?p:q;number(k,u,b.x+152,mid+capOf(n)/2,n,tone(level(k,u)),AL_RIGHT,T12,84);
   }
   break;}
  case FACE_STRIPS:{
   const uint8_t ids[3]={slotId(0),slotId(1),slotId(2)};slotBox(f,0,b);const uint8_t n=stripFont(ids,b.h);
   for(uint8_t i=0;i<3;i++){slotBox(f,i,b);if(i)rule(8,b.y,304);stripRow(ids[i],b.y,b.h,15,n);}
   gfxText("15 s ago",108,B-4,T12,P->dim);gfxText("Now",312,B-4,T12,P->dim,AL_RIGHT);break;}
  case FACE_CORNERS:
   post(160,T+6,H-12);rule(8,T+H/2,304);for(uint8_t i=0,n=cellFont(0,4,true);i<4;i++){slotBox(f,i,b);cell(i,b,true,n);}break;
  case FACE_DIAL:{
   slotBox(f,0,b);const uint8_t id=slotId(0);const Shown v=get(id);const float x=98,r=fminf(88,(b.h-14)/2),y=b.y+8+r+(b.h-14-2*r)/2;
   const auto *l=touchLabel(id);const bool rpm=id==SIG_ENGINE_SPEED;
   if(l&&!flat(id))for(int k=0;k<=(rpm?14:10);k++){
    const float t=(.625f+k/(rpm?14.f:10.f)*.75f)*6.2831853f,s=sinf(t),q=-cosf(t);const bool big=k%2==0;const float in=r-(big?15:11);
    gfxLine(x+s*(r-7),y+q*(r-7),x+s*in,y+q*in,big?1.6f:1,big?P->mute:P->dim);
    if(rpm&&big&&r>80){const char n[2]={char('0'+k/2),0};gfxText(n,x+s*(r-23),y+q*(r-23)+4,T12,P->mute,AL_CENTER);}
   }
   dial(id,v,x,y,r);if(known(id)){middle(id,v,x,y+r*.2f,fontFor(r*.52f),r*(rpm&&r>80?1.28f:1.36f));gfxText(unitOf(id),x,y+r*.2f+20,T14,P->mute,AL_CENTER);}
   gfxText(nameOf(id),x,y+r*.94f,r>80?T16:T14,P->mute,AL_CENTER);post(196,T+6,H-12);
   slotBox(f,1,b);const bool scale=b.h>70;const uint8_t n=cellFont(1,4,scale);
   for(uint8_t i=1;i<4;i++){slotBox(f,i,b);if(i>1)rule(204,b.y,108);cell(i,b,scale,n);}
   break;}
  case FACE_DUO:
   rule(8,T+H/2,304);
   for(uint8_t i=0;i<2;i++){
    slotBox(f,i,b);const uint8_t id=slotId(i);const Shown v=get(id);gfxText(nameOf(id),8,b.y+20,T16,P->mute,AL_LEFT,72);if(!known(id))continue;
    float lo,hi;if(prefs.max60&&!review&&v.ok&&!flat(id)&&touchRange(id,lo,hi)){const bool low=lowCounts(id);gfxText(low?"60 s min":"60 s max",8,b.y+37,T12,P->mute);gfxDigits(write(id,low?fminf(lo,v.v):fmaxf(hi,v.v)).s,8,b.y+56,N20,P->ink);}
    const float room=b.h-24;uint8_t n=fontFor(room);for(uint8_t k=0;k<2;k++)n=fit(slotId(k),n,T16,226);
    number(id,v,312,b.y+4+(room+capOf(n))/2,n,tone(level(id,v)),AL_RIGHT,T16,226);if(!flat(id))scaleBar(id,v,8,b.y+b.h-9,304,full?4:3);
   }
   break;
  case FACE_GRID:
   for(int i=1;i<3;i++)post(roundf(i*106.67f),T+6,H-12);rule(8,T+H/2,304);for(uint8_t i=0,n=cellFont(0,6,true);i<6;i++){slotBox(f,i,b);cell(i,b,true,n);}break;
  default:
   for(uint8_t i=0;i<6;i++){
    slotBox(f,i,b);const uint8_t id=slotId(i);const Shown v=get(id);const float mid=b.y+b.h/2;const bool tall=b.h>30;if(i)rule(8,b.y,304);
    gfxText(nameOf(id),8,mid+5,tall?B17:B15,P->ink,AL_LEFT,88);if(!known(id))continue;
    if(!flat(id))scaleBar(id,v,102,mid-(tall?2:1),104,tall?5:4);
    const uint8_t n=tall?N30:N24;number(id,v,312,mid+capOf(n)/2,n,tone(level(id,v)),AL_RIGHT,T12,96);
   }
 }
 for(uint8_t i=0;i<6;i++)slotZone(i);
}
// ---- editing the layout: tap two readings, or drag one onto the other
#if AUDOBD_MONITOR
int tileAt(float x,float y);
#else
int tileAt(float x,float y){Box b;for(uint8_t i=0;i<6;i++)if(slotBox(faceNow(),i,b)&&x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)return i;return -1;}
#endif
void frame(const Box &b,uint16_t c){gfxRect(b.x+1,b.y+1,b.w-2,2,c);gfxRect(b.x+1,b.y+b.h-3,b.w-2,2,c);gfxRect(b.x+1,b.y+1,2,b.h-2,c);gfxRect(b.x+b.w-3,b.y+1,2,b.h-2,c);}
void swapTiles(int a,int b){
 if(a<0||b<0||a==b)return;
 // The first reading of each group is never empty.
 if((editIds[a]==SLOT_EMPTY&&(b==0||b==2))||(editIds[b]==SLOT_EMPTY&&(a==0||a==2))){say("Can't be empty");return;}
 memcpy(editUndo,editIds,6);editCanUndo=true;const uint8_t t=editIds[a];editIds[a]=editIds[b];editIds[b]=t;
}
void editView(){
 drivePage();zoneCount=0;
 gfxText("Cancel",8,22,B16,P->acc);zone(0,0,100,36,A_EDITCANCEL);
 gfxText("Undo",160,22,B16,editCanUndo?P->acc:P->dim,AL_CENTER);if(editCanUndo)zone(110,0,100,36,A_EDITUNDO);
 gfxText("Done",312,22,B16,P->acc,AL_RIGHT);zone(220,0,100,36,A_EDITDONE);
 Box b;const int over=dragging==D_TILE?tileAt(dragX,dragY):-1;
 for(uint8_t i=0;i<6;i++)if(slotBox(faceNow(),i,b)){if(i==editSel)frame(b,P->ink);else if(i==over)frame(b,P->acc);else frame(b,P->line);}
 zone(0,36,320,160,A_DRAG,D_TILE);
 if(editSel>=0){char s[40];snprintf(s,sizeof(s),"Replace %s",nameOf(editIds[editSel]));gfxText(s,160,223,B16,P->acc,AL_CENTER,300);zone(0,196,320,44,A_SWAP,uint8_t(editSel));}
 else gfxText("Tap two to swap, or drag",160,222,T14,P->mute,AL_CENTER,304);
}

// ---- settings
void settingsView(){
 sub("Settings","Drive",A_PAGE,PG_DRIVE);const auto &o=opt();char shift[20],look[32],units[28],begin[32];
 if(o.shiftOn)snprintf(shift,sizeof(shift),"%s RPM",write(SIG_ENGINE_SPEED,float(o.shiftRpm)).s);else snprintf(shift,sizeof(shift),"Shift light off");
 snprintf(look,sizeof(look),"%s, %s",ACCENT_NAME[prefs.accent],prefs.night?"night":"day");
 snprintf(units,sizeof(units),"%s, %s, %s",o.tempUnit?DEG "F":DEG "C",o.speedUnit?"mph":"km/h",o.pressureUnit==1?"psi":o.pressureUnit?"bar":"kPa");
 snprintf(begin,sizeof(begin),"%s, %s",PAGE_NAME[prefs.start],INTRO_NAME[prefs.intro]);
 const Item L[8]={{"Simulation data",previewReplaying()?"Replay":previewEnabled()?"On":obdLinkReady()?"Car connected":"Off",A_VIEW,V_SIM,previewEnabled()},
  {"Drive layout",layoutTitle(),A_VIEW,V_LAYOUT},{"Appearance",look,A_VIEW,V_LOOK},{"Units",units,A_VIEW,V_UNITS},
  {"Shift and alarms",shift,A_VIEW,V_SHIFT},{"Touch",prefs.lock?"Layout locked":"Hold time, graphs, lock",A_VIEW,V_TOUCH},
  {"Startup",begin,A_VIEW,V_START},{"Tools","Connection, resets",A_VIEW,V_TOOLS}};
 grid(L,8,36,51);
}
void simView(){
 sub("Simulation data");const bool on=previewEnabled();
 choices(36,46,"Simulation",S_SIM,OFF_ON,2,0,180);
 if(!on){
  rule(8,82,304);
  wrap(obdLinkReady()?"Off while the car is connected":"Demo readings. Not recorded.",8,108,304,T15,P->mute,19);return;
 }
 if(previewReplaying()){rule(8,82,304);char s[60];snprintf(s,sizeof(s),"Replaying %s",previewReplayName());wrap(s,8,108,304,T15,P->mute,19);return;}
 static constexpr const char *SCENE[SCENES]={"Drive","Cold start","Heat soak","No signal"};
 choices(82,50,nullptr,S_SCENE,SCENE,SCENES,0,4);
 rule(8,132,304);gfxText("Pedal by hand",8,163,B15,P->ink);gfxText(previewByHand()?"In use":"Open",298,163,B15,P->acc,AL_RIGHT);chevron(302,151,14,P->acc,true);zone(0,132,320,50,A_PEDAL);
 rule(8,182,304);wrap("Turns off when the car connects",8,206,304,T14,P->mute,17);
}
void unitsView(){
 sub("Units");static constexpr const char *ALL[2]={"US","Metric"},*TEMP[2]={DEG "C",DEG "F"},*SPEED[2]={"km/h","mph"},*PRESS[3]={"kPa","psi","bar"};
 choices(36,50,"All",S_ALL,ALL,2);choices(86,50,"Temperature",S_TEMP,TEMP,2);choices(136,50,"Speed",S_SPEED,SPEED,2);choices(186,50,"Pressure",S_PRESS,PRESS,3);
}
void lookView(){
 sub("Appearance");static constexpr const char *LIGHT[4]={"Low","Medium","High","Full"};
 static constexpr const char *AFTER[4]={"Off","10 s","20 s","30 s"};
 choices(36,34,"Accent",S_ACCENT,ACCENT_NAME,4);choices(70,34,"Night colors",S_NIGHT,OFF_ON,2,0,180);choices(104,34,"Brightness",S_BRIGHT,LIGHT,4);
 choices(138,34,"Full screen after",S_FULL,AFTER,4,0,134);choices(172,34,"Show 60 s max",S_MAX60,OFF_ON,2,0,180);choices(206,34,"Big numbers only",S_QUIET,OFF_ON,2,0,180);
}
void touchView(){
 sub("Touch");static constexpr const char *HOLD[3]={"0.5 s","0.8 s","1.2 s"},*BACK[4]={"Off","15 s","30 s","60 s"},*SIDE[2]={"Right","Left"},*SPAN[3]={"15 s","30 s","60 s"};
 choices(36,40,"Hold time",S_HOLD,HOLD,3);choices(76,40,"Lock layout",S_LOCK,OFF_ON,2,0,180);choices(116,40,"Return to page",S_BACK,BACK,4,0,114);
 choices(156,40,"Mark button",S_REACH,SIDE,2,0,180);choices(196,40,"Graph length",S_GRAPH,SPAN,3);
}
void startView(){
 sub("Startup");
 choices(36,48,"First page",S_START,PAGE_NAME,4,0,84);choices(84,48,"Temps page until warm",S_WARM,OFF_ON,2,0,180);
 rule(8,132,304);gfxText("Animation",8,161,B15,P->ink);gfxText(INTRO_NAME[prefs.intro],292,161,B15,P->acc,AL_RIGHT);chevron(300,147,18,P->acc,true,2);zone(0,132,320,48,A_VIEW,V_INTRO);
}
// Choosing one plays it.
void introView(){
 sub("Animation");static constexpr const char *TAB[2]={"Drawn","Rendered"};
 for(uint8_t t=0;t<2;t++){const float x=t*160.f;const bool on=introTab==t;gfxText(TAB[t],x+80,55,on?B16:T16,on?P->ink:P->mute,AL_CENTER);if(on)gfxRect(x+8,62,144,2,P->acc);zone(x,36,160,28,A_INTROTAB,t);}
 const uint8_t first=introTab?IN_DRL:0,n=introTab?INTRO_CLIPS:IN_DRL;const float h=introTab?34:42;
 for(uint8_t i=0;i<n;i++){
  const uint8_t id=first+i;const float x=i%2*160.f,y=68+i/2*h;const bool on=prefs.intro==id,have=id<IN_DRL||clipMs(uint8_t(id-IN_DRL));
  gfxRect(x,y,158,h-2,on?P->acc:P->up,2);gfxText(INTRO_NAME[id],x+10,y+h/2+4,B16,on?BLACK:have?P->ink:P->mute,AL_LEFT,140);if(have)zone(x,y,159,h-1,A_INTRO,id);
 }
}
void shiftView(){
 sub("Shift and alarms","Test",A_TEST);static constexpr const char *LOOK[3]={"Banner","Edges","Both"};
 choices(36,46,"Shift light",S_SHIFT,OFF_ON,2,0,180);choices(82,46,"Style",S_SHIFTLOOK,LOOK,3);
 rule(8,128,304);gfxText("Shift at",8,157,B15,P->ink);
 gfxText(MINUS,138,161,B24,P->acc,AL_CENTER);zone(104,128,68,46,A_SHIFTRPM,0);gfxDigits(write(SIG_ENGINE_SPEED,float(opt().shiftRpm)).s,208,161,N24,P->ink,AL_CENTER);
 gfxText("+",278,161,B24,P->acc,AL_CENTER);zone(244,128,76,46,A_SHIFTRPM,1);
 choices(174,40,"Alarms",S_ALERTS,OFF_ON,2,0,180);gfxText("Alert limits are in the app",8,231,T13,P->mute);
}
const char *signalWord(int dbm){return !dbm?"Not heard":dbm>=-70?"Strong":dbm>=-85?"Good":"Weak";}
void toolsView(){
 char crash[20];if(bootCrashes())snprintf(crash,sizeof(crash),"%lu crash%s",(unsigned long)bootCrashes(),bootCrashes()==1?"":"es");else snprintf(crash,sizeof(crash),"Version, memory");
 sub("Tools");
 const Item L[8]={{"Connection",obdLinkReady()?"Car connected":carLink.isReady()?"OBDLink connected":"Waiting",A_VIEW,V_LINK},{"Last alarm",event.have?eventTitle:"None yet",A_EVENT,0,event.have},
  {"Snapshot",snap.have?"Compare":"Not taken",A_VIEW,V_SNAP},{"Reset peaks","Also pulls, heat map",A_VIEW,V_CONFIRM},
  {"Align touch","Four taps",A_ALIGN,0},{"Test touch","Check tap accuracy",A_VIEW,V_TEST},{"Clean screen","Touch off for 20 s",A_CLEAN,0},{"About",crash,A_VIEW,V_ABOUT,bootCrashes()>0}};
 grid(L,8,36,51);
}
void confirmView(){
 sub("Reset peaks");gfxText("Clear peaks and pulls?",160,65,B20,P->ink,AL_CENTER);
 wrap("Also clears the pinned pull and heat map. Saved drives and rolling graph history stay.",160,92,286,T15,P->mute,19,AL_CENTER);
 gfxRect(12,170,142,48,P->up,6);gfxText("Cancel",83,200,B17,P->ink,AL_CENTER);zone(0,160,158,80,A_BACK);
 gfxRect(166,170,142,48,P->red,6);gfxText("Reset",237,200,B17,WHITE,AL_CENTER);zone(162,160,158,80,A_PEAKS);
}
void agoText(char *out,size_t n,float s){
 if(s<10)snprintf(out,n,"%.1f s ago",double(s));else if(s<120)snprintf(out,n,"%.0f s ago",double(s));else snprintf(out,n,"%.0f min ago",double(s/60));
}
void linkDetail(){
 sub("Connection",phonesAllowed()?"Phones":nullptr,A_VIEW,V_PHONES);const LinkView l=linkView();LinkStats st;obdStats(st);char a[48],c[48];const int dbm=Link::signal();
 if(dbm)snprintf(a,sizeof(a),dbm<Link::FAINT?"Out of range, %s%s%d dBm":"%s signal, %s%d dBm",dbm<Link::FAINT?"":signalWord(dbm),MINUS,-dbm);else snprintf(a,sizeof(a),"Not heard");
 const TouchFlow f=touchFlow(SIG_ENGINE_SPEED);
 if(obdLinkReady())snprintf(c,sizeof(c),"%.0f reads/s, %u ms",double(st.reqPerS),unsigned(st.latencyP50Ms));
 else if(f.have&&!previewActive()){char t[20];agoText(t,sizeof(t),f.age);snprintf(c,sizeof(c),"Last reading %s",t);}else snprintf(c,sizeof(c),"No readings yet");
 const bool phone=phoneConnected();
 const struct{const char *n,*state,*line;uint8_t tone;}R[3]={{"Phone",phone?"Connected":"Not connected",phone?(phoneStreamReady()?"Recording ready":"Open the app to record"):"Optional for live readings",uint8_t(phone?1:0)},
  {"OBDLink",carLink.isReady()?"Connected":l.adapter,a,uint8_t(carLink.isReady()?1:l.tone)},{"Car",obdLinkReady()?"Sending data":carLink.isReady()?"No data yet":"--",c,uint8_t(obdLinkReady()?1:0)}};
 for(int i=0;i<3;i++){
  const float y=36+i*48.f;rule(8,y,304);gfxText(R[i].n,8,y+20,B16,P->ink);gfxText(R[i].state,312,y+20,B15,R[i].tone==2?P->warn:R[i].tone?P->ink:P->mute,AL_RIGHT);gfxText(R[i].line,8,y+38,T14,P->mute,AL_LEFT,304);
 }
 rule(8,180,304);
 cx::button(4,186,312,"Car adapter",A_VIEW,true,V_CX);
}
// Both buttons sit where confirmView has them.
void phonePrompt(const char *who){
 gfxText("Allow this phone?",160,78,B24,P->ink,AL_CENTER,300);gfxText(who,160,106,B17,P->acc,AL_CENTER,290);
 gfxText("It can change settings and record drives",160,136,T14,P->mute,AL_CENTER,304);
 gfxRect(12,170,142,48,P->up,6);gfxText("Don't allow",83,200,B17,P->ink,AL_CENTER);zone(0,160,158,80,A_PHONE,0);
 gfxRect(166,170,142,48,P->acc,6);gfxText("Allow",237,200,B17,BLACK,AL_CENTER);zone(162,160,158,80,A_PHONE,1);
}
void phonesView(){
 const int n=phonesAllowed();char s[24];snprintf(s,sizeof(s),"%d phone%s allowed",n,n==1?"":"s");
 sub("Phones");gfxText(s,160,86,B20,P->ink,AL_CENTER);
 wrap("Remove all? Each one has to be allowed again here.",160,112,270,T15,P->mute,19,AL_CENTER);
 gfxRect(12,170,142,48,P->up,6);gfxText("Cancel",83,200,B17,P->ink,AL_CENTER);zone(0,160,158,80,A_BACK);
 gfxRect(166,170,142,48,P->red,6);gfxText("Remove",237,200,B17,WHITE,AL_CENTER);zone(162,160,158,80,A_FORGET);
}
void aboutView(){
 sub("About");char v[48],up[24],mem[40],why[72];snprintf(v,sizeof(v),"%s, %s",AUDOBD_RELEASE_VERSION,AUDOBD_RELEASE_DESIGN);clockText(up,sizeof(up),frameNow/1000);
 snprintf(mem,sizeof(mem),"%u KB free, %u KB lowest",unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getMinFreeHeap()/1024));
 const auto *c=bootLastCrash();
 if(c)snprintf(why,sizeof(why),"%lu, last one %lu s after start",(unsigned long)bootCrashes(),(unsigned long)(c->uptime/1000));else snprintf(why,sizeof(why),"None");
 const struct{const char *n,*v;}R[4]={{"Version",v},{"Running for",up},{"Memory",mem},{"Crashes",why}};
 for(int i=0;i<4;i++){const float y=36+i*36.f;rule(8,y,304);gfxText(R[i].n,8,y+23,B15,P->ink);gfxText(R[i].v,96,y+23,T15,i==3&&c?P->warn:P->mute,AL_LEFT,216);}
 rule(8,180,304);if(c){char s[80];snprintf(s,sizeof(s),"%s, core %lu, at %08lX",c->reason[0]?c->reason:"Unknown cause",(unsigned long)c->core,(unsigned long)c->pc);wrap(s,8,201,304,T13,P->mute,16);}
}
// ---- touch test
void testView(){
 sub(oldCalKept?"Check alignment":"Test touch",oldCalKept?"Keep":nullptr,A_KEEPCAL);
 for(int i=0;i<9;i++){const float x=40+i%3*120.f,y=66+i/3*62.f;gfxRect(x-7,y-.5f,15,1,P->dim);gfxRect(x-.5f,y-7,1,15,P->dim);}
 zone(0,36,320,204,A_DRAG,D_DOT);
 if(testDown){gfxDisc(testX,testY,9,P->acc,14);gfxDisc(testX,testY,3,P->ink);char s[24];snprintf(s,sizeof(s),"%d, %d",int(lrintf(testX)),int(lrintf(testY)));gfxText(s,160,100,T14,P->mute,AL_CENTER);}
 else gfxText("Tap the crosses",160,100,T14,P->mute,AL_CENTER,304);
 if(oldCalKept){gfxRect(96,204,128,32,P->up,5);gfxText("Undo",160,225,B15,P->ink,AL_CENTER);zone(90,198,140,42,A_OLDCAL);}
}

// ---- rewind, and the moments around the last alert
void agoShort(char *out,size_t n,float s){if(s<.05f)snprintf(out,n,"Now");else snprintf(out,n,"%s%.1f s",MINUS,double(s));}
void timeBar(float x,float y,float w,float h){
 // Oldest on the left. The whole bar is the handle.
 const float X=x+w*(1-reviewAt/TouchMoment::SPAN);gfxRect(x,y+h/2-1,w,2,P->dim);gfxRect(x,y+h/2-1,X-x,2,P->acc);gfxDisc(X,y+h/2,9,BLACK);gfxDisc(X,y+h/2,7,P->ink);
 dragX0=x;dragW=w;zone(x-8,y,w+16,h,A_DRAG,D_TIME);
}
void plotTrace(uint8_t id,float y,float h,float at){
 float lo=INFINITY,hi=-INFINITY;for(int i=0;i<=60;i++){const float v=review->back(id,i*.25f);if(isfinite(v)){lo=fminf(lo,v);hi=fmaxf(hi,v);}}
 if(lo>hi)return;const auto *l=touchLabel(id);if(!l||l->hi<=l->lo)return;const float room=(l->hi-l->lo)*.1f;if(hi-lo<room){const float m=(lo+hi)/2;lo=m-room/2;hi=m+room/2;}
 int16_t *out=gfxCurve(8,304,1.8f,P->acc,5,int(y+h));if(!out)return;
 for(int i=0;i<=304;i++){const float v=review->back(id,TouchMoment::SPAN*(1-i/304.f));if(isfinite(v))out[i]=int16_t(lrintf((y+h-h*(v-lo)/(hi-lo))*8));}
 const float v=review->back(id,at);if(isfinite(v))gfxDisc(8+304*(1-at/TouchMoment::SPAN),y+h-h*(v-lo)/(hi-lo),3.2f,P->ink);
}
float peakAt(const TouchMoment &m,uint8_t id=SIG_BOOST_ACTUAL_A){
 float best=-INFINITY,at=0;for(int i=0;i<=60;i++){const float v=m.back(id,i*.25f);if(v>best){best=v;at=i*.25f;}}
 return at;
}
void rewindView(){
 char s[24],title[48];agoShort(s,sizeof(s),reviewAt);
#if AUDOBD_MONITOR
 if(reviewAt==0)snprintf(s,sizeof(s),moment==&event?"":"At capture");
#endif
 snprintf(title,sizeof(title),"%s  %s",moment==&event?eventTitle:"Rewind",s);
 sub(title,obdLinkReady()||previewActive()?"Live":"Close",A_HOME);review=moment;
 if(rewindDash){
  const uint8_t keep=zoneCount;drivePage();zoneCount=keep;review=nullptr;   // the drawing only: its taps belong to live data
  timeBar(18,200,206,40);gfxText("Traces",312,226,B16,P->acc,AL_RIGHT);zone(240,198,80,42,A_REWINDDASH);return;
 }
 const uint8_t ids[3]={SIG_BOOST_ACTUAL_A,SIG_ENGINE_SPEED,SIG_PEDAL_D};
 for(int i=0;i<3;i++){const float x=8+i*106.f;if(i)post(x-8,42,36);gfxText(nameOf(ids[i]),x,51,T13,P->mute);number(ids[i],get(ids[i]),x,77,N24,P->ink);}
 plotTrace(SIG_BOOST_ACTUAL_A,99,35,reviewAt);plotTrace(SIG_ENGINE_SPEED,157,33,reviewAt);gfxText("Boost",10,96,T12,P->mute);gfxText("RPM",10,154,T12,P->mute);
 gfxRect(8+304*(1-reviewAt/TouchMoment::SPAN)-.5f,84,1,110,P->ink);dragX0=8;dragW=304;zone(0,80,320,116,A_DRAG,D_TIME);review=nullptr;
 #if AUDOBD_MONITOR
 return; // Vehicle Monitor supplies the A/B controls.
#endif
 rule(0,198,320);gfxText("Peak boost",80,224,B16,P->acc,AL_CENTER);zone(0,196,160,44,A_REWINDPEAK);post(160,204,30);
 gfxText("Dashboard",240,224,B16,P->acc,AL_CENTER);zone(160,196,160,44,A_REWINDDASH);
}
void openRewind(){
 uint8_t ids[TouchMoment::MAX]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A,SIG_PEDAL_D};for(uint8_t i=0;i<6;i++)ids[3+i]=slotId(i);
 touchCapture(held,ids,TouchMoment::MAX,frameNow);moment=&held;reviewAt=0;rewindDash=false;open(V_REWIND);
}
void captureEvent(const char *title){
 uint8_t ids[]={SIG_ENGINE_SPEED,
#if AUDOBD_MONITOR
  SLOT_OVER,
#else
  SIG_BOOST_ACTUAL_A,
#endif
  SIG_PEDAL_D,SIG_COOLANT_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CONTROL_MODULE_VOLTAGE,SIG_AMBIENT_TEMP,SIG_VEHICLE_SPEED,SIG_OIL_TEMP};
 touchCapture(event,ids,sizeof(ids),frameNow);char t[8];
 if(screenClockText(t,sizeof(t)))snprintf(eventTitle,sizeof(eventTitle),"%s %s",title,t);else snprintf(eventTitle,sizeof(eventTitle),"%s",title);
}

// ---- comparing pulls
const PullResult &reference(){return touchPinned().have?touchPinned():touchPulls().previous();}
int biggestGap(){
 const auto &a=touchPulls().last(),&b=reference();int best=-1;float most=0;
 for(int i=0;i<PullResult::BINS;i++)if(a.boost[i]&&b.boost[i]){const float d=fabsf(a.at(i)-b.at(i));if(best<0||d>most){best=i;most=d;}}
 return best;
}
void compareView(){
 const auto &a=touchPulls().last(),&b=reference();const bool kept=touchPinned().have;
 sub("Compare pulls",a.have||kept?kept?"Release":"Keep last":nullptr,A_PIN);
 if(!a.have||!b.have){
  gfxText(a.have?"1 pull recorded":"No pulls yet",160,100,B20,P->ink,AL_CENTER);
  wrap(a.have?"Do one more to compare":"80% pedal or more, across 1,500 rpm",160,124,270,T15,P->mute,19,AL_CENTER);return;
 }
 if(gapBin<0||gapBin>=PullResult::BINS)gapBin=biggestGap();
 const int k=gapBin<0?20:gapBin;const float x=a.at(k),y=b.at(k);
 char at[24];snprintf(at,sizeof(at),"At %s rpm",write(SIG_ENGINE_SPEED,PullResult::rpmOf(k)).s);
 const struct{const char *n;float v;uint16_t c;bool sign;}V[3]={{"Last",x,P->acc,false},{kept?"Kept":"Previous",y,P->ref,false},{"Difference",x-y,P->mute,true}};
 for(int i=0;i<3;i++){
  const float X=8+i*106.f;if(i)post(X-8,42,36);gfxText(V[i].n,X,51,B15,V[i].c);
  Text t=write(SIG_BOOST_ACTUAL_A,V[i].v);char s[24];snprintf(s,sizeof(s),"%s%s",V[i].sign&&isfinite(V[i].v)&&V[i].v>.05f&&t.s[0]!='0'?"+":"",t.s);
  const float w=gfxDigits(s,X,77,N24,P->ink);if(isfinite(V[i].v))gfxText(t.unit,X+w+3,77,T12,P->mute);
 }
 plot={14,298,92,88};boostGrid();
 pullCurve(b,P->ref,1.6f,true);pullCurve(a,P->acc,2.4f,false);
 for(int r=2;r<=6;r+=2){char s[8];snprintf(s,sizeof(s),"%dk",r);gfxText(s,powerX(r*1000.f),191,T12,P->mute,AL_CENTER);}
 const float cx=powerX(PullResult::rpmOf(k));gfxRect(cx-.5f,84,1,96,P->ink);if(isfinite(y))gfxDisc(cx,powerY(y),3.2f,P->ref);if(isfinite(x))gfxDisc(cx,powerY(x),3.6f,P->ink);
 gfxText(at,cx>160?cx-6:cx+6,96,T13,P->mute,cx>160?AL_RIGHT:AL_LEFT);
 plot=PLOT;dragX0=14;dragW=298;zone(0,80,320,116,A_DRAG,D_RPM);
 rule(0,198,320);gfxText("Biggest gap",80,224,B16,P->acc,AL_CENTER);zone(0,196,160,44,A_GAP);post(160,204,30);
 char sa[10],sb[10],line[40];seconds(sa,sizeof(sa),a.seconds);seconds(sb,sizeof(sb),b.seconds);
 snprintf(line,sizeof(line),"%s s, %s %s s",sa,kept?"kept":"before",sb);gfxText("3,000" DASH "6,000 rpm",176,215,T12,P->mute);gfxText(line,176,231,T14,P->ink,AL_LEFT,138);
}

// ---- one reading, and three together
void focusView(){
 const Shown v=get(sel);const int l=level(sel,v);const Text t=write(sel,v);gfxText(titleOf(sel),12,26,B17,P->mute);
 if(previewActive())gfxText("SIM",308,26,B15,P->warn,AL_RIGHT);
 if(isWord(sel))gfxText(t.s,160,140,B24,tone(l),AL_CENTER);
 else{
  uint8_t f=N120;const float room=t.unit[0]?gfxWidth(t.unit,B20)+8:0,u=v.ok?room:0;while(f>N62&&widest(sel,t.s,f)+room>300)f--;
  const float w=gfxWidth(t.s,f,true),x=160-(w+u)/2,y=93+capOf(f)/2+(flat(sel)?22:0);gfxDigits(t.s,x,y,f,tone(l));if(u>0)gfxText(t.unit,x+w+8,y,B20,P->mute);
 }
 trace(sel,8,176,304,48,touchGraphSeconds(prefs.graph),l?tone(l):P->acc,1.6f,true);zone(0,0,320,240,A_BACK);
}
void trioView(){
 const auto &t=TRIO[trio];sub(t.title);const float span=touchGraphSeconds(prefs.graph);
 for(uint8_t i=0;i<3;i++){const float y=36+i*62.f;rule(8,y,304);stripRow(t.ids[i],y,62,span,stripFont(t.ids,62));zone(0,y,320,62,A_OPEN,t.ids[i]);}
 char s[16];snprintf(s,sizeof(s),"%.0f s ago",double(span));gfxText(s,108,234,T12,P->dim);gfxText("Now",312,234,T12,P->dim,AL_RIGHT);
}

// ---- charge air
void overText(char *out,size_t n,float c,bool sign=true){
 if(!isfinite(c)){snprintf(out,n,"--");return;}
 const float v=roundf(c*(opt().tempUnit?1.8f:1));snprintf(out,n,"%s%.0f",v<0?MINUS:sign&&v>0?"+":"",double(fabsf(v)));
}
void soakView(){
 sub("Charge air","Heat map",A_VIEW,V_HEAT);const float over=touchOver();char s[12];overText(s,sizeof(s),over,false);const char *u=opt().tempUnit?DEG "F":DEG "C";
 const float w=gfxDigits(s,8,80,N46,!isfinite(over)?P->mute:over>=opt().overAlarm?P->bad:over>=opt().overWarn?P->warn:P->ink);gfxText(u,8+w+4,80,T15,P->mute);
 gfxText("over outside",8+w+(w>0?30:0),80,T15,P->mute);
 const uint8_t path[4]={SIG_AMBIENT_TEMP,SIG_INTAKE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B2S1};const Shown out=get(SIG_AMBIENT_TEMP);
 rule(8,92,304);
 for(int i=0;i<4;i++){
  const float x=8+i*79.f;const Shown v=get(path[i]);gfxText(nameOf(path[i]),x,109,T13,P->mute,AL_LEFT,60);number(path[i],v,x,134,N24,tone(level(path[i],v)));
  if(i){chevron(x-15,115,13,P->dim,true);overText(s,sizeof(s),v.ok&&out.ok?v.v-out.v:NAN);gfxText(s,x,150,T14,P->mute);}
  zone(x-8,94,79,62,A_OPEN,path[i]);
 }
 const auto &r=touchRecovery();rule(8,160,304);
 if(!r.have){gfxText("No full-throttle pull yet",8,190,T15,P->mute);return;}
 char a[24]="",b[32],c[24]="";overText(s,sizeof(s),r.peak);snprintf(a,sizeof(a),"%s%s",s,isfinite(r.peak)?DEG:"");
 if(!r.done)snprintf(b,sizeof(b),"in %d s",int((Recovery::AFTER-(frameNow-r.liftAt))/1000)+1);
 else if(!isfinite(r.after))snprintf(b,sizeof(b),"No reading");
 else{overText(s,sizeof(s),r.after);snprintf(b,sizeof(b),"%s" DEG,s);overText(s,sizeof(s),r.after-r.peak);snprintf(c,sizeof(c),"%s" DEG,s);}
 const struct{const char *n,*v;}R[3]={{"Pull peak",a},{"30 s later",b},{"Change",c[0]?c:"--"}};
 for(int i=0;i<3;i++){const float x=8+i*106.f;if(i)post(x-8,168,54);gfxText(R[i].n,x,182,T13,P->mute,AL_LEFT,96);gfxText(R[i].v,x,214,B24,P->ink,AL_LEFT,96);}
}
void heatCell(int k,char *out,size_t n){
 static constexpr const char *R[5]={"below 1,500","1,500" DASH "2,500","2,500" DASH "3,500","3,500" DASH "4,500","above 4,500"},*L[3]={"high","medium","light"};
 const auto &h=touchHeat();const uint8_t r=uint8_t(k/5),c=uint8_t(k%5);char s[12];overText(s,sizeof(s),h.mean(r,c));
 if(isfinite(h.mean(r,c)))snprintf(out,n,"%s rpm, %s load: %s" DEG ", %u samples",R[c],L[r],s,unsigned(h.n[r][c]));else snprintf(out,n,"%s rpm, %s load: not enough data",R[c],L[r]);
}
void heatView(){
 sub("Heat map");const auto &h=touchHeat();gfxText("Charge air over outside, avg",8,50,T13,P->mute);
 static constexpr const char *R[5]={"to 1.5k","1.5k+","2.5k+","3.5k+","4.5k+"},*L[3]={"High","Med","Light"};
 for(int r=0;r<3;r++){
  const float y=56+r*41.f;gfxText(L[r],8,y+25,T13,P->mute);
  for(int c=0;c<5;c++){
   const int k=r*5+c;const float x=46+c*54.f,m=h.mean(uint8_t(r),uint8_t(c));gfxRect(x,y,52,39,P->up,2);
   if(isfinite(m)){gfxRect(x,y,52,39,P->warn,2,uint8_t(clampTo(m/45,.06f,1)*24));char s[12];overText(s,sizeof(s),m,false);gfxDigits(s,x+26,y+27,N20,P->ink,AL_CENTER);}
   if(k==heatA||k==heatB)frame({x-1,y-1,54,41},k==heatA?P->ink:P->acc);zone(x-1,y-1,54,41,A_CELL,uint8_t(k));
  }
 }
 for(int c=0;c<5;c++)gfxText(R[c],46+c*54.f,191,T12,P->mute,AL_LEFT);gfxText("rpm",8,191,T12,P->mute);
 char s[72];rule(8,197,304);
 if(heatA<0){gfxText("Tap two squares to compare",8,216,T14,P->mute);return;}
 heatCell(heatA,s,sizeof(s));gfxText(s,8,214,T14,P->ink,AL_LEFT,304);
 if(heatB>=0){
  const float a=h.mean(uint8_t(heatA/5),uint8_t(heatA%5)),b=h.mean(uint8_t(heatB/5),uint8_t(heatB%5));char d[12];heatCell(heatB,s,sizeof(s));gfxText(s,8,232,T14,P->acc,AL_LEFT,236);
  overText(d,sizeof(d),b-a);gfxText(d,312,232,B16,P->ink,AL_RIGHT);
 }
}
void banksView(){
 sub("Compare banks","Fuel pressure",A_TRIO,2);gfxText("Bank 1",196,50,T13,P->mute,AL_RIGHT);gfxText("Bank 2",252,50,T13,P->mute,AL_RIGHT);gfxText("Diff.",312,50,T13,P->mute,AL_RIGHT);
 const struct{const char *n;uint8_t a,b;int d;}R[5]={{"Lambda",SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1,2},{"Short trim",SIG_STFT_B1,SIG_STFT_B2,1},{"Long trim",SIG_LTFT_B1,SIG_LTFT_B2,1},{"Charge air",SIG_CHARGE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B2S1,0},{"O2 current",SIG_O2_B1S1_CURRENT,SIG_O2_B2S1_CURRENT,2}};
 for(int i=0;i<5;i++){
  const auto &r=R[i];const float y=56+i*36.f;const Shown a=get(r.a),b=get(r.b);rule(8,y,304);gfxText(r.n,8,y+24,B15,P->ink);
  const char *u=i==3?opt().tempUnit?DEG "F":DEG "C":i==1||i==2?"%":i==4?"mA":"";gfxText(u,84,y+24,T12,P->mute);
  auto put=[&](Shown v,float x,uint16_t c){char s[12];if(i==0||i==3)snprintf(s,sizeof(s),"%s",write(r.a,v).s);else if(v.ok)snprintf(s,sizeof(s),"%s%.*f",v.v<0?MINUS:"",r.d,double(fabsf(v.v)));else snprintf(s,sizeof(s),"--");gfxDigits(s,x,y+27,N20,c,AL_RIGHT);};
  put(a,196,P->ink);put(b,252,P->ink);char s[12]="--";
  if(a.ok&&b.ok){float d=b.v-a.v;if(i==3)overText(s,sizeof(s),d);else{const float e=.5f*powf(10,float(-r.d));if(fabsf(d)<e)d=0;snprintf(s,sizeof(s),"%s%.*f",d<0?MINUS:d>0?"+":"",r.d,double(fabsf(d)));}}
  gfxDigits(s,312,y+27,N20,P->acc,AL_RIGHT);zone(0,y,160,36,A_OPEN,r.a);zone(160,y,160,36,A_OPEN,r.b);
 }
}

// ---- the pedal drawn on the glass
void pedalView(){
 sub("Pedal by hand","Automatic",A_AUTO);const uint8_t ids[2]={SIG_ENGINE_SPEED,SIG_BOOST_ACTUAL_A};
 for(int i=0;i<2;i++){const Shown v=get(ids[i]);const float x=80+i*160.f;dial(ids[i],v,x,88,42);const Text t=write(ids[i],v);gfxDigits(t.s,x,97,N24,P->ink,AL_CENTER);gfxText(i?t.unit:"RPM",x,114,T12,P->mute,AL_CENTER);}
 const bool hot=previewHandHeatOn(),baro=previewHandBaroOn();rule(8,136,304);post(160,140,32);
 gfxText("Heat soak",16,161,B15,P->ink);gfxText(hot?"On":"Off",148,161,B15,hot?P->warn:P->mute,AL_RIGHT);zone(0,136,160,40,A_HANDHOT);
 gfxText("No baro sensor",172,161,B15,P->ink);gfxText(baro?"On":"Off",308,161,B15,baro?P->warn:P->mute,AL_RIGHT);zone(160,136,160,40,A_HANDBARO);
 const float p=previewPedalNow();gfxRect(8,184,304,48,P->up,6);if(p>0)gfxRect(8,184,fmaxf(12,3.04f*p),48,P->acc,6,12);
 char s[8];snprintf(s,sizeof(s),"%.0f%%",double(p));gfxText("Pedal",20,214,B16,P->ink);gfxText(s,300,214,B20,P->ink,AL_RIGHT);dragX0=8;dragW=304;zone(0,176,320,64,A_DRAG,D_PEDAL);
}
// ---- six readings kept to compare later
void takeSnap(){
 slotsNow(snap.ids);for(uint8_t i=0;i<6;i++){const Shown v=get(snap.ids[i]);snap.v[i]=v.ok?v.v:NAN;}
 snap.have=true;snap.at=frameNow;
}
void snapView(){
 sub("Snapshot",live()?snap.have?"Take again":"Take":nullptr,A_SNAP);
 if(!snap.have){gfxText("No snapshot",160,100,B20,P->ink,AL_CENTER);return;}
 char s[24];agoText(s,sizeof(s),(frameNow-snap.at)/1000.f);gfxText(s,196,50,T13,P->acc,AL_RIGHT);gfxText("Now",258,50,T13,P->mute,AL_RIGHT);gfxText("Change",312,50,T13,P->mute,AL_RIGHT);
 for(uint8_t i=0;i<6;i++){
  const uint8_t id=snap.ids[i];if(!known(id))continue;const float y=56+i*30.f;const Shown v=get(id);rule(8,y,304);const float w=gfxText(nameOf(id),8,y+21,B15,P->ink,AL_LEFT,86);
  gfxText(unitOf(id),12+w,y+21,T12,P->mute);if(isWord(id)){gfxText(write(id,snap.v[i]).s,196,y+21,T14,P->ink,AL_RIGHT);gfxText(write(id,v).s,258,y+21,T14,P->mute,AL_RIGHT);continue;}
  gfxDigits(write(id,snap.v[i]).s,196,y+23,N20,P->ink,AL_RIGHT);gfxDigits(write(id,v).s,258,y+23,N20,P->mute,AL_RIGHT);
  if(!v.ok||!isfinite(snap.v[i]))continue;const float d=v.v-snap.v[i];
  if(id==SLOT_CLOCK)continue;if(id==SLOT_OVER||(id<SIG_COUNT&&!strcmp(SIGNALS[id].unit,"degC")))overText(s,sizeof(s),d);else{const Text t=write(id,fabsf(d));bool zero=true;for(const char *p=t.s;*p;p++)if(*p>='1'&&*p<='9')zero=false;snprintf(s,sizeof(s),"%s%s",zero?"":d<0?MINUS:"+",t.s[0]=='+'?t.s+1:t.s);}
  gfxDigits(s,312,y+23,N20,P->acc,AL_RIGHT);
 }
}
// ---- shortcuts, held under More
void quickView(){
 gfxRect(0,60,320,136,P->up);gfxRect(0,60,320,1,P->acc);zone(0,0,320,240,A_BACK);
 const struct{const char *n,*v;uint8_t a,arg;}Q[6]={{"Night",prefs.night?"On":"Off",A_SET,uint8_t(S_NIGHT<<3|!prefs.night)},{"Brightness",brightName(),A_BRIGHT,0},{"Layouts",layoutTitle(),A_VIEW,V_LAYOUT},
  {"Rewind",live()?"15 s":"No data",A_REWIND,0},{"Snapshot",snap.have?"Compare":"Take",A_VIEW,V_SNAP},{"Clean screen","20 s",A_CLEAN,0}};
 for(int i=0;i<6;i++){const float x=i%3*106.67f,y=61+i/3*68.f;if(i%3)post(x,y+10,48);if(i==3)rule(8,y,304);gfxText(Q[i].n,x+53,y+30,B16,P->ink,AL_CENTER,100);gfxText(Q[i].v,x+53,y+49,T14,P->mute,AL_CENTER,100);zone(x,y,106.67f,68,Q[i].a,Q[i].arg);}
}
void cleanView(){
 const int left=int((cleanUntil-frameNow+999)/1000);char s[12];snprintf(s,sizeof(s),"%d",left);
 gfxText("Touch off",160,80,B20,P->ink,AL_CENTER);gfxDigits(s,160,160,N62,P->acc,AL_CENTER);gfxText("Seconds left",160,184,T14,P->mute,AL_CENTER);
}
// Why a reading shows a dash, in words that only say what is known.
void whyBlank(uint8_t id,char *out,size_t n){
 if(!live()){snprintf(out,n,"No car data");return;}
 if(id==SLOT_CLOCK){snprintf(out,n,"Open the app to set the clock");return;}
 if(id==SLOT_AVERAGE_SPEED&&get(SLOT_DRIVE_TIME).ok){snprintf(out,n,"Shows after 30 s");return;}
 if(id>=SLOT_DRIVE_TIME&&id<SLOT_CALC_END){snprintf(out,n,"No drive running");return;}
 uint8_t a,b;
 if(touchParts(id,a,b)){
  for(uint8_t k:{a,b})if(!get(k).ok){char why[100];whyBlank(k,why,sizeof(why));snprintf(out,n,"%s: %s",titleOf(k),why);return;}
  snprintf(out,n,"Fuel cut");return;
 }
 const TouchFlow f=touchFlow(id);char ago[24]="";if(f.have)agoText(ago,sizeof(ago),f.age);
 const TouchFlow baro=touchFlow(SIG_BARO_PRESSURE);
 if(id>=SIG_COUNT){snprintf(out,n,"Choose a reading");return;}
 if(SIG_DISPLAY[id].kind==DK_GAUGE_PRESSURE&&f.have&&f.age<5&&(!baro.have||baro.age>12)){snprintf(out,n,"Outside pressure unavailable");return;}
 if(tooHigh(id)){snprintf(out,n,"Above 327 %s",unitOf(id));return;}
 if(id==SIG_DID_5122&&f.state==NOT_AVAILABLE){snprintf(out,n,"No leak test run yet");return;}
 const char *why;
 switch(f.state){
  case NEVER_SAMPLED:why="Not read yet";break;case ABSENT:case NOT_AVAILABLE:case NRC:why="Not reported by the car";break;
  case OUT_OF_RANGE:why="Bad value from the car";break;case VALID:why="Stopped updating";break;default:why="No reply from the car";
 }
 if(f.have)snprintf(out,n,"%s. Last reading %s.",why,ago);else snprintf(out,n,"%s",why);
}
