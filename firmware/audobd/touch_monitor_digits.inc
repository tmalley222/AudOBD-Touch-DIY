// One mask per digit, no heap allocation and no full framebuffer. A single
// shape stores a complete value in the same bounded arena as ordinary text.
#include "touch_figures.h"
int glyphIndex(uint16_t c){
 if(c>='0'&&c<='9')return c-'0';
 if(c=='.')return 10;
 if(c==0x2212||c==0x2013||c=='-')return 11;
 if(c=='+')return 12;
 if(c==':')return 13;
 return -1;
}
void paintDigits(const Shape& s,int top){
 const char *p=chars+s.data;
 int x=int(s.p[0]),y=int(s.p[1]),bottom=y+caps[s.font];
 while(*p){
  const auto& g=atlas[s.font][uint8_t(*p++)-1];
  for(int j=top>y?top:y;j<bottom&&j<top+TBAND;j++){
   uint16_t *line=band+(j-top)*TW;
   const auto *src=masks+g.offset+(j-y)*g.width/2;
   for(int i=0;i<g.width;i++){
    const int a=i&1?src[i>>1]&15:src[i>>1]>>4;
    if(a&&x+i>=s.x0&&x+i<s.x1)blend(line[x+i],s.color,a==15?32:2*a+1);
   }
  }
  x+=g.step;
 }
}
float recordDigits(const char *s,float x,float baseline,int cap,float width,uint16_t color,TAlign align,int *used){
 uint8_t digits[22];int n=0;
 for(auto p=s;*p;){
  uint16_t c=next(p);if(c==',')continue;int i=glyphIndex(c);
  if(i<0||n>=21)return gfxText(s,x,baseline,cap>=22?B24:B16,color,align,width);
  digits[n++]=uint8_t(i+1);
 }
 if(!n||width<1)return 0;
 int f=int(sizeof(caps))-1,w;
 for(;;){
  w=0;for(int i=0;i<n;i++)w+=atlas[f][digits[i]-1].step;
  w-=int(caps[f]*.1f);
  if(f==0||(caps[f]<=cap&&w<=width))break;
  f--;
 }
 if(used)*used=caps[f];
 if(w>width)return gfxText(s,x,baseline,T13,color,align,width);
 if(charCount+n+1>CHARS){lost=true;return w;}
 int l=int(lrintf(x-(align==AL_RIGHT?w:align==AL_CENTER?w*.5f:0))),b=int(lrintf(baseline));
 auto *r=add(K_FIGURES,color,l,b-caps[f],l+w+3,b);
 if(!r)return w;
 r->font=f;r->data=charCount;r->count=n;r->p[0]=l;r->p[1]=lrintf(b-caps[f]+moved);
 memcpy(chars+charCount,digits,n);charCount+=n;chars[charCount++]=0;
 return w;
}
