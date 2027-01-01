// Adapter setup is a touchscreen client of the same OBD task as the phone.
// Never do a BLE scan on the draw thread or auto-pick the strongest signal.
namespace cx {
constexpr uint8_t PER_PAGE = 3;
constexpr uint32_t EXPIRES = 60000;
uint8_t offset = 0;
char rows[PER_PAGE][18] = {};
char chosen[18] = {};
uint64_t original = 0;
bool repair = false;

// A name is a discovery hint, not proof of identity. Require the user to
// confirm the address. Never select arbitrary ELM/FFF0 devices automatically.
bool matches(const AdapterSeen &item) {
 if (!item.obd) return false;
 const char *s = item.name;
 for (const char *p = "obdlinkcx"; *p; ++p) {
  while (*s == ' ' || *s == '-' || *s == '_') ++s;
  char c = *s++;
  if (c >= 'A' && c <= 'Z') c += 'a'-'A';
  if (c != *p) return false;
 }
 return !*s || *s == ' ' || *s == '-' || *s == '_';
}
const char *blocked() {
 if (previewActive()) return "Exit simulation or replay first";
 float speed; uint32_t at;
 const bool known = store.lastGood(SIG_VEHICLE_SPEED,speed,at);
 const auto age = known ? sampleAge(frameNow,at) : UINT32_MAX;
 if ((age < 30000 && speed > 0) || (obdLinkReady() && (age > 2000 || speed != 0)))
  return "Park before changing the adapter";
 return nullptr;
}
void button(int x,int y,int w,const char *title,uint8_t action,bool primary=false,uint8_t arg=0) {
 gfxRect(x+6,y+2,w-12,42,primary ? P->acc : P->up,6);
 gfxText(title,x+w/2,y+29,B17,primary ? BLACK : P->ink,AL_CENTER,w-22);
 zone(x,y,w,46,action,arg);
}
void setup() {
 sub("Car adapter");
 AdapterReport r; obdAdapterReport(r);
 const bool saved = r.address[0];
 const char *status = !saved ? "No CX selected" : obdLinkReady() ? "Receiving car data" :
     r.connected ? "Waiting for ignition" : linkNow().title;
 gfxText(status,160,65,B20,P->ink,AL_CENTER,302);
 gfxText(saved ? r.address : "Park first. Close other OBD apps.",160,92,T15,P->mute,AL_CENTER,302);
 if (const char *reason = blocked()) {
  gfxText(reason,160,149,B17,P->warn,AL_CENTER,300);
  return;
 }
 gfxText("Replug your CX to open pairing for 5 min.",160,129,T15,P->mute,AL_CENTER,304);
 if (r.scan == 1) {
  gfxText("Searching...",160,186,B17,P->acc,AL_CENTER);return;
 }
 button(8,140,304,"Find adapters",A_CX_SCAN,true);
 if (saved) button(8,189,304,"Pair again",A_CX_REPAIR);
}
void results() {
 sub("Choose your CX");
 AdapterReport r; obdAdapterReport(r);
 if (r.scan == 1) {
  gfxText("Searching...",160,116,B20,P->ink,AL_CENTER);
  gfxText("Keep the CX plugged in",160,145,T15,P->mute,AL_CENTER);
  return;
 }
 const bool valid = r.scan == 2 && r.scanAgoMs <= EXPIRES;
 uint8_t count = 0;
 uint8_t ids[ADAPTER_SEEN_MAX];
 if (valid) for (uint8_t i=0; i<r.seenCount; ++i)
  if (matches(r.seen[i])) ids[count++] = i;
 if (offset >= count) offset = 0;
 if (!count) {
  gfxText(valid ? "No OBDLink CX found" : "Search expired",160,85,B20,P->ink,AL_CENTER);
  gfxText("Close other OBD apps, replug the CX",160,117,T15,P->mute,AL_CENTER,300);
  gfxText("and try again. Other adapters are hidden.",160,138,T15,P->mute,AL_CENTER,304);
 }
 for (uint8_t i=0; i<PER_PAGE && i+offset<count; ++i) {
  const auto &item = r.seen[ids[i+offset]];
  snprintf(rows[i],sizeof(rows[i]),"%s",item.address);
  char title[36];snprintf(title,sizeof(title),"OBDLink CX   %s",rows[i]);
  button(2,42+47*i,316,title,A_CX_PICK,false,i);
 }
 button(2,188,count>PER_PAGE ? 158 : 316,"Scan again",A_CX_SCAN);
 if (count>PER_PAGE) button(160,188,158,"Next",A_CX_NEXT);
}
void confirm() {
 sub(repair ? "Pair again" : "Use this CX?");
 gfxText("OBDLink CX",160,69,B20,P->ink,AL_CENTER);
 gfxText(chosen,160,98,B17,P->acc,AL_CENTER);
 if (const char *reason = blocked()) {
  gfxText(reason,160,146,B16,P->warn,AL_CENTER,302);return;
 }
 gfxText(repair ? "This removes the saved Bluetooth bond." :
    original ? "This replaces your saved adapter." : "Check the address matches your adapter.",
    160,134,T15,P->mute,AL_CENTER,304);
 gfxText(repair ? "Replug the CX before continuing." : "Only continue while parked.",160,155,T15,P->mute,AL_CENTER,302);
 button(4,181,154,"Cancel",A_BACK);
 button(162,181,154,repair ? "Pair again" : "Use this CX",A_CX_CONFIRM,true);
}
void action(uint8_t a,uint8_t arg) {
 if (const char *reason = blocked()) { say(reason);return; }
 AdapterReport r; obdAdapterReport(r);
 if (r.scan == 1) {say("Search in progress");return;}
 if (a == A_CX_SCAN) {
  offset = 0; obdAdapterScan(); open(V_CX_LIST);return;
 }
 if (a == A_CX_NEXT) {offset += PER_PAGE;return;}
 if (a == A_CX_REPAIR) {
  if (!r.address[0]) return;
  original = carLink.adapter();repair = true;
  snprintf(chosen,sizeof(chosen),"%s",r.address);
  open(V_CX_CONFIRM);return;
 }
 if (a == A_CX_PICK) {
  if (arg >= PER_PAGE) return;
  original = carLink.adapter();repair = false;
  snprintf(chosen,sizeof(chosen),"%s",rows[arg]);
 }
 if (original != carLink.adapter()) {
  if (view==V_CX_CONFIRM) back();
  say("Adapter changed. Try again.");return;
 }
 if (!repair) {
  bool fresh = false;
  if (r.scan == 2 && r.scanAgoMs <= EXPIRES)
   for (uint8_t i=0; i<r.seenCount; ++i)
    if (matches(r.seen[i]) && !strcmp(r.seen[i].address,chosen)) fresh = true;
  if (!fresh) {
   if (view==V_CX_CONFIRM) back();
   say("Scan again");return;
  }
 }
 if (a == A_CX_PICK) {open(V_CX_CONFIRM);return;}
 if (a != A_CX_CONFIRM || view != V_CX_CONFIRM) return;
 if (repair) {
  if (!original || strcmp(chosen,r.address)) {say("Adapter changed. Try again.");return;}
  obdAdapterPairAgain();
 } else {
  const char *why = nullptr;
  if (!obdAdapterSelect(chosen,why)) {say(why ? why : "Could not save adapter");return;}
 }
 home();page = PG_DRIVE; say(repair ? "Pairing again" : "CX saved. Connecting...");
}
} // namespace cx
