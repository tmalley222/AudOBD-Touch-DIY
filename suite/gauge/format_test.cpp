#include "suite_format.h"
#include <cassert>
#include <cstdio>
int main(){
 using namespace suite;
 assert(crc("123456789",9)==0xcbf43926u);
 assert(later("2026.12.30-r10","2026.12.30-r4"));
 assert(!later("2026.12.30-r4","2026.12.30-r10"));
 assert(!later("2026.12.30-r10","2026.12.30-r10"));
 assert(!later("2026.12.30-r2x","2026.12.30-r1"));
 assert(!validId("../example"));
 assert(validId("00112233445566778899aabbccddeeff"));
 Activity timer;
 assert(!timer.observe(100,850));assert(!timer.observe(101,0));
 assert(!timer.observe(200,850));assert(timer.observe(350,900));
 assert(timer.observe(20000,0));assert(timer.running(65000));assert(!timer.running(65350));
 assert(!timer.observe(70000,800));assert(!timer.observe(75000,800));
 assert(timer.observe(75500,900));
 uint8_t id[16]={1},h[64],ids[]={0,6,17,31,66},quality[]={0,0,0,0,0};
 header(h,3192949914u,id,73,"2026.12.30-r5");
 fwrite(h,1,64,stdout);
 for(uint32_t i=0;i<9;i++){
    Frame f{};float values[]={float(900+i),50,165,100,98};
    const uint32_t rx=0xffffff40u+i*100;
    f.set(3192949914u,19,120+i,rx-5,rx,5,ids,quality,values);
    float rpm=0;assert(f.rpm(rpm)&&rpm==900+i);
    block(h,i,f.data,f.n);fwrite(h,1,16,stdout);fwrite(f.data,1,f.n,stdout);
 }
 uint32_t lost=0;block(h,9,&lost,4,true);fwrite(h,1,16,stdout);fwrite(&lost,1,4,stdout);
}
