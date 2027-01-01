// Reuse the real gauge test fixture, including the car, NVS and 320x240 panel.
// Compile with -DAUDOBD_TOUCH=1 -DAUDOBD_MONITOR=1 and touch_{gfx,data}.cpp.
#define main legacyTouchMain
#include "test_touch.cpp"
#undef main
#include "touch_ui.cpp"

int main(int argc,char **argv){
 if(argc>1)folder=argv[1];
 store.begin();viewsBegin();fakeNow=100000;touchUiBegin();CHECK(mon.boot==2);prefs.full=1;
 settingSet(S_ALL,0);f.rec.km=23.4f;f.rec.day=-1;run(18);run(7.6f,pullStep);
 car.rpm=4100;car.boost=72;car.pedal=78;run(1);settle();run(.1f);lastTouch=fakeNow;frame();
 CHECK(!full&&on("Drive"));shot("drive");
 tap(35,18);CHECK(on("Layouts"));shot("layouts");tap(36,58);CHECK(on("Drive"));
 tap(95,222);CHECK(on("Power"));shot("power");tap(159,218);CHECK(on("Temps"));shot("temps");
 tap(239,218);CHECK(on("Fuel"));shot("fuel");tap(302,220);CHECK(on("More"));shot("more");
 tap(65,55);CHECK(on("Analysis"));shot("analysis");tap(219,180);CHECK(on("Trace review"));tap(17,15);tap(14,12);
 CHECK(on("More"));tap(218,57);CHECK(on("Settings"));shot("settings");tap(221,47);CHECK(on("Appearance"));tap(232,212);CHECK(on("Drive numbers"));
 home();page=0;frame();tap(32,94);CHECK(on("Detail"));shot("detail");tap(17,15);CHECK(on("Drive"));
 touchUiIntro(fakeNow,123);frame();CHECK(monPlaying&&clipAsked==10);
 tap(291,22);CHECK(!monPlaying&&on("Drive"));run(11);frame();CHECK(full);shot("expanded");
 swipe(TE_LEFT);CHECK(!full&&on("Drive"));swipe(TE_LEFT);CHECK(on("Power"));
 int cases=0;
 for(int u=0;u<2;u++){
  settingSet(S_ALL,u);setNight(u);
  for(int q=0;q<4;q++){
   for(int i=0;i<monBase(q)+5;i++){
    monChange(q,i);lastTouch=fakeNow;frame();CHECK(mon.layout[q]==i&&page==q);
    char tag[64];snprintf(tag,sizeof(tag),"layout-%d-%d-%02d",u,q,i);shot(tag);
    uint8_t liveIds[13];CHECK(touchUiVisible(liveIds,13)<=13);
    lastTouch=fakeNow-11000;frame();CHECK(full);snprintf(tag,sizeof(tag),"full-%d-%d-%02d",u,q,i);shot(tag);
    tap(288,32);CHECK(!full&&view==V_PAGE&&page==q);cases+=2;
   }
  }
 }
 for(int q=0;q<4;q++)monChange(q,0);
 page=0;setNight(false);settingSet(S_ALL,0);frame();tap(244,12);CHECK(view==V_REWIND);tap(32,211);CHECK(monAt==0);
 tap(100,140);tap(109,219);CHECK(view==VM_DELTA);shot("delta");tap(15,18);tap(249,219);shot("dash");tap(283,18);
 for(auto id:{V_SOAK,V_BANKS,V_PULLS,V_SNAP,V_HEAT,V_COMPARE,V_SIM,V_TRIP,V_QUICK,V_SETTINGS,V_UNITS,V_LOOK,V_START,V_INTRO,V_SHIFT,V_TOOLS,VM_INFO,VM_CONFIG,VM_PRESETS,VM_PREVIEW,VM_ZONES,VM_LIMITS,VM_KEY,VM_TRACES,VM_CUSTOM,VM_TRACE_EDIT}){
  home();open(id);if(id==V_SNAP)act(A_SNAP,0);
  char tag[56];snprintf(tag,sizeof(tag),"menu-%s",touchUiPage());shot(tag);
 }
 home();page=0;for(uint8_t i=0;i<TOUCH_LABELS;i++){sel=TOUCH_LABEL[i].id;view=V_DETAIL;frame();view=V_FOCUS;frame();view=VM_INFO;frame();}
 f.car=false;home();frame();shot("no-car");tap(280,21);CHECK(on("Simulation"));tap(282,53);CHECK(previewActive());run(1);
 for(uint8_t i=0;i<4;i++){page=i;frame();lastTouch=fakeNow-11000;frame();tap(20,15);}
 f.preview=false;f.car=true;home();page=0;frame();
 monChange(2,7);monChange(1,8);auto rev=mon.rev;mon={};touchUiBegin();CHECK(mon.rev==rev&&mon.layout[1]==8&&mon.layout[2]==7);
 savedBlobs[mon.rev&1?"vm7-a":"vm7-b"][12]^=1;monLoad();CHECK(mon.rev==rev-1);
 // A missed packet, preview choice, or hot restart must not fall through to Mark.
 f.car=true;f.preview=false;home();page=0;monDefaults();prefs=touchDefaults();
 CHECK(mon.boot==2&&monId(0,0)==SIG_ENGINE_SPEED&&monId(0,1)==SIG_BOOST_ACTUAL_A);
 CHECK(monId(1,3)==SIG_CHARGE_AIR_TEMP_B1S1&&monId(3,2)==SLOT_MIXTURE&&monId(2,5)==SIG_AMBIENT_TEMP);
 setNight(true);frame();shot("night-drive");touchUiIntro(fakeNow,134);
 for(int ms=0;ms<4200;ms+=50){fakeNow+=50;feed();viewsTick(fakeNow);frame();}
 CHECK(!monPlaying);frame();
 tap(36,16);tap(242,13);CHECK(monSheet);tap(100,58);CHECK(mon.layout[0]==10);
 hold(90,120);CHECK(view==V_PICK);tap(125,54);CHECK(view==V_PAGE&&monId(0,0)==SIG_VEHICLE_SPEED);
 monChange(0,0);monChange(3,1);frame();hold(37,80);CHECK(view==VM_BANK_PICK);tap(100,215);
 CHECK(monId(3,0)==SIG_O2_B1S1_CURRENT&&monId(3,1)==SIG_O2_B2S1_CURRENT);
 monChange(0,0);monChange(2,0);frame();tap(165,16);CHECK(view==VM_ZONES);tap(264,18);CHECK(view==VM_LIMITS);tap(275,18);CHECK(view==VM_KEY);
 home();page=0;setNight(false);prefs.warm=0;mon.hidden=1;monFirst=true;frame();CHECK(full);tap(297,20);CHECK(!full&&on("Drive"));
 // Spotlight shows five of the Drive readings, and each can be opened and edited.
 mon.hidden=0;prefs.bars=1<<FACE_CLASSIC;monChange(0,2);lastTouch=fakeNow;frame();CHECK(monSlots()==5);
 for(int i=0;i<5;i++){bool there=false;for(int j=0;j<zoneCount;j++)there|=zones[j].tap==A_OPEN&&zones[j].arg==monId(0,i);CHECK(there);}
 // The numbers on a dial are round ones that cover its scale.
 for(float span:{7000.f,28.f,.6f,288.f,3600.f}){const float n=span/monStep(span);CHECK(n>=3&&n<=11);}
 CHECK(fabsf(monWritten(SIG_ENGINE_SPEED,7000)-7000)<1&&monWritten(SIG_BOOST_ACTUAL_A,-90)<0);
 // Never a comma beside figures that have none; the fuel loop in words.
 CHECK(!strcmp(write(SIG_ENGINE_SPEED,6310.f).s,"6310"));
 CHECK(!strcmp(monLoop({true,2},false),"Closed")&&!strcmp(monLoop({true,4},false),"Open")&&!strcmp(monLoop({false,NAN},false),DASH));
 // A startup's line lands on the line the page is built on.
 monChange(3,4);lastTouch=fakeNow;frame();CHECK(seam().y==137.5f);monChange(1,2);frame();CHECK(seam().y==148.5f);monChange(2,0);frame();CHECK(seam().y==97.5f);monChange(0,0);frame();
 // The high shown covers the same time as the graph beside it.
 {const auto graph=prefs.graph;float lo,hi,l60,h60;prefs.graph=2;CHECK(monSpan()==60&&monExtent(SIG_ENGINE_SPEED,l60,h60));
  prefs.graph=0;CHECK(monSpan()==15&&monExtent(SIG_ENGINE_SPEED,lo,hi)&&hi<=h60+1&&lo>=l60-1);prefs.graph=graph;}
 monChange(0,0);frame();
 // The boost peak survives when a quick sample falls between two plotted values.
 float v,age;car.boost=105;run(.05f);car.boost=15;run(.4f);CHECK(touchBoostPeak(15,v,age)&&v>80);
 run(16);CHECK(!touchBoostPeak(15,v,age)||v<70);
 CHECK(touchBoostPeak(30,v,age)&&v>80);
 // Drive formats edit their own field set. Test tap selection, picker,
 // swapping by dragging, cancel, undo, saving, preset and backup.
 monDefaults();mon.hidden=0;monChange(0,0);page=0;lastTouch=fakeNow;frame();
 uint8_t original[6],phone[6];monGetSlots(original);slotsNow(phone);
 monChange(0,10);act(A_EDIT,0);frame();
 CHECK(view==V_EDIT&&editIds[0]==SIG_ENGINE_SPEED&&monSlots()==1);
 CHECK(tileAt(100,50)==0&&tileAt(290,170)==0&&tileAt(50,217)==-1);
 shot("edit-one");tap(160,216);CHECK(view==V_PICK);tap(114,57);CHECK(view==V_EDIT);
 tap(270,19);CHECK(view==V_PAGE&&mon.layout[0]==10&&monId(0,0)==SIG_VEHICLE_SPEED);
 tap(282,18);CHECK(monId(0,0)==SIG_ENGINE_SPEED);
 monChange(0,12);act(A_EDIT,0);frame();shot("edit-six");
 slide(70,56,250,164);CHECK(editCanUndo&&editIds[5]==SIG_ENGINE_SPEED);
 tap(149,20);CHECK(editIds[0]==SIG_ENGINE_SPEED);tap(49,56);tap(201,108);CHECK(editIds[3]==SIG_ENGINE_SPEED);
 tap(25,18);CHECK(!editing&&monId(0,0)==SIG_ENGINE_SPEED);
 act(A_EDIT,0);frame();slide(70,56,250,164);tap(280,19);
 CHECK(!editing&&monId(0,5)==SIG_ENGINE_SPEED&&mon.layout[0]==12);
 monLoad();CHECK(monId(0,5)==SIG_ENGINE_SPEED&&mon.layout[0]==12);
 act(AM_PRESET,3);act(AM_APPLY,0);frame();CHECK(mon.layout[0]==12&&monPresetNow()==3);
 tap(284,18);CHECK(monId(0,5)==SIG_ENGINE_SPEED);
 uint8_t same[6];slotsNow(same);CHECK(!memcmp(same,phone,6)&&!memcmp(original,mon.fields[0][0],6));
 monChange(0,4);act(A_EDIT,0);frame();CHECK(monSlots()==4&&tileAt(201,162)==3);tap(30,16);
 monChange(0,0);prefs.lock=1;act(A_EDIT,0);CHECK(!editing);prefs.lock=0;toastUntil=0;
 // The eight-channel bank page plus the three trace references must fit.
 monChange(3,1);frame();act(A_REWIND,0);CHECK(moment==&held&&monFrozenCount==8);
 for(int i=0;i<8;i++)CHECK(held.row(monId(3,i))>=0);
 act(A_REWINDDASH,0);frame();shot("eight-frozen");
 const float saved=held.back(SIG_ENGINE_SPEED,0);CHECK(isfinite(saved));
 car.rpm=900;run(1);frame();CHECK(held.back(SIG_ENGINE_SPEED,0)==saved);
 CHECK(held.back(SIG_ENGINE_SPEED,.25f)==halfUnpack(held.v[held.row(SIG_ENGINE_SPEED)][1]));
 // Cold/hot language belongs to temperatures, never fuel or battery.
 uint16_t col;CHECK(!strcmp(monState(SLOT_TRIM_1,{true,16},col),"Warning"));
 CHECK(!strcmp(monState(SIG_OIL_TEMP,{true,38},col),"Cool"));
 CHECK(!monTemp(SIG_CONTROL_MODULE_VOLTAGE)&&monTemp(SIG_OIL_TEMP));
 home();monChange(0,10);act(A_SNAP,0);CHECK(snap.have&&snap.ids[0]==monId(0,0)&&snap.ids[1]==SLOT_EMPTY);
 f.car=false;f.preview=true;frame();CHECK(!snap.have&&!held.have);tap(296,19);CHECK(view==V_SIM&&previewActive());
 tap(214,58);CHECK(!previewActive());f.car=true;home();monChange(0,0);frame();
 // No delayed release may operate a different control. No fall-through
 // when two complete taps arrive in the same display frame.
 touchUiEvent(ev(TE_TAP,95,224),fakeNow);touchUiEvent(ev(TE_TAP,52,123),fakeNow);
 CHECK(view==V_PAGE&&page==1);frame();
 touchUiEvent(ev(TE_DOWN,42,18),fakeNow);touchUiEvent(ev(TE_HOLD,42,18),fakeNow);frame();
 CHECK(view==VM_LAYOUT);lift(42,18);CHECK(view==VM_LAYOUT);
 home();page=0;frame();touchUiEvent(ev(TE_DOWN,294,16),fakeNow);
 say("Temporary",UNDO_LAYOUT);frame();tap(294,16);CHECK(!strcmp(toast,"Temporary"));
 toastUntil=0;frame();viewsResetPeaks();CHECK(!touchBoostPeak(60,v,age));
 // The question about a new phone stands over the page and the startup clip.
 toastUntil=0;home();page=0;touchUiIntro(fakeNow,5);monPlaying=true;asker="Test phone";answered=-1;frame();CHECK(!monPlaying);shot("phone-ask");
 tap(240,195);CHECK(answered==-1);fakeNow+=900;feed();frame();tap(240,195);CHECK(answered==1&&on("Drive"));
 open(V_TOOLS);act(A_VIEW,V_LINK);frame();shot("connection");phones=1;frame();tap(290,18);CHECK(view==V_PHONES);shot("phones");tap(240,195);CHECK(phones==0&&view==V_LINK);home();
 // From a cold start the first page waits for the oil, then Temps opens by itself.
 {
  auto step=[&](int ms,bool oil){for(int i=0;i<ms;i+=25){fakeNow+=25;if(f.car){feed();if(!oil)store.set(SIG_OIL_TEMP,0,VALID,0,0);}viewsTick(fakeNow);frame();}};
  prefs.warm=1;car.oil=14;f.car=false;touchUiBegin();prefs.warm=1;touchUiIntro(fakeNow,1);step(2950,false);CHECK(monPlaying);
  step(1500,false);CHECK(!monPlaying&&!entry.on&&!live()&&page==PG_DRIVE);              // connecting
  f.car=true;step(1000,false);CHECK(holding&&!live()&&page==PG_DRIVE);uint8_t ask[13];CHECK(touchUiVisible(ask,13)&&ask[0]==SIG_OIL_TEMP);
  step(50,true);CHECK(entry.on&&entry.away&&page==PG_TEMPS);step(1200,true);CHECK(!entry.on&&page==PG_TEMPS&&grown==1);
  car.oil=81;step(100,true);CHECK(entry.on&&page==PG_DRIVE);step(1200,true);CHECK(!entry.on&&page==PG_DRIVE);
  // The car is there before the clip ends: straight onto Temps.
  car.oil=14;touchUiBegin();prefs.warm=1;touchUiIntro(fakeNow,1);step(3050,true);CHECK(entry.on&&!entry.away&&page==PG_TEMPS);tap(32,220);CHECK(!entry.on&&page==PG_TEMPS);tap(32,220);CHECK(page==PG_DRIVE);
  // No oil temperature at all: not longer than 2.5 s.
  f.car=false;touchUiBegin();prefs.warm=1;step(200,false);f.car=true;step(2400,false);CHECK(!live());step(200,false);CHECK(live()&&page==PG_DRIVE);step(1200,false);
  // A lost link that comes back changes nothing else on the way.
  f.car=false;step(500,false);f.car=true;step(25,false);CHECK(live()&&!entry.on);
  prefs.warm=0;car={};home();page=0;run(1);frame();
 }
 // The A6 clips by their numbers. A gauge without its chosen clip draws the built-in sweep.
 for(int c:{9,10}){clipArrived=c;touchUiBegin();CHECK(touchStartup()==32+c&&mon.boot==(c==10?2:1));}
 haveClips=false;touchUiIntro(fakeNow,5);CHECK(!monPlaying&&intro.active(fakeNow)&&touchStartup()==IN_RINGS);intro.stop();CHECK(!touchSetStartup(41));
 CHECK(!strcmp(monStartupName(),"Sweep"));
 monDefaults();CHECK(mon.boot==0);
 toastUntil=0;entryStop();home();open(V_INTRO);frame();
 int startupRows=0;
 for(int i=0;i<zoneCount;i++){
  CHECK(zones[i].tap!=AM_BOOT&&zones[i].tap!=AM_INTROTAB);
  if(zones[i].tap==A_INTRO){
   CHECK(zones[i].arg==IN_RINGS||zones[i].arg==IN_REDLINE||zones[i].arg==IN_OFF);
   startupRows|=1<<zones[i].arg;
  }
 }
 CHECK(startupRows==((1<<IN_RINGS)|(1<<IN_REDLINE)|(1<<IN_OFF)));
 tap(120,160);CHECK(touchStartup()==IN_OFF);CHECK(touchSetStartup(IN_RINGS));intro.stop();home();
 haveClips=true;
 CHECK(touchSetStartup(33)&&!mon.boot&&touchStartup()==33&&touchSetStartup(42)&&mon.boot==2);monPlaying=false;
 // Validate the production profile with alarms enabled, including an interruption of the startup.
 prefs=touchDefaults();config.options.alertsOn=1;car.cool=90;run(.5f);lastTouch=fakeNow;frame();
 touchUiEvent(ev(TE_DOWN,98,98),fakeNow);
 car.cool=125;run(.5f);touchUiIntro(fakeNow,7);frame();
 tap(98,98);CHECK(!hushed);
 CHECK(!monPlaying&&zoneCount&&zones[zoneCount-1].tap==A_HUSH);
 tap(98,98);CHECK(hushed);
 act(A_EVENT,0);CHECK(view==V_REWIND&&moment==&event);act(A_REWINDDASH,0);frame();shot("alarm-frozen");
 // A start: no warning at the top either, until the engine has settled.
 home();car={};car.rpm=0;wobble=0;run(1);frame();car.rpm=1800;car.volts=10.9f;run(1);frame();Headline top={0,""};
 CHECK(running()&&!voltsCount()&&!warning(top));run(5);frame();CHECK(voltsCount()&&warning(top)&&!strcmp(top.text,"Voltage low"));car={};wobble=1;
 // What the gauge calls out of range is what it will not dial.
 const bool wasCar=f.car;const int wasSignal=f.dbm;f.car=false;f.dbm=Link::FAINT-1;run(1);
 if(carLink.lastFail()==LF_NO_ANSWER)CHECK(!strcmp(linkView().title,"OBDLink out of range"));
 f.dbm=Link::FAINT;CHECK(strcmp(linkView().title,"OBDLink out of range"));f.dbm=wasSignal;f.car=wasCar;run(1);
 // Large gaps and wraparound must not cause an unbounded catch-up loop.
 fakeNow=0xffffff00u;feed();viewsTick(fakeNow);fakeNow=1100;feed();viewsTick(fakeNow);
 printf("monitor: ok, %d layout states, %d reading details\n",cases,TOUCH_LABELS);
}
