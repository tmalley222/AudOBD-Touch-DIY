// Vehicle Monitor. Built with experiments/build-firmware.sh monitor.
// Only the drawing and navigation live here. The existing Touch still owns
// the car link, alarms, data freshness, calibration and the phone protocol.
constexpr uint8_t MON_SIZE=10,MON_PAGE_COUNT=4;
constexpr const char* MON_THEME[10]={"Vehicle Monitor","Classic","Spotlight","Strips","Corners","Duo","Grid","List","Twin","Dial + 3"};
constexpr uint8_t MON_FACE[10]={FACE_CLASSIC,FACE_CLASSIC,FACE_SPOTLIGHT,FACE_STRIPS,FACE_CORNERS,FACE_DUO,FACE_GRID,FACE_LIST,FACE_TWIN,FACE_DIAL};
constexpr const char* MON_MODE[3][5]={
 {"Boost history","Boost control","Throttle","Engine output","Boost by RPM"},
 {"Temp zones","Warm-up","Charge air","Cooling","Air path"},
 {"Mixture","Bank readings","Rail pressure","Tank & trip","Fuel balance"}
};
constexpr const char* MON_FORMAT[5]={"One reading","Side by side","Six readings","Three traces","Single dial"};
constexpr uint8_t MON_LENGTH[4][5]={{6,0,0,0,0},{4,5,3,6,4},{6,3,5,4,5},{6,8,6,5,5}};
constexpr uint8_t MON_LOCK[4][5]={{0},{1,2,2,2,4},{0,3,3,2,5},{3,0,3,1,5}};
constexpr uint8_t MON_SLOTS[5]={1,2,6,3,1};
constexpr uint8_t MON_PAIRS[5][2]={
 {SIG_LAMBDA_B1S1,SIG_LAMBDA_B2S1},{SIG_STFT_B1,SIG_STFT_B2},{SIG_LTFT_B1,SIG_LTFT_B2},
 {SLOT_TRIM_1,SLOT_TRIM_2},{SIG_O2_B1S1_CURRENT,SIG_O2_B2S1_CURRENT}};
constexpr const char *PAIR_NAME[5]={"Lambda","Short trim","Long trim","Total trim","O2 current"};
struct MonitorSetup {
 uint16_t version,bytes;uint32_t rev;
 uint8_t layout[4],fields[4][10][8],boot,hidden,rpm,previous;
 uint8_t trace[3],useTrace;
 uint32_t crc;
};
MonitorSetup mon;
uint8_t monPage=0,monSheet=0,monPick=255,monPreset=0,monBank=0;
uint32_t monStart=0;
bool monPlaying=false,monFirst=true;
struct MonitorPress{
 bool down=false;uint8_t pageAt=0,viewAt=0;Zone target={};
 void start(const Zone *z){down=true;pageAt=page;viewAt=view;target=z?*z:Zone{};}
 bool matches(const Zone *z)const{
  Zone current=z?*z:Zone{};
  return page==pageAt&&view==viewAt&&target.tap==current.tap&&target.arg==current.arg&&
    target.hold==current.hold&&target.holdArg==current.holdArg;
 }
} monPress;
float monAt=-1;bool editTrace=false;
int monBase(int q){return q==0?10:5;}
int monIndex(int q){int k=mon.layout[q];return k>=monBase(q)?5+k-monBase(q):q?k:0;}
int monCount(int q){int i=monIndex(q);return i>=5?MON_SLOTS[i-5]:MON_LENGTH[q][i];}
const char *monName(int q,int k){
 if(k>=monBase(q))return MON_FORMAT[k-monBase(q)];
 return q?MON_MODE[q-1][k]:MON_THEME[k];
}
bool monValid(uint8_t id){return known(id)&&touchLabel(id);}
// Indices here are the channel order in touch_labels.h, also used by the
 // recorded A6 preview. Only durable firmware signal IDs are saved in NVS.
constexpr uint8_t MON_BASE[4][5][8]={
  {{0,3,8,7,10,14}},
  {{3,0,6,10},{3,4,0,5,6},{6,29,15},{0,5,63,15,10,3},{3,63,10,6}},
  {{8,7,9,10,11,12},{8,7,9},{10,70,78,11,12},{74,75,7,8},{12,11,10,70,78}},
  {{42,44,61,59,60,45},{42,43,49,51,50,52,59,60},{45,46,62,0,15,54},{13,54,100,99,101},{42,44,61,59,60}}
 };
// Older records can contain user replacements in what are now defining positions.
bool monCustom(int q,int k){
 if(!q||k>=5)return false;
 for(int i=0;i<MON_LOCK[q][k];i++)if(mon.fields[q][k][i]!=TOUCH_LABEL[MON_BASE[q][k][i]].id)return true;
 return false;
}
const char *monName(int q){return monCustom(q,mon.layout[q])?"Custom":monName(q,mon.layout[q]);}
// Old saved profiles can point to a movie that is no longer on the board.
const char *monStartupName(){
 const uint8_t choice=touchStartup();
 if(choice==42)return "A6 night drive";
 if(choice==41)return "A6 reveal";
 return INTRO_NAME[choice>=32?IN_DRL+choice-32:choice];
}
void monDefaults(){
 constexpr uint8_t traces[][3]={{1,0,3},{3,0,6},{8,7,10},{42,44,43}};
 static_assert(TOUCH_LABELS>=103,"A6 reading catalog required");
 mon={};mon.version=7;mon.bytes=sizeof(mon);mon.rpm=1;mon.boot=prefs.intro!=IN_OFF&&clipMs(10)?2:0;
 for(int q=0;q<4;q++){
  for(int k=0;k<5;k++)for(int j=0;j<MON_LENGTH[q][k];j++)mon.fields[q][k][j]=TOUCH_LABEL[MON_BASE[q][k][j]].id;
  for(int k=0;k<5;k++)for(int j=0;j<MON_SLOTS[k];j++){
   int i=k==3?traces[q][j]:q==1&&k==1&&j==1?4:q==1&&j==4?63:q==1&&j==5?5:MON_BASE[q][0][j];
   mon.fields[q][k+5][j]=TOUCH_LABEL[i].id;
  }
 }
 memcpy(mon.trace,mon.fields[0][8],3);
}
uint32_t monChecksum(const MonitorSetup &m){return ClipFile::crc(reinterpret_cast<const uint8_t *>(&m),offsetof(MonitorSetup,crc));}
bool monRead(const char *key,MonitorSetup &m){
 if(store_.getBytesLength(key)!=sizeof(m)||store_.getBytes(key,&m,sizeof(m))!=sizeof(m)||
    m.version!=7||m.bytes!=sizeof(m)||m.crc!=monChecksum(m)||m.boot>2||m.hidden>1||m.rpm>1)return false;
 for(int q=0;q<4;q++){
  if(m.layout[q]>=monBase(q)+5)return false;
  for(int k=0;k<10;k++)for(int j=0;j<(k<5?MON_LENGTH[q][k]:MON_SLOTS[k-5]);j++)if(!monValid(m.fields[q][k][j]))return false;
 }
 for(auto id:m.trace)if(!monValid(id))return false;
 return true;
}
void monLoad(){
 MonitorSetup other={};bool first=monRead("vm7-a",mon),second=monRead("vm7-b",other);
 if(second&&(!first||int32_t(other.rev-mon.rev)>0))mon=other;
 else if(!first)monDefaults();
}
bool monSave(){
 mon.rev++;mon.crc=monChecksum(mon);
 if(store_.putBytes(mon.rev&1?"vm7-a":"vm7-b",&mon,sizeof(mon))==sizeof(mon))return true;
 monLoad();say("Could not save layout");return false;
}
bool monLegacy(int q){return !q&&mon.layout[0]>0&&mon.layout[0]<10;}
uint8_t monId(int q,int slot){
 if(q<0||q>3||slot<0||slot>=monCount(q))return SLOT_EMPTY;
 return monLegacy(q)?slotId(slot):mon.fields[q][monIndex(q)][slot];
}
uint8_t monitorField(){return editTrace?mon.trace[monPick]:monId(monPage,monPick);}
int monVisible(int q);
void monCommit(const uint8_t *ids,bool preset);
int monFind(uint8_t id){
 if(page>3)return -1;
 for(int i=0;i<monVisible(page);i++)if(monId(page,i)==id)return i;
 return -1;
}
void monReplace(uint8_t id){
 if(monPage>=4)return;
 uint8_t *a=editTrace?mon.trace:mon.fields[monPage][monIndex(monPage)];
 const int n=editTrace?3:monVisible(monPage);
 uint8_t changed[6];
 const bool drive=!editTrace&&monPage==PG_DRIVE;
 if(drive){memcpy(changed,a,n);a=changed;}
 if(monPick>=n||!monValid(id)||prefs.lock)return;
 const int fixed=editTrace||monIndex(monPage)>=5?0:MON_LOCK[monPage][monIndex(monPage)];
 if(monPick<fixed)return;
 for(int j=0;j<n;j++)if(a[j]==id){
  if(j<fixed){say("Already used by this layout");return;}
  a[j]=a[monPick];break;
 }
 a[monPick]=id;
 if(drive){monCommit(changed,false);if(view==V_PAGE)monPick=255;return;}
 if(!monSave())return;monPick=255;
 if(editTrace){editTrace=false;back();}else{page=monPage;home();}
}
void monChange(uint8_t q,uint8_t k){
 if(q>=4||k>=monBase(q)+5)return;
 if(prefs.lock){say("Layout locked");return;}
 if(!q&&k>0&&k<10&&!settingSet(S_FACE,MON_FACE[k]))return;
 if(mon.layout[q]!=k){mon.layout[q]=k;if(!monSave())return;}
 page=q;home();
}
bool monSetStyle(uint8_t face){
 for(int i=1;i<10;i++)if(MON_FACE[i]==face){if(mon.layout[0]==i)return true;mon.layout[0]=i;return monSave();}
 return false;
}
constexpr uint16_t MON_RED=rgb(0xf42b3c);
uint16_t monStrip(){return prefs.night?rgb(0x150e0b):rgb(0x0c0f12);}
float monSpan(){return review?15:touchGraphSeconds(prefs.graph);}
void monCaption(const char *s,float x,float y,float w,uint8_t f=B15,TAlign a=AL_LEFT){
 char label[48];snprintf(label,sizeof(label),"%s",s);
 for(char *p=label;*p;p++)if(*p>='a'&&*p<='z')*p-=32;
 gfxText(label,x,y,f,P->mute,a,w);
}
bool signedChannel(uint8_t id){
 return id==SIG_STFT_B1||id==SIG_STFT_B2||id==SIG_LTFT_B1||id==SIG_LTFT_B2||id==SLOT_MIXTURE||id==SLOT_TRIM_1||id==SLOT_TRIM_2||id==SLOT_RAIL_GAP;
}
const char *monLoop(Shown v,bool why);
int monLevel(uint8_t id,Shown v){
 if(!v.ok)return 0;
 const bool scrub=dragging==D_GRAPH&&graphAt>=0;
 if(id==SIG_CHARGE_AIR_TEMP_B1S1&&(scrub||view==V_PULLS)){
  const auto &o=opt();
  int status=thresholdLevel(v.v,o.iatWarn,o.iatAlarm);
  // A historic charge temperature must never be compared to today's ambient.
  if(scrub){
   float outside=back(SIG_AMBIENT_TEMP,graphAt);
   if(isfinite(outside)){
    int delta=thresholdLevel(v.v-outside,o.overWarn,o.overAlarm);
    if(delta>status)status=delta;
   }
  }
  return status;
 }
 if(scrub&&id==SIG_CONTROL_MODULE_VOLTAGE)
  return back(SIG_ENGINE_SPEED,graphAt)>=400?voltageLevel(v.v,opt()):0;
 return level(id,v);
}
void monReading(uint8_t id,Shown v,float x,float y,int h,float w,uint8_t uf=T13,TAlign a=AL_LEFT){
 if(!known(id))return;
 Text t=write(id,v);
 const uint16_t color=tone(monLevel(id,v));
 if(!v.ok){gfxFigures(!review&&dragging!=D_GRAPH&&tooHigh(id)?"327+":DASH,x,y,h,w,P->mute,a);return;}
 if(isWord(id)){gfxText(id==SIG_FUEL_SYSTEM_STATUS?monLoop(v,false):t.s,x,y,h>=25?B24:B17,color,a,w);return;}
 char s[28];snprintf(s,sizeof(s),"%s%s",signedChannel(id)&&v.v>0&&*t.s!='+'&&strspn(t.s,"0.")!=strlen(t.s)?"+":"",t.s);
 float uw=t.unit[0]?gfxWidth(t.unit,uf)+3:0;
 if(a==AL_RIGHT){
  int tall=h;gfxFigures(s,x-uw,y,h,w-uw,color,AL_RIGHT,&tall);
  if(uw)gfxText(t.unit,x,strcmp(t.unit,DEG)?y:y-tall+10,uf,P->mute,AL_RIGHT);
 }else{
  int tall=h;const float span=gfxFigures(s,x,y,h,w-uw,color,AL_LEFT,&tall);
  if(uw)gfxText(t.unit,x+span+3,strcmp(t.unit,DEG)?y:y-tall+10,uf,P->mute);
 }
}
void monValue(uint8_t id,float x,float y,int h,float w,uint8_t uf=T13,TAlign a=AL_LEFT){monReading(id,get(id),x,y,h,w,uf,a);}
void monHit(int i,float x,float y,float w,float h){
 if(review)return;
 uint8_t id=monId(page,i);const auto edit=prefs.lock?A_LOCKED:AM_FIELD;
 if(!known(id)){zone(x,y,w,h,edit,i,edit,i);return;}
 zone(x,y,w,h,A_OPEN,id,edit,i);
}
const TouchSeries &monLine(int x,int y,int w,int h,uint8_t id,float seconds,float lo,float hi,uint16_t c,bool dashed=false){
 auto &monSeries=touchWork<TouchSeries>();
 monSeries.last=-1;if(flat(id)||!(hi>lo))return monSeries;
 auto *curve=gfxCurve(x,w,1.5f,c,0,0,dashed);if(!curve)return monSeries;
 int last=-1;
 monSeries.read(id,seconds);
 if(monSeries.last<0)return monSeries;
 for(int i=0;i<=w;i++){
  const float v=monSeries.at(float(monSeries.last*(w-i))/w);
  if(!isfinite(v))continue;
  int yy=int(lrintf(y+h-h*clampTo((v-lo)/(hi-lo),0,1)));
  curve[i]=int16_t(yy*8);if(i==w)last=yy;
 }
 if(last>=0)gfxDisc(x+w,last,1.7f,c);
 return monSeries;
}
struct MonRange{
 float lo=INFINITY,hi=-INFINITY;
 bool valid()const{return hi>=lo;}
 void add(uint8_t id,float span){
  if(flat(id))return;
  float l,h,mean;
  if(id==SIG_BOOST_ACTUAL_A&&!review&&touchBoostPeak(span,h,l))hi=fmaxf(hi,h);
  if(touchSpan(id,span,l,h,mean)){lo=fminf(lo,l);hi=fmaxf(hi,h);}
  auto r=get(id);if(r.ok){lo=fminf(lo,r.v);hi=fmaxf(hi,r.v);}
 }
 void pad(uint8_t id){
  const auto *l=touchLabel(id);float p=fmaxf(.00001f,fmaxf((hi-lo)*.08f,l?(l->hi-l->lo)*.01f:0));lo-=p;hi+=p;
 }
};
void monTrend(uint8_t id,int x,int y,int w,int h,uint16_t color){
 MonRange r;r.add(id,monSpan());if(!r.valid())return;r.pad(id);
 monLine(x,y,w,h,id,monSpan(),r.lo,r.hi,color);
}
void monTicks(int x,int y,int w,int span){
 char text[14];snprintf(text,sizeof(text),MINUS "%d s",span);
 gfxText(text,x,y,T13,P->mute);gfxText("Now",x+w,y,T13,P->mute,AL_RIGHT);
}
void monMeter(uint8_t id,float x,float y,float w,float h,uint16_t under);
void monSupport(int first,int n,int y,int bottom,bool scales=false){
 const int height=bottom-y;gfxRect(0,y,320,height,monStrip());
 for(int i=0;i<n;i++){
  int x=i*320/n,w=(i+1)*320/n-x;uint8_t id=monId(page,i+first);if(!known(id)){monHit(i+first,x,y,w,height);continue;}
  if(n<4&&i)post(x,y+7,height-14);
  monCaption(id==SLOT_MIXTURE?"Mix error":nameOf(id),x+6,y+(scales&&!full?13:16),w-10,n==4?T14:B15);
  monValue(id,x+6,y+(full?52:height-(scales?14:8)),full?25:20,w-10,T13);
  if(scales)monMeter(id,x+6,full?y+66:bottom-9,w-14,4,monStrip());
  else if(full)monTrend(id,x+8,y+59,w-16,height-67,prefs.night?P->mute:rgb(0x91a8b9));
  monHit(i+first,x,y,w,height);
 }
}
void monTach(int y){
 auto val=get(SIG_ENGINE_SPEED);
 const float lim=clampTo(opt().shiftRpm,SHIFT_MIN,SHIFT_MAX),red=8+304*lim/SHIFT_MAX;
 gfxRect(8,y+22,304,7,P->line);gfxRect(red,y+22,312-red,7,P->red);
 if(val.ok){float rpm=clampTo(glide(SIG_ENGINE_SPEED,val),0,SHIFT_MAX)*grown;float pos=8+rpm*304/SHIFT_MAX;
  gfxRect(8,y+22,pos-8,7,P->ink);if(pos>red)gfxRect(red,y+22,pos-red,7,MON_RED);
  gfxRect(pos-1,y+20,2,10,P->ink);
 }
 for(int i=0;i<=SHIFT_MAX/200;i++){
  float u=roundf(8+304.f*i*200/SHIFT_MAX);bool major=i%5==0;uint16_t col=i*200>=lim?MON_RED:major?P->mute:P->dim;
  gfxRect(u,y+(major?14:17),1,major?7:4,col);
  if(major){char s[2]={char('0'+i/5),0};gfxFigures(s,u,y+11,11,15,col,AL_CENTER);}
 }
 gfxRect(red,y+17,1.5f,14,MON_RED);
}
// A peak badge always covers one minute. Graph statistics use the plotted interval.
bool monMinute(uint8_t id,float &peak){
 if(flat(id)||review||!prefs.max60)return false;
 float lo,hi;const auto v=get(id);
 if(!touchRange(id,lo,hi)){
  if(!v.ok)return false;
  lo=hi=v.v;
 }else if(v.ok){lo=fminf(lo,v.v);hi=fmaxf(hi,v.v);}
 peak=lowCounts(id)?lo:hi;
 return true;
}
void monPeak(uint8_t id,float right,float y,float w){
 float v;if(!monMinute(id,v))return;
 char s[32];snprintf(s,sizeof(s),"60s %s %s",lowCounts(id)?"min":"max",write(id,v).s);
 gfxText(s,right,y,T12,P->mute,AL_RIGHT,w);
}
void monPair(bool engine){
 Headline msg={};int y=engine&&full?(warning(msg)?18:6):38;bool tach=engine||mon.rpm;
 if(tach){monTach(y);y+=33;}
 int end=engine?145:prefs.quiet?(full?240:200):148;
 for(int i=0;i<2;i++){
  int x=i*160;uint8_t id=monId(page,i+int(engine));
  if(i)post(x,y+9,end-y-19);
  monCaption(nameOf(id),x+11,y+18,prefs.max60&&!engine?65:138,B15);
  if(!engine)monPeak(id,x+151,y+18,73);
  monValue(id,x+11,end-11,end-y>100?55:38,139,T14);
  monHit(i+int(engine),x,y,160,end-y);
 }
 if(engine||!prefs.quiet)monSupport(engine?3:2,engine?3:4,end,full?240:200);
}

// Every graph shares the same time origin. Related channels share a scale
// only when the dimensions match. Retain missing samples as breaks.
void monComparison(int y,int height,uint8_t a,uint8_t b,float span){
 const bool pair=b!=SLOT_EMPTY;
 if(flat(a)&&(!pair||flat(b))){gfxText("No graph for this reading",160,y+height/2+5,T15,P->mute,AL_CENTER);return;}
 const int bottom=y+height;
 MonRange r;r.add(a,span);
 // The display drops the unit for RPM and lambda. Those still need separate axes.
 const bool sameUnits=!strcmp(unitOf(a),unitOf(b))&&
  (*unitOf(a)||a==b||(a<SIG_COUNT&&b<SIG_COUNT&&!strcmp(SIGNALS[a].unit,SIGNALS[b].unit)));
 if(pair&&!sameUnits){
  monTrend(a,11,y,297,height/2-3,P->ink);
  monTrend(b,11,y+height/2+3,297,height/2-3,P->acc);return;
 }
 if(pair)r.add(b,span);
 if(!r.valid()){gfxText("Waiting for readings",160,y+height/2+5,T15,P->mute,AL_CENTER);return;}
 r.pad(a);const bool zero=r.lo<0&&r.hi>0;
 int x=zero?19:10,w=310-x;
 for(int j=0;j<6;j++)gfxRect(x+w*j/5.f,y,1,height,P->line);
 rule(x,bottom,w);
 if(zero){float z=y+height*r.hi/(r.hi-r.lo);gfxRect(x,z,w,1,P->dim);gfxText("0",9,z+4,T13,P->mute,AL_CENTER);}
 const auto &monSeries=monLine(x,y,w,height,a,span,r.lo,r.hi,P->ink);
 if(pair)monLine(x,y,w,height,b,span,r.lo,r.hi,P->acc,true);
 if(!pair){
  float peak=-INFINITY;int at=-1;
  for(int j=0;j<=monSeries.last;j++){
   float v=monSeries.value[j];
   if(v>peak){at=monSeries.last>0?int(lrintf(j*span*4/monSeries.last)):0;peak=v;}
  }
  float age,best;
  if(a==SIG_BOOST_ACTUAL_A&&!review&&touchBoostPeak(span,best,age)&&best>=peak){peak=best;at=int(age*4);}
  if(at>=0)gfxDisc(x+w*(1-at/(span*4)),y+height*(r.hi-peak)/(r.hi-r.lo),2.8f,P->acc);
 }
}
void monPower(int top){
 const uint8_t id=monId(page,0);
 const int high=full?57:43;
 monCaption(nameOf(id),10,top+16,126);
 MonRange r;r.add(id,monSpan());
 auto t=write(id,r.hi);char s[46];
 if(flat(id))snprintf(s,sizeof(s),"Value only");
 else if(r.valid())snprintf(s,sizeof(s),"%d s peak %s %s",int(monSpan()),t.s,t.unit);else snprintf(s,sizeof(s),"Peak " DASH);
 gfxText(s,10,top+35,T15,P->mute,AL_LEFT,138);
 monValue(id,310,top+high-10,full?38:29,165,T15,AL_RIGHT);
 monComparison(top+high,125-top-high,id,SLOT_EMPTY,monSpan());
 if(!flat(id))monTicks(10,141,300,int(monSpan()));monHit(0,0,top,320,148-top);
 monSupport(1,3,148,full?240:200);
}
void monTrim(uint8_t id,int y,int h,const char*label){
 Shown s=get(id);monCaption(label,10,y+h*.5f+5,70);
 gfxRect(84,y+h*.5f-2,145,4,P->line);gfxRect(156,y+h*.5f-7,1,14,P->mute);
 if(s.ok){const float d=clampTo(s.v/20,-1,1)*72;gfxRect(156+fminf(0,d),y+h*.5f-2,fabsf(d),4,tone(level(id,s)));}
 monValue(id,310,y+h*.5f+(h>40?11:8),h>40?23:17,76,T13,AL_RIGHT);
}
// One reading across the strip at the bottom, with its graph beside it.
void monWide(int slot,int y,int bottom){
 const uint8_t id=monId(page,slot);gfxRect(0,y,320,bottom-y,monStrip());
 monCaption(nameOf(id),10,y+17,120);monValue(id,10,bottom-(full?18:9),full?38:23,flat(id)?300:118,T14);
 monTrend(id,140,y+9,170,bottom-y-18,prefs.night?P->mute:rgb(0x91a8b9));monHit(slot,0,y,320,bottom-y);
}
void monTwin(int top,int k){
 const bool balance=page==PG_FUEL&&k==4,rail=page==PG_FUEL&&k==2,pedal=page==PG_POWER&&k==2;
 const int cols=balance||rail?3:2,height=full?63:53,span=balance?30:int(monSpan()),end=balance&&!full?137:148;
 for(int j=0;j<cols;j++){
  const int x=j*320/cols,w=(j+1)*320/cols-x;uint8_t id=monId(page,j);
  if(j)post(x,top+6,height-14);
  if(j<2)for(int n=0;n<(j?3:1);n++)gfxRect(x+10+n*7,top+11,j?5:18,2,j?P->acc:P->ink);
  const char *name=j>1?rail?nameOf(id):"Mix error":id==SIG_LAMBDA_COMMANDED?"Target":id==SIG_LAMBDA_B1S1?"Lambda":id==SIG_CHARGE_AIR_TEMP_B1S1?"Bank 1":id==SIG_CHARGE_AIR_TEMP_B2S1?"Bank 2":nameOf(id);
  monCaption(name,x+(j<2?34:10),top+16,w-(j<2?40:14));monValue(id,x+10,top+height-5,full?35:25,w-(cols>2?14:21),cols>2?T13:T14);
  monHit(j,x,top,w,end-top);
 }
 const int y=top+height+3;
 monComparison(y,end-y-19,monId(page,0),monId(page,1),span);if(!flat(monId(page,0))||!flat(monId(page,1)))monTicks(10,end-4,300,span);
 if(pedal){monWide(2,148,full?240:200);return;}
 if(balance){
  const int low=full?240:200,h=(low-end)/2;rule(8,end,304);monTrim(SLOT_TRIM_1,end,h,"Trim 1");monTrim(SLOT_TRIM_2,end+h,h,"Trim 2");
  zone(0,end,320,h*2,A_VIEW,V_BANKS);
 }else monSupport(rail?3:2,page==PG_FUEL&&k==0?4:3,148,full?240:200);
}
bool monTemp(uint8_t id){return id==SLOT_OVER||(id<SIG_COUNT&&!strcmp(SIGNALS[id].unit,"degC"));}
const char*monState(uint8_t id,Shown r,uint16_t &col){
 col=P->ink;if(!r.ok){col=P->mute;return DASH;}
 const int l=monLevel(id,r);const auto *s=touchLabel(id);
 if(l>0){col=tone(l);if(!monTemp(id))return l==2?"Alarm":"Warning";return l==2?"Limit":"Hot";}
 if(!banded(s))return id==SIG_AMBIENT_TEMP?"Outside":"";
 const bool fluid=id==SIG_OIL_TEMP||id==SIG_ATF_TEMP||id==SIG_COOLANT_TEMP;
 if(r.v<s->bandLo){col=P->cold;return fluid?"Cool":"Low";}
 if(r.v>s->bandHi){col=P->warn;return "High";}
 return fluid?"Warm":"In range";
}
void monScale(uint8_t id,Shown v,int x,int y,int w){
 const auto *d=touchLabel(id);if(!v.ok||!d)return;
 if(!banded(d))monTrend(id,x,y-5,w,10,P->mute);else monMeter(id,x,y-2,w,4,y>(full?184:157)?monStrip():BLACK);
}
void monTemps(int top,int bottom){
 const int low=bottom-(full?56:43),h=(low-top)/2;
 gfxRect(0,low,320,bottom-low,monStrip());post(160,top+3,bottom-top-7);rule(8,top+h,304);rule(0,low,320);
 for(int i=0;i<6;i++){
  bool small=i>3;int x=i%2*160,y=small?low:top+i/2*h,b=small?bottom:y+h;
  uint8_t id=monId(page,i);const auto r=get(id);uint16_t c;const char *label=monState(id,r,c);
  monCaption(nameOf(id),x+10,y+(small?16:17),117,small?T14:B15);
  if(r.ok){
   float v=back(id,10);
   if(isfinite(v)){int d=(r.v-v>.2f)?-1:(v-r.v>.2f)?1:0;
    if(d){int X=x+145,Y=y+12;gfxLine(X,Y-6,X,Y+6,1.6f,c);for(int k:{-1,1})gfxLine(X,Y+d*6,X+k*4,Y+d*2,1.6f,c);}
   }
  }
  if(!small){
   monValue(id,x+9,b-(full?17:12),full?32:23,83,T13);
   gfxText(label,x+150,b-(full?18:14),B15,c,AL_RIGHT,54);monScale(id,r,x+10,b-(full?9:6),140);
   if(id==SIG_OIL_TEMP&&r.ok&&r.v<80){
    float s=touchSlope(id),mins=s>.1f?(80-r.v)/s:50;
    if(mins<40){char eta[22];snprintf(eta,sizeof(eta),"~%d min",mins<1?1:int(lrintf(mins)));gfxText(eta,x+128,y+16,T13,c,AL_RIGHT);}
   }
  }else{
   monValue(id,x+9,b-(full?7:5),full?23:18,81,T13);monScale(id,r,x+92,b-(full?17:13),57);
  }
  monHit(i,x,y,160,b-y);
 }
}
void monBankTable(int top,int bottom){
 int h=(bottom-top-18)/4;post(160,top+3,bottom-top-7);
 for(int j=0;j<2;j++)gfxText(j?"Bank 2":"Bank 1",j*160+10,top+14,B15,P->mute);
 for(int i=0;i<8;i++){
  uint8_t id=monId(page,i);int x=i%2*160,y=top+18+i/2*h;
  rule(x+8,y,144);int pair=0;
  for(int k=0;k<5;k++)if(MON_PAIRS[k][i%2]==id)pair=k;
  gfxText(PAIR_NAME[pair],x+9,y+h/2+4,T14,P->mute,AL_LEFT,65);
  monValue(id,x+152,y+h/2+6,full?20:17,78,T12,AL_RIGHT);
  if(pair>=1&&pair<=3){
   auto v=get(id);gfxRect(x+10,y+h-5,140,2,P->line);gfxRect(x+80,y+h-7,1,6,P->dim);
   if(v.ok){float st=clampTo(v.v/20,-1,1)*70;gfxRect(x+80+fminf(0,st),y+h-5,fabsf(st),2,tone(level(id,v)));}
  }
  monHit(i,x,y,160,h);
 }
}
// ---- The parts every layout is made of, after Vehicle Monitor: capital names,
// wide white figures, a scale, and the graph in whatever room is left.
bool monExtent(uint8_t id,float &lo,float &hi){      // lowest and highest over the time the graphs show
 if(flat(id))return false;
 MonRange r;
 r.add(id,monSpan());
 lo=r.lo;hi=r.hi;return r.valid();
}
constexpr uint16_t MON_COLD=rgb(0x376686),MON_HOT=rgb(0x98532b);
uint16_t monMid(){return prefs.night?P->dim:rgb(0x63737d);}
// Where a reading sits: zones for a temperature, a normal band, or a filled bar.
void monMeter(uint8_t id,float x,float y,float w,float h=4,uint16_t under=BLACK){
 const auto *d=touchLabel(id);const Shown v=get(id);if(!d||flat(id)||!(d->hi>d->lo))return;
 const uint16_t c=tone(monLevel(id,v));
 if(banded(d)){
  const bool temp=monTemp(id);
  gfxRect(x,y,w*.32f-1,h,temp?MON_COLD:P->line);gfxRect(x+w*.32f,y,w*.42f-1,h,monMid());gfxRect(x+w*.74f,y,w*.26f,h,temp?MON_HOT:P->line);
  if(v.ok){const float u=x+w*lane(*d,glide(id,v))*grown;gfxRect(u-2,y-3,5,h+6,under);gfxRect(u-1,y-2,3,h+4,c);}
  return;
 }
 gfxRect(x,y,w,h,P->line);const float zero=d->lo<0?share(*d,0):0;
 if(id==SIG_ENGINE_SPEED){const float r=share(*d,clampTo(opt().shiftRpm,SHIFT_MIN,SHIFT_MAX));gfxRect(x+w*r,y,w*(1-r),h,P->red);}
 if(v.ok){const float f=zero+(share(*d,glide(id,v))-zero)*grown;gfxRect(x+w*fminf(f,zero),y,fmaxf(1.5f,w*fabsf(f-zero)),h,c);}
 if(zero>0)gfxRect(x+w*zero,y-2,1,h+4,P->mute);
 float peak;if(monMinute(id,peak))gfxRect(x+(w-2)*share(*d,peak),y-2,2,h+4,P->acc);
}
void monPlot(uint8_t id,int x,int y,int w,int h,bool times){
 if(flat(id)||h<8)return;
 if(times){h-=15;for(int i=0;i<=4;i++)gfxRect(x+(w-1)*i/4,y,1,h,P->line);gfxRect(x,y+h,w,1,P->line);monTicks(x,y+h+13,w,int(monSpan()));}
 monTrend(id,x,y+1,w-1,h-3,times?P->ink:P->mute);
}
void monStats(uint8_t id,float x,float w,float y,float gap,bool stacked){
 float l,h,mean=NAN,lo,hi;if(!monExtent(id,lo,hi))return;
 touchSpan(id,monSpan(),l,h,mean);
 constexpr const char *name[]={"MAX","AVG","MIN"};const float v[]={hi,mean,lo};
 for(int i=0;i<3;i++){
  const float at=y+i*gap;char t[20];snprintf(t,sizeof(t),"%s",isfinite(v[i])?write(id,v[i]).s:DASH);
  gfxText(name[i],stacked?x+w:x,stacked?at-18:at,T12,P->mute,stacked?AL_RIGHT:AL_LEFT);
  gfxFigures(t,x+w,at,15,stacked?w:w-30,P->ink,AL_RIGHT);
 }
}
// A round step for a scale of about six numbers.
float monStep(float span){
 const float raw=span/6,p=powf(10,floorf(log10f(raw))),k=raw/p;
 return p*(k<1.5f?1:k<3.5f?2:k<7.5f?5:10);
}
// The number a reading is written as, for a scale in the driver's own units.
float monWritten(uint8_t id,float base){
 const Text t=write(id,base);const char *p=t.s;const bool less=!strncmp(p,MINUS,3);if(less)p+=3;
 return less?-float(atof(p)):float(atof(p));
}
void monDial(uint8_t id,float x,float y,float r,int cap){
 const auto *d=touchLabel(id);const Shown v=get(id);const uint16_t c=tone(monLevel(id,v));float room=r*1.5f;
 if(d&&!flat(id)&&d->hi>d->lo){
  arc(x,y,r,2,0,1,P->line);
  if(id==SIG_ENGINE_SPEED)arc(x,y,r,2,share(*d,clampTo(opt().shiftRpm,SHIFT_MIN,SHIFT_MAX)),1,P->red);
  else if(banded(d)&&monTemp(id)){arc(x,y,r,2,share(*d,d->bandLo),share(*d,d->bandHi),monMid());arc(x,y,r,2,share(*d,d->bandHi),1,MON_HOT);}
  auto mark=[&](float f,float from,float to,float w,uint16_t k){const float t=(.625f+f*.75f)*6.2831853f,s=sinf(t),q=-cosf(t);gfxLine(x+s*from,y+q*from,x+s*to,y+q*to,w,k);};
  const bool rpm=id==SIG_ENGINE_SPEED,figures=r>=56;
  const float a=monWritten(id,d->lo),b=monWritten(id,d->hi);
  if(b>a){
   const float step=monStep(b-a);float widest=0;
   for(int k=int(ceilf(a/step*2-.001f));k*step/2<=b+step*.01f;k++){
    const float n=k*step/2,f=(n-a)/(b-a);const bool big=!(k&1),red=rpm&&n>=opt().shiftRpm;
    mark(f,r-5,r-(big?11:8),big?1.6f:1,red?MON_RED:big?P->mute:P->dim);
    if(!big||!figures)continue;
    const float t=(.625f+f*.75f)*6.2831853f,s=sinf(t),q=-cosf(t),shown=rpm?n/1000:n;
    char text[14];snprintf(text,sizeof(text),"%s%.*f",shown<-.001f?MINUS:"",step<1&&!rpm?1:0,double(fabsf(shown)));
    const uint8_t font=r>90?T14:T12;const float w=gfxWidth(text,font),in=r-14-(fabsf(s)*w+fabsf(q)*9)/2;
    gfxText(text,x+s*in,y+q*in+4,font,red?MON_RED:P->mute,AL_CENTER);widest=fmaxf(widest,w*fabsf(s));
   }
   room=2*(r-(figures?18:13)-widest)-4;
  }
  float peak;if(monMinute(id,peak))mark(share(*d,peak),r-4,r+4,2,P->acc);
  if(v.ok){const float zero=d->lo<0&&!banded(d)?share(*d,0):0,f=zero+(share(*d,glide(id,v))-zero)*grown;arc(x,y,r,2.6f,zero,f,c);mark(f,r-9,r+4,3,P->ink);}
 }
 if(!known(id))return;
 const float base=y+cap*.5f-(r<56?5:0);
 if(v.ok&&isWord(id))gfxText(id==SIG_FUEL_SYSTEM_STATUS?monLoop(v,false):write(id,v).s,x,base,cap>=25?B24:B17,c,AL_CENTER,room);
 else gfxFigures(v.ok?write(id,v).s:tooHigh(id)?"327+":DASH,x,base,cap,room,v.ok?c:P->mute,AL_CENTER);
 gfxText(write(id,v).unit,x,base+(r<56?13:15),r<56?T12:T13,P->mute,AL_CENTER);
 monCaption(nameOf(id),x,y+r*(r>84?.76f:.72f),r*1.1f,r>80?B15:T14,AL_CENTER);
}
// One reading in its own box. The scale sits under the number; a graph goes
// below that, or beside the number when the box is low.
enum MonCell:uint8_t{MC_PLAIN,MC_BELOW,MC_BESIDE};
void monCell(int slot,int x,int y,int w,int h,int cap,MonCell plot){
 const uint8_t id=monId(page,slot);const int in=w-20,cy=y+(h<60?14:17);
 const bool peak=h>=70&&w>=150&&prefs.max60&&!flat(id);
 monCaption(nameOf(id),x+10,cy,peak?in-75:in);if(peak)monPeak(id,x+w-10,cy,73);
 const bool none=flat(id);
 const int base=plot==MC_BELOW&&!none?cy+cap+(h>=100?9:5):none&&h>=100?y+(h+cap)/2:y+h-(h<60?12:15);
 monValue(id,x+10,base,cap,plot==MC_BESIDE&&!none?in-43:in,T13);
 if(!none){
  monMeter(id,x+10,base+(h<60?5:8),in);
  if(plot==MC_BESIDE)monPlot(id,x+w-48,cy+6,38,base-cy-7,false);
  else if(plot==MC_BELOW)monPlot(id,x+10,base+(h>=100?20:16),in,y+h-base-(h>=100?22:20),w>=140&&y+h-base>=60);
 }
 monHit(slot,x,y,w,h);
}
void monCells(int n,int cols,int top,int bottom,int cap,MonCell plot){
 const int rows=n/cols,h=bottom-top;
 for(int i=0;i<n;i++){
  const int x=i%cols*320/cols,y=top+i/cols*h/rows;
  if(i&&i%cols==0)rule(8,y,304);
  monCell(i,x,y,(i%cols+1)*320/cols-x,top+(i/cols+1)*h/rows-y,cap,plot);
 }
 for(int i=1;i<cols;i++)post(i*320/cols,top+6,h-12);
}
// Rows of one number each, with its graph and the top and bottom of that graph.
void monRows(int top,int bottom,int span,const uint8_t *ids=nullptr){
 bool graphs=false;
 for(int j=0;j<3;j++)if(!flat(ids?ids[j]:monId(page,j)))graphs=true;
 const int h=(bottom-top-(graphs?14:0))/3;
 for(int i=0;i<3;i++){
  const int y=top+i*h;const uint8_t id=ids?ids[i]:monId(page,i);if(i)rule(8,y,304);
  monCaption(nameOf(id),10,y+(h>60?16:h>46?14:13),92,h>46?B15:T14);monValue(id,10,y+h-(h>46?7:5),h>60?32:h>46?23:20,flat(id)?290:96,T13);
  MonRange r;r.add(id,span);
  if(r.valid()){
   const Text hi=write(id,r.hi),lo=write(id,r.lo);const bool same=!strcmp(hi.s,lo.s);
   gfxText(hi.s,138,y+(same?h/2+5:15),T12,P->mute,AL_RIGHT,30);if(!same)gfxText(lo.s,138,y+h-6,T12,P->mute,AL_RIGHT,28);
   for(int k=0;k<=3;k++)gfxRect(144+166*k/3,y+5,1,h-9,P->line);
   r.pad(id);monLine(144,y+6,166,h-12,id,span,r.lo,r.hi,P->ink);
  }
  if(flat(id))gfxText("Value only",309,y+14,T13,P->mute,AL_RIGHT);
  if(ids)zone(0,y,320,h,A_OPEN,id);else monHit(i,0,y,320,h);
 }
 if(graphs)monTicks(144,bottom-3,166,span);
}
void monOne(int top,int bottom){
 const uint8_t id=monId(page,0);const bool tall=bottom-top>200;
 monCaption(titleOf(id),10,top+17,300,B16);
 if(flat(id)){monValue(id,10,top+(bottom-top+(tall?74:55))/2,tall?74:55,300,B20);monHit(0,0,top,320,bottom-top);return;}
 const int base=top+(tall?101:81);
 monValue(id,10,base,tall?74:55,tall?243:216,T15);
 monStats(id,tall?256:236,tall?54:74,top+(tall?41:37),tall?30:22,tall);
 monMeter(id,10,base+9,300,5);monPlot(id,10,base+22,300,bottom-base-24,true);
 monHit(0,0,top,320,bottom-top);
}
void monSingleDial(int top,int bottom){
 const uint8_t id=monId(page,0);if(flat(id)){
  monOne(top,bottom);
  gfxText("Value only " DASH " no dial scale",10,bottom-12,T15,P->mute);
  return;
 }
 const int h=bottom-top;const bool tall=h>200;
 const float r=tall?107:83,x=r+9,cx=tall?240:200;
 monDial(id,x,top+(h-r*1.72f)/2+r+1,r,tall?46:32);post(cx-9,top+8,h-16);
 monStats(id,cx,310-cx,top+(tall?42:19),tall?40:22,tall);
 const int y=top+(tall?136:76);monPlot(id,cx,y,310-cx,bottom-y-2,true);
 monHit(0,0,top,320,h);
}
// A name for each fuel loop state, where the car sends only a number.
const char *monLoop(Shown v,bool why){
 switch(v.ok?int(lrintf(v.v)):-1){
  case 1:return why?"Engine still cold":"Open";
  case 2:return why?"O2 sensors trim fuel":"Closed";
  case 4:return why?"Hard pull or coasting":"Open";
  case 8:return why?"System fault":"Open";
  case 16:return why?"O2 sensor fault":"Closed";
  default:return why?"":v.ok?"Off":DASH;
 }
}
// The RPM bar of a Drive style, numbered where there is room. Returns its height.
int monBar(int top,bool numbered){
 if(!settingGet(S_BAR))return 0;
 const int h=numbered?33:15;
 if(numbered)monTach(top);
 else monMeter(SIG_ENGINE_SPEED,8,top+5,304,5);
 zone(0,top,320,h,A_OPEN,SIG_ENGINE_SPEED);return h;
}
// Three instruments, with the current fill and the minute extremum on the
// same scale. A small break on either side keeps the marker visible at peak.
void monStrips(int top,int bottom){
 const bool tall=bottom-top>180;
 for(int i=0;i<3;i++){
  const int y=top+i*(bottom-top)/3,b=top+(i+1)*(bottom-top)/3;
  const auto id=monId(0,i);const auto *d=touchLabel(id);
  const Shown v=get(id);const int h=tall?10:7,mid=b-h-(tall?11:8);
  if(i)rule(9,y,302);
  monHit(i,0,y,320,b-y);
  monCaption(nameOf(id),10,mid-9,91,tall?B17:B15);
  if(!d||flat(id)||d->hi<=d->lo){
   gfxText(d?"Value only":"Choose a reading",10,b-6,T13,P->mute);
   if(d)monValue(id,310,mid-6,tall?32:20,185,T14,AL_RIGHT);
   continue;
  }
  monValue(id,310,mid-8,tall?32:20,112,T14,AL_RIGHT);
  const auto position=[&](float value){return 11+298*share(*d,value);};
  const float zero=position(0);
  gfxRect(10,mid,300,h,P->line);
  if(banded(d)){
   const float left=position(d->bandLo),right=position(d->bandHi);
   gfxRect(left,mid-2,right-left,h+4,monMid());
  }
  if(id==SIG_ENGINE_SPEED){const float red=position(opt().shiftRpm);gfxRect(red,mid,310-red,h,P->red);}
  if(v.ok){
   const float pos=zero+grown*(position(glide(id,v))-zero);
   gfxRect(fminf(zero,pos),mid,fmaxf(1,fabsf(pos-zero)),h,tone(monLevel(id,v)));
  }
  if(d->lo<0&&d->hi>0)gfxRect(zero,mid-2,1,h+4,P->dim);
  float peak;
  if(monMinute(id,peak)){
   char text[36];snprintf(text,sizeof(text),"60s %s %s",lowCounts(id)?"min":"max",write(id,peak).s);
   gfxText(text,190,mid-9,T13,P->acc,AL_RIGHT,86);
   const float x=position(peak);
   gfxRect(x-2,mid-3,5,h+6,BLACK);gfxRect(x-1,mid-4,3,h+8,P->acc);
  }
 }
}
void monDrive(int top,int bottom){
 const uint8_t face=faceNow();const bool tall=bottom-top>200;
 if(face!=FACE_SPOTLIGHT)top+=monBar(top,tall||face==FACE_CLASSIC);
 const int h=bottom-top;
 switch(face){
  case FACE_TWIN:{
   const int low=prefs.quiet?bottom:full?148:bottom-52;const float r=clampTo((low-top-8)/1.72f,30,76);
   for(int j=0;j<2;j++){monDial(monId(0,j),80+j*160,top+(low-top-r*1.72f)/2+r+1,r,r>70?25:r>52?17:15);monHit(j,j*160,top,160,low-top);}
   if(!prefs.quiet)monSupport(2,4,low,bottom);
   break;}
  case FACE_SPOTLIGHT:{
   const uint8_t id=monId(0,0);const bool rpm=settingGet(S_BAR);
   monCaption(nameOf(id),10,top+17,130,B16);
   const int base=full?107:top+69;
   if(full)monValue(id,10,base,top>10?55:74,flat(id)?300:243,T15);else monValue(id,10,base,46,flat(id)?300:166,T15);
   if(full)monStats(id,256,54,46,30,true);
   else if(!flat(id)){monPeak(id,310,top+17,90);monPlot(id,184,top+24,126,50,false);}
   if(rpm)monTach(114);else if(id!=SIG_ENGINE_SPEED)monMeter(id,8,133,304,7);
   monHit(0,0,top,320,148-top);monSupport(1,4,148,bottom);
   break;}
  case FACE_STRIPS:monStrips(top,bottom);break;
  case FACE_CORNERS:monCells(4,2,top,bottom,tall?46:h>150?32:29,tall?MC_BELOW:MC_PLAIN);break;
  case FACE_DIAL:{
   const float r=fminf((h-11)/1.74f,tall?95:83);const int x=int(2*r)+22;
   monDial(monId(0,0),r+9,top+(h-r*1.72f)/2+r+1,r,tall?38:29);monHit(0,0,top,x,h);post(x,top+6,h-12);
   for(int i=1;i<4;i++){const int y=top+(i-1)*h/3;if(i>1)rule(x+8,y,304-x);monCell(i,x,y,320-x,top+i*h/3-y,h>210?32:h>150?23:20,MC_PLAIN);}
   break;}
  case FACE_DUO:
   for(int i=0;i<2;i++){
    const uint8_t id=monId(0,i);const int y=top+i*h/2,b=top+(i+1)*h/2,base=b-(tall?21:19);if(i)rule(8,y,304);
    monCaption(nameOf(id),10,y+17,170,B16);monPeak(id,310,y+17,100);
    monValue(id,10,base,b-y>95?55:b-y>75?38:32,flat(id)?300:190,T15);monPlot(id,206,y+24,104,base-y-24,false);
    monMeter(id,10,b-12,300,5);monHit(i,0,y,320,b-y);
   }
   break;
  case FACE_GRID:monCells(6,3,top,bottom,tall?29:h>150?25:20,MC_BELOW);break;
  case FACE_LIST:{
   char span[14];snprintf(span,sizeof(span),"%d s",int(monSpan()));gfxText(span,10,top+13,T13,P->mute);
   gfxText("NOW",186,top+13,T13,P->mute,AL_RIGHT);gfxText("MIN",247,top+13,T13,P->mute,AL_RIGHT);gfxText("MAX",310,top+13,T13,P->mute,AL_RIGHT);
   for(int i=0;i<6;i++){
    const uint8_t id=monId(0,i);const int y=top+17+i*(h-17)/6,b=top+17+(i+1)*(h-17)/6,mid=(y+b)/2;rule(8,y,304);
    gfxText(nameOf(id),10,mid+6,b-y>30?B17:B16,P->mute,AL_LEFT,76);monValue(id,186,mid+(b-y>30?12:9),b-y>30?23:17,96,T13,AL_RIGHT);
    float lo,hi;if(monExtent(id,lo,hi)){gfxFigures(write(id,lo).s,247,mid+8,15,53,P->mute,AL_RIGHT);gfxFigures(write(id,hi).s,310,mid+8,15,53,P->mute,AL_RIGHT);}
    monHit(i,0,y,320,b-y);
   }
   break;}
  default:                                       // Classic: every number with its scale
   if(prefs.quiet){monCells(2,2,top,bottom,tall?55:46,MC_PLAIN);break;}
   {const int low=full?148:bottom-52;
    for(int i=0;i<2;i++)monCell(i,i*160,top,160,low-top,low-top>95?46:low-top>72?32:29,low-top>=100?MC_BELOW:MC_PLAIN);
    post(160,top+6,low-top-12);monSupport(2,4,low,bottom,true);}
 }
}
void monFormat(int k,int top,int bottom){
 const bool tall=bottom-top>200;
 switch(k){
  case 0:monOne(top,bottom);break;
  case 1:monCells(2,2,top,bottom,tall?46:38,MC_BELOW);break;
  case 2:monCells(6,2,top,bottom,tall?32:23,MC_BESIDE);break;
  case 3:monRows(top,bottom,int(monSpan()));break;
  default:monSingleDial(top,bottom);
 }
}
// Cold: how far along, and when. Warm: where it sits and where it is going.
void monWarm(int top,int bottom){
 const int h=(bottom-top)/3;
 for(int i=0;i<3;i++){
  const uint8_t id=monId(page,i);const Shown v=get(id);const auto *d=touchLabel(id);const int y=top+i*h,b=y+h;uint16_t c;
  if(i)rule(8,y,304);
  char state[28];snprintf(state,sizeof(state),"%s",v.ok?monState(id,v,c):"");if(!v.ok)c=P->mute;
  const bool cold=v.ok&&(id==SIG_OIL_TEMP||id==SIG_ATF_TEMP||id==SIG_COOLANT_TEMP)&&v.v<d->bandLo;
  if(cold){const float rise=touchSlope(id),left=rise>.1f?(d->bandLo-v.v)/rise:99;if(left<40)snprintf(state,sizeof(state),"Warm in %d min",left<1?1:int(lrintf(left)));}
  monCaption(nameOf(id),10,y+(h>60?16:14),110);monValue(id,10,b-(h>60?13:8),h>60?38:25,flat(id)?290:112,T14);
  gfxText(state,310,y+16,B15,c,AL_RIGHT,170);
  if(cold){
   const int at=b-(h>60?36:27);char goal[20];snprintf(goal,sizeof(goal),"%s%s",write(id,d->bandLo).s,unitOf(id));
   gfxRect(130,at,180,8,P->line);gfxRect(130,at,180*clampTo(v.v/d->bandLo,0,1)*grown,8,c);
   gfxText("Cold",130,b-6,T12,P->mute);gfxText(goal,310,b-6,T12,P->mute,AL_RIGHT);
  }else if(!flat(id)){monPlot(id,130,y+22,180,h-37,false);monMeter(id,130,b-10,180);}
  monHit(i,0,y,320,h);
 }
}
void monCooling(int top,int bottom){
 for(int j=0;j<2;j++){const int x=j*160;monCell(j+2,x,top,160,148-top,full?46:32,MC_BELOW);}
 post(160,top+7,134-top);gfxRect(0,148,320,bottom-148,monStrip());post(160,155,bottom-162);
 for(int j=0;j<2;j++){
  const int x=j*160;const uint8_t id=monId(page,j);monCaption(nameOf(id),x+10,full?172:167,64);
  monValue(id,x+150,full?208:181,full?32:20,86,T14,AL_RIGHT);monMeter(id,x+10,bottom-(full?18:11),140,5,monStrip());monHit(j,x,148,160,bottom-148);
 }
}
void monTank(int top,int bottom){
 const uint8_t id=monId(page,0),other=monId(page,1);const Shown v=get(id);const int base=top+(full?78:62),y=base+14;
 monCaption(nameOf(id),10,top+17,140,B16);monValue(id,10,base,full?55:38,150,T15);
 gfxRect(10,y,300,9,P->line);if(v.ok)gfxRect(10,y,300*clampTo(v.v/100,0,1)*grown,9,tone(monLevel(id,v)));
 constexpr const char *part[]={"E","1/4","1/2","3/4","F"};
 for(int j=0;j<5;j++){const float x=10+j*75-(j==4);gfxRect(x,y+9,1,5,P->mute);gfxText(part[j],x+(j==4),y+26,T13,P->mute,j==0?AL_LEFT:j==4?AL_RIGHT:AL_CENTER);}
 const int half=310;monCaption(nameOf(other),half,top+17,130,B15,AL_RIGHT);
 if(other==SIG_FUEL_SYSTEM_STATUS){
  const Shown s=get(other);gfxText(monLoop(s,false),half,top+(full?46:40),B20,s.ok?P->ink:P->mute,AL_RIGHT);gfxText(monLoop(s,true),half,top+(full?64:57),T13,P->mute,AL_RIGHT,140);
 }else monValue(other,half,base,full?38:25,136,T14,AL_RIGHT);
 monHit(0,0,top,170,148-top);monHit(1,170,top,150,148-top);monSupport(2,3,148,bottom);
}
void monCurve(int top){
 const auto &p=touchPulls();const auto &run=p.active()?p.current():p.last();
 plot={14,292,float(top+18),float(108-top)};
 gfxText(p.active()?"Current pull":run.have?"Last pull":"No pulls yet",11,top+12,B15,P->mute);
 gfxText(unitOf(SIG_BOOST_ACTUAL_A),310,top+12,T14,P->mute,AL_RIGHT);
 for(int i=1;i<=7;i++){int x=powerX(1000*i);gfxRect(x,plot.y,1,plot.h,P->line);
  char s[5];snprintf(s,sizeof(s),"%dk",i);gfxText(s,x,142,T13,P->mute,AL_CENTER);}
 gfxRect(14,powerY(0),292,1,P->dim);pullCurve(run,P->ink,1.8f,false);
 Shown rpm=get(SIG_ENGINE_SPEED),boost=get(SIG_BOOST_ACTUAL_A);
 if(rpm.ok&&boost.ok){gfxDisc(powerX(rpm.v),powerY(boost.v),3,P->acc);gfxDisc(232,top+8,3,P->acc);gfxText("Now",239,top+12,T14,P->mute);}
 zone(0,top,320,148-top,A_VIEW,V_COMPARE);
 gfxRect(0,148,320,full?92:52,monStrip());
 for(int j=0;j<3;j++){
  int x=j*106+9;monCaption(j==0?"Peak boost":j==1?"3-6k":"Min timing",x,165,93);
  if(j==1){char s[20];snprintf(s,sizeof(s),DASH);if(isfinite(run.seconds))snprintf(s,sizeof(s),"%.2f",double(run.seconds));
   const float w=gfxFigures(s,x,full?211:192,full?29:20,80,P->ink);if(isfinite(run.seconds))gfxText("s",x+w+3,full?211:192,T13,P->mute);}
  else{float v=j?run.minTiming:run.peakBoost;monReading(j?SIG_IGNITION_TIMING:SIG_BOOST_ACTUAL_A,{bool(isfinite(v)),v},x,full?211:192,full?29:20,92);}
 }
 zone(0,148,320,full?92:52,A_VIEW,V_PULLS);
}
void monAir(int top,int bottom,bool recovery);
void monBody(){
 Headline status={};const int k=monIndex(page),top=full?(warning(status)?18:6):38,bottom=full?240:200;area={float(top),float(bottom)};
 if(k>=5){monFormat(k-5,top,bottom);return;}
 if(page==PG_DRIVE){if(!mon.layout[0])monPair(false);else monDrive(top,bottom);return;}
 if(page==PG_POWER)switch(k){
  case 0:monPower(top);break;
  case 3:monPair(true);break;
  case 4:monCurve(top);break;
  default:monTwin(top,k);
 }else if(page==PG_TEMPS)switch(k){
  case 0:monTemps(top,bottom);break;
  case 1:monWarm(top,bottom);break;
  case 2:monTwin(top,k);break;
  case 3:monCooling(top,bottom);break;
  default:monAir(top,bottom,false);
 }else if(k==1)monBankTable(top,bottom);
 else if(k==3)monTank(top,bottom);
 else monTwin(top,k);
}
void monTabs(){
 rule(0,200,320);
 for(int i=0;i<PAGES;i++){
  int x=i*64;bool on=i==page;
  gfxText(PAGE_NAME[i],x+32,225,on?B17:B16,on?P->ink:P->mute,AL_CENTER);
  if(on)gfxRect(x+16,237,32,3,MON_RED);
  zone(x,200,64,40,A_PAGE,i,i==PG_MORE?A_VIEW:A_NONE,V_QUICK);
 }
}

// Use a narrow status line only where the upper controls have actually gone.
void monHeader(){
 const bool drive=page==PG_DRIVE&&(!full||mon.layout[0]==0),sim=previewActive();
 Headline h={0,""};bool warn=warning(h);
 if(!shiftEdgesOnly(warn)&&opt().shiftOn&&opt().shiftStyle!=4&&live()){
  const auto rpm=get(SIG_ENGINE_SPEED);if(rpm.ok&&rpm.v>=opt().shiftRpm)return;
 }
 if(full&&!drive){if(warn)gfxText(h.text,9,13,B15,tone(h.level));return;}
 const bool reverse=live()&&prefs.reach;
 if(page==PG_MORE){if(!warn||sim)gfxText("More",reverse?147:10,25,B17,P->ink);}
 else if(!full){
  int x=reverse?230:0;
  for(int i=0;i<4;i++)gfxRect(x+10+i%2*8,13+i/2*8,6,6,P->ink);
  gfxText("Layout",x+31,25,B17,P->ink);
  zone(x,0,90,38,AM_LAYOUT,page);
 }
 const int cx=full?160:reverse?166:151;
 if(!live()&&page!=PG_MORE){
  if(!linkView().trying)gfxText("No car",cx,25,B16,P->warn,AL_CENTER);
  zone(cx-47,0,94,38,A_VIEW,V_LINK);
 }else if(warn&&!sim){
  gfxText(h.text,cx,24,B16,tone(h.level),AL_CENTER,full?292:118);
 }else if(drive){
  monValue(SIG_VEHICLE_SPEED,cx-6,25,20,54,T13,AL_RIGHT);
  gfxText("GEAR",cx+3,24,T13,P->mute);monValue(SIG_GEAR_UDS,cx+59,25,20,23,T12,AL_RIGHT);
  if(full&&sim)gfxText(previewReplaying()?"Replay":"SIM",9,24,B15,P->warn);
 }else if(page!=PG_MORE){
  gfxText(page==PG_POWER?"Pulls":page==PG_FUEL?"Banks":mon.layout[2]?"Charge air":"Zones",cx,25,B17,P->acc,AL_CENTER);
  zone(cx-50,0,100,38,A_VIEW,page==PG_POWER?V_PULLS:page==PG_FUEL?V_BANKS:mon.layout[2]?V_SOAK:VM_ZONES);
 }
 if(!full){
  int rx=reverse?81:249,mx=reverse?27:298;
  if(live()){
   gfxRing(rx,20,11,1,.84f,P->ink,0,32,0);                       // back around, from the top
   for(int i=0;i<7;i++)gfxRect(rx-6+i,9-i*.75f,1,i*1.5f+1,P->ink);  // its arrowhead
   gfxText("15",rx,24,T12,P->ink,AL_CENTER);
   zone(rx-23,0,46,38,A_REWIND);
  }
  if(sim){gfxText(previewReplaying()?"RPL":"SIM",mx,24,B15,P->warn,AL_CENTER);zone(mx-22,0,44,38,A_VIEW,V_SIM);}
  else if(live()){flag(mx-14,5,27,P->mute);zone(mx-22,0,44,38,A_MARK);}
  else {gfxText("Demo",285,24,B15,P->acc,AL_CENTER);zone(248,0,72,38,A_VIEW,V_SIM);}
  if(!drive||mon.layout[0])rule(8,36,304);
 }
}
void monAction(int x,int y,int w,int h,const char *label,const char *value,uint8_t action,uint8_t arg=0,bool on=false){
 if(on){gfxRect(x,y,w,h,monStrip());gfxRect(x,y+3,3,h-6,MON_RED);}
 rule(x+8,y,w-16);
 gfxText(label,x+10,y+h/2+5,B17,on?P->acc:P->ink,AL_LEFT,w-30-(value?fminf(w*.45f,gfxWidth(value,T15)+4):0));
 if(value)gfxText(value,x+w-24,y+h/2+5,B15,P->mute,AL_RIGHT,w*.45f);
 chevron(x+w-21,y+h/2-8,16,on?P->acc:P->mute,true,1.5f);zone(x,y,w,h,action,arg);
}
void monGrid(const Item *rows,int n,int top=38,int bottom=240,bool note=false){
 const int count=(n+1)/2;post(160,top+4,bottom-top-9);
 for(int i=0;i<n;i++){
  const int x=i%2*160,y=top+i/2*(bottom-top)/count,h=top+(i/2+1)*(bottom-top)/count-y;
  auto&r=rows[i];
  if(!note)monAction(x,y,160,h,r.n,r.v,r.act,r.arg);
  else{
   rule(x+8,y,144);
   gfxText(r.n,x+10,y+h/2-2,B17,P->ink,AL_LEFT,141);
   gfxText(r.v,x+10,y+h/2+15,T15,r.warn?P->warn:P->mute,AL_LEFT,141);
   zone(x,y,160,h,r.act,r.arg);
  }
 }
}
void monMore(){
 bool moving=false;auto t=carlogTrip(moving);
 const Item m[]={{"Analysis",nullptr,A_VIEW,VM_ANALYSIS},{"Settings",nullptr,A_VIEW,V_SETTINGS},
  {t&&!moving?"Last drive":"Current drive",nullptr,A_VIEW,V_TRIP},{"Health check",nullptr,A_VIEW,V_HEALTH},
  {"Snapshot",snap.have?"1":nullptr,A_VIEW,V_SNAP},{"Drive layout",nullptr,A_VIEW,VM_CONFIG},
  {"Night",prefs.night?"On":"Off",A_SET,uint8_t(S_NIGHT<<3|!prefs.night)},{"Brightness",brightName(),A_BRIGHT,0}};
 monGrid(m,8,38,200);
}
void monAnalysis(){
 sub("Analysis");
 const Item m[]={{"Pull results",touchPulls().last().have?"1+":nullptr,A_VIEW,V_PULLS},{"Compare pulls",nullptr,A_VIEW,V_COMPARE},
 {"Charge air",nullptr,A_VIEW,V_SOAK},{"Heat map",nullptr,A_VIEW,V_HEAT},{"Bank differences",nullptr,A_VIEW,V_BANKS},{"Fuel pressure",nullptr,A_TRIO,2},
 {"Temp zones",nullptr,A_VIEW,VM_ZONES},{"Trace review",nullptr,A_VIEW,VM_TRACES},{"Drive summary",nullptr,A_VIEW,V_TRIP},{"Snapshot",nullptr,A_VIEW,V_SNAP}};
 monGrid(m,10);
}
void monSettings(){
 sub("Settings","Drive",A_PAGE,PG_DRIVE);const auto &o=opt();char units[32],bright[36],shift[32];
 snprintf(units,sizeof(units),"%s   %s   %s",o.tempUnit?DEG "F":DEG "C",o.speedUnit?"mph":"km/h",o.pressureUnit==1?"psi":o.pressureUnit?"bar":"kPa");
 snprintf(bright,sizeof(bright),"%s / %s",prefs.night?"Night":ACCENT_NAME[prefs.accent],brightName());
 snprintf(shift,sizeof(shift),"%d RPM",int(o.shiftRpm));
 const Item m[]={{"Drive layout",monName(0),A_VIEW,VM_CONFIG},{"Appearance",bright,A_VIEW,V_LOOK},{"Units",units,A_VIEW,V_UNITS},
 {"Touch",prefs.lock?"Layout locked":"Hold and reach",A_VIEW,V_TOUCH},{"Startup",monStartupName(),A_VIEW,V_START},
 {"Shift and alarms",o.shiftOn?shift:"Shift light off",A_VIEW,V_SHIFT},{"Simulation",previewEnabled()?"On":"Off",A_VIEW,V_SIM,previewEnabled()},
 {"Tools","Device and tests",A_VIEW,V_TOOLS}};
 monGrid(m,8,38,240,true);
}
void monLook(){
 sub("Appearance");
 static constexpr const char *light[]={"Low","Medium","High","Full"},*hide[]={"Off","10 s","20 s","30 s"};
 choices(38,40,"Accent",S_ACCENT,ACCENT_NAME,4,0,82);
 choices(78,40,"Night colors",S_NIGHT,OFF_ON,2,0,172);
 choices(118,40,"Brightness",S_BRIGHT,light,4,0,98);
 choices(158,40,"Hide controls",S_FULL,hide,4,0,105);
 monAction(0,198,320,42,"Drive numbers",prefs.quiet?"Main pair":prefs.max60?"With peaks":"All readings",A_VIEW,VM_NUMBERS);
}
void monNumbers(){
 sub("Drive numbers");
 choices(38,89,"60 s peak",S_MAX60,OFF_ON,2,0,173);
 choices(127,89,"Main pair only",S_QUIET,OFF_ON,2,0,173);
}
// The extra Drive formats each own their readings. The original nine share
// the phone's two panels. Never copy an unrelated panel into a monitor format.
int monSlotsFor(int k,bool quiet){
 if(k>=10)return MON_SLOTS[k-10];
 if(quiet&&(k==0||k==1||k==8))return 2;
 switch(MON_FACE[k]){
  case FACE_DUO:return 2;
  case FACE_STRIPS:return 3;
  case FACE_SPOTLIGHT:return 5;
  case FACE_DIAL:case FACE_CORNERS:return 4;
  default:return 6;
 }
}
int monSlots(){return monSlotsFor(mon.layout[0],prefs.quiet);}
int monVisible(int q){return q?monCount(q):monSlots();}
// Keep these small, infrequently written backups independent of the VM7 record.
// A main pair must never replace the full six-field backup.
uint8_t monMine[6];
void monMineKey(char *key,size_t n){snprintf(key,n,"mine-%d-%d",mon.layout[0],monSlots());}
bool monReadMine(){
 char key[16];monMineKey(key,sizeof(key));const int n=monSlots();
 if(store_.getBytesLength(key)!=n||store_.getBytes(key,monMine,n)!=n){
  if(!prefs.haveMine||n!=6||!monLegacy(0)||prefs.mineFace!=faceNow())return false;
  memcpy(monMine,prefs.mine,6);
 }
 for(int i=0;i<n;i++)if(!monValid(monMine[i])&&!(monLegacy(0)&&i!=0&&i!=2&&monMine[i]==SLOT_EMPTY))return false;
 return true;
}
bool monRemember(const uint8_t *ids){
 char key[16];monMineKey(key,sizeof(key));const int n=monSlots();
 return (monReadMine()&&!memcmp(ids,monMine,n))||store_.putBytes(key,ids,n)==n;
}
// Small formats use the actual reading names so two identical prefixes cannot
// silently turn one named preset into another.
int monPresetFor(const uint8_t *ids){
 for(int k=0;k<MINE;k++)if(!memcmp(ids,PRESET[k].ids,monSlots()))return k;
 return monReadMine()&&!memcmp(ids,monMine,monSlots())?MINE:-1;
}
const char *monPresetLabel(int k,char *text,size_t n){
 if(k<0)return "Custom";
 if(k==MINE)return "My layout";
 if(monSlots()>2)return PRESET[k].name;
 names(text,n,PRESET[k].ids,0,monSlots());return text;
}
void monGetSlots(uint8_t *dst){
 if(monLegacy(0))slotsNow(dst);
 else{memset(dst,SLOT_EMPTY,6);memcpy(dst,mon.fields[0][monIndex(0)],monCount(0));}
}
int monPresetNow(){uint8_t ids[6];monGetSlots(ids);return monPresetFor(ids);}
bool monPutSlots(const uint8_t *src){
 if(prefs.lock)return false;
 if(monLegacy(0))return useSlots(src);
 for(int i=0;i<monCount(0);i++)if(!monValid(src[i])){say("Choose every reading");return false;}
 memcpy(mon.fields[0][monIndex(0)],src,monCount(0));
 return monSave();
}
uint8_t monUndoLayout=255,monEditLayout=255;
void monCommit(const uint8_t *ids,bool preset){
 uint8_t old[6],next[6];monGetSlots(old);memcpy(next,old,6);
 const int count=monSlots();memcpy(next,ids,count);
 if(memcmp(old,next,count)){
  // Do not overwrite hidden positions or a previous custom backup with a preset.
  if(preset&&monPreset!=MINE&&monPresetFor(old)<0&&!monRemember(old)){say("Could not back up layout");return;}
  if(!monPutSlots(next))return;
  memcpy(undoIds,old,6);monUndoLayout=mon.layout[0];
  if(!preset&&!monRemember(next)){page=0;home();say("Saved, backup failed",UNDO_LAYOUT);return;}
  say(preset?"Preset applied":"Layout saved",UNDO_LAYOUT);
 }
 page=0;home();
}
Box monEditBox(int i){
 const int count=monSlots(),style=mon.layout[0];
 if((count==6&&(style==0||style==1||style==8))||style==2){
  const int first=style==2?1:2;
  if(i<first)return {float(i*320/first),38,float(320/first),94};
  return {float((i-first)*80),132,80,65};
 }
 if(style==9){
  if(!i)return {0,38,160,159};
  return {160,float(38+(i-1)*53),160,53};
 }
 const int cols=style==6?3:count==1||style==3||style==5||style==7||style==13?1:2;
 const int rows=(count+cols-1)/cols;
 const int x=i%cols*320/cols,y=38+i/cols*159/rows,b=38+(i/cols+1)*159/rows;
 const int end=i==count-1?320:(i%cols+1)*320/cols;
 return {float(x),float(y),float(end-x),float(b-y)};
}
int tileAt(float x,float y){
 for(int i=0;i<monSlots();i++){
  auto b=monEditBox(i);
  if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)return i;
 }
 return -1;
}
void monEdit(){
 gfxText("Cancel",10,24,B16,P->acc);zone(0,0,100,38,A_EDITCANCEL);
 gfxText("Undo",160,24,B16,editCanUndo?P->acc:P->dim,AL_CENTER);if(editCanUndo)zone(110,0,100,38,A_EDITUNDO);
 gfxText("Done",310,24,B16,P->acc,AL_RIGHT);zone(220,0,100,38,A_EDITDONE);
 const int over=dragging==D_TILE?tileAt(dragX,dragY):-1;
 for(int i=0;i<monSlots();i++){
  auto b=monEditBox(i);uint8_t id=editIds[i];
  if(i==editSel)gfxRect(b.x,b.y,b.w,b.h,monStrip());
  gfxText(nameOf(id),b.x+10,b.y+18,B15,P->mute,AL_LEFT,b.w-20);
  if(known(id)){
   if(b.h<44)monValue(id,b.x+b.w-10,b.y+19,15,149,T12,AL_RIGHT);
   else monValue(id,b.x+10,b.y+b.h-8,b.h>90?38:b.h>65?27:19,b.w-21);
  }
  if(i==editSel||i==over)frame(b,P->acc);else rule(b.x+8,b.y,b.w-16);
  zone(b.x,b.y,b.w,b.h,A_DRAG,D_TILE);
 }
 if(editSel>=0){
  char s[44];if(known(editIds[editSel]))snprintf(s,sizeof(s),"Replace %s",nameOf(editIds[editSel]));
  else snprintf(s,sizeof(s),"Choose a reading");
  gfxText(s,160,224,B17,P->acc,AL_CENTER,300);zone(0,197,320,43,A_SWAP,uint8_t(editSel));
 }else gfxText(monLegacy(0)?"Shared readings " DASH " drag to swap":monSlots()==1?"":"Drag to swap",160,224,T15,P->mute,AL_CENTER);
}
void monConfig(){
 sub("Drive layout","Drive",A_PAGE,PG_DRIVE);
 monAction(0,38,320,40,"Layout",monName(0),AM_LAYOUT,0);
 int k=monPresetNow();char text[64];uint8_t current[6];monGetSlots(current);
 const char *label=monPresetLabel(k,text,sizeof(text));
 if(monSlots()<=2){names(text,sizeof(text),current,0,monSlots());label=text;}
 monAction(0,78,320,40,monSlots()<=2?"Readings":"Reading preset",label,A_VIEW,VM_PRESETS);
 monAction(0,118,320,40,monLegacy(0)?"Edit shared Drive readings":"Edit this layout",nullptr,A_EDIT);
 const bool rpm=mon.layout[0]==0?mon.rpm:settingGet(S_BAR);
 if(mon.layout[0]<10)monAction(0,158,320,40,"RPM bar",rpm?"On":"Off",AM_RPM);
 else{rule(8,158,304);gfxText("This layout has no RPM bar",10,184,T15,P->mute);}
 choices(198,42,"Lock layout",S_LOCK,OFF_ON,2,0,170);
}
// A small drawing of each layout for the list: boxes on a 28 by 20 field, then
// a graph line or a dial where the layout has one.
struct MonIcon{uint8_t box[7][4];uint8_t curve[4];uint8_t dial[2][3];};
constexpr MonIcon MON_ICON[]={
 {{{0,0,28,3},{0,5,13,8},{15,5,13,8},{0,15,6,5},{7,15,6,5},{15,15,6,5},{22,15,6,5}},{},{}},   // 0 Vehicle Monitor, Engine output
 {{{0,0,28,2},{0,4,13,7},{15,4,13,7},{0,13,28,3},{0,18,12,2},{16,18,12,2}},{},{}},            // 1 Classic
 {{{0,0,16,9},{0,11,28,2},{0,15,6,5},{7,15,6,5},{15,15,6,5},{22,15,6,5}},{18,0,10,8},{}},     // 2 Spotlight
 {{{0,2,18,3},{0,9,11,3},{0,16,22,3},{21,1,2,5},{15,8,2,5},{25,15,2,5}},{},{}},             // 3 Strips
 {{{0,0,13,9},{15,0,13,9},{0,11,13,9},{15,11,13,9}},{},{}},                                   // 4 Corners, Cooling
 {{{0,0,28,9},{0,11,28,9}},{},{}},                                                            // 5 Duo
 {{{0,0,8,9},{10,0,8,9},{20,0,8,9},{0,11,8,9},{10,11,8,9},{20,11,8,9}},{},{}},                // 6 Grid
 {{{0,0,28,2},{0,4,28,2},{0,8,28,2},{0,12,28,2},{0,16,28,2}},{},{}},                          // 7 List, Bank readings
 {{{0,16,6,4},{7,16,6,4},{15,16,6,4},{22,16,6,4}},{},{{6,7,6},{21,7,6}}},                     // 8 Twin
 {{{20,0,8,5},{20,7,8,5},{20,14,8,5}},{},{{9,11,9}}},                                         // 9 Dial + 3
 {{{0,0,20,10}},{0,12,28,8},{}},                                                              // 10 One reading, Boost history
 {{{0,0,13,20},{15,0,13,20}},{},{}},                                                          // 11 Side by side
 {{{0,0,13,5},{15,0,13,5},{0,7,13,5},{15,7,13,5},{0,14,13,5},{15,14,13,5}},{},{}},            // 12 Six readings, Temp zones
 {{},{},{{14,11,10}}},                                                                        // 13 Single dial
 {{{0,0,13,5},{15,0,13,5}},{0,7,28,12},{}},                                                   // 14 Two readings on one graph
 {{{0,0,28,5},{0,7,20,5},{0,14,24,5}},{},{}},                                                 // 15 Warm-up
 {{{0,0,6,5},{7,0,6,5},{15,0,6,5},{22,0,6,5}},{0,8,28,11},{}},                                // 16 Air path
 {{{0,0,12,8},{0,10,28,3},{0,15,8,5},{10,15,8,5},{20,15,8,5}},{},{}},                         // 17 Tank & trip
 {{{0,18,28,2}},{0,0,28,16},{}},                                                              // 18 Boost by RPM
 {{{0,0,6,5},{0,7,6,5},{0,14,6,5},{9,2,17,1},{9,16,17,1}},{9,5,18,8},{}},                  // 19 Three traces
 {{{0,1,8,4},{10,1,8,4},{20,1,8,4},{0,17,28,2}},{0,6,27,9},{}},                             // 20 Rail pressure
 {{{0,11,20,3},{0,17,26,3}},{0,0,27,9},{}},                                                  // 21 Fuel balance
};
constexpr uint8_t MON_PICTURE[3][5]={{10,14,14,0,18},{12,15,14,4,16},{14,7,20,17,21}},MON_SHARED[5]={10,11,12,19,13};
void monIcon(int q,int k,float x,float y,uint16_t c){
 const int f=k-monBase(q);const auto &m=MON_ICON[f>=0?MON_SHARED[f]:q?MON_PICTURE[q-1][k]:k];
 for(const auto &b:m.box)if(b[2])gfxRect(x+b[0],y+b[1],b[2],b[3],c);
 const uint8_t *g=m.curve;
 if(g[2]){constexpr float up[]={.1f,.35f,.25f,.9f,.6f,1};for(int i=0;i<5;i++)gfxLine(x+g[0]+g[2]*i/5.f,y+g[1]+g[3]*(1-up[i]),x+g[0]+g[2]*(i+1)/5.f,y+g[1]+g[3]*(1-up[i+1]),1.5f,c);}
 for(const auto &d:m.dial)if(d[2])gfxRing(x+d[0],y+d[1],d[2],1,.75f,c,0,32,160);
}
void monLayouts(){
 char name[28];snprintf(name,sizeof(name),"%s layouts",PAGE_NAME[monPage]);
 sub(name,monPage?nullptr:monSheet?"<  2 / 2":"1 / 2  >",AM_SHEET);
 int n=monSheet?5:10;
 if(!monSheet)post(160,40,196);
 for(int i=0;i<n;i++){
  int x=i/5*160,y=38+i%5*202/5,h=38+(i%5+1)*202/5-y,w=monSheet?320:160;
  int k=monSheet?10+i:i;bool on=mon.layout[monPage]==k;
  if(on){gfxRect(x,y,w,h,monStrip());gfxRect(x,y+3,3,h-6,MON_RED);}
  rule(x+6,y,w-12);
  uint16_t c=on?P->ink:P->mute;
  monIcon(monPage,k,x+9,y+(monSheet?20:h/2)-10,c);
  gfxText(monCustom(monPage,k)?"Custom":monName(monPage,k),x+42,y+(monSheet?17:25),B16,on?P->ink:P->mute,AL_LEFT,w-47);
  if(monSheet){char s[72];names(s,sizeof(s),mon.fields[0][5+i],0,MON_SLOTS[i]);gfxText(s,x+42,y+33,T14,P->mute,AL_LEFT,268);}
  zone(x,y,w,h,AM_STYLE,k);
 }
}
void monAir(int top,int bottom,bool recovery){
 const uint8_t ids[]={SIG_AMBIENT_TEMP,SIG_INTAKE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B1S1,SIG_CHARGE_AIR_TEMP_B2S1};
 const char *label[]={"Outside","Intake","Bank 1","Bank 2"};int mid=top+(bottom-top)*.46f;
 for(int i=0;i<4;i++){
  int x=i*80;monCaption(label[i],x+8,top+17,68,T14);monValue(ids[i],x+8,mid-19,20,67,T12);
  zone(x,top,80,mid-top,A_OPEN,ids[i]);
 }
 rule(8,mid,304);gfxText("Charge above outside",9,mid+22,B16,P->mute);monValue(SLOT_OVER,310,mid+24,20,109,T15,AL_RIGHT);
 if(!recovery){monTrend(SLOT_OVER,11,mid+32,298,bottom-mid-51,P->ink);monTicks(10,bottom-4,300,int(monSpan()));zone(0,mid,320,bottom-mid,A_VIEW,V_SOAK);return;}
 const auto &r=touchRecovery();const char *names[]={"Pull peak","At 30 s","Change"};
 float vals[]={r.peak,r.after,r.after-r.peak};gfxRect(0,mid+33,320,bottom-mid-33,monStrip());
 for(int i=0;i<3;i++){
  int x=i*106+9;monCaption(names[i],x,mid+49,94,T14);
  char s[20];overText(s,sizeof(s),r.have?vals[i]:NAN);
  if(i==1&&r.have&&!r.done){
   auto elapsed=frameNow-r.liftAt;snprintf(s,sizeof(s),"%u s left",elapsed>30000?0u:unsigned(30-elapsed/1000));
   gfxText(s,x,bottom-11,B17,P->mute);
  }else gfxFigures(r.have&&(i==0||r.done)&&isfinite(vals[i])?s:DASH,x,bottom-10,23,91,P->ink);
 }
 monAction(0,200,106,40,"Zones",nullptr,A_VIEW,VM_ZONES);monAction(106,200,106,40,"Fans",nullptr,A_TRIO,0);monAction(212,200,108,40,"Banks",nullptr,A_VIEW,V_BANKS);
}
void monZones(){
 bool key=view==VM_KEY,limits=view==VM_LIMITS;
 if(limits){
  sub("Limits","Zone key",A_VIEW,VM_KEY);
  const auto &o=opt();
  const char *labels[]={"Oil","Coolant","Gearbox","Charge air","Above outside"};
  float hot[]={130.f,float(o.coolantWarn),112.f,float(o.iatWarn),float(o.overWarn)};
  float alarm[]={NAN,float(o.coolantAlarm),NAN,float(o.iatAlarm),float(o.overAlarm)};
  gfxText(opt().tempUnit?"Temperature " DEG "F":"Temperature " DEG "C",10,57,B15,P->mute);
  gfxText("Hot",220,57,B15,P->warn,AL_RIGHT);gfxText("Limit",309,57,B15,P->bad,AL_RIGHT);
  for(int j=0;j<5;j++){
   int y=64+j*35;rule(8,y,304);
   const uint8_t id=j==4?SLOT_OVER:SIG_COOLANT_TEMP;
   gfxText(labels[j],10,y+20,B16,P->ink);
   if(j==0||j==2)gfxText(">",157,y+20,B15,P->warn);
   gfxFigures(write(id,hot[j]).s,220,y+22,15,48,P->warn,AL_RIGHT);
   gfxFigures(isfinite(alarm[j])?write(id,alarm[j]).s:DASH,309,y+22,15,52,P->bad,AL_RIGHT);
  }
  return;
 }
 if(key){
  sub("Zone key");
  const char *state[]={"Cool","Warm","High","Hot","Limit"},*note[]={"Below range","In range","Above range","Warning threshold","Alert threshold"};
  uint16_t colors[]={P->cold,P->ink,P->warn,P->warn,P->bad};
  for(int i=0;i<5;i++){int y=38+i*31;rule(8,y,304);gfxText(state[i],10,y+20,B16,colors[i]);gfxText(note[i],77,y+20,T15,P->ink,AL_LEFT,235);}
  gfxText("Charge air",10,211,B15,P->ink);gfxText("Absolute and above outside",310,211,T14,P->mute,AL_RIGHT);
  gfxText("Arrows",10,232,B15,P->ink);gfxText("10 s trend",310,232,T14,P->mute,AL_RIGHT);return;
 }
 sub(opt().tempUnit?"Temp zones " DEG "F":"Temp zones " DEG "C","Limits",A_VIEW,VM_LIMITS);
 const auto &o=opt();uint8_t id[]={SIG_OIL_TEMP,SIG_COOLANT_TEMP,SIG_ATF_TEMP,SIG_CHARGE_AIR_TEMP_B1S1,SLOT_OVER,SIG_INTAKE_AIR_TEMP_B1S1};
 float hot[]={130.f,float(o.coolantWarn),112.f,float(o.iatWarn),float(o.overWarn),NAN};
 float alarm[]={NAN,float(o.coolantAlarm),NAN,float(o.iatAlarm),float(o.overAlarm),NAN};
 post(160,43,190);char txt[64];
 for(int j=0;j<6;j++){
  int x=j%2*160,y=38+j/2*67;auto l=touchLabel(id[j]);
  rule(x+8,y,144);gfxText(j==4?"Above outside":l->name,x+9,y+18,B16,P->mute);
  if(banded(l))snprintf(txt,sizeof(txt),"%s" DEG " " DASH " %s" DEG,write(id[j],l->bandLo).s,write(id[j],l->bandHi).s);
  else snprintf(txt,sizeof(txt),"Charge " MINUS " outside");
  gfxText(txt,x+9,y+41,B20,P->ink,AL_LEFT,140);
  if(isfinite(hot[j])){
   snprintf(txt,sizeof(txt),"Hot %s%s" DEG,(j==0||j==2)?"> ":"",write(id[j],hot[j]).s);
   gfxText(txt,x+9,y+59,B15,P->warn,AL_LEFT,69);
   if(isfinite(alarm[j])){snprintf(txt,sizeof(txt),"Limit %s" DEG,write(id[j],alarm[j]).s);gfxText(txt,x+81,y+59,B15,P->bad,AL_LEFT,73);}
  }else gfxText("Reference only",x+9,y+59,T14,P->mute);
  zone(x,y,160,67,A_OPEN,id[j]);
 }
}
void monTitle(uint8_t id,char *out,size_t n){
 const bool likely=id<SIG_COUNT&&SIGNALS[id].likely;
 snprintf(out,n,"%s%s",titleOf(id),likely&&!strchr(titleOf(id),'?')?"?":"");
}
void monDetail(){
 const auto relatedView=related(sel);const int slot=monFind(sel);
 const bool replace=slot>=0&&!prefs.lock&&page<=3&&(monIndex(page)>=5||slot>=MON_LOCK[page][monIndex(page)]);
 char title[60];monTitle(sel,title,sizeof(title));
 const bool restore=page<4&&!prefs.lock&&monCustom(page,mon.layout[page]);
 sub(title,restore?"Restore":replace?"Replace":nullptr,restore?AM_RESTORE:AM_FIELD,replace?slot:0);
 const float span=monSpan();const bool scrub=dragging==D_GRAPH&&graphAt>=0;
 Shown v=get(sel);if(scrub){
  auto &monSeries=touchWork<TouchSeries>();
  monSeries.read(sel,span);v.v=monSeries.at(graphAt*monSeries.last/span);v.ok=isfinite(v.v);
 }
 monReading(sel,v,10,86,38,178,T16);zone(0,38,185,58,A_VIEW,V_FOCUS);

 float l=NAN,h=NAN,a=NAN;const auto *d=touchLabel(sel);
 bool ok=!flat(sel)&&touchSpan(sel,span,l,h,a);
 if(ok){
  auto now=get(sel);if(now.ok){l=fminf(l,now.v);h=fmaxf(h,now.v);}
  float peak,age;if(sel==SIG_BOOST_ACTUAL_A&&touchBoostPeak(span,peak,age))h=fmaxf(h,peak);
 }
 const char *tag[]={"Min","Avg","Max"};
 for(int i=0;i<3;i++){
  float val=i==0?l:i==1?a:h;int y=52+16*i;gfxText(tag[i],192,y,T14,P->mute);
  gfxText(ok?write(sel,val).s:DASH,310,y,B16,P->ink,AL_RIGHT,83);
 }
 if(ok){
  MonRange r;r.add(sel,span);r.pad(sel);
  if(banded(d)){
   float start=clampTo((r.hi-d->bandHi)/(r.hi-r.lo),0,1),end=clampTo((r.hi-d->bandLo)/(r.hi-r.lo),0,1);
   gfxRect(9,96+start*44,302,(end-start)*44,P->up);
  }
  const int extra=!banded(d)&&(v.ok||scrub)?30:0;
  monLine(9,96,302,44+extra,sel,span,r.lo,r.hi,P->ink);monTicks(9,157+extra,302,span);
  if(scrub){
   gfxRect(9+302*(1-graphAt/span),93,1.5f,51+extra,P->acc);
   char ago[23];agoShort(ago,sizeof(ago),graphAt);
   gfxText(!v.ok&&extra?"No sample":ago,160,157+extra,T14,P->acc,AL_CENTER);
  }
  dragX0=9;dragW=302;zone(0,92,320,70+extra,A_DRAG,D_GRAPH);
 }else gfxText(flat(sel)?"Value only":"Waiting for history",160,123,T16,P->mute,AL_CENTER);
 char text[110]={};uint16_t c;
 if(!v.ok){
  if(!scrub){whyBlank(sel,text,sizeof(text));wrap(text,9,177,302,T14,P->mute,16);}
  else if(banded(d)||!ok)gfxText("No sample",9,180,T14,P->mute);
 } else if(banded(d)){
  const char *state=monState(sel,v,c);gfxText(state,10,186,B17,c);
  snprintf(text,sizeof(text),"Range %s " DASH " %s %s",write(sel,d->bandLo).s,write(sel,d->bandHi).s,unitOf(sel));
  gfxText(text,310,186,T15,P->mute,AL_RIGHT,221);
 }
 monAction(0,200,98,40,"Info",nullptr,A_VIEW,VM_INFO);
 if(relatedView.name)monAction(98,200,120,40,relatedView.name,nullptr,relatedView.act,relatedView.arg);
 else if(monTemp(sel))monAction(98,200,120,40,"Zones",nullptr,A_VIEW,VM_ZONES);
 monAction(218,200,102,40,"Focus",nullptr,A_VIEW,V_FOCUS);
}
void monInfo(){
 char title[60];monTitle(sel,title,sizeof(title));sub(title);char txt[132];const auto f=touchFlow(sel);
 const Shown value=get(sel);
 monReading(sel,value,10,91,40,295,T16);
 if(!value.ok){whyBlank(sel,txt,sizeof(txt));wrap(txt,10,124,300,T16,P->mute,18);}
 else{
  readingLimits(sel,txt,sizeof(txt));
  const bool limits=txt[0]!=0;
  if(limits)gfxText(txt,10,119,T16,P->ink,AL_LEFT,300);
  if(f.have){
   rule(10,limits?129:108,300);
   const int y=limits?151:136,rateY=limits?184:179;
   gfxText("Sample age",10,y,T16,P->mute);
   snprintf(txt,sizeof(txt),"%.1f s",double(f.age));gfxText(txt,310,y,B17,P->ink,AL_RIGHT);
   rule(10,limits?161:151,300);
   gfxText("Update rate",10,rateY,T16,P->mute);
   snprintf(txt,sizeof(txt),"%.1f Hz",double(f.perSecond));gfxText(txt,310,rateY,B17,P->ink,AL_RIGHT);
  }
 }
 if(monTemp(sel))monAction(0,198,320,42,"Temperature zones",nullptr,A_VIEW,VM_ZONES);
 else monAction(0,198,320,42,"Connection",nullptr,A_VIEW,V_LINK);
}
void monCompareFields(bool banks){
 if(!banks&&!snap.have){
  sub("Snapshot",live()?"Take":nullptr,A_SNAP);
  gfxText("No snapshot",160,91,B20,P->ink,AL_CENTER);
  gfxText(monName(0),160,120,T15,P->mute,AL_CENTER,275);return;
 }
 if(banks)sub("Bank 2 " MINUS " 1","Pressure",A_TRIO,2);else sub("Snapshot",live()?"Take again":nullptr,A_SNAP);
 char left[24];if(banks)snprintf(left,sizeof(left),"Bank 1");else agoText(left,sizeof(left),(frameNow-snap.at)*.001f);
 post(160,40,196);for(int x:{0,160}){
  gfxText(left,x+9,51,T14,P->mute,AL_LEFT,80);gfxText(banks?"Bank 2":"Now",x+151,51,T14,P->mute,AL_RIGHT);
 }
 constexpr int order[]={0,-1,1,2,3,4};
 for(int i=0;i<6;i++){
  int x=i%2*160,y=56+i/2*61,k=order[i];
  uint8_t id=banks?k==-1?SIG_CHARGE_AIR_TEMP_B1S1:MON_PAIRS[k][0]:snap.ids[i];
  uint8_t other=banks?k==-1?SIG_CHARGE_AIR_TEMP_B2S1:MON_PAIRS[k][1]:id;
  if(!known(id))continue;
  Shown a=banks?get(id):Shown{bool(isfinite(snap.v[i])),snap.v[i]},b=get(other);
  char name[36],gap[30]=DASH;
  snprintf(name,sizeof(name),"%s %s",banks?(k<0?"Air":PAIR_NAME[k]):nameOf(id),write(id,b.ok?b:a).unit);
  rule(x+8,y,144);gfxText(name,x+9,y+19,B15,P->mute,AL_LEFT,85);
  if(a.ok&&b.ok&&!isWord(id)&&id!=SLOT_CLOCK){
   float d=b.v-a.v;
   if(id==SLOT_OVER||(id<SIG_COUNT&&!strcmp(SIGNALS[id].unit,"degC")))overText(gap,sizeof(gap),d);
   else{auto raw=write(id,fabsf(d));const char *s=raw.s;if(*s=='+')s++;
    const bool zero=strspn(s,"0,.:")==strlen(s);snprintf(gap,sizeof(gap),"%s%s",zero?"":d<0?MINUS:"+",s);}
  }
  gfxFigures(gap,x+151,y+20,13,56,P->acc,AL_RIGHT);
  gfxFigures(a.ok?write(id,a).s:DASH,x+9,y+49,17,68,P->ink);
  gfxFigures(b.ok?write(other,b).s:DASH,x+151,y+49,17,68,P->ink,AL_RIGHT);
  zone(x,y,80,61,A_OPEN,id);zone(x+80,y,80,61,A_OPEN,other);
 }
}
void monResults(){
 auto &r=touchPulls().last();
 if(!r.have||touchPulls().previous().have){pullsView();return;}
 sub("Pull results","Compare",A_VIEW,V_COMPARE);
 const char *names[]={"Peak boost","3,000 to 6,000 RPM","Minimum timing","Charge air"};
 float raw[]={r.peakBoost,r.seconds,r.minTiming,r.chargeAir};
 uint8_t ids[]={SIG_BOOST_ACTUAL_A,SLOT_EMPTY,SIG_IGNITION_TIMING,SIG_CHARGE_AIR_TEMP_B1S1};
 for(int j=0;j<4;j++){
  int x=j%2*160,y=38+j/2*100;rule(x+8,y,144);gfxText(names[j],x+10,y+24,B16,P->mute,AL_LEFT,140);
  if(j==1){char t[16]=DASH;if(isfinite(raw[j]))snprintf(t,sizeof(t),"%.2f",double(raw[j]));
   float w=gfxFigures(t,x+10,y+74,32,119,P->ink);gfxText("s",x+14+w,y+74,T15,P->mute);}
  else monReading(ids[j],{bool(isfinite(raw[j])),raw[j]},x+10,y+74,32,139,T14);
 }
 post(160,42,192);
}
void monTraces(){
 if(view==VM_TRACES){
  sub("Trace review");
  const Item a[]={{"Cooling fans",nullptr,A_TRIO,0},{"Throttle",nullptr,A_TRIO,1},{"Fuel pressure",nullptr,A_TRIO,2},{"Coasting",nullptr,A_TRIO,3},
   {"Custom traces",nullptr,A_VIEW,VM_CUSTOM},{"Rewind",nullptr,A_REWIND,0},{"Last alarm",nullptr,A_EVENT,0},{"Snapshot",nullptr,A_VIEW,V_SNAP}};
  monGrid(a,8);return;
 }
 if(view==VM_TRACE_EDIT){
  sub("Choose traces","Done",A_BACK);
  for(int j=0;j<3;j++)monAction(0,38+67*j,320,67,titleOf(mon.trace[j]),"Replace",AM_TRACE,j);
  return;
 }
 sub("Custom traces","Edit",A_VIEW,VM_TRACE_EDIT);monRows(38,239,int(monSpan()),mon.trace);
}
void monPresets(){
 char label[64];const int count=monSlots();
 if(view==VM_PRESETS){
  int active=monPresetNow();sub(count<=2?"Readings":"Reading preset");
  int row=0;
  for(int k=0;k<=MINE;k++){
   if(k==MINE&&!monReadMine())continue;
   if(k!=MINE&&monPresetFor(PRESET[k].ids)!=k)continue;
   monAction(row%2*160,38+row/2*50,160,50,monPresetLabel(k,label,sizeof(label)),nullptr,AM_PRESET,k,active==k);
   row++;
  }
  if(count==1)monAction(row%2*160,38+row/2*50,160,50,"Choose other",nullptr,A_EDIT);
  return;
 }
 const uint8_t *a=monPreset==MINE?monMine:PRESET[monPreset].ids;
 sub(monPresetLabel(monPreset,label,sizeof(label)),"Apply",AM_APPLY);
 for(int j=0;j<count;j++){
  const int x=j%2*160,y=38+j/2*59;rule(x+8,y,144);gfxText(nameOf(a[j]),x+9,y+18,B16,P->mute);
  if(known(a[j]))monValue(a[j],x+9,y+49,23,141);
 }
 post(160,39,173);
 gfxText(monLegacy(0)?"Updates visible shared fields":"Changes this layout only",160,233,T14,P->mute,AL_CENTER);
}
void monBankPick(){
 sub("Bank pair");
 for(int j=0;j<5;j++)monAction(0,38+40*j,320,40,PAIR_NAME[j],"Both banks",AM_BANK,j,mon.fields[3][1][monBank]==MON_PAIRS[j][0]);
}
void monStartup(){
 if(view==V_START){
  sub("Startup");
  choices(38,40,"First page",S_START,PAGE_NAME,4,0,87);
  choices(78,40,"Temps until warm",S_WARM,OFF_ON,2,0,181);
  monAction(0,118,320,40,"Animation",monStartupName(),A_VIEW,V_INTRO);
  monAction(0,158,320,40,"Start expanded",mon.hidden?"On":"Off",AM_HIDDEN);
  monAction(0,198,320,42,"Play startup",nullptr,AM_PLAY);
  return;
 }
 if(!touchClips()&&!clipMs(9)&&!clipMs(10)){
  sub("Animation");
  const uint8_t styles[]={IN_RINGS,IN_REDLINE,IN_OFF};
  for(int i=0;i<3;i++){
   const uint8_t id=styles[i];
   monAction(0,38+i*50,320,50,INTRO_NAME[id],nullptr,A_INTRO,id,touchStartup()==id);
  }
  monAction(0,188,320,52,"Play startup",nullptr,AM_PLAY);
  return;
 }
 sub("Animation",introTab?"A6 / Drawn":"Original clips",AM_INTROTAB);
 for(int i=0;i<9;i++){
  int old=introTab?i+IN_DRL:i-2;
  bool have=old<0?clipMs(i?9:10)>0:old<IN_DRL||clipMs(old-IN_DRL);
  const char *n=old<0?(i==0?"A6 night drive":"A6 reveal"):INTRO_NAME[old];
  bool active=old<0?mon.boot==2-i:!mon.boot&&prefs.intro==old;
  monAction(i%2*160,38+i/2*40,160,40,n,have?nullptr:"Missing",!have?A_NONE:old<0?AM_BOOT:A_INTRO,old<0?2-i:old,active);
 }
 monAction(160,198,160,40,"Play",nullptr,AM_PLAY);
}
void monStartClip(uint32_t now){
 monPlaying=true;monStart=now;intro.stop();lastTouch=now;
}
uint8_t monFrozen[8]={},monFrozenCount=0;
uint8_t monAlarmSubject=SIG_COOLANT_TEMP;
bool monAtCapture(uint8_t id){return id>=SLOT_DRIVE_TIME&&id<SLOT_CALC_END;}
// Use captured signal IDs for every action, including when the live dashboard changes.
int monSubjects(uint8_t ids[3]){
 const auto *src=moment==&event?event.ids+3:monFrozen;
 const int count=moment==&event?event.count-3:monFrozenCount;
 int n=0;
 if(moment==&event&&moment->row(monAlarmSubject)>=0){
  ids[n++]=monAlarmSubject;
  if(monAlarmSubject==SLOT_OVER){ids[n++]=SIG_CHARGE_AIR_TEMP_B1S1;ids[n++]=SIG_AMBIENT_TEMP;}
 }
 for(int i=0;i<count&&n<3;i++){
  const auto id=src[i];if(!known(id)||moment->row(id)<0)continue;
  bool seen=false;for(int j=0;j<n;j++)if(id==ids[j])seen=true;
  if(!seen)ids[n++]=id;
 }
 return n;
}
int monPeakSubject(){
 uint8_t ids[3];const int n=monSubjects(ids);
 for(int i=0;i<n;i++)if(!flat(ids[i])){
  for(int k=0;k<TouchMoment::N;k++)if(isfinite(moment->back(ids[i],k*.25f)))return ids[i];
 }
 return -1;
}
void monRewind(){
 uint8_t ids[3];const int subjects=monSubjects(ids);
 if(!rewindDash&&monAt>=0&&view==VM_DELTA){
  sub("B " MINUS " A","Traces",A_BACK);
  char ta[22],tb[22];agoShort(ta,sizeof(ta),monAt);agoShort(tb,sizeof(tb),reviewAt);
  gfxText("A",9,58,B16,P->acc);gfxText(ta,147,58,T15,P->mute,AL_RIGHT);
  gfxText("B",158,58,B16,P->ink);gfxText(tb,224,58,T15,P->mute,AL_RIGHT);gfxText("Change",311,58,T15,P->acc,AL_RIGHT);
  for(int j=0;j<subjects;j++){
   auto id=ids[j];float a=moment->back(id,monAt),b=moment->back(id,reviewAt);int y=64+j*55;
   rule(8,y,304);gfxText(nameOf(id),8,y+31,B15,P->mute,AL_LEFT,65);
   if(monAtCapture(id)){
    gfxText("At capture only",310,y+31,T15,P->mute,AL_RIGHT);continue;
   }
   gfxText(isfinite(a)?write(id,a).s:DASH,145,y+31,B16,P->ink,AL_RIGHT,69);
   gfxText(isfinite(b)?write(id,b).s:DASH,222,y+31,B16,P->ink,AL_RIGHT,71);
   char d[36]=DASH;
   if(isfinite(a)&&isfinite(b)){
    if(flat(id))snprintf(d,sizeof(d),"%s",a==b?"Same":"Changed");
    else{
     // Unit conversion for a temperature difference has no 32-degree offset.
     const Text t=write(monTemp(id)?uint8_t(SLOT_OVER):id,fabsf(b-a));
     const char *value=t.s[0]=='+'?t.s+1:t.s;
     const char *unit=id==SIG_ENGINE_SPEED?"rpm":t.unit;
     snprintf(d,sizeof(d),"%s%s %s",a==b?"":b<a?MINUS:"+",value,unit);
    }
   }
   gfxText(d,311,y+31,B16,P->acc,AL_RIGHT,84);
  }
  return;
 }
 if(rewindDash){
  // Never substitute current pulls, peaks, or a newer layout for a frozen sample.
  const uint8_t *ids=moment==&event?event.ids+3:monFrozen;
  int n=moment==&event?event.count-3:monFrozenCount;
  char label[40],age[18];agoShort(age,sizeof(age),reviewAt);
  if(reviewAt==0)snprintf(age,sizeof(age),"At capture");
  snprintf(label,sizeof(label),"%s  %s",moment==&event?"Last alarm":"Rewind",age);
  sub(label,live()?"Live":"Close",A_HOME);
  int columns=n==1?1:2,rows=(n+columns-1)/columns;
  review=moment;
  for(int i=0;i<n;i++){
   int x=i%columns*160,y=38+i/columns*160/rows,h=160/rows;
   uint8_t id=ids[i];if(!known(id))continue;
   rule(x+8,y,320/columns-16);
   if(n>6){
    gfxText(nameOf(id),x+8,y+24,T14,P->mute,AL_LEFT,65);
    monValue(id,x+152,y+26,17,77,T12,AL_RIGHT);
   }else{
    gfxText(nameOf(id),x+9,y+17,B15,P->mute,AL_LEFT,143);
    if(reviewAt>0&&monAtCapture(id))gfxText("At capture only",x+9,y+h-10,T14,P->mute);
    else monValue(id,x+9,y+h-8,n>4?20:32,320/columns-17);
   }
  }
  review=nullptr;
  if(columns==2)post(160,41,154);
  timeBar(18,200,206,40);gfxText("Traces",312,226,B16,P->acc,AL_RIGHT);zone(240,200,80,40,A_REWINDDASH);return;
 }
 char age[24],title[54];agoShort(age,sizeof(age),reviewAt);
 if(reviewAt==0)snprintf(age,sizeof(age),"%s",moment==&event?"":"At capture");
 snprintf(title,sizeof(title),"%s  %s",moment==&event?eventTitle:"Rewind",age);
 sub(title,live()?"Live":"Close",A_HOME);
 review=moment;
 int plots=0;
 for(int j=0;j<subjects;j++){
  const int x=j*320/subjects,w=(j+1)*320/subjects-x;
  if(j)post(x,42,36);
  gfxText(nameOf(ids[j]),x+8,51,T13,P->mute,AL_LEFT,w-12);
  if(reviewAt>0&&monAtCapture(ids[j]))gfxText("Capture only",x+8,74,T13,P->mute);
  else monValue(ids[j],x+8,77,19,w-12,T12);
  if(!flat(ids[j]))plots++;
 }
 int row=0;
 for(int j=0;j<subjects;j++)if(!flat(ids[j])){
  int y=83+row*112/plots;
  gfxText(nameOf(ids[j]),10,y+12,T12,P->mute,AL_LEFT,144);
  plotTrace(ids[j],y+14,112/plots-18,reviewAt);row++;
 }
 if(!plots)gfxText("Value only",160,132,T15,P->mute,AL_CENTER);
 review=nullptr;
 gfxRect(8+304*(1-reviewAt/TouchMoment::SPAN)-.5f,84,1,110,P->ink);
 dragX0=8;dragW=304;zone(0,80,320,116,A_DRAG,D_TIME);
 if(monAt>=0)gfxRect(8+304*(1-monAt/TouchMoment::SPAN),85,1.5f,109,P->warn);
 monAction(0,197,80,43,monAt>=0?"Clear":"Set A",nullptr,AM_A);
 if(monAt>=0||monPeakSubject()>=0)monAction(80,197,85,43,monAt>=0?"B - A":"Peak",nullptr,monAt>=0?A_VIEW:A_REWINDPEAK,VM_DELTA);
 monAction(165,197,155,43,"Dashboard",nullptr,A_REWINDDASH);
}
uint8_t monReviewPage=0;
bool monActionEvent(uint8_t a,uint8_t arg){
 // A confirmation belongs to the screen that produced it. Let subsequent
 // navigation reveal the destination's header immediately.
 if(a!=A_UNDO&&a!=A_NONE)toastUntil=0;
 if(prefs.lock&&(a==AM_FIELD||a==A_EDIT||a==AM_APPLY||a==AM_RPM||a==AM_STYLE||a==AM_TRACE||a==AM_BANK||a==A_EDITDONE||a==A_CHOOSE||a==A_SWAP)){say("Layout locked");return true;}
 switch(a){
  case AM_LAYOUT:monPage=arg;monSheet=!arg&&mon.layout[0]>=10;open(VM_LAYOUT);break;
  case AM_SHEET:monSheet=!monSheet;break;
  case AM_STYLE:monChange(monPage,arg);break;
  case AM_RPM:if(!mon.layout[0]){mon.rpm=!mon.rpm;monSave();}else settingSet(S_BAR,!settingGet(S_BAR));break;
  case AM_RESTORE:{
   if(page>=4||prefs.lock||!monCustom(page,mon.layout[page]))break;
   const int k=monIndex(page);auto *ids=mon.fields[page][k];
   for(int i=0;i<MON_LOCK[page][k];i++){
    auto id=TOUCH_LABEL[MON_BASE[page][k][i]].id;
    for(int j=i+1;j<monCount(page);j++)if(ids[j]==id)ids[j]=ids[i];
    ids[i]=id;
   }
   if(monSave()){home();say("Original inputs restored");}break;}
  case AM_FIELD:{
   if(page>=4||arg>=monVisible(page))break;
   editTrace=false;
   if(monLegacy(page)){swapSlot=arg;monPick=255;pick=0;open(V_PICK);break;}
   int k=monIndex(page);if(k<5&&arg<MON_LOCK[page][k]){say("Fixed comparison input");break;}
   if(page==3&&k==1){monBank=arg&~1;open(VM_BANK_PICK);break;}
   editTrace=false;monPick=arg;monPage=page;pick=0;open(V_PICK);break;}
  case AM_TRACE:editTrace=true;monPick=arg;pick=0;open(V_PICK);break;
  case AM_BANK:{
   auto p=mon.fields[3][1];
   for(int j=0;j<8;j+=2)if(p[j]==MON_PAIRS[arg][0])memcpy(p+j,p+monBank,2);
   memcpy(p+monBank,MON_PAIRS[arg],2);if(monSave())home();break;}
  case AM_PRESET:if(arg>MINE)break;if(arg==MINE&&!monReadMine()){say("No saved layout yet");break;}monPreset=arg;open(VM_PREVIEW);break;
  case AM_APPLY:if(monPreset==MINE&&!monReadMine()){say("No saved layout yet");break;}
   monCommit(monPreset==MINE?monMine:PRESET[monPreset].ids,true);break;
  case AM_PLAY:home();page=prefs.start;touchUiIntro(frameNow,frameNow);break;
  case AM_HIDDEN:mon.hidden=!mon.hidden;monSave();break;
  case AM_INTROTAB:introTab=!introTab;break;
  case AM_BOOT:mon.boot=arg;if(monSave())monStartClip(frameNow);break;
  case A_REWINDPEAK:{
   const int id=monPeakSubject();
   if(id>=0){reviewAt=peakAt(*moment,id);char s[38];snprintf(s,sizeof(s),"Peak %s",nameOf(id));say(s);}
   break;}
  case AM_A:monAt=monAt>=0?-1:reviewAt;break;
  case A_REWIND:{
   if(!live()){say("No car data");break;}
   monReviewPage=page>=4?0:page;monAt=-1;
   // RPM is retained for voltage validity. Other channels come from this tab.
   uint8_t list[TouchMoment::MAX]={SIG_ENGINE_SPEED};int count=1;
   monFrozenCount=monVisible(monReviewPage);
   for(int i=0;i<monFrozenCount;i++){
    auto id=monFrozen[i]=monId(monReviewPage,i);bool have=false;for(int j=0;j<count;j++)if(id==list[j])have=true;
    if(!have&&known(id))list[count++]=id;
   }
   touchCapture(held,list,count,frameNow);moment=&held;reviewAt=0;rewindDash=false;open(V_REWIND);break;}
  case A_EVENT:if(previewActive()){say("Unavailable in simulation");break;}monAt=-1;monReviewPage=0;return false;
  case A_EDIT:
   monGetSlots(editIds);monEditLayout=mon.layout[0];monPick=255;editTrace=false;
   editing=true;editCanUndo=false;editSel=monSlots()==1?0:-1;open(V_EDIT);break;
  case A_EDITDONE:
   if(!editing||monEditLayout!=mon.layout[0]){home();say("Layout changed");break;}
   monCommit(editIds,false);break;
  case A_SWAP:monPick=255;editTrace=false;return false;
  case A_CHOOSE:if(monPick==255)return false;monReplace(TOUCH_LABEL[arg].id);break;
  case A_SNAP:
   if(!live()){say("No car data");break;}
   for(int i=0;i<6;i++){
    snap.ids[i]=i<monSlots()?monId(0,i):uint8_t(SLOT_EMPTY);auto v=get(snap.ids[i]);snap.v[i]=v.ok?v.v:NAN;
   }
   snap.have=true;snap.at=frameNow;break;
  case A_VIEW:if(arg==V_LAYOUT){open(VM_CONFIG);break;}
   if(arg==V_INTRO){introTab=mon.boot?0:prefs.intro>=IN_DRL;open(V_INTRO);break;}return false;
  case A_UNDO:if(toastUndo!=UNDO_LAYOUT)return false;
   if(prefs.lock||mon.layout[0]!=monUndoLayout){say("Layout changed");break;}
   if(monPutSlots(undoIds))say("Layout restored");break;
  default:return false;
 }
 return true;
}
// A demo or a replay may end at any time when the ECU connects.
uint8_t monSource(){
 return !previewActive()?0:previewReplaying()?1:previewByHand()?2:uint8_t(3+previewScene());
}
uint8_t monLastSource=0;
void monCheckSource(){
 uint8_t source=monSource();
 if(source==monLastSource)return;
 monLastSource=source;monAt=-1;held.have=false;snap.have=false;
 if(view==V_REWIND||view==VM_DELTA||view==V_PEDAL&&!previewByHand())home();
 if(monPress.down||dragging!=D_NONE){monPress.down=false;dragging=D_NONE;swallow=true;}
}
void monQuick(){
 sub("Shortcuts",PAGE_NAME[page],A_HOME);
 const int q=page<4?page:0;
 const Item items[]={
  {"Night",prefs.night?"On":"Off",A_SET,uint8_t(S_NIGHT<<3|!prefs.night)},
  {"Brightness",brightName(),A_BRIGHT,0},
  {"Layout",monName(q),AM_LAYOUT,uint8_t(q)},
  {"Rewind",live()?"15 s":"No data",A_REWIND,0},
  {"Snapshot",snap.have?"Compare":"Take",A_VIEW,V_SNAP},
  {"Clean screen","20 s",A_CLEAN,0}};
 monGrid(items,6,38,240,true);
}
bool monDraw(){
 switch(view){
  case V_QUICK:monQuick();break;
  case V_PAGE:
   monHeader();
   if(page==PG_MORE)monMore();
   else if(live())monBody();
   else linkPage();
   if(!full)monTabs();
   break;
  case V_EDIT:monEdit();break;
  case V_SETTINGS:monSettings();break;
  case V_LOOK:monLook();break;
  case V_START:case V_INTRO:monStartup();break;
  case V_DETAIL:monDetail();break;
  case VM_INFO:monInfo();break;
  case V_REWIND:case VM_DELTA:{auto old=page;page=monReviewPage;monRewind();page=old;break;}
  case V_SOAK:sub("Charge air","Heat map",A_VIEW,V_HEAT);monAir(38,198,true);break;
  case V_SNAP:case V_BANKS:monCompareFields(view==V_BANKS);break;
  case V_PULLS:monResults();break;
  case VM_LAYOUT:monLayouts();break;
  case VM_CONFIG:monConfig();break;
  case VM_ANALYSIS:monAnalysis();break;
  case VM_ZONES:case VM_KEY:case VM_LIMITS:monZones();break;
  case VM_NUMBERS:monNumbers();break;
  case VM_TRACES:case VM_CUSTOM:case VM_TRACE_EDIT:monTraces();break;
  case VM_PRESETS:case VM_PREVIEW:monPresets();break;
  case VM_BANK_PICK:monBankPick();break;
  default:return false;
 }
 return true;
}
