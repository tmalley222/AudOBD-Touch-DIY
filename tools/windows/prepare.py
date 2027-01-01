"""Stage Windows installer inputs on the Mac alongside the checked source archive."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import hashlib

root = Path(__file__).resolve().parents[2]
dest, art = (Path(p).resolve() for p in sys.argv[1:])
if hashlib.sha256(art.read_bytes()).hexdigest() != '524855d83c4ae5d63f4e9728df476a91c6595de77eb457a002583d4feb4da015':
    raise SystemExit("Use the published fit.webp")
dest.mkdir(parents=True, exist_ok=False)
subprocess.run([sys.executable, "-B", "tools/check.py", "--history", "--source-zip", dest/"Touch.zip"],
               cwd=root, check=True)
with tempfile.TemporaryDirectory() as tmp:
    iconset = Path(tmp)/'Gauge.iconset'
    subprocess.run(['xcrun','swift',root/'tools/mac/Icon.swift',iconset],check=True)
    sizes = [16,32,64,128,256]
    images = [(iconset/('icon_32x32' + '@2x.png' if s == 64 else f'icon_{s}x{s}.png')).read_bytes() for s in sizes]
    offset = 6 + len(images)*16
    with (dest/'Gauge.ico').open('wb') as out:
        out.write(struct.pack('<3H',0,1,len(images)))
        for s,b in zip(sizes,images):
            out.write(struct.pack('<4B2H2I',s%256,s%256,0,0,1,32,len(b),offset))
            offset += len(b)
        out.write(b''.join(images))
subprocess.run(['sips','-s','format','png',art,'--out',dest/'Display.png'],check=True)
license_text = (root/'LICENSE').read_text()
rtf = license_text.replace('\\','\\\\').replace('{','\\{').replace('}','\\}').replace('\n','\\par\n')
(dest/'License.rtf').write_text(r'{\rtf1\ansi\deff0{\fonttbl{\f0 Segoe UI;}}\fs18 '+rtf+'}',encoding='ascii')
shutil.copyfile(root/'tests/windows/WindowTests.cs',dest/'WindowTests.cs')
for n in ('Flasher.cs','Setup.wxs','build.cmd'):
    src=root/'tools/windows'/n
    if n.endswith('.cmd'):
        (dest/n).write_text(src.read_text(),newline='\r\n')
    else:
        shutil.copyfile(src,dest/n)
