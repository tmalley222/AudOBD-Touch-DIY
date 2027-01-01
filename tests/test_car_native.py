"""The car, request and reply tests with clang++, for a computer without MSVC."""
from pathlib import Path
import json
import re
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / 'firmware/audobd'
NATIVE = ROOT / 'tests/native'
OUT = ROOT / 'build/native-car'

# The largest reply the Touch can have to give: every live reading, every stored
# code, and values that print long.
TOUCH_STATE = r"""
#include <cstring>
#include <vector>
#define obdSmartSnapshot unusedSmart
#define fixturePeak unusedPeak
#define appendPeaks unusedAppend
#include "state_snapshot_fixture.h"
#undef obdSmartSnapshot
#undef fixturePeak
#undef appendPeaks
#include "phone.h"
#include "touch_clip.h"
#include "touch_data.h"
#include "touch_ui.h"
#include "update.h"
std::vector<uint8_t> shown;
void obdSmartSnapshot(SmartCaptureSnapshot &s){
 s={};s.mode=1;s.backgroundStatus=2;
 for(uint8_t id:shown){const uint8_t i=s.visibleCount++;s.visible[i]=id;s.hasValid[i]=true;s.hz[id]=14.4891329f;s.ageMs[i]=60125;s.gapMs[i]=29180;}
 s.displayCount=std::min<uint8_t>(25,s.visibleCount);
 for(uint8_t i=0;i<CHECK_COUNT;i++){s.checks[i]={};s.checks[i].kind=i;s.checks[i].state=CHECK_IN_PROGRESS;s.checks[i].lastCompletedMs=500;}
}
bool longest=true;
bool peak(uint8_t id,float &v){v=longest?86.2745132f:id%3?id*8.5f:86.2745132f;return SIGNALS[id].gaugeOk;}
bool appendPeaks(char *out,size_t n){return appendPeaksJSON(out,n,SIG_COUNT,peak);}
bool updatePossible(){return true;}
const char *touchMonitorProfile(){static std::string data(TOUCH_PROFILE_BYTES*2,'A');return data.c_str();}
uint32_t touchMonitorToken(){return UINT32_MAX;}
bool touchNight(){return false;}uint8_t touchIntro(){return 0;}uint8_t touchClips(){return 1;}uint8_t touchStartup(){return 42;}int clipHeld(){return 10;}uint32_t clipSize(){return 451866;}
bool touchValue(uint8_t,float &v){v=1234.56703f;return true;}bool previewReplaying(){return false;}
uint8_t touchMarks(const TouchMark *&l){static const TouchMark marks[4]={{65535,0},{65534,0},{65533,0},{65532,0}};l=marks;return 4;}
bool touchMarkDue(const TouchMark &,uint32_t){return true;}
const char *touchSettingName(uint8_t i){static const char *const K[]={"accent","night","max60","quiet","hold","lock","back","reach","graph","start","warm","intro","scene","hand","face","full","bar"};return i<17?K[i]:nullptr;}
int touchSettingValue(uint8_t){return 1;}
"""
TOUCH_MAIN = r"""
#include "standby.h"
int main(){
 std::vector<uint8_t> all;for(int i=0;i<SIG_COUNT;i++)if(SIGNALS[i].gaugeOk&&SIGNALS[i].supported)all.push_back(uint8_t(i));
 const size_t room=sizeof(SmartCaptureSnapshot::visible);
 // The longest names there are, so no page can need more.
 for(size_t i=0;i<all.size();i++)for(size_t j=i;j>0&&strlen(SIGNALS[all[j]].name)>strlen(SIGNALS[all[j-1]].name);j--)std::swap(all[j],all[j-1]);
 shown.assign(all.begin(),all.begin()+(all.size()<room?all.size():room));
 fakeMillis=3600000;const char *id="0123456789012345678901234567890123456";
 if(!writeState(id,true)||strstr(reply,"dualMin")||strstr(reply,"dualBlock"))return 5;
 dualHeap.sample(43000,29000);dualHeap.sample(35000,31000);dualHeap.sample(47000,22000);
 config.logging={1000,LOG_SELECTED_ONLY,6,{200,201,202,203,204,205}};
 if(!writeState(id,false,true))return 2;puts(reply);                  // the most there can ever be
 // Alternating the real state writer and every other workspace user must
 // preserve a pending full reply, even with dirty bytes from a previous call.
 const std::string cached=reply;
 void *area=touch_work::storage();
 if(area==static_cast<void*>(reply))return 6;
 for(unsigned i=0;i<100;i++){
  auto &series=touchWork<TouchSeries>();
  if(&series!=area)return 7;
  series.last=240;
  for(float &v:series.value)v=float(i);
  auto &head=touchWork<TouchArray<uint8_t,256>>().data;
  if(head!=area)return 8;
  memset(head,0xff,sizeof(head));
  auto &page=touchWork<TouchArray<StandbyPage,1>>().data;
  if(page!=area)return 9;
  memset(page,0x5a,sizeof(page));
  auto &line=touchWork<TouchArray<char,1536>>().data;
  if(line!=area||&touchWork<SmartCaptureSnapshot>()!=area)return 10;
  auto &next=touchWork<TouchArray<char,1536>>().data;
  memset(next,int(i),sizeof(next));
  if(cached!=reply||!writeState(id,false,true)||cached!=reply)return 11;
 }
 longest=false;shown={12,202,25,27,26,28,18,201,13,203,0,6};
 if(!writeState(id))return 3;puts(reply);
 if(!writeConfigReply(id))return 4;puts(reply);return 0;
}
"""


@unittest.skipUnless(shutil.which('clang++'), 'Requires clang++')
class CarNative(unittest.TestCase):
    def run_it(self, source, name, *flags):
        OUT.mkdir(parents=True, exist_ok=True)
        subprocess.run(['clang++', '-std=c++17', '-O0', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        *flags, '-I', str(FW), '-I', str(NATIVE), str(source), '-o', str(OUT / name)], check=True)
        done = subprocess.run([str(OUT / name)], capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout[-3000:] + done.stderr[-3000:])
        return done.stdout

    def test_requests_and_car_task(self):
        stubs = ['-I', str(NATIVE / 'stubs')]
        for tri in (0, 1):
            with self.subTest(tri=tri):
                flag = f'-DAUDOBD_TRI={tri}'
                self.assertIn('failures 0', self.run_it(NATIVE / 'test_screen_lane.cpp', f'lane{tri}', flag, *stubs))
                self.assertIn('checks, 0 failures', self.run_it(NATIVE / 'test_obd_runtime.cpp', f'obd{tri}', flag, *stubs))

    def test_grouped_requests(self):
        out = self.run_it(NATIVE / 'test_grouped_requests.cpp', 'grouped', '-DAUDOBD_TOUCH=1', '-I', str(NATIVE / 'stubs'))
        self.assertIn('checks, 0 failures', out)

    def test_trip_worker(self):
        out = self.run_it(NATIVE / 'test_carlog_worker.cpp', 'trip_worker',
                          '-I', str(NATIVE / 'storage_stubs'), '-I', str(NATIVE / 'spool_stubs'))
        self.assertIn('RAM-only trip summary: PASS', out)

    def test_short_numbers(self):
        self.run_it(NATIVE / 'test_state_json.cpp', 'json', '-I', str(NATIVE / 'stubs'))
        source = OUT / 'decimal.cpp'
        source.write_text('#include <initializer_list>\n#include "state_json.h"\nint main(){char b[200];StateJSON w(b,sizeof(b));w.array();'
                          'for(float v:{0.f,-0.f,-.001f,14.4891329f,100.f,-2.5f,1234567.f,NAN})w.decimal(nullptr,v);w.end();puts(b);return !w.good();}')
        self.assertEqual(json.loads(self.run_it(source, 'decimal')), [0, 0, 0, 14.49, 100, -2.5, 1234567, None])

    def test_the_largest_touch_reply_fits(self):
        phone = (FW / 'phone.cpp').read_text(encoding='utf-8')
        room = int(re.search(r'reply\[AUDOBD_TOUCH\?(\d+):', phone).group(1))
        self.assertLess(room, 8192)  # maximum control message buffer on the wire
        OUT.mkdir(parents=True, exist_ok=True)
        source = OUT / 'touch_state.cpp'
        body = phone[phone.index('void writeConfig('):phone.index('// "12,4,-,-"')]
        source.write_text(TOUCH_STATE + body + TOUCH_MAIN, encoding='utf-8')
        text = self.run_it(source, 'touch_state', '-w', '-DAUDOBD_TOUCH=1', '-DAUDOBD_MONITOR=1', '-I', str(NATIVE / 'lite_stubs')).strip()
        text, usual, settings = text.splitlines()
        response = json.loads(settings)
        self.assertTrue(response['ok'])
        expected = json.loads(usual)['config']
        expected.update(monitor='A' * 292, monitorToken=2**32 - 1)
        self.assertEqual(response['config'], expected)
        self.assertEqual(expected['logging'], [1,3,1000,200,201,202,203,204,205])
        self.assertEqual(len(json.loads(usual)['smartCapture']['ageMs']), 12)   # the Banks page keeps everything
        self.assertIn('!writeState(id,compact)&&!writeState(id,compact,true)', phone)
        state = json.loads(text)
        self.assertEqual(len(state['smartCapture']['displayIds']), 25)
        self.assertEqual(len(state['smartCapture']['focusHz']), 6)
        self.assertEqual(state['smartCapture']['phase'], 0)
        self.assertEqual(state['memory']['previousFailed'], 12345)
        self.assertEqual(state['memory']['dualMin'], 35000)
        self.assertEqual(state['memory']['dualBlock'], 22000)
        self.assertEqual(state['memory']['pc'], 0x4008a1b2)
        self.assertEqual(state['adapter']['drops'], 12)
        self.assertEqual(state['adapter']['reason'], 256)
        self.assertEqual(len(state['touch']['monitor']), 292)
        self.assertEqual(len(state['touch']['marks']), 4)
        self.assertNotIn('ageMs', state['smartCapture'])
        self.assertEqual(len(state['smartCapture']['rates']), 29)
        self.assertEqual(len(state['faults']['modules'][0]['records']), 8)
        self.assertLess(len(text.encode()) + 150, room)


if __name__ == '__main__':
    unittest.main()
