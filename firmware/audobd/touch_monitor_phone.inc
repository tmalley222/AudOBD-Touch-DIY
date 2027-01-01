// Included by touch_ui.cpp. The phone exchanges the active tab, four layout
// indexes, the Drive bars and main-pair switch, the three analysis channels,
// and each layout's own readings. Shared Drive fields travel in panels A/B.
// No calibration data, raw NVS bytes, padding or firmware-only flags on the wire.
namespace {
constexpr int profileCount(int q,int k){return k<5?MON_LENGTH[q][k]:MON_SLOTS[k-5];}
constexpr int profileSize(){
 int n=13;
 for(int q=0;q<4;q++)for(int k=0;k<10;k++)n+=profileCount(q,k);
 return n;
}
static_assert(profileSize()==TOUCH_PROFILE_BYTES,"Update phone profile version");
int hexDigit(char c){return c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?10+c-'A':-1;}
bool readMonitorProfile(const char *text,MonitorSetup &next,TouchPrefs &ui,uint8_t &tab){
 if(strlen(text)!=TOUCH_PROFILE_BYTES*2)return false;
 uint8_t data[TOUCH_PROFILE_BYTES];
 for(int i=0;i<TOUCH_PROFILE_BYTES;i++){
  const int h=hexDigit(text[2*i]),l=hexDigit(text[2*i+1]);
  if(h<0||l<0)return false;
  data[i]=h*16+l;
 }
 if(data[0]!=1||data[1]>PG_MORE||data[6]>1||data[8]>1||data[9]>1)return false;
 tab=data[1];next.rpm=data[6];ui.bars=data[7]|uint16_t(data[8])<<8;ui.quiet=data[9];
 memcpy(next.trace,data+10,3);
 for(auto id:next.trace)if(!monValid(id))return false;
 int n=13;
 for(int q=0;q<4;q++){
  if(data[2+q]>=monBase(q)+5)return false;
  next.layout[q]=data[2+q];
  for(int k=0;k<10;k++){
   auto row=next.fields[q][k];
   for(int i=0;i<profileCount(q,k);i++){
    const auto id=data[n++];if(!monValid(id))return false;
    // Allow an unchanged earlier customization, never introduce a new
    // unrelated signal into a named comparison.
    if(k<5&&i<MON_LOCK[q][k]&&id!=row[i]&&id!=TOUCH_LABEL[MON_BASE[q][k][i]].id)return false;
    if(q==3&&k==1&&(i&1)){
     bool valid=false;
     for(auto &pair:MON_PAIRS)if(row[i-1]==pair[0]&&id==pair[1])valid=true;
     if(!valid)return false;
    }
    row[i]=id;
   }
  }
 }
 if(next.layout[0]>0&&next.layout[0]<10)ui.face=MON_FACE[next.layout[0]];
 return true;
}
}
const char *touchMonitorProfile(){
 static char out[TOUCH_PROFILE_BYTES*2+1];
 constexpr char digits[]="0123456789ABCDEF";int n=0;
 auto put=[&](uint8_t v){out[n++]=digits[v>>4];out[n++]=digits[v&15];};
 put(1);put(page);for(auto k:mon.layout)put(k);
 put(mon.rpm);put(prefs.bars&255);put(prefs.bars>>8);put(prefs.quiet);
 for(auto id:mon.trace)put(id);
 for(int q=0;q<4;q++)for(int k=0;k<10;k++)
  for(int i=0;i<profileCount(q,k);i++)put(mon.fields[q][k][i]);
 out[n]=0;return out;
}
uint32_t touchMonitorToken(){
 return ClipFile::crc(reinterpret_cast<const uint8_t *>(touchMonitorProfile()),2*TOUCH_PROFILE_BYTES);
}
const char *touchPhoneConfig(const GaugeConfig &next,const char *profile,uint32_t expected){
 bool shared=false;
 for(int p=0;p<2;p++){
  const auto &a=next.panels[p],&b=cfg().panels[p];
  if(a.count!=b.count||a.view!=b.view||memcmp(a.ids,b.ids,b.count))shared=true;
 }
 const bool changed=profile&&strcmp(profile,touchMonitorProfile());
 if(profile&&expected!=touchMonitorToken())return "Dashboard changed. Reload before applying.";
 if(shared||changed){
  if(prefs.lock)return "Unlock the layout on the gauge or phone first.";
  if(editing||view==V_PICK||view==VM_PREVIEW||view==VM_BANK_PICK||dragging!=D_NONE)
   return "Finish the edit on the gauge first.";
 }
 if(!changed)return screenApplyConfig(next)?nullptr:"Gauge settings could not be saved";
 if(view!=V_PAGE)return "Return to the dashboard before changing its layout.";
 // Stage and validate everything before touching the current configuration.
 // Static copies keep these records off the limited display task stack.
 static MonitorSetup proposed,previous;proposed=previous=mon;
 const auto saved=prefs;auto ui=prefs;uint8_t tab=page;
 if(!readMonitorProfile(profile,proposed,ui,tab)||!configValid(next))return "Invalid monitor layout";
 const bool saveUI=ui.face!=prefs.face||ui.bars!=prefs.bars||ui.quiet!=prefs.quiet;
 const bool saveLayout=memcmp(&proposed,&mon,sizeof(mon))!=0;
 if(saveUI){prefs=ui;if(!savePrefs()){prefs=saved;return "Display settings not saved";}}
 if(saveLayout)mon=proposed;
 const bool committed=!saveLayout||monSave();
 if(!committed||!screenApplyConfig(next)){
  bool restored=true;
  if(saveLayout&&committed){const auto rev=mon.rev;mon=previous;mon.rev=rev;restored=monSave();}
  else mon=previous;
  if(saveUI){prefs=saved;if(!savePrefs())restored=false;}
  return restored?"Settings not saved":"Save incomplete. Reload from the gauge.";
 }
 page=tab;handsOff=false;monFirst=false;lastTouch=millis();zoneCount=0;toastUntil=0;
 if(monPress.down){monPress.down=false;swallow=true;}
 return nullptr;
}
