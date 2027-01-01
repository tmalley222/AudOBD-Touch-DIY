import shutil,subprocess,unittest
from tests.run_native import VCVARS,FW,OUT,ROOT
class BootDiagnosticsTest(unittest.TestCase):
 def test_on_this_computer(self):
  if not shutil.which('clang++'):self.skipTest('clang++ unavailable')
  OUT.mkdir(parents=True,exist_ok=True);binary=OUT/'boot_diag'
  build=subprocess.run(['clang++','-std=c++17','-fsanitize=address,undefined','-I',str(ROOT/'tests/native/boot_stubs'),'-I',str(FW),
   str(ROOT/'tests/native/test_boot_diag.cpp'),str(FW/'boot_diag.cpp'),'-o',str(binary)],capture_output=True,text=True)
  self.assertEqual(build.returncode,0,build.stderr)
  result=subprocess.run([str(binary)],capture_output=True,text=True)
  self.assertEqual(result.returncode,0,result.stdout+result.stderr)
 def test_retained_warm_reset_history(self):
  if not VCVARS.exists():self.skipTest('MSVC unavailable')
  OUT.mkdir(parents=True,exist_ok=True)
  script=OUT/'_boot_diag.bat';binary=OUT/'boot_diag.exe'
  script.write_text(f'@echo off\ncall "{VCVARS}" >nul 2>&1\ncl /nologo /std:c++17 /EHsc /W4 /WX /I "{ROOT / "tests/native/boot_stubs"}" /I "{FW}" "{ROOT / "tests/native/test_boot_diag.cpp"}" "{FW / "boot_diag.cpp"}" /Fe:"{binary}" /Fo:"{OUT.as_posix()}/"\nif errorlevel 1 exit /b 1\n"{binary}"\n')
  result=subprocess.run(['cmd','/c',str(script)],cwd=ROOT,capture_output=True,text=True)
  self.assertEqual(result.returncode,0,result.stdout+result.stderr)
