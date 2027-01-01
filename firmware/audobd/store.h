#pragma once
#include <stdint.h>
#include <atomic>
#include "signals.inc"
enum Validity : uint8_t {
 VALID=0,OUT_OF_RANGE,NOT_AVAILABLE,ABSENT,PARSE_ERROR,TRUNCATED,NRC,NO_DATA,
 ADAPTER_ERROR,TIMEOUT,COMM_FAIL,NEVER_SAMPLED
};
struct Sample {
 float value;
 uint32_t atMs; // prompt completion, not first-byte receipt
 uint32_t txMs;
 uint8_t validity;
 uint32_t seq;
};
// The OBD writer runs concurrently with rendering. A sample may be newer
// than the reader's frame clock: unsigned subtraction alone turns -1 ms into
// 49 days and blanks a perfectly fresh reading. Signed wrap-safe ordering
// treats that case as age zero, while retaining genuine elapsed time.
inline uint32_t sampleAge(uint32_t now,uint32_t at){
 const int32_t age=(int32_t)(now-at);
 return age>0?(uint32_t)age:0;
}
// One writer. Every field is atomic, so a retrying reader has no C++ data race.
// Sequential consistency also orders the version against the snapshot fields.
class Store {
 public:
 void begin(){
  for(auto &s:slots_){s.version=0;s.value=0;s.at=0;s.tx=0;s.quality=NEVER_SAMPLED;s.seq=0;s.goodValue=0;s.goodAt=0;s.haveGood=false;}
  valid_=0;total_=0;
 }
 void set(uint8_t id,float value,uint8_t quality,uint32_t at,uint32_t tx){
  if(id>=SIG_COUNT)return;
  auto &s=slots_[id];s.version++;
  s.value=value;s.quality=quality;s.at=at;s.tx=tx;s.seq++;
  if(quality==VALID){s.goodValue=value;s.goodAt=at;s.haveGood=true;}
  s.version++;if(quality==VALID)valid_++;total_++;
 }
 bool get(uint8_t id,Sample &out)const{
  if(id>=SIG_COUNT)return false;
  const auto &s=slots_[id];
  for(int i=0;i<8;i++){
   const uint32_t version=s.version.load();if(version&1)continue;
   out={s.value.load(),s.at.load(),s.tx.load(),s.quality.load(),s.seq.load()};
   if(s.version.load()==version)return true;
  }
  return false;
 }
 // The newest VALID reading, whatever has arrived since. The display holds it
 // through a transport failure; the phone stream never uses it, so recordings
 // still show every failure where it happened.
 bool lastGood(uint8_t id,float &value,uint32_t &at)const{
  if(id>=SIG_COUNT)return false;
  const auto &s=slots_[id];
  for(int i=0;i<8;i++){
   const uint32_t version=s.version.load();if(version&1)continue;
   value=s.goodValue.load();at=s.goodAt.load();const bool have=s.haveGood.load();
   if(s.version.load()==version)return have;
  }
  return false;
 }
 bool isStale(uint8_t id,uint32_t now,uint32_t limit)const{
  Sample s;return !get(id,s)||s.validity==NEVER_SAMPLED||sampleAge(now,s.atMs)>limit;
 }
 uint32_t validCount()const{return valid_;}
 uint32_t totalCount()const{return total_;}
 private:
 struct Slot {
  std::atomic<uint32_t> version{0},at{0},tx{0},seq{0},goodAt{0};
  std::atomic<float> value{0},goodValue{0};
  std::atomic<uint8_t> quality{NEVER_SAMPLED};
  std::atomic<bool> haveGood{false};
 };
 Slot slots_[SIG_COUNT];
 std::atomic<uint32_t> valid_{0},total_{0};
};
extern Store store;
