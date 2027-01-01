"""Drive the actual Touch GAP/GATT transitions with timed controller callbacks."""
import unittest

from tests.test_phone_tx import build_and_run, FW, OUT


class Coexistence(unittest.TestCase):
    def test_touch_update_boot_memory(self):
        """Exercise the Touch startup branches with a constrained transfer buffer."""
        OUT.mkdir(parents=True, exist_ok=True)
        sketch = (FW / 'audobd.ino').read_text(encoding='utf-8')
        phone = (FW / 'phone.cpp').read_text(encoding='utf-8')
        update = (FW / 'update.cpp').read_text(encoding='utf-8')
        source = OUT / 'touch_update_boot.cpp'
        source.write_text('\n'.join([
            r'''
#include <cstdint>
#include <cstdlib>
#include <memory>
#define AUDOBD_TOUCH 1
bool mode=true,allowBuffer=true,allowRadio=true,restarting=false;
bool updateMode(){return mode;}
unsigned graphs=0,radio=0,calibration=0;
void viewsBegin(){graphs++;}
struct {uint32_t getFreeHeap(){return 32000;}} ESP;
struct {void println(const char*){} void printf(const char*,unsigned){}} Serial;
struct {void begin(){}} store;
struct {bool begin(){radio++;return allowRadio;}} carLink;
struct LiveReadings{};LiveReadings *live=nullptr;
uint32_t bootID=0,heard=0;
void panelBegin(){} void screensBegin(){} void clipBegin(){} void touchUiBegin(){}
int touchUiCal(){return 1;} int touchUiHoldMs(){return 500;}
void panelTouchCal(int,int){calibration++;}
void phoneLockBegin(){} uint32_t spoolBegin(){return 1;}
void restartSoon(){restarting=true;} void updateCancel(){restartSoon();}
uint32_t millis(){return 1;}
int sum=0;
void mbedtls_sha256_init(int*){}
void *line_=nullptr;
std::unique_ptr<uint8_t[]> block;
void *xStreamBufferCreate(size_t,int){return allowBuffer?&sum:nullptr;}
''',
            update[update.index('constexpr size_t BLOCK='):update.index('constexpr uint32_t PATIENCE')],
            update[update.index('bool updateBegin()'):update.index('const char *updateStart(')],
            phone[phone.index('bool fastLink()'):phone.index('class ServerCB')],
            phone[phone.index('void phoneCaptureBegin()'):phone.index('// How far an update')],
            'void start(){',
            sketch[sketch.index('  store.begin();'):sketch.index('  previewBegin();')],
            ' phoneCaptureBegin();\n}',
            r'''
int main(){
 allowBuffer=false;start();
 if(!restarting||block||graphs||live||radio||calibration!=1)return 1;
 restarting=false;allowBuffer=true;allowRadio=false;start();
 if(!restarting||graphs||live||radio!=1)return 2;
 restarting=false;allowRadio=true;start();
 if(restarting||!block||!line_||live||graphs||radio!=2||calibration!=3)return 3;
 mode=false;start();
 if(graphs!=1||!live)return 4;
 delete live;
}
''',
        ]), encoding='utf-8')
        done = build_and_run(self, source, 'touch_update_boot')
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_phone_and_adapter(self):
        OUT.mkdir(parents=True, exist_ok=True)
        phone = (FW / 'phone.cpp').read_text(encoding='utf-8')
        link = (FW / 'link.cpp').read_text(encoding='utf-8')

        def part(text, start, end):
            at = text.index(start)
            return text[at:text.index(end, at)]

        code = [
            '#include "ble_fixture.h"',
            part(phone, 'enum OfferState', 'std::atomic<bool> streamReady'),
            part(phone, 'std::mutex offerLock', 'const cJSON *get('),
            part(phone, 'bool phoneHold(', 'void phoneSecurityEvent('),
            part(phone, 'void phoneOffered(', 'bool phoneStreamReady('),
            part(link, 'constexpr uint16_t APP_ID', 'class SecurityCB'),
            part(link, 'bool waitAnswer(', '// The adapter\'s own announcement'),
            part(link, 'void onNotify(const uint8_t *data, size_t len) {', '// Called for EVERY GAP'),
            '#include "ble_scenarios.h"',
        ]
        source = OUT / 'ble_coexistence.cpp'
        source.write_text('\n'.join(code), encoding='utf-8')
        done = build_and_run(self, source, 'ble_coexistence')
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn("dual BLE: PASS", done.stdout)
