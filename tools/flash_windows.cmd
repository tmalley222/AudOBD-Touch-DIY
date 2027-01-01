@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\WindowsPowerShell\v1.0"
set "mode="
if not "%~2"=="" goto usage
if "%~1"=="--build-only" set "mode=--build-only"
if "%~1"=="--windows-app" set "mode=--windows-app"
if not "%~1"=="" if not defined mode goto usage
if /i not "%PROCESSOR_ARCHITECTURE%"=="AMD64" goto arch
cd /d "%~dp0" || goto unpack
if /i "%~nx0"=="flash_windows.cmd" cd ..
if not exist "tools\flasher.py" goto unpack
if not exist "firmware\audobd\audobd.ino" goto unpack
if not defined LOCALAPPDATA goto failed
echo AudOBD Flasher for Windows
echo Leave the display unplugged while Flasher builds AudOBD Touch.
set "base=%LOCALAPPDATA%\AudOBD"
set "sha=51ce1061f62891598a63d3adefd55d4e6381ac82f2d2dbc7fe352511789831da"
set "runtime=%base%\python-%sha:~0,16%"
if exist "%runtime%\python.exe" goto ready
echo Downloading Python 3.12 for this account...
set "stage=%base%\setup-%RANDOM%-%RANDOM%"
mkdir "%stage%" || goto failed
set "archive=%stage%\runtime.tar.gz"
"%SystemRoot%\System32\curl.exe" -q --proto "=https" --proto-redir "=https" -fLsS --retry 3 --connect-timeout 20 --max-time 600 -o "%archive%" "https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.12.16%%2B20261215-x86_64-pc-windows-msvc-install_only_stripped.tar.gz" || goto download
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "if ((Get-FileHash -Algorithm SHA256 -LiteralPath $env:archive -ErrorAction Stop).Hash -ne $env:sha) { exit 1 }" || goto download
"%SystemRoot%\System32\tar.exe" -xf "%archive%" -C "%stage%" || goto download
"%stage%\python\python.exe" -IB -c "import tomllib" || goto download
if not exist "%runtime%" move "%stage%\python" "%runtime%" >nul
if not exist "%runtime%\python.exe" goto download
rmdir /s /q "%stage%"
:ready
set "PATH=%runtime%;%PATH%"
"%runtime%\python.exe" -IB -X utf8 "tools\flasher.py" %mode%
if not "%errorlevel%"=="0" goto failed
if not defined mode pause
exit /b 0

:usage
echo Usage: AudOBD-Flasher.cmd [--build-only]
exit /b 2
:arch
echo Use Windows 11 on an Intel or AMD 64-bit PC.
goto failed
:unpack
echo Use Extract All, then open AudOBD-Flasher.cmd inside the extracted folder.
goto failed
:download
echo The Python download or verification failed. Check your connection and disk space.
rmdir /s /q "%stage%"
:failed
echo Setup stopped. See docs\troubleshooting.md for help.
if not defined mode pause
exit /b 1
