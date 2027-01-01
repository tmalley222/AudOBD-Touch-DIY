#include "hardware.h"
#if AUDOBD_TOUCH
#ifdef ARDUINO
#pragma GCC optimize("O2")                   // animations repaint most of the glass; built for size this is slower
#endif
#include "touch_gfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace {
enum Kind:uint8_t{K_RECT,K_DISC,K_LINE,K_TEXT,K_CURVE,K_RING,K_FIGURES};
struct Shape{
 Kind kind;uint8_t a,b,font;                 // a alpha, b flags; font: a ring or line lit from there down by count
 uint8_t glow,shine;                         // how far its light reaches, and how strong it starts
 uint16_t color,data,count;
 int16_t x0,y0,x1,y1;                        // painted bounds, y1/x1 exclusive
 float p[5];
};
constexpr uint16_t SHAPES=230,CHARS=1500,HEIGHTS=1000;
Shape shapes[SHAPES];uint16_t shapeCount=0;
char chars[CHARS];uint16_t charCount=0;
int16_t heights[HEIGHTS];uint16_t heightCount=0;
bool lost=false;
int clipX0=0,clipY0=0,clipX1=TW,clipY1=TH;
uint8_t glowWidth=0,glowAlpha=0,shadeTop=0,shadeHeight=0;
bool revealing=false,leaving_=false;float revealSeam=0,revealMs=0,moved=0;   // moved: how far the last shape is from its place
alignas(8) uint16_t band[TW*TBAND];
constexpr int BANDS=TH/TBAND,CELLS=TW/TCELL;
uint32_t bandSeen[BANDS],cellSeen[BANDS][CELLS];bool known=false;

uint32_t mix(uint32_t h,uint32_t v){h^=v;h*=0x9E3779B1u;return h^(h>>15);}
uint32_t hashBytes(uint32_t h,const void *p,size_t n){
 const uint8_t *b=(const uint8_t*)p;
 while(n>=4){uint32_t v;memcpy(&v,b,4);h=mix(h,v);b+=4;n-=4;}
 uint32_t v=0;memcpy(&v,b,n);return mix(h,v+n);
}
inline void blend(uint16_t &d,uint16_t c,uint32_t t);
float soft(float x){x=x<0?0:x>1?1:x;return x*x*(3-2*x);}
Shape *add(Kind k,uint16_t c,float x0,float y0,float x1,float y1){
 moved=0;
 if(revealing){
  const float off=(y0+y1)/2-revealSeam,near=leaving_?1-soft(revealMs/REVEAL_OUT):soft((revealMs-fminf(fabsf(off),200)*1.2f)/320);
  const uint32_t t=uint32_t(near*32+.5f);if(!t)return nullptr;
  uint16_t dark=0;blend(dark,c,t);c=dark;
  if(!leaving_&&k!=K_CURVE){moved=(off>0?-7:7)*(1-near)*fminf(1,fabsf(off)/12);y0+=moved;y1+=moved;}
 }
 if(shapeCount>=SHAPES){lost=true;return nullptr;}
 x0=floorf(x0);y0=floorf(y0);x1=ceilf(x1);y1=ceilf(y1);
 if(x0<clipX0)x0=float(clipX0);if(y0<clipY0)y0=float(clipY0);if(x1>clipX1)x1=float(clipX1);if(y1>clipY1)y1=float(clipY1);
 if(x0>=x1||y0>=y1)return nullptr;
 Shape &s=shapes[shapeCount++];memset(&s,0,sizeof(s));
 s.kind=k;s.color=c;s.x0=int16_t(x0);s.y0=int16_t(y0);s.x1=int16_t(x1);s.y1=int16_t(y1);return &s;
}
// t in 0..32. Red and blue share one multiply, green the other.
inline void blend(uint16_t &d,uint16_t c,uint32_t t){
 if(t>=32){d=c;return;}if(!t)return;
 const uint32_t a=(d|uint32_t(d)<<16)&0x07E0F81F,b=(c|uint32_t(c)<<16)&0x07E0F81F;
 const uint32_t r=(a+(((b-a)*t)>>5))&0x07E0F81F;d=uint16_t(r|r>>16);
}
inline void cover(uint16_t &d,uint16_t c,float k,uint8_t alpha){
 if(k<=0)return;blend(d,c,uint32_t((k>1?1:k)*alpha+.5f));
}
// Light that fades out u of the way from the edge to the end of its reach. A
// 16-bit screen has 31 steps of red, so the rounding is spread over a 4x4 pattern.
inline void shine(uint16_t &d,uint16_t c,float u,uint8_t strength,int x,int y){
 static constexpr uint8_t D[16]={0,128,32,160,192,64,224,96,48,176,16,144,240,112,208,80};
 if(u>=1)return;if(u<0)u=0;
 const int t=int((1-u)*(1-u)*strength*8),o=D[(y&3)<<2|(x&3)];if(t<=0)return;
 const int r=d>>11,g=d>>5&63,b=d&31;
 d=uint16_t((r*256+((c>>11)-r)*t+o)>>8<<11|(g*256+((c>>5&63)-g)*t+o)>>8<<5|(b*256+((c&31)-b)*t+o)>>8);
}
// Lit from above: a little brighter at the top, darker towards the bottom.
inline uint16_t shaded(const Shape &s,int y){
 if(!s.count)return s.color;
 const int k=(y-s.font)*32/s.count-16;uint16_t c=s.color;   // -16 at the top, 16 at the bottom
 if(k<0)blend(c,0xFFFF,uint32_t((k<-16?16:-k)*(c>>11)*3/248));else blend(c,0,uint32_t((k>16?16:k)*7/8));
 return c;
}
uint16_t next(const char *&s){
 const uint8_t a=uint8_t(*s++);if(a<0x80)return a;
 if((a&0xE0)==0xC0&&*s)return uint16_t((a&31)<<6|(uint8_t(*s++)&63));
 if((a&0xF0)==0xE0&&s[0]&&s[1]){const uint16_t v=uint16_t((a&15)<<12|(uint8_t(s[0])&63)<<6|(uint8_t(s[1])&63));s+=2;return v;}
 return '?';
}
#if AUDOBD_MONITOR
#include "touch_monitor_digits.inc"
#endif
const TouchGlyph *glyph(uint8_t font,uint16_t code){
 const TouchFont &f=TOUCH_FONT[font];int lo=f.first,hi=f.first+f.count-1;
 while(lo<=hi){const int m=(lo+hi)/2;const uint16_t c=TOUCH_GLYPH[m].code;if(c==code)return &TOUCH_GLYPH[m];if(c<code)lo=m+1;else hi=m-1;}
 return nullptr;
}
// Small sizes round to whole pixels, which pinches the space between words.
inline int advance(const TouchGlyph *g,uint8_t font){return g->adv+(g->code==' '&&TOUCH_FONT[font].size<=17?14:0);}
inline bool digit(uint16_t c){return c>='0'&&c<='9';}
int width16(const char *s,uint8_t font,bool tab){
 const TouchGlyph *zero=glyph(font,'0');int w=0;
 while(*s){const uint16_t c=next(s);const TouchGlyph *g=glyph(font,c);if(g)w+=tab&&digit(c)?zero->adv:advance(g,font);}
 return w;
}
float text(const char *s,float x,float y,uint8_t font,uint16_t c,TAlign a,bool tab){
 const int w=width16(s,font,tab);const float W=w/16.f;
 if(a==AL_RIGHT)x-=W;else if(a==AL_CENTER)x-=W/2;
 const size_t n=strlen(s)+1;const int z=TOUCH_FONT[font].size;
 if(!w)return 0;
 if(charCount+n>CHARS){lost=true;return W;}
 Shape *t=add(K_TEXT,c,x-2,y-z,x+W+2,y+z*.35f);if(!t)return W;
 t->font=font;t->b=tab;t->data=charCount;t->count=uint16_t(n);t->p[0]=x;t->p[1]=y+moved;
 memcpy(chars+charCount,s,n);charCount+=n;return W;
}
void paintText(const Shape &s,int top){
 const char *p=chars+s.data;const TouchGlyph *zero=glyph(s.font,'0');
 int pen=int(lrintf(s.p[0]*16));const int base=int(lrintf(s.p[1]));
 while(*p){
  const uint16_t code=next(p);const TouchGlyph *g=glyph(s.font,code);if(!g)continue;
  const int adv=s.b&&digit(code)?zero->adv:advance(g,s.font);
  const int gx=((pen+(adv-g->adv)/2+8)>>4)+g->x,gy=base+g->y;pen+=adv;
  const uint8_t *ink=TOUCH_INK+g->at;
  const int y0=gy>top?gy:top,y1=gy+g->h<top+TBAND?gy+g->h:top+TBAND;
  for(int y=y0;y<y1;y++){
   uint16_t *row=band+(y-top)*TW;int i=(y-gy)*g->w;
   for(int x=gx;x<gx+g->w;x++,i++){
    if(x<0||x>=TW)continue;
    const uint8_t v=i&1?ink[i>>1]&15:ink[i>>1]>>4;
    if(v)blend(row[x],s.color,v==15?32:v*2+1);
   }
  }
 }
}
void paintRect(const Shape &s,int top,int y0,int y1){
 const float x=s.p[0],y=s.p[1],w=s.p[2],h=s.p[3],r=s.p[4];
 for(int j=y0;j<y1;j++){
  uint16_t *row=band+(j-top)*TW;
  if(r<=0){
   const float ky=fminf(j+1,y+h)-fmaxf(j,y);
   // A square-edged fill usually covers whole columns, even when clipped.
   if(x<=s.x0&&x+w>=s.x1){
    const unsigned alpha=unsigned(ky*s.a+.5f);
    if(alpha==32){for(int i=s.x0;i<s.x1;i++)row[i]=s.color;}
    else if(alpha){for(int i=s.x0;i<s.x1;i++)blend(row[i],s.color,alpha);}
    continue;
   }
   for(int i=s.x0;i<s.x1;i++){
    const float kx=fminf(i+1,x+w)-fmaxf(i,x);
    if(kx>=1&&ky>=1&&s.a==32)row[i]=s.color;else cover(row[i],s.color,kx*ky,s.a);
   }
   continue;
  }
  const float cy=j+.5f,dy=fmaxf(fmaxf(y+r-cy,cy-(y+h-r)),0);
  if(s.glow){
   for(int i=s.x0;i<s.x1;i++){
    const float cx=i+.5f,dx=fmaxf(fmaxf(x+r-cx,cx-(x+w-r)),0),d=(dx==0?dy:sqrtf(dx*dx+dy*dy))-r;
    if(d>-.5f)shine(row[i],s.color,d/s.glow,s.shine,i,j);
    if(d<.5f)cover(row[i],s.color,.5f-d,s.a);
   }
   continue;
  }
  for(int i=s.x0;i<s.x1;i++){
   const float cx=i+.5f,dx=fmaxf(fmaxf(x+r-cx,cx-(x+w-r)),0);
   if(dx==0||dy==0){
    const float kx=fminf(i+1,x+w)-fmaxf(i,x),ky=fminf(j+1,y+h)-fmaxf(j,y);cover(row[i],s.color,kx*ky,s.a);
   }else cover(row[i],s.color,r+.5f-sqrtf(dx*dx+dy*dy),s.a);
  }
 }
}
void paintDisc(const Shape &s,int top,int y0,int y1){
 for(int j=y0;j<y1;j++){uint16_t *row=band+(j-top)*TW;const float dy=j+.5f-s.p[1];
  for(int i=s.x0;i<s.x1;i++){const float dx=i+.5f-s.p[0],d=sqrtf(dx*dx+dy*dy)-s.p[2];if(s.glow&&d>-.5f)shine(row[i],s.color,d/s.glow,s.shine,i,j);cover(row[i],s.color,.5f-d,s.a);}}
}
// The colour with the light on it.
inline uint16_t lit(uint16_t c,int glint,int x,int y){
 if(!glint)return c;const int d=abs(x+(y-100)/2-(glint-100));
 if(d<30)blend(c,0xFFFF,uint32_t((30-d)*(30-d)*24/900));return c;
}
// Row by row between the outer and inner edge, so the empty middle costs nothing.
void paintRing(const Shape &s,int top,int y0,int y1){
 const float cx=s.p[0],cy=s.p[1],r=s.p[2],half=s.p[3],turn=s.p[4]*6.2831853f,reach=half+(s.glow?float(s.glow):.5f),out=r+reach,in=r-reach;
 const float ex=sinf(turn),ey=-cosf(turn),from=s.b*(6.2831853f/256),fs=sinf(from),fc=cosf(from);const bool whole=s.p[4]>=1,wide=s.p[4]>.5f;
 for(int j=y0;j<y1;j++){
  uint16_t *row=band+(j-top)*TW;const float dy=j+.5f-cy,o2=out*out-dy*dy;if(o2<=0)continue;const uint16_t c=shaded(s,j);
  const float ox=sqrtf(o2),ix=in>0&&in*in>dy*dy?sqrtf(in*in-dy*dy):0;
  for(int side=0;side<2;side++){
   int a=int(floorf(side?cx+ix:cx-ox)),b=int(ceilf(side?cx+ox:cx-ix));
   if(ix<=0){if(side)break;b=int(ceilf(cx+ox));}
   if(a<s.x0)a=s.x0;if(b>s.x1)b=s.x1;
   for(int i=a;i<b;i++){
    const float dx=i+.5f-cx;
    if(!whole){
     const float u=s.b?dx*fc+dy*fs:dx,v=s.b?dy*fc-dx*fs:dy;   // turned so the start is at the top
     const float past=ex*v-ey*u;                  // > 0: further round than the end
     if(wide?u<0&&past>0:u<0||past>0)continue;}
    const float k=half+.5f-fabsf(sqrtf(dx*dx+dy*dy)-r);
    if(s.glow&&k<1)shine(row[i],s.color,(.5f-k)/s.glow,s.shine,i,j);
    if(k>0)cover(row[i],lit(c,s.data,i,j),k,s.a);
   }
  }
 }
}
void paintLine(const Shape &s,int top,int y0,int y1){
 const float ax=s.p[0],ay=s.p[1],bx=s.p[2]-ax,by=s.p[3]-ay,len=bx*bx+by*by;
 for(int j=y0;j<y1;j++){uint16_t *row=band+(j-top)*TW;const uint16_t c=shaded(s,j);
  for(int i=s.x0;i<s.x1;i++){
   const float px=i+.5f-ax,py=j+.5f-ay;float t=len>0?(px*bx+py*by)/len:0;t=t<0?0:t>1?1:t;
   const float dx=px-t*bx,dy=py-t*by,k=s.p[4]/2+.5f-sqrtf(dx*dx+dy*dy);
   if(s.glow&&k<1)shine(row[i],s.color,(.5f-k)/s.glow,s.shine,i,j);
   if(k>0)cover(row[i],lit(c,s.data,i,j),k,32);
  }}
}
void paintCurve(const Shape &s,int top,int y0,int y1){
 const int16_t *h=heights+s.data;const int x=int(s.p[0]),n=int(s.p[1]);const float half=s.p[2]/2,floorY=s.p[3];
 for(int i=0;i<n;i++){
  if(h[i]==GAP_Y||h[i+1]==GAP_Y||x+i<0||x+i>=TW)continue;
  const float a=h[i]/8.f,b=h[i+1]/8.f,mid=(a+b)/2;
  if(s.b&&i%6>=3&&fabsf(b-a)<3)continue;
  // A line of this width covers more of a column the steeper it runs.
  const float d=fabsf(b-a),grow=half*(d<2?sqrtf(1+d*d):1.6f),lo=d<2?mid-grow:fminf(a,b)-half,hi=d<2?mid+grow:fmaxf(a,b)+half;
  // Visit only rows intersecting this column, including the optional fill.
  int first=y0,last=y1;
  if(lo>first)first=int(lo);
  const float end=s.a&&floorY>hi?floorY:hi;
  if(end<last)last=int(end)+1;
  for(int j=first;j<last;j++){
   uint16_t &px=band[(j-top)*TW+x+i];
   if(s.a&&j+1>mid&&j<floorY)blend(px,s.color,j>=mid?s.a:uint32_t(s.a*(j+1-mid)));
   cover(px,s.color,fminf(j+1,hi)-fmaxf(j,lo),32);
  }
 }
}
}

#if AUDOBD_MONITOR
float gfxFigures(const char *s,float x,float b,int h,float w,uint16_t c,TAlign a,int *used){return recordDigits(s,x,b,h,w,c,a,used);}
#endif
void gfxClip(int x0,int y0,int x1,int y1){clipX0=x0<0?0:x0;clipY0=y0<0?0:y0;clipX1=x1>TW?TW:x1;clipY1=y1>TH?TH:y1;}
void gfxGlow(float width,uint8_t alpha){glowWidth=uint8_t(width);glowAlpha=glowWidth?alpha:0;}
void gfxShade(int top,int height){shadeTop=uint8_t(top);shadeHeight=uint8_t(height);}
void gfxReveal(float seam,float ms,bool leaving){revealing=ms>=0;leaving_=leaving;revealSeam=seam;revealMs=ms;}
void gfxBegin(){shapeCount=charCount=heightCount=0;lost=false;gfxClip();gfxGlow();gfxShade();gfxReveal();}
bool gfxOverflow(){return lost;}
void gfxForget(){known=false;}
void *gfxSpare(size_t n){return n<=sizeof(band)?band:nullptr;}
void gfxRect(float x,float y,float w,float h,uint16_t c,float r,uint8_t alpha){
 if(w<=0||h<=0)return;
 const float g=r>0?glowWidth:0;
 if(auto *s=add(K_RECT,c,x-g,y-g,x+w+g,y+h+g)){s->a=alpha;s->glow=uint8_t(g);s->shine=glowAlpha;s->p[0]=x;s->p[1]=y+moved;s->p[2]=w;s->p[3]=h;s->p[4]=fminf(r,fminf(w,h)/2);}
}
void gfxDisc(float x,float y,float r,uint16_t c,uint8_t alpha){
 const float e=r+1+glowWidth;
 if(auto *s=add(K_DISC,c,x-e,y-e,x+e,y+e)){s->a=alpha;s->glow=glowWidth;s->shine=glowAlpha;s->p[0]=x;s->p[1]=y+moved;s->p[2]=r;}
}
void gfxRing(float x,float y,float r,float half,float sweep,uint16_t c,uint16_t glint,uint8_t alpha,uint8_t from){
 const float e=r+half+1+glowWidth;if(sweep<=0||r<=0)return;
 if(auto *s=add(K_RING,c,x-e,y-e,x+e,y+e)){s->a=alpha;s->b=from;s->data=glint;s->glow=glowWidth;s->shine=glowAlpha;s->font=shadeTop;s->count=shadeHeight;s->p[0]=x;s->p[1]=y+moved;s->p[2]=r;s->p[3]=half;s->p[4]=sweep;}
}
void gfxLine(float x0,float y0,float x1,float y1,float w,uint16_t c,uint16_t glint){
 const float m=w/2+1+glowWidth;
 if(auto *s=add(K_LINE,c,fminf(x0,x1)-m,fminf(y0,y1)-m,fmaxf(x0,x1)+m,fmaxf(y0,y1)+m)){s->glow=glowWidth;s->shine=glowAlpha;s->font=shadeTop;s->count=shadeHeight;s->p[0]=x0;s->p[1]=y0+moved;s->p[2]=x1;s->p[3]=y1+moved;s->p[4]=w;s->data=glint;}
}
float gfxWidth(const char *s,uint8_t font,bool tab){return width16(s,font,tab)/16.f;}
float gfxDigits(const char *s,float x,float y,uint8_t font,uint16_t c,TAlign a){return text(s,x,y,font,c,a,true);}
float gfxText(const char *s,float x,float y,uint8_t font,uint16_t c,TAlign a,float maxWidth){
 if(maxWidth<=0||gfxWidth(s,font)<=maxWidth)return text(s,x,y,font,c,a,false);
 const uint8_t first=font<=T16?T12:font<=B24?B15:N20;
 while(font>first&&gfxWidth(s,font)>maxWidth)font--;
 if(gfxWidth(s,font)<=maxWidth)return text(s,x,y,font,c,a,false);
 char cut[64];size_t n=strlen(s);if(n>sizeof(cut)-4)n=sizeof(cut)-4;
 for(;n>0;n--){
  if((uint8_t(s[n])&0xC0)==0x80||s[n-1]==' ')continue;
  memcpy(cut,s,n);strcpy(cut+n,"\xE2\x80\xA6");if(gfxWidth(cut,font)<=maxWidth)break;
 }
 return n?text(cut,x,y,font,c,a,false):0;
}
int16_t *gfxCurve(int x,int n,float width,uint16_t c,uint8_t fill,int fillTo,bool dashed){
 if(n<1||heightCount+n+1>HEIGHTS){lost=true;return nullptr;}
 auto *s=add(K_CURVE,c,x,0,x+n,TH);if(!s)return nullptr;
 s->a=fill;s->b=dashed;s->data=heightCount;s->count=uint16_t(n+1);
 s->p[0]=float(x);s->p[1]=float(n);s->p[2]=width;s->p[3]=float(fillTo);
 int16_t *out=heights+heightCount;for(int i=0;i<=n;i++)out[i]=GAP_Y;
 heightCount+=n+1;return out;
}
int gfxPaint(TPush push,void (*between)()){
 // Curves were filled after they were added: settle their real bounds now.
 for(uint16_t i=0;i<shapeCount;i++){
  Shape &s=shapes[i];if(s.kind!=K_CURVE)continue;
  int lo=INT16_MAX,hi=INT16_MIN;
  for(uint16_t k=0;k<s.count;k++){const int v=heights[s.data+k];if(v==GAP_Y)continue;if(v<lo)lo=v;if(v>hi)hi=v;}
  if(lo>hi){s.y0=s.y1=0;continue;}
  lo=lo/8-3;hi=hi/8+4;if(s.a&&hi<int(s.p[3]))hi=int(s.p[3]);
  s.y0=int16_t(lo<0?0:lo);s.y1=int16_t(hi>TH?TH:hi);
 }
 int sent=0;
 for(int b=0;b<BANDS;b++){
  const int top=b*TBAND,end=top+TBAND;uint32_t h=2166136261u;
  for(uint16_t i=0;i<shapeCount;i++){
   const Shape &s=shapes[i];if(s.y1<=top||s.y0>=end)continue;
   h=mix(h,uint32_t(s.kind)|uint32_t(s.a)<<8|uint32_t(s.b)<<16|uint32_t(s.font)<<24);
   h=mix(h,uint32_t(s.color)|uint32_t(uint16_t(s.x0))<<16);
   h=mix(h,uint32_t(s.x1)|uint32_t(s.y0)<<10|uint32_t(s.y1)<<20);h=hashBytes(h,s.p,sizeof(s.p));
   if(s.kind==K_LINE||s.kind==K_RING)h=mix(h,uint32_t(s.data)|uint32_t(s.count)<<16);
   if(s.glow)h=mix(h,uint32_t(s.glow)|uint32_t(s.shine)<<8);
   if(s.kind==K_TEXT||s.kind==K_FIGURES)h=hashBytes(h,chars+s.data,s.count);
   if(s.kind==K_CURVE)h=hashBytes(h,heights+s.data,s.count*2u);
  }
  if(known&&h==bandSeen[b])continue;
  bandSeen[b]=h;memset(band,0,sizeof(band));
  for(uint16_t i=0;i<shapeCount;i++){
   const Shape &s=shapes[i];if(s.y1<=top||s.y0>=end)continue;
   const int y0=s.y0>top?s.y0:top,y1=s.y1<end?s.y1:end;
   switch(s.kind){
    case K_FIGURES:
#if AUDOBD_MONITOR
     paintDigits(s,top);
#endif
     break;
    case K_RECT:paintRect(s,top,y0,y1);break;case K_DISC:paintDisc(s,top,y0,y1);break;
    case K_LINE:paintLine(s,top,y0,y1);break;case K_RING:paintRing(s,top,y0,y1);break;case K_TEXT:paintText(s,top);break;
    case K_CURVE:paintCurve(s,top,y0,y1);break;
   }
  }
  int run=-1;
  for(int c=0;c<=CELLS;c++){
   bool changed=false;
   if(c<CELLS){
    uint32_t v=2166136261u;for(int y=0;y<TBAND;y++)v=hashBytes(v,band+y*TW+c*TCELL,TCELL*2);
    changed=!known||v!=cellSeen[b][c];cellSeen[b][c]=v;
   }
   if(changed){if(run<0)run=c;sent++;}
   else if(run>=0){push(run*TCELL,top,(c-run)*TCELL,TBAND,band+run*TCELL,TW);run=-1;}
  }
  if(between)between();
 }
 known=true;return sent;
}
#endif
