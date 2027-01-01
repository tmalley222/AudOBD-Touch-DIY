// Inspect the native renderer, including the actual advance widths and mask heights.
#include "touch_gfx.cpp"
#include <algorithm>
#include <string>
#include <vector>
#include <cstdio>
struct InkBox { int x=320,y=240,r=0,b=0; std::string label;
 void add(int x0,int y0,int w,int h){if(!w||!h)return;x=std::min(x,x0);y=std::min(y,y0);r=std::max(r,x0+w);b=std::max(b,y0+h);}
};
int monitorBounds(const char*tag){
 std::vector<InkBox> boxes;int errors=0;
 for(int i=0;i<shapeCount;i++){
  const auto &s=shapes[i];const int f=s.font;
  if(s.kind!=K_TEXT&&s.kind!=K_FIGURES)continue;
  const char *p=chars+s.data;InkBox b;
  if(s.kind==K_FIGURES){
   int x=s.p[0];
   while(*p){int k=*p++-1;b.label+="0123456789.-+:"[k];auto d=atlas[f][k];b.add(x,s.p[1],d.width,caps[f]);x+=d.step;}
  }else{
   b.label=p;int pen=lrintf(s.p[0]*16);
   while(*p){auto code=next(p);auto g=glyph(f,code);if(!g){errors++;printf("glyph %s %u %s\n",tag,code,b.label.c_str());continue;}
    int adv=s.b&&digit(code)?glyph(f,'0')->adv:advance(g,f);
    b.add(((pen+(adv-g->adv)/2+8)>>4)+g->x,lrintf(s.p[1])+g->y,g->w,g->h);pen+=adv;
   }
  }
  if(b.x<0||b.r>320||b.y<0||b.b>240){printf("clip %s %d,%d,%d,%d %s\n",tag,b.x,b.y,b.r,b.b,b.label.c_str());errors++;}
  for(const auto&o:boxes){
   int w=std::min(b.r,o.r)-std::max(b.x,o.x),h=std::min(b.b,o.b)-std::max(b.y,o.y);
   if(w>2&&h>2){printf("overlap %s %dx%d @%d,%d %s / %s\n",tag,w,h,b.x,b.y,o.label.c_str(),b.label.c_str());errors++;}
  }
  boxes.push_back(b);
 }
 return errors;
}

std::string monitorLabels(){
 std::string result;
 for(int i=0;i<shapeCount;i++){
  const auto &s=shapes[i];const char *p=chars+s.data;
  if(s.kind==K_TEXT)result+=p;
  else if(s.kind==K_FIGURES){while(*p)result+="0123456789.-+:"[int(*p++)-1];}
  else continue;
  result+=' ';
 }
 return result;
}
