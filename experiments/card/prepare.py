"""Assemble a card-only experimental sketch outside the default build."""
import hashlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = ROOT/'build/card-sketch/audobd'
SKETCH = ROOT/'firmware/audobd'


def assemble():
    files = {}
    for p in SKETCH.iterdir():
        if p.suffix not in {'.ino', '.cpp', '.h', '.inc', '.csv'}:
            continue
        if p.is_symlink() or not p.is_file() or 'secret' in p.name or p.name == 'update_key.h':
            raise ValueError(f'Unexpected sketch input: {p.name}')
        files[p.name] = p.read_text(encoding='utf-8')
    files['phone.cpp'] = (HERE/'standalone.cpp').read_text(encoding='utf-8')
    files['suite_format.h'] = (ROOT/'suite/gauge/suite_format.h').read_text(encoding='utf-8')
    for name in ('card_log.h', 'card_storage.cpp', 'card_view.inc', 'card.h'):
        files[name] = (HERE/name).read_text(encoding='utf-8')

    def replace(file, old, new):
        if files[file].count(old) != 1:
            raise ValueError(f'Review changed card integration in {file}: {old[:40]}')
        files[file] = files[file].replace(old, new)

    ui = 'touch_ui.cpp'
    replace(ui, '#include "touch_ui.h"', '#include "touch_ui.h"\n#include "card.h"')
    replace(ui, 'V_CX_CONFIRM,VIEWS', 'V_CX_CONFIRM,V_CARD,VIEWS')
    replace(ui, '"Confirm CX"};', '"Confirm CX","Card logging"};')
    replace(ui, 'A_CX_CONFIRM};', 'A_CX_CONFIRM,A_CARD_ON,A_CARD_OFF};')
    replace(ui, '#include "touch_adapter.inc"', '#include "touch_adapter.inc"\n#include "card_view.inc"')
    replace(ui, 'case V_CX:cx::setup();', 'case V_CARD:cardView();break;case V_CX:cx::setup();')
    replace(ui, 'void act(uint8_t a,uint8_t arg){', '''void act(uint8_t a,uint8_t arg){
 if ((a==A_CARD_ON || a==A_CARD_OFF) && view==V_CARD) {
  if (const char *reason=cx::blocked()) {say(reason);return;}
  if (a==A_CARD_ON && cardState()==CardState::Off) cardEnable();
  if (a==A_CARD_OFF && (cardState()==CardState::Ready || cardState()==CardState::Recording)) cardFinish();
  return;
 }''')
    replace(ui, '}const bool phone=phoneConnected();', '}')
    replace(ui, '{"Phone",phone?"Connected":"Not connected",uint8_t(phone?1:0)}',
            '{"Card",cardStatus(),0}')
    detail = 'touch_views.inc'
    replace(detail, 'const bool phone=phoneConnected();', 'zone(0,36,320,48,A_VIEW,V_CARD);')
    replace(detail, '{"Phone",phone?"Connected":"Not connected",phone?(phoneStreamReady()?"Recording ready":"Open the app to record"):"Optional for live readings",uint8_t(phone?1:0)}',
            '{"Card logging",cardStatus(),"Tap for experimental microSD settings",0}')
    replace('touch_monitor.inc', 'else if(live()){flag(mx-14,5,27,P->mute);zone(mx-22,0,44,38,A_MARK);}',
            'else if(live()){cardIcon(mx);}')
    source = hashlib.sha256()
    for name, text in sorted(files.items()):
        source.update((name+'\0'+text+'\0').encode('utf-8'))
    files['release_stamp.h'] = (
        '#define AUDOBD_RELEASE_VERSION "experimental-card"\n'
        '#define AUDOBD_RELEASE_DESIGN "standalone"\n'
        f'#define AUDOBD_FIRMWARE_SOURCE "sha256:{source.hexdigest()}"\n')
    return files


if __name__ == '__main__':
    contents = assemble()
    if OUT.resolve() != OUT:
        raise SystemExit('Refusing redirected sketch directory')
    OUT.mkdir(parents=True, exist_ok=True)
    for previous in OUT.iterdir():
        if previous.is_symlink() or not previous.is_file() or previous.name not in contents:
            raise SystemExit('Unexpected generated file. Inspect build/card-sketch before repeating.')
    for name, text in contents.items():
        (OUT/name).write_text(text, encoding='utf-8')
    print('Prepared experimental microSD build. No USB, phone link or OTA.')
