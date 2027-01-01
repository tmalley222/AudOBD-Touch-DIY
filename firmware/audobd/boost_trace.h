#pragma once
#include <math.h>
#include <stdint.h>

// The trace records gauge boost only when its own absolute-pressure sample
// has a measured barometric reference from the same or an earlier ECU reply.
// The most recent reference after the boost timestamp is never substituted.
inline bool pairedBoost(float absolute,uint32_t boostAt,
                        const float *baro,const uint32_t *baroAt,uint8_t count,
                        uint32_t maxAge,float &gauge){
 bool found=false;uint32_t bestAge=UINT32_MAX;float reference=0;
 for(uint8_t i=0;i<count;i++){
  if(!isfinite(baro[i]))continue;
  const int32_t signedAge=(int32_t)(boostAt-baroAt[i]);
  if(signedAge<0)continue;
  const uint32_t age=(uint32_t)signedAge;
  if(age<=maxAge&&age<bestAge){bestAge=age;reference=baro[i];found=true;}
 }
 if(found)gauge=absolute-reference;
 return found;
}
