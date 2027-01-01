// No filesystem or hardware access. All frames and identifiers are synthetic.
#include "card_log.h"
#include <cassert>
#include <cstdio>
#include <vector>

struct Memory {
  std::vector<uint8_t> data;
  bool shortWrite = false, flushError = false, error = false;
  size_t size() const { return data.size(); }
  size_t write(const uint8_t *src,size_t count) {
    size_t n = shortWrite ? count-1 : count;
    data.insert(data.end(),src,src+n);
    return n;
  }
  bool getWriteError() const { return error; }
  void flush() { error = flushError; }
};
static uint32_t u32(const uint8_t *p) {
  return p[0] | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
}
int main() {
  using namespace suite;
  uint8_t id[16]={1},ids[2]={0,6},quality[2]={};
  float values[2]={910,12};
  constexpr uint32_t catalogue = 3192949914u;
  Memory disk;
  CardLog<Memory> log(disk);
  assert(log.start(catalogue,id,1,"synthetic"));
  assert(!log.start(catalogue,id,2,"synthetic"));
  Frame f{};
  assert(!log.append(f));
  for (int i=0; i<450; ++i) {
    f.set(catalogue,7,i,i*100,i*100+5,2,ids,quality,values);
    assert(log.append(f));
    if (i == 110) assert(log.flush());
  }
  assert(log.finish(3));
  assert(!log.finish(0) && !log.append(f));
  assert(!log.start(catalogue,id,2,"synthetic"));
  auto p = disk.data.data();
  assert(!memcmp(p,"AOD1",4) && u32(p+4)==catalogue && u32(p+60)==crc(p,60));
  size_t at = 64;
  uint32_t part = 0,frames = 0;
  while (at + 16 <= disk.size()) {
    auto block = p+at;
    size_t length = u32(block+8);
    at += 16;
    assert(u32(block+4)==part++ && length<=2048 && at+length<=disk.size());
    assert(u32(block+12)==crc(p+at,length));
    if (!memcmp(block,"END1",4)) {
      assert(length==4 && u32(p+at)==3 && at+4==disk.size());
      at += 4;
      break;
    }
    assert(!memcmp(block,"BLK1",4) && !(length%f.n));
    for (size_t i=0; i<length; i+=f.n) {
      assert(u32(p+at+i+12)==frames++);
    }
    at += length;
  }
  assert(at==disk.size() && frames==450 && part>2);
  for (int fail=0; fail<3; ++fail) {
    Memory broken;
    CardLog<Memory> bad(broken);
    if (!fail) {
      broken.shortWrite=true;
      assert(!bad.start(catalogue,id,2,"synthetic"));
      continue;
    }
    assert(bad.start(catalogue,id,2,"synthetic") && bad.append(f));
    broken.shortWrite=fail==1;
    broken.flushError=fail==2;
    assert(!bad.flush() && !bad.finish(0));
  }
  Activity timer;
  assert(!timer.observe(100,900) && timer.observe(400,900));
  assert(timer.running(65399) && !timer.running(65400));
  assert(!timer.observe(65401,900) && timer.observe(65500,900));
  assert(fwrite(p,1,disk.size(),stdout)==disk.size());
}
