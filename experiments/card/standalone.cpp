// Experimental card logger. No phone GATT server. Same OBD task publication hook.
#include <Arduino.h>
#include "phone.h"
#include "store.h"
#include "card.h"
namespace { uint32_t bootId=0,sequence=0; }
void phoneCaptureBegin(){bootId=esp_random();}
void phonePublishBatch(const uint8_t *ids,uint8_t count,uint32_t at){
 if(!count||count>6)return;
 uint8_t q[6];float v[6];uint32_t tx=at;
 for(int i=0;i<count;i++){Sample s{};if(!store.get(ids[i],s))s.validity=NEVER_SAMPLED;
   if(!i)tx=s.txMs;q[i]=s.validity;v[i]=s.value;}
 suiteSample(bootId,++sequence,tx,at,count,ids,q,v);
}
void phoneBegin(){}
void phoneServiceTx(){}
void phoneTick(){}
bool phoneHold(bool){return true;}
bool phoneConnected(){return false;}
bool phoneStreamReady(){return false;}
bool phoneVisible(){return false;}
void phoneOffered(bool){}
void phoneOfferStopped(bool){}
void phoneProgress(uint8_t,uint32_t){}
void phoneSecurityEvent(const uint8_t*,bool){}
uint16_t phoneStateBytesMax(){return 0;}
#define UNUSED_STAT(x) uint32_t x(){return 0;}
UNUSED_STAT(phoneConnectCount)
UNUSED_STAT(phoneDropCount)
UNUSED_STAT(phoneFramesSent)
UNUSED_STAT(phoneFramesDropped)
UNUSED_STAT(phoneStateTreeMax)
UNUSED_STAT(phoneOversizeReplies)
UNUSED_STAT(phoneTxWaits)
UNUSED_STAT(phoneTxBusy)
UNUSED_STAT(phoneTxResent)
UNUSED_STAT(phoneTxGiveUps)
UNUSED_STAT(phoneWritesSeen)
UNUSED_STAT(phoneRequestsHandled)
