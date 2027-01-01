"""What goes to the phone: packets, retries, and no reading lost on the way."""
import shutil
import subprocess
import unittest

from tests.run_native import VCVARS, FW, OUT, ROOT


def build_and_run(test, source, name):
    """Compile with whichever compiler this computer has, then run it."""
    if shutil.which('clang++'):
        binary = OUT / name
        built = subprocess.run(['clang++', '-std=c++17', '-O0', '-Wall', '-Wextra', '-fsanitize=address,undefined',
                                f'-I{FW}', f'-I{ROOT / "tests/native"}', str(source), '-o', str(binary)],
                               capture_output=True, text=True)
        test.assertEqual(built.returncode, 0, built.stderr)
        return subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    if not VCVARS.exists():
        test.skipTest("No C++ compiler")
    script = OUT / f'_{name}.bat'
    script.write_text(f'@echo off\ncall "{VCVARS}" >nul 2>&1\n'
                      f'cl /nologo /std:c++17 /EHsc /W4 /WX /I "{FW}" /I "{ROOT / "tests/native"}" '
                      f'"{source}" /Fe:"{OUT / name}.exe" /Fo:"{OUT.as_posix()}/"\n'
                      f'if errorlevel 1 exit /b 1\n"{OUT / name}.exe"\n')
    return subprocess.run(["cmd", "/c", str(script)], cwd=ROOT, capture_output=True, text=True)


class PhoneTxTest(unittest.TestCase):
    def test_drive_with_status_and_stalls(self):
        OUT.mkdir(parents=True, exist_ok=True)
        phone = (FW / 'phone.cpp').read_text()
        body = phone[phone.index('// Only one phone packet'):phone.index('// "sweep,number')]
        scenario = r'''
#include "touch_work.h"
// One simulated minute. Three six-reading frames every 50 ms, a large
// state reply every two seconds and periodic controller stalls.
int main(){
 gattsIf=1;testServer.mtu=185;
 uint32_t produced=0,received=0,lastSend=0,lines=0,bytes=0;
 memset(reply,'s',6950);reply[6950]=0;
 uint8_t ids[6]={1,2,3,4,5,6},q[6]={};float values[6]={};
 for(clockMs=0;clockMs<62000;clockMs++){
  if(clockMs<60000&&clockMs%50==0){
   for(int i=0;i<3;i++)dropped+=live->push(++produced,clockMs,clockMs,6,ids,q,values);
  }
  if(clockMs<60000&&clockMs%2000==0){
   if(replyPending)return 10;
   sendText(reply);
  }
  // Exercise scratch reuse while a reply or live packet is still in flight.
  auto &work=touchWork<TouchArray<char,1536>>().data;
  memset(work,int(clockMs&255),sizeof(work));
  sendable=clockMs%5000>=180;
  const uint32_t before=calls;
  pumpPhoneTx();
  if(calls==before)continue;
  if(before&&clockMs-lastSend<10)return 11;
  lastSend=clockMs;
  const auto &p=packets.back();
  if(p.size()>182)return 12;
  esp_ble_gatts_cb_param_t e={};e.conf.conn_id=connID;e.conf.handle=flightHandle;
  if(calls%47==0)e.conf.status=9;
  else if(flightHandle==testTx.handle){
   if(p=="\n"){if(bytes!=6950)return 13;bytes=0;lines++;}
   else{if(p.find_first_not_of('s')!=std::string::npos)return 14;bytes+=uint32_t(p.size());}
  }else{
   if(p.size()%60)return 15;
   for(size_t i=0;i<p.size();i+=60){
    uint32_t seq;memcpy(&seq,p.data()+i+12,4);
    if(seq!=++received)return 16;
   }
  }
  gattsEvent(ESP_GATTS_CONF_EVT,1,&e);
 }
 if(!txResent||!txWaits||txGiveUps||dropped||testServer.disconnects)return 17;
 if(lines!=30||produced!=3600||received!=produced||sent!=produced||!live->empty())return 18;
 puts("drive: PASS");
}
'''
        source = OUT / 'phone_drive.cpp'
        source.write_text('#define TEST_LIVE_BYTES 10240\n#include "phone_tx_fixture.h"\n' + body + scenario)
        result = build_and_run(self, source, 'phone_drive')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('drive: PASS', result.stdout)

    def test_actual_phone_pump(self):
        OUT.mkdir(parents=True, exist_ok=True)
        phone = (FW / 'phone.cpp').read_text()
        body = phone[phone.index('// Only one phone packet'):phone.index('// "sweep,number')]
        scenario = r'''
void confirm(uint8_t status=ESP_GATT_OK){
 clockMs+=15;
 esp_ble_gatts_cb_param_t p={};p.conf.conn_id=connID;p.conf.handle=flightHandle;p.conf.status=status;
 gattsEvent(ESP_GATTS_CONF_EVT,1,&p);
}
void reading(uint32_t seq,uint8_t count=1){
 uint8_t ids[6]={1,2,3,4,5,6},q[6]={};float v[6]={1,2,3,4,5,6};
 dropped+=live->push(seq,seq*100,seq*100+5,count,ids,q,v);
}
// The frame numbers in one packet.
std::vector<uint32_t> numbers(const std::string &p){
 std::vector<uint32_t> out;size_t i=0;
 while(i<p.size()){uint32_t n;memcpy(&n,p.data()+i+12,4);out.push_back(n);i+=24+uint8_t(p[i+2])*6;}
 return out;
}
using List=std::vector<uint32_t>;
int main(){
 gattsIf=1;snprintf(reply,sizeof(reply),"abcdefghijklmnopqrstuvwxyz");sendText(reply);
 pumpPhoneTx();if(calls!=1||packets.back().size()!=20)return 10;
 for(int i=0;i<1000;i++)pumpPhoneTx(); // no completion: returns immediately, no resend
 if(calls!=1||replyAt!=0)return 11;
 confirm();pumpPhoneTx();pumpPhoneTx();if(packets.back()!="uvwxyz")return 12;
 confirm(ESP_GATT_CONGESTED);pumpPhoneTx();pumpPhoneTx();if(packets.back()!="\n")return 13;
 confirm();pumpPhoneTx();if(replyPending)return 14;
 // Rejected completion retries the same bytes, without extending deadline.
 sendText(reply);pumpPhoneTx();const auto previous=packets.back();const auto attempts=calls;
 confirm(9);pumpPhoneTx();for(int i=0;i<1000;i++)pumpPhoneTx();
 if(calls!=attempts)return 43;
 clockMs+=20;pumpPhoneTx();
 if(packets.back()!=previous||txResent!=1)return 15;
 clockMs+=PhonePacket::TIMEOUT_MS;pumpPhoneTx();if(replyPending||packet.active()||txGiveUps!=1)return 16;
 if(testServer.disconnects!=1||!txSuspended)return 21;
 const auto oldCalls=calls;confirm();pumpPhoneTx();if(calls!=oldCalls)return 22;
 resetTx=true;pumpPhoneTx(); // reconnected; late completion was not reused
 // Several readings share a packet, in order.
 testServer.mtu=185;
 reading(1);reading(2);reading(3);pumpPhoneTx();if(numbers(packets.back())!=List({1,2,3}))return 30;
 // The packet never completes: the link is recovered and the same readings go again, none dropped.
 clockMs+=400;pumpPhoneTx();if(txSuspended||!livePending)return 44;
 clockMs+=PhonePacket::TIMEOUT_MS;pumpPhoneTx();if(!txSuspended||livePending||dropped)return 31;
 resetTx=true;pumpPhoneTx();pumpPhoneTx();if(numbers(packets.back())!=List({1,2,3}))return 32;
 confirm();pumpPhoneTx();if(sent!=3||livePending)return 33;
 // The phone drops out in mid packet and returns: again from the unconfirmed ones.
 reading(4);reading(5);pumpPhoneTx();connected=false;pumpPhoneTx();if(packet.active()||dropped)return 34;
 connected=true;resetTx=true;approved=false;const auto beforeLock=calls;
 pumpPhoneTx();pumpPhoneTx();if(calls!=beforeLock)return 45;
 approved=true;pumpPhoneTx();if(numbers(packets.back())!=List({4,5}))return 35;
 confirm();pumpPhoneTx();if(sent!=5)return 36;
 // Back a little after a reconnect: what the phone may not have kept is sent twice.
 live->goBack(150);pumpPhoneTx();if(numbers(packets.back())!=List({4,5}))return 37;
 confirm();pumpPhoneTx();
 // The progress of an update goes alone and ahead of readings, and a lost one is not repeated.
 reading(6);progressReady=true;progress[0]=0x5A;pumpPhoneTx();
 if(packets.back().size()!=sizeof(progress)||uint8_t(packets.back()[0])!=0x5A)return 38;
 confirm();pumpPhoneTx();pumpPhoneTx();if(numbers(packets.back())!=List({6}))return 39;
 confirm();pumpPhoneTx();
 // With no phone listening the oldest make room and are counted; the newest stay.
 testStreamCccd.enabled=false;for(uint32_t i=10;i<30;i++)reading(i,6);
 if(dropped!=15)return 40;
 testStreamCccd.enabled=true;pumpPhoneTx();if(numbers(packets.back()).front()!=25)return 41;
 confirm();pumpPhoneTx();
 // A short packet still carries a long frame, in pieces.
 while(!live->empty()||livePending){pumpPhoneTx();confirm();}
 testServer.mtu=23;reading(40,6);const auto first=packets.size();
 while(!live->empty()||livePending){pumpPhoneTx();confirm();}
 std::string whole;for(size_t i=first;i<packets.size();i++)whole+=packets[i];
 if(packets.size()-first!=3||numbers(whole)!=List({40}))return 42;
 // Nowhere to send: given up after a while, not a hang.
 const auto gaveUp=txGiveUps;sendable=false;sendText(reply);pumpPhoneTx();clockMs+=PhonePacket::TIMEOUT_MS;pumpPhoneTx();
 if(replyPending||packet.active()||txGiveUps!=gaveUp+1)return 19;
 // A reconnect clears old transmission state.
 sendable=true;sendText(reply);pumpPhoneTx();resetTx=true;pumpPhoneTx();
 if(replyPending||packet.active())return 20;
 // The other link cannot stall the phone or clear its congestion flag.
 esp_ble_gatts_cb_param_t e={};e.congest={connID,true};gattsEvent(ESP_GATTS_CONGEST_EVT,1,&e);
 const auto beforeBusy=calls;sendText(reply);pumpPhoneTx();
 e.congest={uint16_t(connID+1),false};gattsEvent(ESP_GATTS_CONGEST_EVT,1,&e);
 clockMs+=30;pumpPhoneTx();if(calls!=beforeBusy)return 46;
 e.congest={connID,false};gattsEvent(ESP_GATTS_CONGEST_EVT,1,&e);
 clockMs+=40;pumpPhoneTx();if(calls!=beforeBusy+1)return 47;
 // A sustained refusal previously drove dozens of retries in milliseconds.
 const uint32_t until=clockMs+1300;
 while(clockMs<until){if(packet.waiting())confirm(9);pumpPhoneTx();clockMs++;}
 if(calls-beforeBusy>12||replyPending||packet.active())return 48;
 puts("phone pump: PASS");
}
'''
        source = OUT / 'phone_pump.cpp'
        source.write_text('#include "phone_tx_fixture.h"\n'+body+scenario)
        result = build_and_run(self, source, 'phone_pump')
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        self.assertIn('phone pump: PASS', result.stdout)

    def test_nonblocking_packet_state(self):
        OUT.mkdir(parents=True, exist_ok=True)
        source = ROOT / "tests/native/test_phone_tx.cpp"
        result = build_and_run(self, source, 'test_phone_tx')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("phone packet state: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
