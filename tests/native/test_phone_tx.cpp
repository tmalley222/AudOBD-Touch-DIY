#include "phone_tx.h"
#include <cstdio>
int main(){
 PhonePacket p;
 if(p.active())return 1;
 p.start(100);p.queued(20,180);
 if(!p.waiting()||p.completed(20)||!p.completed(21)||p.bytes()!=180)return 2;
 p.retry();if(p.waiting()||p.expired(1299)||!p.expired(1300))return 3;
 p.queued(21,180);if(!p.expired(1301))return 4; // retries cannot prolong a stall
 p.clear();if(p.active()||p.waiting()||p.bytes())return 5;
 p.start(0xffffff00u);if(p.expired(0x3afu)||!p.expired(0x3b0u))return 6;
 PhonePace pace;pace.queued(0xfffffffbu,false);
 if(pace.ready(4)||!pace.ready(5))return 9;
 pace.queued(10,true);if(!pace.ready(10))return 10;
 // Even a full live frame queue must yield at the boundary between frames.
 if(!phoneCommandReady(true,true,false,false,false,false))return 7;
 if(phoneCommandReady(true,true,false,false,true,false)||
    phoneCommandReady(true,true,false,false,false,true)||
    phoneCommandReady(true,true,false,true,false,false))return 8;
 std::puts("phone packet state: PASS");return 0;
}
