"""Run the Touch adapter scan against a controller with a missed scan stop."""
import unittest
from tests.test_phone_tx import build_and_run, FW, OUT


class AdapterScan(unittest.TestCase):
    def test_adapter_returns_after_stalled_stop(self):
        link = (FW / "link.cpp").read_text(encoding="utf-8")
        OUT.mkdir(parents=True, exist_ok=True)
        source = OUT / "scan_recovery.cpp"
        # The controller owns an active scan until its timer expires or it
        # accepts STOP. While active it can refuse CONFIG for the next scan.
        code = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define pdMS_TO_TICKS(ms) (ms)
uint32_t now=0xfffffff0u;
uint32_t millis(){return now;}
void vTaskDelay(uint32_t ms);
bool phone=true;
bool phoneConnected(){return phone;}
struct Log {void printf(const char *,int){}} Serial;
struct Link {static constexpr int FAINT=-93;};
constexpr int ESP_OK=0,BLE_SCAN_TYPE_PASSIVE=0,BLE_ADDR_TYPE_PUBLIC=0,BLE_SCAN_FILTER_ALLOW_ALL=0,BLE_SCAN_DUPLICATE_DISABLE=0;
struct esp_ble_scan_params_t{int scan_type,own_addr_type,scan_filter_policy,scan_interval,scan_window,scan_duplicate;};
int esp_ble_gap_set_scan_params(esp_ble_scan_params_t*);
int esp_ble_gap_start_scanning(uint32_t);
int esp_ble_gap_stop_scanning();
'''
        code += link[link.index("bool waitAnswer("):link.index("void onNotify(")]
        code += link[link.index("// The adapter's own announcement"):link.index("// Phase 0 capture.")]
        code += r'''
bool running=false,refuseStop=false,dropAck=false;
int dbm=-50;
uint32_t lifeMs=0,since=0;
void vTaskDelay(uint32_t ms){
 now+=ms;
 if(running&&lifeMs&&now-since>=lifeMs)running=false;
 if(running&&listening&&dbm){
  anySignal=true;signalNow=dbm;
  if(dbm>=Link::FAINT)heard=true;
 }
}
int esp_ble_gap_set_scan_params(esp_ble_scan_params_t* p){
 if(running)return 1;
 assert(p->scan_window==(phone?48:64));
 scanReady=0;return 0;
}
int esp_ble_gap_start_scanning(uint32_t seconds){
 assert(!running);
 running=true;lifeMs=seconds*1000;since=now;scanReady=0;return 0;
}
int esp_ble_gap_stop_scanning(){
 if(refuseStop)return 1;
 running=false;
 if(!dropAck)scanEnded=0;
 return 0;
}
int main(){
 assert(hearAdapter(10000)&&!running);  // first connect, across clock wrap
 dbm=0;assert(!hearAdapter(10000)&&!running&&signalNow==0);
 dbm=-97;assert(!hearAdapter(10000)&&!running&&signalNow==-97);
 dbm=-50;dropAck=true;
 assert(!hearAdapter(10000)&&!running);  // never dial without a confirmed stop
 dropAck=false;assert(hearAdapter(10000)&&!running);
 for(bool withPhone:{true,false}){
  phone=withPhone;
  refuseStop=true;
  assert(!hearAdapter(10000)&&running);
  refuseStop=false;
  const uint32_t began=now;
  bool recovered=false;
  for(int i=0;i<120;i++){
   vTaskDelay(500);
   if(hearAdapter(10000)){recovered=true;break;}
  }
  printf("phone=%d recovered=%d elapsed=%u ms scanActive=%d\n",int(phone),int(recovered),now-began,int(running));
  if(!recovered||now-began>16000||running)return 2;
 }
}
'''
        source.write_text('#include <initializer_list>\n'+code,encoding="utf-8")
        done = build_and_run(self, source, "scan_recovery")
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertEqual(done.stdout.count("recovered=1"), 2)
