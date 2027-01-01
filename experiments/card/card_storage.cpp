// Experimental E32R28T card writer. No card access until the local opt-in.
// Only this FreeRTOS task touches SPI or FAT. The OBD task never waits on I/O.
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <atomic>
#include "card.h"
#include "card_log.h"
#include "signals.inc"
#include "release_stamp.h"

namespace {
using State = CardState;
std::atomic<State> state{State::Off};
std::atomic<bool> stopping{false};
std::atomic<uint32_t> dropped{0};
QueueHandle_t queue = nullptr;
File file;
CardLog<File> logFile(file);

State mountCard() {
  // The E32R28T display uses HSPI. The microSD socket uses VSPI.
  SPI.begin(18,19,23,5);
  if (!SD.begin(5,SPI,10000000,"/sd",5,false) || SD.cardType()==CARD_NONE) return State::Missing;
  const uint64_t total = SD.totalBytes(), used = SD.usedBytes();
  if (!total || used>total) return State::Error;
  if (total-used < 256*1024) return State::Full;
  if (!SD.exists("/AUDOBD") && !SD.mkdir("/AUDOBD")) return State::Error;
  return State::Ready;
}
bool openDrive() {
  uint8_t id[16];
  esp_fill_random(id,sizeof(id));
  char path[56]="/AUDOBD/";
  for (int i=0; i<16; ++i) snprintf(path+8+2*i,3,"%02x",id[i]);
  strcat(path,".aod");
  if (SD.exists(path)) return false;
  Preferences p;
  if (!p.begin("suite",false)) return false;
  const uint32_t number = p.getUInt("order",0)+1;
  const bool saved = number && p.putUInt("order",number)==4;
  p.end();
  if (!saved) return false;
  file = SD.open(path,FILE_APPEND);
  if (!file || !logFile.start(CATALOGUE_HASH,id,number,AUDOBD_RELEASE_VERSION)) return false;
  state = State::Recording;
  return true;
}
bool closeDrive() {
  const bool ok = logFile.finish(dropped.exchange(0));
  file.close();
  if (ok) state = State::Ready;
  return ok;
}
State collect() {
  auto mode = mountCard();
  if (mode != State::Ready) return mode;
  state = State::Ready;
  suite::Activity timer;
  uint32_t lastFlush = millis();
  for (;;) {
    suite::Frame frame{};
    const bool got = xQueueReceive(queue,&frame,pdMS_TO_TICKS(100))==pdTRUE;
    if (!got && stopping) break;
    const uint32_t now = millis();
    float rpm;
    if (got && frame.rpm(rpm)) timer.observe(now,rpm);
    if (!timer.running(now)) {
      if (file && !closeDrive()) return State::Error;
      continue;
    }
    if (got && !file) {
      if (!openDrive()) return State::Error;
      lastFlush = now;
    }
    if (!file) continue;
    if (got && !logFile.append(frame)) return State::Error;
    if (now-lastFlush>=2000) {
      if (!logFile.flush()) return State::Error;
      lastFlush = now;
      if (file.size()>=64u*1024u*1024u && !closeDrive()) return State::Error;
    }
  }
  return !file || closeDrive() ? State::Closed : State::Error;
}
void worker(void *) {
  const auto result = collect();
  stopping = true;
  if (file) file.close();
  SD.end();
  SPI.end();
  state = result;
  vTaskDelete(nullptr);
}
}

void cardEnable() {
  auto expected = CardState::Off;
  if (!state.compare_exchange_strong(expected,CardState::Checking)) return;
  // Keep a single queue until restart. No dangling handle in the OBD task.
  queue = xQueueCreate(32,sizeof(suite::Frame));
  if (!queue || xTaskCreatePinnedToCore(worker,"card",5120,nullptr,1,nullptr,1)!=pdPASS)
    state = CardState::Error;
}
void cardFinish() { stopping = true; }
CardState cardState() {
  auto mode = state.load();
  return stopping && (mode==State::Ready || mode==State::Recording) ? State::Closing : mode;
}
const char *cardStatus() {
  static constexpr const char *names[]={"Off","Checking","Ready","Recording","Finishing","Closed","No card","Full","Card error"};
  return names[unsigned(cardState())];
}
uint32_t cardDrops() { return dropped.load(); }
void suiteSample(uint32_t boot,uint32_t seq,uint32_t tx,uint32_t rx,uint8_t count,
                 const uint8_t *ids,const uint8_t *quality,const float *values) {
  const auto mode = state.load();
  if (stopping || (mode!=State::Ready && mode!=State::Recording)) return;
  suite::Frame frame{};
  frame.set(CATALOGUE_HASH,boot,seq,tx,rx,count,ids,quality,values);
  if (frame.n && xQueueSend(queue,&frame,0)!=pdTRUE && mode==State::Recording) ++dropped;
}
