#pragma once
#include <stdint.h>
// Unknown RPM during connection/setup is not evidence that the engine is off.
inline bool allowOfflineTransfer(uint32_t uptime,bool connecting,bool adapterReady,
                                 bool rpmFresh,float rpm){
 if(uptime<30000||connecting)return false;
 if(rpmFresh)return rpm>=0&&rpm<400;
 return !adapterReady;
}
