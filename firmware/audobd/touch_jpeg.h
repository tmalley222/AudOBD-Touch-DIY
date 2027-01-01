// Reads the startup clips' pictures: baseline JPEG, 16x16 blocks with halved
// colour, a restart mark after every row. The chip's ROM does this too, at 98 ms
// a picture; the clips need 50. These pictures are mostly black and mostly the
// same as the one before, so here a block that did not change is never worked
// out, and a flat one costs almost nothing.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class JpegReader{
public:
 // Reads the tables. They are kept while the next picture has the same ones.
 bool open(const uint8_t *d,size_t n){
  size_t at=2;w_=h_=0;if(n<4||d[0]!=0xFF||d[1]!=0xD8)return false;
  while(at+4<=n){
   if(d[at]!=0xFF)return false;
   const uint8_t k=d[at+1];const size_t len=size_t(d[at+2])<<8|d[at+3];const uint8_t *b=d+at+4;if(len<2||at+2+len>n)return false;
   if(k==0xDA){
    if(!w_||len!=12||b[0]!=3)return false;
    at+=2+len;const uint32_t key=sum(d,at);if(key!=key_){key_=0;if(!tables(d,at))return false;key_=key;}
    p_=d+at;end_=d+n;return true;
   }
   if(k==0xC0){
    if(len!=17||b[0]!=8||b[5]!=3||b[7]!=0x22||b[10]!=0x11||b[13]!=0x11||b[8]||b[11]!=1||b[14]!=1)return false;
    h_=b[1]<<8|b[2];w_=b[3]<<8|b[4];
   }else if(k==0xDD)every_=b[0]<<8|b[1];
   else if(k>=0xC1&&k<=0xCF&&k!=0xC4)return false;
   at+=2+len;
  }
  return false;
 }
 int width()const{return w_;}int height()const{return h_;}
 // Every block in turn: seen[] is what the last picture held there, zero at first.
 // draw(x,y,yy,cb,cr) gets a block that changed: 256 bytes of light, 64 of each colour.
 template<class Row,class Draw>bool each(uint32_t *seen,Row row,Draw draw){
  const int cols=(w_+15)/16,rows=(h_+15)/16;int left=every_;restart();
  for(int y=0,i=0;y<rows;y++){
   row();
   for(int x=0;x<cols;x++,i++){
    if(every_&&!left--){if(!mark())return false;left=every_-1;}
    uint32_t hash=2166136261u;memset(z_,0,sizeof(z_));
    for(int b=0;b<6;b++)if(!block(b,hash))return false;
    if(!hash)hash=1;
    if(seen[i]==hash)continue;
    seen[i]=hash;
    for(int b=0;b<4;b++)pixels(b,0,light_+(b>>1)*128+(b&1)*8,16);
    pixels(4,1,colour_,8);pixels(5,1,colour_+64,8);
    draw(x*16,y*16,light_,colour_,colour_+64);
   }
  }
  return true;
 }
 // Those three as 16-bit colour. Dark blends would show steps on such a screen, so
 // the rounding is spread over a 4x4 pattern.
 static void colour(const uint8_t *yy,const uint8_t *cb,const uint8_t *cr,uint16_t *to,int stride){
  static constexpr uint8_t D[16]={0,4,1,5,6,2,7,3,1,5,0,4,7,3,6,2};
  for(int j=0;j<16;j++,to+=stride-16){
   const uint8_t *d=D+(j&3)*4,*u=cb+(j>>1)*8,*v=cr+(j>>1)*8;
   for(int i=0;i<16;i+=2,yy+=2,to+=2){
    const int b=*u++-128,r=*v++-128,R=(r*359+128)>>8,G=(-88*b-183*r+128)>>8,B=(b*454+128)>>8;
    for(int k=0;k<2;k++){
     const int o=d[(i+k)&3],y=yy[k];
     to[k]=uint16_t(clip(y+R+o)>>3<<11|clip(y+G+(o>>1))>>2<<5|clip(y+B+o)>>3);
    }
   }
  }
 }
private:
 struct Huff{uint16_t look[256];int32_t past[17],from[17];const uint8_t *symbols;};   // past: first code too long for its length
 Huff huff_[4];int32_t scale_[2][64];int16_t z_[6][64];uint8_t top_[6];uint8_t light_[256],colour_[128];
 const uint8_t *p_=nullptr,*end_=nullptr;uint32_t bits_=0;int have_=0,dc_[3]={};int w_=0,h_=0,every_=0;uint32_t key_=0;

 static uint32_t sum(const uint8_t *d,size_t n){uint32_t h=2166136261u;while(n--)h=(h^*d++)*16777619u;return h?h:1;}
 static const uint8_t *order(){
  static const uint8_t Z[64]={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
  return Z;
 }
 bool tables(const uint8_t *d,size_t n){
  // The transform below leaves these factors out; they go into the table, times 4096.
  static const uint16_t F[8]={16384,22725,21407,19266,16384,12873,8867,4520};
  uint8_t got=0;
  for(size_t at=2;at+4<=n;){
   const uint8_t k=d[at+1];const size_t len=size_t(d[at+2])<<8|d[at+3];const uint8_t *b=d+at+4,*e=d+at+2+len;
   if(k==0xDB)while(b<e){
    if(b[0]>1||e-b<65)return false;
    for(int i=0;i<64;i++){const int r=order()[i];scale_[b[0]][r]=int32_t((uint64_t(b[1+i])*F[r>>3]*F[r&7]+(1<<15))>>16);}
    got|=uint8_t(1<<b[0]);b+=65;
   }
   if(k==0xC4)while(b<e){
    if((b[0]&0xEE)||e-b<17)return false;
    Huff &h=huff_[(b[0]>>4)*2+(b[0]&1)];memset(h.look,0,sizeof(h.look));h.symbols=b+17;int code=0,s=0;
    for(int l=1;l<=16;l++){
     h.from[l]=s-code;
     for(int i=0;i<b[l];i++,code++,s++)if(l<=8){if(b+17+s>=e)return false;for(int j=0;j<1<<(8-l);j++){const int q=(code<<(8-l))+j;if(q>255)return false;h.look[q]=uint16_t(l<<8|b[17+s]);}}
     h.past[l]=code<<(16-l);code<<=1;
    }
    if(b+17+s>e)return false;
    got|=uint8_t(4<<((b[0]>>4)*2+(b[0]&1)));b+=17+s;
   }
   at+=2+len;
  }
  return got==0x3F;
 }
 void restart(){bits_=0;have_=0;dc_[0]=dc_[1]=dc_[2]=0;}
 bool mark(){while(p_+1<end_&&!(p_[0]==0xFF&&p_[1]>=0xD0&&p_[1]<=0xD7)){if(p_[0]==0xFF&&p_[1]==0xD9)return false;p_++;}if(p_+1>=end_)return false;p_+=2;restart();return true;}
 // At least 25 bits, zeros after the end: enough for one code, and then for its value.
 void fill(){while(have_<=24){uint32_t b=0;if(p_<end_){b=*p_;if(b!=0xFF)p_++;else if(p_+1<end_&&!p_[1])p_+=2;else b=0;}bits_|=b<<(24-have_);have_+=8;}}
 int symbol(const Huff &h){
  if(have_<16)fill();
  const uint16_t e=h.look[bits_>>24];if(e){bits_<<=e>>8;have_-=e>>8;return e&255;}
  const int32_t c=int32_t(bits_>>16);
  for(int l=9;l<=16;l++)if(c<h.past[l]){bits_<<=l;have_-=l;return h.symbols[(c>>(16-l))+h.from[l]];}
  return -1;
 }
 int value(int n){if(!n)return 0;if(have_<n)fill();const int v=int(bits_>>(32-n));bits_<<=n;have_-=n;return v<1<<(n-1)?v-(1<<n)+1:v;}
 bool block(int b,uint32_t &hash){
  const int c=b<4?0:b-3,t=c>0;int16_t *z=z_[b];
  int s=symbol(huff_[t]);if(s<0||s>11)return false;
  dc_[c]+=value(s);z[0]=int16_t(dc_[c]);hash=(hash^uint16_t(z[0]))*16777619u;
  int last=0;const Huff &h=huff_[2+t];
  for(int k=1;k<64;k++){
   s=symbol(h);if(s<0)return false;
   if(!(s&15)){if(s!=0xF0)break;k+=15;continue;}
   k+=s>>4;if(k>63)return false;
   const int v=value(s&15);z[order()[k]]=int16_t(v);last=k;hash=(hash^(uint32_t(k)<<16|uint16_t(v)))*16777619u;
  }
  hash=(hash^0x40)*16777619u;top_[b]=uint8_t(last);return true;
 }
 static uint8_t clip(int v){return uint8_t(v<0?0:v>255?255:v);}
 // The usual fast transform (Arai, Agui and Nakajima), columns and then rows.
 template<class T>static void turn(T *d,int s){
  static constexpr int A=5793,B=7568,C=4433,D=-10703;   // 4096 times 1.414, 1.848, 1.082, -2.613
  int e0=d[0],e1=d[2*s],e2=d[4*s],e3=d[6*s];
  int p=e0+e2,q=e0-e2,r=e1+e3,u=((e1-e3)*A>>12)-r;
  const int t0=p+r,t3=p-r,t1=q+u,t2=q-u;
  const int o0=d[s],o1=d[3*s],o2=d[5*s],o3=d[7*s];
  const int z13=o2+o1,z10=o2-o1,z11=o0+o3,z12=o0-o3;
  const int o7=z11+z13,m=(z11-z13)*A>>12,z5=(z10+z12)*B>>12;
  const int o10=(C*z12>>12)-z5,o12=(D*z10>>12)+z5;
  const int o6=o12-o7,o5=m-o6,o4=o10+o5;
  d[0]=t0+o7;d[7*s]=t0-o7;d[s]=t1+o6;d[6*s]=t1-o6;d[2*s]=t2+o5;d[5*s]=t2-o5;d[4*s]=t3+o4;d[3*s]=t3-o4;
 }
 void pixels(int b,int table,uint8_t *to,int stride){
  const int16_t *z=z_[b];const int32_t *q=scale_[table];
  if(!top_[b]){const uint8_t v=clip(((z[0]*q[0]+(1<<14))>>15)+128);for(int j=0;j<8;j++,to+=stride)memset(to,v,8);return;}
  int32_t w[64];
  for(int x=0;x<8;x++){
   int32_t *c=w+x;const int16_t *s=z+x;
   if(!(s[8]|s[16]|s[24]|s[32]|s[40]|s[48]|s[56])){const int32_t v=s[0]*q[x]>>7;for(int j=0;j<64;j+=8)c[j]=v;continue;}
   for(int j=0;j<64;j+=8)c[j]=s[j]*q[x+j]>>7;
   turn(c,8);
  }
  for(int j=0;j<8;j++,to+=stride){
   int32_t *r=w+j*8;r[0]+=(128<<8)+(1<<7);
   if(!(r[1]|r[2]|r[3]|r[4]|r[5]|r[6]|r[7])){memset(to,clip(r[0]>>8),8);continue;}
   turn(r,1);for(int i=0;i<8;i++)to[i]=clip(r[i]>>8);
  }
 }
};
