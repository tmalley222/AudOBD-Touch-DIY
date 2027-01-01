#if AUDOBD_TOUCH && defined(ARDUINO)
// A clip has 50 ms for a picture; built for size this takes half as long again.
#pragma GCC optimize("O3")
#include "touch_clip.h"
#include "touch_jpeg.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "update_package.h"

namespace {
constexpr int COLS=TW/TCELL,ROWS=TH/TCELL,RUN=4;   // neighbours go to the screen together
// Neighbouring blocks for the screen. n is 0 for the last one.
struct Strip{int16_t x,y;uint8_t n;uint16_t cells[TCELL*TCELL*RUN];};
// Lives where pages are drawn, which is idle while a clip plays. The other
// processor sends one strip while this one works out the next.
struct Film{
 JpegReader jpeg;uint32_t seen[COLS*ROWS];Strip strip[2];int shown;uint32_t frames,busy,worst,late;
 TPush push;QueueHandle_t ready,empty;bool helper;
};
ClipFile file;int held=-1;uint32_t heldSize=0;
// The first sector says which clip follows it, and is written last.
constexpr size_t HEAD=4096;
struct Label{char magic[4];uint32_t clip,size,check;};
uint32_t checkOf(const Label &l){return ~(l.clip*0x9E3779B1u^l.size);}
const esp_partition_t *room(){return esp_partition_find_first(ESP_PARTITION_TYPE_DATA,esp_partition_subtype_t(0x40),"clip");}
Film *film=nullptr;int want=-1;

void sendStrip(Film &f,const Strip &s){f.push(s.x,s.y,s.n*TCELL,TCELL,s.cells,RUN*TCELL);}
void sender(void *p){
 Film &f=*static_cast<Film *>(p);Strip *s;
 for(;;){
  xQueueReceive(f.ready,&s,portMAX_DELAY);const bool last=!s->n;if(!last)sendStrip(f,*s);
  xQueueSend(f.empty,&s,portMAX_DELAY);if(last)vTaskDelete(nullptr);
 }
}
Strip *take(Film &f){
 Strip *s;
 // Bluetooth starting up can hold the other processor for 100 ms. What it has
 // not begun by then is sent from here.
 while(xQueueReceive(f.empty,&s,2)!=pdTRUE)if(xQueueReceive(f.ready,&s,0)==pdTRUE){if(s->n){sendStrip(f,*s);break;}xQueueSend(f.ready,&s,0);}
 s->n=0;return s;
}
// Both strips back: the screen has everything.
void settle(Film &f){Strip *a=take(f),*b=take(f);xQueueSend(f.empty,&a,0);xQueueSend(f.empty,&b,0);}
bool openFilm(TPush push){
 static_assert(sizeof(Film)<=TW*TBAND*2,"fits the strip");
 void *room=gfxSpare(sizeof(Film));if(!room)return false;
 memset(room,0,sizeof(Film));film=static_cast<Film *>(room);Film &f=*film;f.shown=-1;f.push=push;f.ready=xQueueCreate(2,sizeof(Strip *));f.empty=xQueueCreate(2,sizeof(Strip *));
 if(!f.ready||!f.empty){if(f.ready)vQueueDelete(f.ready);if(f.empty)vQueueDelete(f.empty);film=nullptr;return false;}
 for(Strip &s:f.strip){Strip *p=&s;xQueueSend(f.empty,&p,0);}
 f.helper=xTaskCreatePinnedToCore(sender,"clip",2560,film,20,nullptr,0)==pdPASS;return true;   // ahead of Bluetooth starting up there
}
void closeFilm(){
 Film &f=*film;
 if(f.helper){settle(f);Strip *s=take(f);xQueueSend(f.ready,&s,0);settle(f);delay(2);}   // it has let go of the queues
 vQueueDelete(f.ready);vQueueDelete(f.empty);film=nullptr;
}

}

void clipBegin(){
 held=-1;const esp_partition_t *p=room();Label l;const void *data=nullptr;esp_partition_mmap_handle_t map;
 if(p&&esp_partition_read(p,0,&l,sizeof(l))==ESP_OK&&!memcmp(l.magic,"ACLP",4)&&l.check==checkOf(l)&&l.clip<UP_CLIPS&&l.size<=p->size-HEAD&&
    esp_partition_mmap(p,0,p->size,ESP_PARTITION_MMAP_DATA,&data,&map)==ESP_OK){
  if(file.open(static_cast<const uint8_t *>(data)+HEAD,l.size)&&file.clips()==1){held=int(l.clip);heldSize=l.size;}else esp_partition_munmap(map);
 }
 Serial.printf("clip: holds %d\n",held);
}
int clipHeld(){return held;}
uint32_t clipSize(){return held<0?0:heldSize;}
bool clipClear(uint32_t size){const esp_partition_t *p=room();return p&&size<=p->size-HEAD&&esp_partition_erase_range(p,0,HEAD)==ESP_OK;}
int clipWrite(uint32_t at,const uint8_t *data,size_t n){
 const esp_partition_t *p=room();if(!p||at%HEAD||n>HEAD)return ESP_ERR_INVALID_ARG;
 const esp_err_t e=esp_partition_erase_range(p,HEAD+at,HEAD);return e!=ESP_OK?e:esp_partition_write(p,HEAD+at,data,n);
}
bool clipKeep(uint8_t clip,uint32_t size){
 Label l={{'A','C','L','P'},clip,size,0};l.check=checkOf(l);const esp_partition_t *p=room();
 if(!p||esp_partition_write(p,0,&l,sizeof(l))!=ESP_OK)return false;
 clipBegin();if(held!=clip)return false;
 Preferences s;if(s.begin("clip",false)){s.putUChar("new",uint8_t(clip+1));s.end();}   // played and chosen at the next start
 return true;
}
int clipNew(){
 Preferences s;if(!s.begin("clip",false))return -1;
 const int n=int(s.getUChar("new",0))-1;if(n>=0)s.remove("new");s.end();return n==held?n:-1;
}
uint32_t clipMs(uint8_t clip){return clip==held?file.ms(0):0;}
bool clipLit(uint8_t clip){return clip==held&&file.lit();}
void clipShow(uint8_t,uint32_t t){want=file.at(0,t);}
int clipPaint(TPush push,void (*between)()){
 const int i=want;want=-1;
 if(i<0){
  if(film){
   Serial.printf("clip: pictures=%lu average=%lu ms longest=%lu ms late=%lu helper=%d\n",(unsigned long)film->frames,(unsigned long)(film->frames?film->busy/film->frames/1000:0),(unsigned long)film->worst/1000,(unsigned long)film->late,film->helper);
   closeFilm();gfxForget();
  }
  return -1;
 }
 if(!film&&!openFilm(push))return 0;
 Film &f=*film;if(f.shown==i)return 0;
 f.shown=i;size_t n;const uint8_t *p=file.picture(i,n);int sent=0;const uint32_t began=micros();
 Strip *s=take(f);
 const auto send=[&]{
  if(!s->n)return;
  sent+=s->n;if(!f.helper){sendStrip(f,*s);s->n=0;return;}
  xQueueSend(f.ready,&s,portMAX_DELAY);s=take(f);
 };
 if(f.jpeg.open(p,n)&&f.jpeg.width()==TW&&f.jpeg.height()==TH)
  f.jpeg.each(f.seen,[&]{send();if(between)between();},[&](int x,int y,const uint8_t *light,const uint8_t *cb,const uint8_t *cr){
   if(s->n==RUN||x!=s->x+s->n*TCELL)send();
   if(!s->n){s->x=int16_t(x);s->y=int16_t(y);}
   JpegReader::colour(light,cb,cr,s->cells+s->n*TCELL,RUN*TCELL);s->n++;
  });
 send();xQueueSend(f.empty,&s,0);settle(f);
 const uint32_t took=micros()-began;f.frames++;f.busy+=took;f.late+=took>50000;if(took>f.worst)f.worst=took;
 return sent;
}
#endif
