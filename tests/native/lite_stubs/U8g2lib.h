#pragma once
#include <stdint.h>
#include <string.h>
using u8g2_cb_t=int;
inline const int rotations[4]={0,1,2,3};
#define U8G2_R0 (&rotations[0])
#define U8G2_R1 (&rotations[1])
#define U8G2_R2 (&rotations[2])
#define U8G2_R3 (&rotations[3])
#define U8X8_PIN_NONE 255
inline uint8_t u8g2_font_5x7_tf[1],u8g2_font_7x13B_tf[1],u8g2_font_logisoso16_tn[1],u8g2_font_logisoso28_tn[1],
  u8g2_font_helvB08_tr[1],u8g2_font_6x10_tf[1],u8g2_font_fub11_tn[1],u8g2_font_fub14_tn[1],u8g2_font_fub17_tn[1],
  u8g2_font_fub20_tn[1],u8g2_font_fub25_tn[1],u8g2_font_fub30_tn[1],u8g2_font_fub35_tn[1],u8g2_font_fub42_tn[1],
  u8g2_font_helvB10_tr[1],u8g2_font_helvB14_tr[1],u8g2_font_helvB18_tr[1],u8g2_font_helvB24_tr[1];
inline int aPushes=0,aContrast=0,aAreas=0,aLastArea=-1;
class U8G2 {
 uint8_t buffer[1024]={};
public:
 void setBusClock(int){}
 bool begin(){return true;}
 void setDisplayRotation(const u8g2_cb_t*){}
 void clearBuffer(){memset(buffer,0,sizeof(buffer));}
 void sendBuffer(){aPushes++;}
 void updateDisplayArea(unsigned,unsigned ty,unsigned,unsigned){aAreas++;aLastArea=(int)ty;}
 uint8_t *getBufferPtr(){return buffer;}
 int getDisplayWidth(){return 128;}
 int getDisplayHeight(){return 64;}
 void setDrawColor(int){}
 void setFont(const uint8_t*){}
 void drawStr(int,int,const char*){}
 int getStrWidth(const char*s){return (int)strlen(s);}
 void drawLine(int,int,int,int){}
 void drawFrame(int,int,int,int){}
 void drawBox(int,int,int,int){}
 void drawTriangle(int,int,int,int,int,int){}
 void drawPixel(int,int){}
 void setContrast(uint8_t n){aContrast=n;}
};
class U8G2_SSD1306_128X64_NONAME_F_HW_I2C:public U8G2 {
public: U8G2_SSD1306_128X64_NONAME_F_HW_I2C(const u8g2_cb_t*,int){}
};
class U8G2_SSD1306_128X64_NONAME_F_SW_I2C:public U8G2 {
public: U8G2_SSD1306_128X64_NONAME_F_SW_I2C(const u8g2_cb_t*,int,int,int){}
};
