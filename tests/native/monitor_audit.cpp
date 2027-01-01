// The production replay drives these checks, including calculated channels.
// A frame must be visually identical before and after invalidating the cache.
#define main oldChecks
#define REAL_TOUCH_PREVIEW
#include "test_touch.cpp"
#undef main
#include "touch_ui.cpp"
#include <set>
int monitorBounds(const char*);
static int checked=0,overlap=0,cacheErrors=0,targets=0,cached=0,lostFrames=0;
void inspect(const std::string&tag,bool capture=false){
 frame();checked++;overlap+=monitorBounds(tag.c_str());
 if(gfxOverflow()){printf("no room %s\n",tag.c_str());lostFrames++;}
 if(!full)for(int i=0;i<zoneCount;i++){
  const Zone &z=zones[i];
  if(z.tap==A_NONE)continue;
  const auto *under=zoneAt(z.x+z.w/2,z.y+z.h/2);
  if(z.x<0||z.y<0||z.w<1||z.h<1||z.x+z.w>320||z.y+z.h>240||under!=&z){
   printf("target %s #%d act %d @%d,%d,%d,%d\n",tag.c_str(),i,z.tap,z.x,z.y,z.w,z.h);targets++;
  }
 }
 if(capture){
  cached++;
  std::vector<uint16_t> pixels(glass,glass+TW*TH);
  shot(tag.c_str());if(!std::equal(pixels.begin(),pixels.end(),glass)){cacheErrors++;printf("stale %s\n",tag.c_str());}
 }
}
void simulated(int n){for(int j=0;j<n;j++){fakeNow+=100;previewTick(fakeNow);viewsTick(fakeNow);}}
int main(int argc,char **argv){
 if(argc>1)folder=argv[1];
 store.begin();viewsBegin();touchUiBegin();fakeNow=100000;f.car=false;f.adapter=false;previewBegin();
 CHECK(previewSetEnabled(true));simulated(1841);prefs.warm=0;prefs.full=1;lastTouch=fakeNow;
 // Compare the entire framebuffer at a single demo time with default controls.
 std::set<std::vector<uint16_t>> screens[2];
 for(int u=0;u<3;u++){
  setNight(u==1);settingSet(S_ALL,u==2);
  prefs.reach=u==2;prefs.max60=u!=2;
  if(u==1){previewSetScene(SCENE_SOAK);simulated(132);}
  if(u==2){previewSetScene(SCENE_COLD);simulated(85);}
  for(int q=0;q<4;q++){
   for(int k=0;k<monBase(q)+5;k++){
    monChange(q,k);
    for(int mode=0;mode<4;mode++){
     if(!q&&k<10){if(k==0)mon.rpm=mode<2;else settingSet(S_BAR,mode>=2);}
     if(mode>1&&(q||k>=10))break;
     lastTouch=fakeNow-(mode%2?12000:0);
     std::string tag=std::to_string(u)+"-"+std::to_string(q)+"-"+std::to_string(k)+"-"+std::to_string(mode);
     inspect(tag,true);CHECK(full==bool(mode%2));
     if(!u&&mode/2==(!q&&k==1))CHECK(screens[mode%2].emplace(glass,glass+TW*TH).second);
     if(full)tap(310,220);
    }
   }
   monChange(q,0);
  }
  page=0;
  for(auto &d:TOUCH_LABEL){
   sel=d.id;
   for(auto v:{V_DETAIL,VM_INFO,V_FOCUS}){home();open(v);inspect(std::string(touchUiPage())+"_"+std::to_string(u)+"_"+std::to_string(d.id),u==0);}
   home();mon.fields[0][0][0]=d.id;inspect("Primary_"+std::to_string(u)+"_"+std::to_string(d.id));
  }
  // Any reading may be put in any box of a shared layout or a Drive style.
  const int count=TOUCH_LABELS;
  for(int first=0;first<count;first+=2){
   uint8_t six[6];for(int j=0;j<6;j++)six[j]=TOUCH_LABEL[(first+j)%count].id;
   for(int k=1;k<15;k++){
    if(k<10)useSlots(six);
    monChange(0,k);if(k>=10)memcpy(mon.fields[0][monIndex(0)],six,MON_SLOTS[k-10]);
    for(int wide=0;wide<2;wide++){
     lastTouch=fakeNow-(wide?12000:0);inspect("any_"+std::to_string(u)+"_"+std::to_string(k)+"_"+std::to_string(wide)+"_"+std::to_string(six[0]));
     if(full)tap(310,220);
    }
   }
  }
  monDefaults();home();page=0;
  for(int v=1;v<=VM_DELTA;v++){
   if(v==V_LAYOUT||v==VM_DELTA||v==V_ALIGN||v==V_CLEAN)continue;
   home();page=0;monPick=255;monPage=0;
   if(v==V_REWIND)act(A_REWIND,0);else if(v==V_EDIT)act(A_EDIT,0);else open(v);
   if(v==V_SNAP)act(A_SNAP,0);
   if(v==V_PICK){for(int j=0;j<PICK_PAGES;j++){pick=j;inspect("picker_"+std::to_string(u)+"_"+std::to_string(j),true);}pick=0;}
   inspect("menu_"+std::to_string(u)+"_"+std::to_string(v),true);
  }
  home();page=4;inspect("more_"+std::to_string(u),true);
 }
 // Interrupted signals, cold history, and the transition to a real link.
 previewSetScene(SCENE_LOSS);simulated(292);lastTouch=fakeNow;
 for(int q=0;q<4;q++)for(int k=0;k<monBase(q)+5;k++){
  monChange(q,k);inspect("loss_"+std::to_string(q)+"_"+std::to_string(k),true);
 }
 monDefaults();home();page=0;frame();act(A_SNAP,0);act(A_REWIND,0);CHECK(held.have&&snap.have);
 f.car=true;previewTick(fakeNow);frame();CHECK(!previewActive()&&!held.have&&!snap.have&&view==V_PAGE);
 prefs=touchDefaults();prefs.warm=0;config.options.alertsOn=0;settingSet(S_ALL,0);
 run(16);lastTouch=fakeNow;
 // Real, unsimulated values use different labels, actions and warnings.
 for(int q=0;q<4;q++)for(int k=0;k<monBase(q)+5;k++){
  monChange(q,k);inspect("car_"+std::to_string(q)+"_"+std::to_string(k),true);
 }
 monDefaults();home();page=0;
 car.cool=113;run(.5f);lastTouch=fakeNow;
 for(int q=0;q<=4;q++){
  page=q;inspect("warn_"+std::to_string(q),true);
  lastTouch=fakeNow-11000;inspect("warnfull_"+std::to_string(q),true);lastTouch=fakeNow;
 }
 config.options.alertsOn=1;car.cool=125;run(1);frame();CHECK(zoneCount&&zones[0].tap==A_HUSH);
 inspect("alarm",true);tap(212,204);act(A_EVENT,0);inspect("last-alarm",true);
 act(A_REWINDDASH,0);inspect("alarm-data",true);
 home();car.cool=90;car.volts=9;run(2);inspect("voltage",true);
 car.volts=14;run(1);home();page=0;lastTouch=fakeNow;
 act(A_EDIT,0);inspect("edit",true);act(A_EDITCANCEL,0);
 home();open(V_CLEAN);cleanUntil=fakeNow+20000;inspect("clean",true);
 home();open(V_ALIGN);for(alignStep=0;alignStep<4;alignStep++)inspect("align_"+std::to_string(alignStep));
 alignStep=0;
 home();open(V_INTRO);introTab=1;inspect("originals",true);
 home();open(VM_LAYOUT);monPage=0;monSheet=1;inspect("formats",true);
 home();page=0;f.car=false;inspect("offline",true);
 prefs.reach=1;inspect("left-offline",true);
 for(auto &d:TOUCH_LABEL){
  sel=d.id;home();open(V_DETAIL);inspect("offline-detail_"+std::to_string(sel));
 }
 CHECK(screens[0].size()==45&&screens[1].size()==45);
 puts("distinct layouts: 45 with controls, 45 expanded");
 printf("checked=%d redraws=%d overlap=%d cache=%d targets=%d room=%d\n",checked,cached,overlap,cacheErrors,targets,lostFrames);
 return cacheErrors||overlap||targets||lostFrames;
}
