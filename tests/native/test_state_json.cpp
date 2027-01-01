#include <cmath>
#include <cstdio>
#include "state_json.h"

static bool peak(uint8_t id,float &v){
  if(id==3){v=NAN;return true;}
  if(id==5){v=-0.001234f;return true;}
  if(id==9){v=123456789.0f;return true;}
  if(id%7==0){v=id*1.25f;return true;}
  return false;
}

// Prints the reply for tests/test_state_json.py to parse, then whether a
// buffer too small for the peaks is refused (0) rather than overrun.
int main(){
  char escaped[256];StateJSON w(escaped,sizeof(escaped));w.object();
  w.string("id","quote\"\\\n\t");w.array("values");w.number(nullptr,42);
  w.null();w.boolean(nullptr,true);w.number(nullptr,NAN);w.object();w.string("key","value");w.end();w.end();w.end();
  if(!w.good())return 3;
  std::puts(escaped);
  char guarded[10]="";guarded[9]='X';StateJSON tiny(guarded,9);tiny.object();tiny.string("long","overflow");tiny.end();
  if(tiny.good()||guarded[9]!='X')return 4;
  StateJSON unfinished(escaped,sizeof(escaped));unfinished.object();if(unfinished.good())return 5;
  char reply[6144];
  std::snprintf(reply,sizeof(reply),"{\"id\":\"x\",\"ok\":true}");
  if(!appendPeaksJSON(reply,sizeof(reply),206,peak))return 2;
  std::puts(reply);
  char small[64];
  std::snprintf(small,sizeof(small),"{\"id\":\"x\"}");
  std::printf("%d\n",appendPeaksJSON(small,sizeof(small),206,peak)?1:0);
  return 0;
}
