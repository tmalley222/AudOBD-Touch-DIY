#include "hardware.h"
#if !AUDOBD_TOUCH
#include "disp.h"
#include "hardware.h"

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#if AUDOBD_TRI
#include "soft_i2c.h"
#endif

namespace {

// Panel A: ordinary U8g2 hardware I2C on Wire.
U8G2_SSD1306_128X64_NONAME_F_HW_I2C panelA(U8G2_R2, U8X8_PIN_NONE);

// Panel B: U8g2 as a pure renderer, with its own full buffer. Nothing in this
// object ever touches a bus -- see the header for why.
U8G2_SSD1306_128X64_NONAME_F_SW_I2C panelB(U8G2_R2, U8X8_PIN_NONE,
                                           U8X8_PIN_NONE, U8X8_PIN_NONE);

TwoWire busB(1);
#if AUDOBD_TRI
U8G2_SSD1306_128X64_NONAME_F_SW_I2C panelC(U8G2_R2,U8X8_PIN_NONE,U8X8_PIN_NONE,U8X8_PIN_NONE);
SoftI2C busC;
#endif
uint8_t target = 0;
int8_t shiftX=0,shiftY=0;
uint32_t lastPush[GAUGE_SCREEN_COUNT] = {};

U8G2 &g(uint8_t panel) {
#if AUDOBD_TRI
 if(panel==2)return panelC;
#endif
 return panel==1?(U8G2 &)panelB:(U8G2 &)panelA;
}

constexpr uint32_t PANEL_CLOCK=400000; // SSD1306 minimum clock period: 2.5 us.
uint32_t busErrors[GAUGE_SCREEN_COUNT]={},retryAt[GAUGE_SCREEN_COUNT]={};
uint32_t onGlass[GAUGE_SCREEN_COUNT][8][16]={};
bool glassKnown[GAUGE_SCREEN_COUNT]={};
TwoWire &busFor(uint8_t panel){return panel?busB:Wire;}
bool packet(uint8_t panel,uint8_t control,const uint8_t *bytes,size_t size){
 uint8_t error=0;
#if AUDOBD_TRI
 if(panel==2){busC.beginTransmission(PANEL_ADDR);busC.write(control);busC.write(bytes,size);error=busC.endTransmission();}
 else
#endif
 {auto &bus=busFor(panel);bus.beginTransmission(PANEL_ADDR);bus.write(control);bus.write(bytes,size);error=bus.endTransmission();}
 if(!error)return true;
 busErrors[panel]++;return false;
}
bool commands(uint8_t panel,const uint8_t *bytes,size_t size){return packet(panel,0x00,bytes,size);}
void cmdB(uint8_t c){commands(1,&c,1);}
uint32_t tileHash(const uint8_t *p){
 uint32_t h=2166136261u;for(uint8_t x=0;x<8;x++)h=(h^p[x])*16777619u;return h;
}
// Address every run explicitly and stop on the first failed transaction.
// Both panels use the same bounded path; only acknowledged writes enter cache.
bool pushRun(uint8_t panel,uint8_t page,uint8_t first,uint8_t last){
 const uint8_t address[]={0x20,0x00,0x21,first,last,0x22,page,page};
 if(!commands(panel,address,sizeof(address)))return false;
 const uint8_t *row=g(panel).getBufferPtr()+size_t(page)*128;
 for(uint16_t x=first;x<=last;){
  const uint8_t n=(last-x+1)>31?31:(uint8_t)(last-x+1);
  if(!packet(panel,0x40,row+x,n))return false;
  x+=n;
 }
 return true;
}
bool pushB(){for(uint8_t page=0;page<8;page++)if(!pushRun(1,page,0,127))return false;return true;}

bool initB() {
  // The init sequence the SSD1306 needs when U8g2's begin() is not allowed to
  // run. U8g2 stays a renderer; this puts the glass in a known state.
  static const uint8_t INIT[] = {
      0xAE,        // display off
      0xD5, 0x80,  // clock
      0xA8, 0x3F,  // multiplex 1/64
      0xD3, 0x00,  // display offset
      0x40,        // start line 0
      0x8D, 0x14,  // charge pump on
      0x20, 0x02,  // page addressing
      0xA1,        // segment remap   } together these are the 180 mount,
      0xC8,        // COM scan dec    } matching U8G2_R2 on panel A
      0xDA, 0x12,  // COM pins
      0x81, 0x7F,  // contrast
      0xD9, 0xF1,  // precharge
      0xDB, 0x40,  // VCOMH
      0xA4,        // resume from RAM
      0xA6,        // normal (not inverted)
      0xAF,        // display on
  };
  busB.beginTransmission(PANEL_ADDR);
  if (busB.endTransmission() != 0) return false;   // nobody home
  for (uint8_t c : INIT) cmdB(c);
  return true;
}

bool answers(uint8_t panel) {
#if AUDOBD_TRI
  if(panel==2){busC.beginTransmission(PANEL_ADDR);return busC.endTransmission()==0;}
#endif
  TwoWire &bus = panel==1 ? busB : Wire;
  bus.beginTransmission(PANEL_ADDR);
  return bus.endTransmission() == 0;
}

const uint8_t *fontFor(uint8_t size) {
  switch (size) {
    case 0: return u8g2_font_5x7_tf;
    case 1: return u8g2_font_7x13B_tf;
    case 2: return u8g2_font_logisoso16_tn;
    case 3: return u8g2_font_logisoso28_tn;
    // Gauge faces (faces.cpp). FreeUniversal Bold digits in every size a
    // face needs, so a number is sized to its box instead of dropping to
    // whichever of two fonts happens to fit.
    case FONT_LABEL: return u8g2_font_helvB08_tr;
    case FONT_UNIT: return u8g2_font_6x10_tf;
    case FONT_NUM11: return u8g2_font_fub11_tn;
    case FONT_NUM14: return u8g2_font_fub14_tn;
    case FONT_NUM17: return u8g2_font_fub17_tn;
    case FONT_NUM20: return u8g2_font_fub20_tn;
    case FONT_NUM25: return u8g2_font_fub25_tn;
    case FONT_NUM30: return u8g2_font_fub30_tn;
    case FONT_NUM35: return u8g2_font_fub35_tn;
    case FONT_NUM42: return u8g2_font_fub42_tn;
    case FONT_TEXT10: return u8g2_font_helvB10_tr;
    case FONT_TEXT14: return u8g2_font_helvB14_tr;
    case FONT_TEXT18: return u8g2_font_helvB18_tr;
    default: return u8g2_font_helvB24_tr;
  }
}

}  // namespace

bool dispBegin() {
  // setBusClock BEFORE begin: begin() re-runs Wire.begin(), and a bare
  // Wire.setClock() afterwards is overwritten before every transfer anyway.
  panelA.setBusClock(PANEL_CLOCK);
  Wire.begin(PANEL_A_SDA, PANEL_A_SCL, PANEL_CLOCK);
  Wire.setTimeOut(10);
  panelA.begin();                 // u8g2 does not report whether anyone answered
  const bool okA = answers(0);   // so the boot log\'s "ok" means it answered
  panelA.setDisplayRotation(U8G2_R2);
  panelA.clearBuffer();
  panelA.sendBuffer();

  if (GAUGE_SCREEN_COUNT == 1) {
    Serial.printf("disp: AudOBD Lite panel %s\n", okA ? "ok" : "MISSING");
    return okA;
  }
  busB.begin(PANEL_B_SDA, PANEL_B_SCL, PANEL_CLOCK);
  busB.setTimeOut(10);
  const bool okB = initB();
  panelB.setDisplayRotation(U8G2_R2);
  panelB.clearBuffer();
  if (okB) pushB();

  Serial.printf("disp: panel A %s, panel B %s\n", okA ? "ok" : "MISSING",
                okB ? "ok" : "MISSING");
#if AUDOBD_TRI
  busC.begin(PANEL_C_SDA,PANEL_C_SCL);
  const bool ackC=answers(2);
  static const uint8_t INIT_C[]={0xAE,0xD5,0x80,0xA8,0x3F,0xD3,0x00,0x40,0x8D,0x14,
   0x20,0x02,0xA1,0xC8,0xDA,0x12,0x81,0x7F,0xD9,0xF1,0xDB,0x40,0xA4,0xA6,0xAF};
  const bool okC=ackC&&commands(2,INIT_C,sizeof(INIT_C));
  panelC.setDisplayRotation(U8G2_R2);panelC.clearBuffer();
  if(okC)for(uint8_t page=0;page<8;page++)if(!pushRun(2,page,0,127))break;
  Serial.printf("disp: Tri panel C %s SDA=%u SCL=%u\n",okC?"ok":"MISSING",PANEL_C_SDA,PANEL_C_SCL);
  return okA&&okB&&okC;
#else
  return okA&&okB;
#endif
}

void dispTarget(uint8_t panel) { if(panel<GAUGE_SCREEN_COUNT)target=panel; }

void dispClear() { shiftX=shiftY=0;g(target).setDrawColor(1);g(target).clearBuffer(); }
U8G2 &dispCanvas(){return g(target);}
int dispW(){return g(target).getDisplayWidth();}
int dispH(){return g(target).getDisplayHeight();}
void dispRotation(uint8_t panel,uint8_t r){
 if(panel>=GAUGE_SCREEN_COUNT)return;
 const u8g2_cb_t *rot[]={U8G2_R0,U8G2_R1,U8G2_R2,U8G2_R3};
 g(panel).setDisplayRotation(rot[r&3]);
}
void dispShift(bool enabled,uint32_t now){
 const uint8_t k=(now/30000)%9;shiftX=enabled?(int8_t)(k%3)-1:0;shiftY=enabled?(int8_t)(k/3)-1:0;
}
void dispShiftImage(uint32_t now){
 // Static logo scenes draw directly into U8g2; shift their native buffer too.
 uint8_t saved[1024];auto *buf=g(target).getBufferPtr();memcpy(saved,buf,sizeof(saved));memset(buf,0,sizeof(saved));
 const int k=(now/30000)%9,dx=k%3-1,dy=k/3-1;
 for(int y=0;y<64;y++)for(int x=0;x<128;x++){
   const int sx=x-dx,sy=y-dy;
   if(sx>=0&&sx<128&&sy>=0&&sy<64&&(saved[(sy/8)*128+sx]&(1<<(sy%8))))buf[(y/8)*128+x]|=1<<(y%8);
 }
}


void dispPush(uint8_t panel) {
 if(panel>=GAUGE_SCREEN_COUNT)return;
 const uint32_t now=millis(),start=micros();
 if((int32_t)(now-retryAt[panel])<0)return;
 const uint8_t *buf=g(panel).getBufferPtr();
 bool okay=true;
 for(uint8_t page=0;page<8&&okay;page++){
  uint8_t first=16,last=0;
  for(uint8_t tile=0;tile<16;tile++){
   if(!glassKnown[panel]||onGlass[panel][page][tile]!=tileHash(buf+size_t(page)*128+tile*8)){
    if(first==16)first=tile;last=tile;
   }
  }
  if(first==16)continue;
  okay=pushRun(panel,page,first*8,last*8+7);
 }
 if(okay){
  for(uint8_t page=0;page<8;page++)for(uint8_t tile=0;tile<16;tile++)
   onGlass[panel][page][tile]=tileHash(buf+size_t(page)*128+tile*8);
  glassKnown[panel]=true;
 }else{
  glassKnown[panel]=false;retryAt[panel]=now+100;
 }
 lastPush[panel]=micros()-start;
}
uint32_t dispBusErrors(uint8_t panel){return panel<GAUGE_SCREEN_COUNT?busErrors[panel]:0;}

uint32_t dispLastPushMicros(uint8_t panel) { return panel<GAUGE_SCREEN_COUNT?lastPush[panel]:0; }

void dispText(int16_t x, int16_t y, const char *text, uint8_t size) {
  U8G2 &d = g(target);
  d.setFont(fontFor(size));
  d.drawStr(x+shiftX, y+shiftY, text);
}

void dispNumber(int16_t x, int16_t y, float value, uint8_t decimals,
                uint8_t size) {
  char buf[16];
  dtostrf(value, 0, decimals, buf);
  dispText(x, y, buf, size);
}

int16_t dispTextWidth(const char *text, uint8_t size) {
  U8G2 &d = g(target);
  d.setFont(fontFor(size));
  return (int16_t)d.getStrWidth(text);
}

void dispLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  g(target).drawLine(x0+shiftX, y0+shiftY, x1+shiftX, y1+shiftY);
}

void dispFrame(int16_t x, int16_t y, int16_t w, int16_t h) {
  g(target).drawFrame(x+shiftX, y+shiftY, w, h);
}

void dispBox(int16_t x, int16_t y, int16_t w, int16_t h) {
  g(target).drawBox(x+shiftX, y+shiftY, w, h);
}

void dispTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2) {
  g(target).drawTriangle(x0+shiftX, y0+shiftY, x1+shiftX, y1+shiftY, x2+shiftX, y2+shiftY);
}

void dispPixel(int16_t x, int16_t y) {
  if (x+shiftX < 0 || y+shiftY < 0) return;   // u8g2 takes unsigned coordinates
  g(target).drawPixel(x+shiftX, y+shiftY);
}

void dispColor(uint8_t color) { g(target).setDrawColor(color); }

void dispBrightness(uint8_t level) {
 panelA.setContrast(level);
 if(GAUGE_SCREEN_COUNT>1){cmdB(0x81);cmdB(level);}
#if AUDOBD_TRI
 const uint8_t contrast[]={0x81,level};commands(2,contrast,sizeof(contrast));
#endif
}
#endif
