// Exercise the monitor's Simulation switch with a fake clock and car link.
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "Arduino.h"
#include "Preferences.h"
#include "preview.h"
#include "store.h"

Store store;
static bool linkReady=false;
static int historyResets=0;
bool obdLinkReady(){return linkReady;}
void viewsBegin(){historyResets++;}
static void tick(uint32_t ms){fakeNow=ms;previewTick(ms);}

int main(){
 store.begin();previewBegin();
 assert(!previewEnabled() && !previewActive() && &displayStore()==&store);
 assert(historyResets==0);
 // Entering monitor simulation must clear any live traces immediately.
 assert(previewSetEnabled(true)&&previewActive());
 assert(&displayStore()!=&store && historyResets==1);
 assert(previewSetEnabled(true) && historyResets==1);
 Sample s;
 float top=0,fast=0,cold=999,hot=0,last=-1,lastSpeed=-1;int idle=0;
 for(uint32_t t=1000;t<521000;t+=100){   // several one-minute cycles
  tick(t);
  for(uint8_t id=0;id<SIG_COUNT;id++)if(displayStore().get(id,s)&&s.validity==VALID)assert(SIGNALS[id].gaugeOk&&sigInRange(id,s.value));
  displayStore().get(SIG_VEHICLE_SPEED,s);const float kph=s.value;if(lastSpeed>=0)assert(fabsf(kph-lastSpeed)<9);   // no jumps, also where the loop joins
  lastSpeed=kph;fast=fmaxf(fast,kph);displayStore().get(SIG_ENGINE_SPEED,s);if(last>=0)assert(fabsf(s.value-last)<1500);
  last=s.value;top=fmaxf(top,s.value);if(kph==0&&s.value<900)idle++;
  displayStore().get(SIG_OIL_TEMP,s);cold=fminf(cold,s.value);hot=fmaxf(hot,s.value);
 }
 printf("drive: %.0f rpm, %.0f km/h, %d s stopped, oil %.0f-%.0f C\n",top,fast,idle/10,cold,hot);
 assert(top>5000&&top<7000&&fast>120&&fast<160&&idle>200&&cold>88&&hot<115&&hot-cold>3);
 assert(displayStore().get(SIG_ENGINE_SPEED,s)&&s.validity==VALID);
 assert(displayStore().get(SIG_OIL_TEMP,s)&&s.validity==VALID);
 for(uint8_t id=0;id<SIG_COUNT;id++)assert(!store.get(id,s)||s.validity==NEVER_SAMPLED);
 // Leaving simulation clears synthetic traces before the next tick.
 assert(previewSetEnabled(false));
 assert(!previewActive() && &displayStore()==&store && historyResets==2);
 tick(521100);
 assert(historyResets==2);
 // A real car connection ends simulation. Losing the link must not restart it.
 assert(previewSetEnabled(true) && historyResets==3);
 tick(523000);
 assert(previewActive());
 linkReady=true;tick(524000);
 assert(!previewEnabled() && !previewActive() && &displayStore()==&store && historyResets==4);
 assert(!previewSetEnabled(true)&&!previewEnabled());
 linkReady=false;tick(530000);assert(!previewActive()&&historyResets==4);
 // Once disconnected, starting a new manual session is allowed.
 assert(previewSetEnabled(true)&&previewActive()&&historyResets==5);tick(531000);
 linkReady=true;tick(532000);
 assert(!previewEnabled() && &displayStore()==&store && historyResets==6);
 printf("Touch fake data: ok\n");
}
