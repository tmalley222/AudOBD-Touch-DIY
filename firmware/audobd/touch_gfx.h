// Drawing for the 320x240 touch gauge, without a full-screen buffer.
//
// A page is recorded once per frame as a short list of shapes, then painted
// band by band into one 320x16 strip. A band whose shapes did not change is
// not painted, and inside a painted band only the 16x16 cells whose pixels
// changed go to the glass. A full RGB565 frame would need 150 KB; this needs
// 10 KB for the strip and about 7 KB for the list.
//
// Pure and host-testable: no Arduino. Core 1 only.
#pragma once
#ifndef AUDOBD_MONITOR
#define AUDOBD_MONITOR 0
#endif
#include <stddef.h>
#include <stdint.h>
#include "touch_font.h"

constexpr int TW=320,TH=240,TBAND=16,TCELL=16;
constexpr int16_t GAP_Y=INT16_MIN;           // a graph column with no reading

constexpr uint16_t rgb(uint32_t c){return uint16_t((c>>8&0xF800)|(c>>5&0x07E0)|(c>>3&0x1F));}

enum TAlign:uint8_t{AL_LEFT,AL_CENTER,AL_RIGHT};

void gfxBegin();                             // start recording a frame
void gfxRect(float x,float y,float w,float h,uint16_t c,float r=0,uint8_t alpha=32);
void gfxDisc(float x,float y,float r,uint16_t c,uint8_t alpha=32);
// glint: a band of light at x = glint-100, slanted; 0 for none.
void gfxLine(float x0,float y0,float x1,float y1,float width,uint16_t c,uint16_t glint=0);
// A ring `half` thick either side of r, drawn clockwise as far as sweep (0..1).
// from: where it starts, in 256ths of a turn past the top.
void gfxRing(float x,float y,float r,float half,float sweep,uint16_t c,uint16_t glint=0,uint8_t alpha=32,uint8_t from=0);
// Shapes added after this only show inside the box. No arguments: the whole glass.
void gfxClip(int x0=0,int y0=0,int x1=TW,int y1=TH);
// Rings, lines, discs and rounded boxes added after this give off light that
// falls to nothing over `width` pixels. No arguments: none.
void gfxGlow(float width=0,uint8_t alpha=0);
// Rings and lines added after this are lit from above between these two heights.
void gfxShade(int top=0,int height=0);
// Shapes added after this come in (or go out) by themselves: the ones nearest the
// height `seam` first. ms is how long that has been going on. No arguments: off.
void gfxReveal(float seam=0,float ms=-1,bool leaving=false);
constexpr float REVEAL_IN=560,REVEAL_OUT=180;   // when everything is there, or gone
// Text on a baseline. Returns its width. maxWidth picks a smaller size, then cuts.
float gfxText(const char *s,float x,float y,uint8_t font,uint16_t c,TAlign a=AL_LEFT,float maxWidth=0);
// Digits in equal cells, so a changing number never jitters.
float gfxDigits(const char *s,float x,float y,uint8_t font,uint16_t c,TAlign a=AL_LEFT);
float gfxWidth(const char *s,uint8_t font,bool tabular=false);
// A curve of one height per column edge (n columns need n+1 heights, 1/8 px).
// Returns the array to fill, or nullptr when the frame has no room.
int16_t *gfxCurve(int x,int n,float width,uint16_t c,uint8_t fillAlpha=0,int fillTo=0,bool dashed=false);
bool gfxOverflow();                          // the last frame lost shapes

#if AUDOBD_MONITOR
// used: the height the digits came out at, when the width made them smaller than cap.
float gfxFigures(const char*,float x,float baseline,int cap,float width,uint16_t color,TAlign align=AL_LEFT,int *used=nullptr);
#endif
// Paints whatever changed. push(x,y,w,h,pixels,stride) gets native RGB565.
typedef void (*TPush)(int x,int y,int w,int h,const uint16_t *px,int stride);
int gfxPaint(TPush push,void (*between)()=nullptr);   // cells sent
void gfxForget();                            // repaint everything next time
void *gfxSpare(size_t n);                      // the strip pages are drawn in, free while none is; null if too small
