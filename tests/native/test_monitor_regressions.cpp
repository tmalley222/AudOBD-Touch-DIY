// Exercise the same display, touch events, saved settings and phone codec as the gauge.
#define main oldTouchChecks
#include "test_touch.cpp"
#undef main
#include "touch_ui.cpp"

std::string monitorLabels();
int monitorBounds(const char *);
using Pixels=std::vector<uint16_t>;
Pixels screen(const char *tag){
 shot(tag);
 CHECK(!monitorBounds(tag));
 return Pixels(glass,glass+TW*TH);
}
void contains(const char *text){
 const auto labels=monitorLabels();
 if(labels.find(text)==std::string::npos){printf("Missing '%s' in %s\n",text,labels.c_str());exit(1);}
}
void resetPage(){
 home();page=0;toastUntil=0;prefs=touchDefaults();config=defaultConfig();monDefaults();monPress.down=false;
 lastTouch=fakeNow;monSheet=0;entryStop();monPage=0;monFirst=false;monPick=255;swallow=false;
 car={};hushed=0;run(1);frame();
}
void alertsAndTouches(){
 resetPage();
 auto next=config;next.panels[1].ids[2]=SLOT_EMPTY;
 CHECK(!touchPhoneConfig(next,nullptr,0));
 monChange(0,6);screen("blank-grid");tap(160,150);CHECK(view==V_PICK&&swapSlot==4);
 contains("Choose a reading");home();act(A_OPEN,SLOT_EMPTY);CHECK(view==V_PAGE);
 prefs.lock=1;frame();tap(160,150);CHECK(view==V_PAGE);
 resetPage();run(6);frame();next=config;next.options.voltsHigh=137;CHECK(screenApplyConfig(next));
 CHECK(!highVoltage(13.6f,opt())&&highVoltage(13.7f,opt()));
 car.volts=13.8;run(1);screen("volts-warning");contains("Voltage high");
 run(4);screen("volts-alert");contains("Voltage too high");tap(60,88);
 car.volts=opt().voltsLow/10.f-.1f;run(1);frame();contains("Voltage low");
 CHECK(!strcmp(alarmTitle(AL_VOLTS),"Voltage too low"));
 resetPage();settingSet(S_ALL,1);car.chg=56;car.amb=12;run(1);
 screen("soak");contains("Above outside");contains("44");contains("Limit 40");contains("Charge air 56");
 settingSet(S_ALL,0);screen("soak-us");contains("79");contains("Limit 72");contains("Charge air 133");tap(100,202);
 act(A_EVENT,0);uint8_t subjects[3];CHECK(monSubjects(subjects)==3);
 CHECK(subjects[0]==SLOT_OVER&&subjects[1]==SIG_CHARGE_AIR_TEMP_B1S1&&subjects[2]==SIG_AMBIENT_TEMP);
 screen("soak-rewind");
 resetPage();car.cool=112;car.rpm=6500;run(1);screen("shift-warning");contains("Coolant hot");
 car.cool=91;run(1);screen("shift");contains("Shift");
 for(int x:{22,247,298}){auto z=zoneAt(x,18);CHECK(z&&z->tap==A_NONE);tap(x,18);CHECK(view==V_PAGE);}
 const TouchMark *marks;CHECK(!touchMarks(marks));
 resetPage();next=config;next.options.shiftRpm=7200;CHECK(screenApplyConfig(next));
 open(V_SHIFT);frame();tap(135,155);CHECK(opt().shiftRpm==7100);tap(135,155);CHECK(opt().shiftRpm==7000);
 CHECK(touchLabel(SIG_ENGINE_SPEED)->hi==7200);
}
void layouts(){
 resetPage();
 CHECK(mon.fields[0][8][0]==SIG_VEHICLE_SPEED&&mon.fields[1][8][0]==SIG_BOOST_ACTUAL_A);
 viewsResetPeaks();car.rpm=5750;car.boost=83;car.pedal=95;run(1);
 car.rpm=3840;car.boost=53;car.pedal=69;run(1);settle();store.set(SIG_GEAR_UDS,4,VALID,fakeNow,fakeNow);
 prefs.graph=0;monChange(0,3);CHECK(useSlots(PRESET[2].ids));
 auto bars=screen("strips");contains("60s max 5750");contains("PEDAL");
 prefs.max60=0;CHECK(bars!=screen("strips-no-peaks"));prefs.max60=1;
 monChange(0,13);act(AM_PRESET,2);act(AM_APPLY,0);toastUntil=0;
 CHECK(bars!=screen("traces"));prefs.graph=2;CHECK(bars!=screen("traces60"));
 resetPage();monChange(0,1);prefs.quiet=1;settingSet(S_BAR,0);lastTouch=fakeNow-11000;
 const auto classic=screen("classic");CHECK(full);monChange(0,11);lastTouch=fakeNow-11000;
 CHECK(classic!=screen("side"));
 resetPage();monChange(0,14);act(AM_FIELD,0);act(A_CHOOSE,2);toastUntil=0;
 store.set(SIG_GEAR_UDS,3,VALID,fakeNow,fakeNow);screen("dial-gear");contains("no dial scale");
 monChange(0,13);auto row=mon.fields[0][8];
 row[0]=SIG_GEAR_UDS;row[1]=SIG_FUEL_SYSTEM_STATUS;row[2]=SLOT_CLOCK;
 screen("value-only");contains("Value only");CHECK(monitorLabels().find("Waiting")==std::string::npos);
 resetPage();monChange(0,2);CHECK(monId(0,0)==SIG_ENGINE_SPEED);
 auto off=screen("spot-off");act(AM_RPM,0);CHECK(off!=screen("spot-on"));
 for(int tab:{1,3}){
  resetPage();monChange(tab,0);const uint8_t id=monId(tab,0);
  act(AM_FIELD,0);CHECK(view==V_PAGE&&monId(tab,0)==id);
  mon.fields[tab][0][0]=SIG_VEHICLE_SPEED;CHECK(monCustom(tab,0));
  act(AM_RESTORE,0);CHECK(!monCustom(tab,0)&&monId(tab,0)==id);
 }
}
void phone(){
 resetPage();const std::string original=touchMonitorProfile();auto token=touchMonitorToken();
 printf("profile %s\n",original.c_str());
 CHECK(original.size()==2*TOUCH_PROFILE_BYTES);
 mon.layout[0]=13;mon.layout[2]=8;mon.rpm=0;mon.fields[0][8][0]=SIG_OIL_TEMP;page=2;
 const std::string changed=touchMonitorProfile();
 resetPage();
 auto next=config;next.panels[0].ids[0]=SIG_OIL_TEMP;
 CHECK(touchPhoneConfig(next,changed.c_str(),token+1));CHECK(touchMonitorToken()==token);
 auto invalid=changed;invalid.replace(26,2,"FF");
 CHECK(touchPhoneConfig(next,invalid.c_str(),token));CHECK(touchMonitorToken()==token);
 invalid=changed;invalid.replace(2*(13+6+13),2,"01"); // Replace fixed Boost with Speed.
 CHECK(touchPhoneConfig(next,invalid.c_str(),token));CHECK(touchMonitorToken()==token);
 f.saveFails=true;CHECK(touchPhoneConfig(next,changed.c_str(),token));f.saveFails=false;
 CHECK(touchMonitorToken()==token&&slotId(0)==SIG_ENGINE_SPEED);
 CHECK(!touchPhoneConfig(next,changed.c_str(),token));
 CHECK(changed==touchMonitorProfile()&&page==2&&mon.layout[2]==8&&mon.rpm==0&&slotId(0)==SIG_OIL_TEMP);
 monLoad();CHECK(changed==touchMonitorProfile());
 CHECK(touchSetSetting("lock",1));CHECK(!touchSetSetting("bar",1)&&!touchSetSetting("face",0));
 CHECK(!settingSet(S_QUIET,1));CHECK(!touchSetSetting("quiet",1));
 CHECK(touchPhoneConfig(defaultConfig(),nullptr,0));CHECK(touchPhoneConfig(config,original.c_str(),touchMonitorToken()));
 CHECK(changed==touchMonitorProfile());CHECK(touchSetSetting("lock",0));
 CHECK(!touchPhoneConfig(defaultConfig(),original.c_str(),touchMonitorToken()));CHECK(original==touchMonitorProfile());
}
void presetsAndEditors(){
 resetPage();char a[64],b[64];
 for(int k:{10,11,14}){
  monChange(0,k);
  CHECK(!strcmp(monPresetLabel(0,a,sizeof(a)),monPresetLabel(2,b,sizeof(b))));
  CHECK(strstr(a,"RPM")&&!strstr(a,"Everyday"));
 }
 monChange(0,13);act(A_EDIT,0);editIds[0]=SIG_OIL_TEMP;act(A_EDITDONE,0);CHECK(monReadMine());
 act(AM_PRESET,3);act(AM_APPLY,0);CHECK(monId(0,0)==SIG_VEHICLE_SPEED);
 act(AM_PRESET,MINE);act(AM_APPLY,0);CHECK(monId(0,0)==SIG_OIL_TEMP);
 monChange(0,10);act(AM_FIELD,0);act(A_CHOOSE,1);
 act(AM_PRESET,0);act(AM_APPLY,0);act(AM_PRESET,MINE);act(AM_APPLY,0);CHECK(monId(0,0)==SIG_VEHICLE_SPEED);
 monChange(0,13);CHECK(monReadMine()&&monMine[0]==SIG_OIL_TEMP);
 resetPage();
 for(int k=0;k<15;k++){
  monChange(0,k);act(A_EDIT,0);screen(("editor-"+std::to_string(k)).c_str());
  for(int i=0;i<monSlots();i++){auto b=monEditBox(i);CHECK(tileAt(b.x+b.w/2,b.y+b.h/2)==i);}
  home();
 }
 monChange(0,6);act(A_EDIT,0);const auto grid=screen("grid-edit");home();
 monChange(0,7);act(A_EDIT,0);CHECK(grid!=screen("list-edit"));home();
 prefs.quiet=1;monChange(0,8);act(A_EDIT,0);CHECK(monSlots()==2);screen("twin-edit");home();
 monChange(0,0);auto hidden=monId(0,2);act(AM_FIELD,0);act(A_CHOOSE,8);
 CHECK(monId(0,2)==hidden); // Main pair only never swaps into a hidden cell.
 resetPage();monChange(0,5);uint8_t old[6],after[6];slotsNow(old);
 act(AM_PRESET,3);act(AM_APPLY,0);slotsNow(after);CHECK(!memcmp(old+2,after+2,4));
 act(A_SNAP,0);CHECK(snap.have&&snap.ids[2]==SLOT_EMPTY);
 home();act(A_REWIND,0);CHECK(monFrozenCount==2);home();
 uint8_t ids[16];int count=touchUiVisible(ids,16);
 CHECK(std::find(ids,ids+count,old[2])==ids+count);
}
void historyAndInfo(){
 resetPage();open(V_CONFIRM);screen("reset");contains("pinned");contains("heat map");contains("history");
 home();monChange(1,0);car.boost=85;run(1);car.boost=10;run(3);open(V_CONFIRM);act(A_PEAKS,0);
 toastUntil=0;screen("rolling-peak");contains("60 s peak");contains("12.3");
 resetPage();viewsResetPeaks();prefs.graph=0;car.rpm=5830;run(2);car.rpm=1700;run(22);lastTouch=fakeNow;
 float v,l,h;CHECK(monMinute(SIG_ENGINE_SPEED,v)&&v>=5830);CHECK(monExtent(SIG_ENGINE_SPEED,l,h)&&h==1700);
 screen("max-vm");contains("60s max");monChange(0,1);screen("max-classic");contains("60s max");
 prefs.max60=0;CHECK(!monMinute(SIG_ENGINE_SPEED,v));monChange(0,7);screen("list-stats");contains("15 s");contains("MAX");
 for(int tab:{2,3}){
  resetPage();monChange(tab,tab==2?8:2);run(5);car.oil+=4;car.rail+=120;run(2);frame();act(A_REWIND,0);
  uint8_t subjects[3];CHECK(monSubjects(subjects)==3);
  for(int i=0;i<3;i++)CHECK(subjects[i]==monId(tab,i));
  CHECK(monPeakSubject()==subjects[0]);act(A_REWINDPEAK,0);CHECK(reviewAt==peakAt(*moment,subjects[0]));
  toastUntil=0;reviewAt=0;screen(tab==2?"temps-rewind":"rail-rewind");contains(nameOf(subjects[0]));
  monAt=5;open(VM_DELTA);screen(tab==2?"temps-change":"rail-change");contains(nameOf(subjects[0]));
  if(tab==2)contains("+7 °F");
 }
 resetPage();monChange(3,3);f.rec.km=4.3f;frame();act(A_REWIND,0);act(A_REWINDDASH,0);reviewAt=1;
 screen("trip-history");contains("At capture only");CHECK(!monAtCapture(SLOT_FAN_AVERAGE));
 resetPage();CHECK(flat(SIG_RUN_TIME));CHECK(!strcmp(write(SIG_RUN_TIME,3599).unit,"min:s"));
 CHECK(!strcmp(write(SIG_RUN_TIME,4850).unit,"h:min"));CHECK(!strcmp(write(SIG_RUN_TIME,4850).s,"1:20"));
 monChange(0,14);mon.fields[0][9][0]=SIG_RUN_TIME;store.set(SIG_RUN_TIME,4850,VALID,fakeNow,fakeNow);
 screen("time-dial");contains("h:min");contains("no dial scale");
 resetPage();prefs.back=1;page=1;act(A_REWIND,0);run(16);frame();CHECK(view==V_REWIND);
 lastTouch=fakeNow;open(V_SETTINGS);run(16);frame();CHECK(view==V_SETTINGS);
 home();lastTouch=fakeNow;run(16);frame();CHECK(page==0);
 resetPage();sel=SIG_BOOST_ACTUAL_A;open(V_DETAIL);screen("boost-graph");
 contains("Min");contains("Avg");contains("Max");
 CHECK(monitorLabels().find("vacuum")==std::string::npos);
 bool expanded=false;
 for(int i=0;i<zoneCount;i++)if(zones[i].tap==A_DRAG&&zones[i].arg==D_GRAPH)expanded=zones[i].h>=100;
 CHECK(expanded);
 open(VM_INFO);screen("boost-info");contains("Sample age");contains("Update rate");contains("Hz");
 CHECK(monitorLabels().find("vacuum")==std::string::npos);
 resetPage();open(VM_NUMBERS);screen("numbers");contains("60 s peak");contains("Main pair only");
 CHECK(monitorLabels().find("Peak labels")==std::string::npos);
 tap(275,169);CHECK(prefs.quiet);tap(210,169);CHECK(!prefs.quiet);
 resetPage();
 auto &module=f.faults[0];module.observed=true;module.complete=true;module.observedMs=fakeNow;
 module.count=1;codeModule=0;codeAt=0;open(V_CODE);
 for(const auto &code:TOUCH_CODE){
  module.records[0].code=uint32_t(code.code)<<8;module.records[0].status=9;
  screen("confirmed-code");contains("Active");contains("Confirmed");
 }
 module.records[0].code=0x030100;module.records[0].status=0;
 screen("pending-code");contains("Misfire, cylinder 1");contains("Pending");contains("Not confirmed");
 CHECK(monitorLabels().find("plug or coil")==std::string::npos);
 module={};
 resetPage();sel=SIG_DID_39C1;open(V_DETAIL);screen("boost-title");contains("Boost target?");
 open(VM_INFO);sel=SIG_ENGINE_SPEED;screen("rpm-info");contains("Shift light");
 sel=SIG_CONTROL_MODULE_VOLTAGE;screen("volts-info");contains("Normal");
}
void phoneFreeSetup(){
 resetPage();f.car=false;f.adapter=false;f.phone=false;f.bonded=false;
 fakeCX=0;store.begin();fakeNow+=3000;frame();settle();
 screen("cx-first");contains("Set up OBDLink CX");contains("Car adapter");
 tap(148,150);CHECK(view==V_CX);screen("cx-setup");contains("No CX selected");
 tap(130,160);CHECK(view==V_CX_LIST&&scans==1);screen("cx-search");contains("Searching...");
 auto seen=[](int count){
  fakeScan={};fakeScan.scan=2;fakeScan.seenCount=count;
  for(int i=0;i<count;i++){
   auto &item=fakeScan.seen[i];adapterFormat(0x0200000000abull+i,item.address);
   snprintf(item.name,sizeof(item.name),"%s",i==0?"OBDLink MX+":i==1?"ELM327":i==2?"OBDLink CXfake":"OBDLink CX");
   item.obd=true;
  }
 };
 seen(3);screen("cx-none");contains("No OBDLink CX found");tap(100,65);
 CHECK(view==V_CX_LIST&&selections==0);
 tap(145,209);CHECK(scans==2);seen(7);screen("cx-many");contains("Next");
 tap(241,205);screen("cx-page2");contains("02:00:00:00:00:b1");
 tap(24,63);CHECK(view==V_CX_CONFIRM);screen("cx-confirm");contains("Use this CX?");
 tap(38,208);CHECK(view==V_CX_LIST&&selections==0);
 tap(22,60);fakeScan.scanAgoMs=60001;tap(230,209);
 CHECK(view==V_CX_LIST&&selections==0);toastUntil=0;screen("cx-expired");contains("Search expired");
 tap(150,209);seen(4);screen("cx-single");tap(32,60);CHECK(view==V_CX_CONFIRM);
 // A new phone scan cannot silently replace a row that was being confirmed.
 adapterFormat(0x0200000000cdull,fakeScan.seen[3].address);
 tap(230,208);CHECK(view==V_CX_LIST&&selections==0);
 toastUntil=0;frame();tap(32,60);f.saveFails=true;tap(230,208);
 CHECK(view==V_CX_CONFIRM&&selections==0);contains("Could not save adapter");f.saveFails=false;
 // A speed update between opening and confirming also blocks the change.
 store.set(SIG_VEHICLE_SPEED,25,VALID,fakeNow,fakeNow);tap(230,208);
 CHECK(view==V_CX_CONFIRM&&selections==0);contains("Park before changing");
 toastUntil=0;store.set(SIG_VEHICLE_SPEED,0,VALID,fakeNow,fakeNow);frame();tap(230,207);
 CHECK(view==V_PAGE&&page==PG_DRIVE&&selections==1&&fakeCX==0x0200000000cdull);
 toastUntil=0;frame();tap(285,222);tap(227,59);tap(222,217);tap(57,61);CHECK(view==V_LINK);
 screen("cx-connection");contains("Car adapter");tap(157,212);CHECK(view==V_CX);
 screen("cx-saved");contains("Pair again");tap(155,211);screen("cx-repair");contains("saved Bluetooth bond");
 tap(46,211);CHECK(view==V_CX&&repairs==0);
 tap(155,211);tap(236,206);CHECK(view==V_PAGE&&repairs==1);
 toastUntil=0;f.car=true;f.adapter=true;run(4);settle();screen("cx-live");CHECK(!phoneConnected()&&live());
 open(V_CX);screen("cx-locked");contains("Park before changing");tap(137,163);CHECK(scans==3);
}
int main(int argc,char **argv){
 if(argc>1)folder=argv[1];
 store.begin();viewsBegin();fakeNow=100000;touchUiBegin();wobble=0;run(25);settle();
 alertsAndTouches();layouts();phone();presetsAndEditors();historyAndInfo();phoneFreeSetup();
 puts("monitor regressions: ok");
}
