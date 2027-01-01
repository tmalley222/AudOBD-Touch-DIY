#pragma once
#include <stdint.h>
// Conservative observed cost: rise immediately after a slow request, decay
// gradually after successes. Small fixed state, no latency history allocation.
struct RequestCost {
 uint16_t ms=90;
 void observe(uint32_t elapsed){
  if(elapsed>2000)elapsed=2000;
  ms=elapsed>ms?(uint16_t)elapsed:(uint16_t)((ms*15u+elapsed+15u)/16u);
 }
};
