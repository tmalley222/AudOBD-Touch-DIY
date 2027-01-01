#include <Preferences.h>
#include "carlog.cpp"
Store store;
bool obdLinkReady(){return true;}
int32_t screenDay(){return -1;}
const char *screenDayName(){return "";}
void obdFaultSnapshot(FaultModuleSnapshot *out){for(uint8_t i=0;i<FAULT_MODULE_COUNT;i++)out[i]={};}
int main(){
 store.begin();carlogBegin();
 for(uint32_t t=1;t<130000;t+=1000){
  store.set(SIG_ENGINE_SPEED,800,VALID,t,t);store.set(SIG_VEHICLE_SPEED,50,VALID,t,t);
  // The first update to every signal has the same sequence number.
  store.set(SIG_BARO_PRESSURE,100,VALID,t,t);
  store.set(SIG_BOOST_ACTUAL_A,145,VALID,t,t);
  store.set(SIG_CHARGE_AIR_TEMP_B1S1,34,VALID,t,t);
  store.set(SIG_COOLANT_TEMP,94,VALID,t,t);
  store.set(SIG_FUEL_LEVEL,61,VALID,t,t);
  if(t==1||t==1001)store.set(SIG_CONTROL_MODULE_VOLTAGE,t==1?12:14,VALID,t,t);
  if(t==2001)store.set(SIG_CONTROL_MODULE_VOLTAGE,17,NO_DATA,t,t);
  carlogTick(t);
  if(t==1)carlogTick(t+1); // repeated tick must not count 12 V twice
 }
 if(!carlog().haveTrip||carlog().trip.seconds<60)return 1;
 if(flashWrites||!savedLog.empty())return 2;
 const auto &trip=carlog().trip;
 if(trip.peakSpeedKmh!=50||trip.peakBoostKpa!=45||trip.peakChargeAirC!=34||
    trip.peakCoolantC!=94||trip.fuelPct!=61||trip.runningVolts!=13)return 3;
 puts("RAM-only trip summary: PASS");
}
