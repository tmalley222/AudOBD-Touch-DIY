@echo off
setlocal
if not exist "Touch.zip" exit /b 1
if not exist "Gauge.ico" exit /b 1
if not exist "Display.png" exit /b 1
if not exist "wix\candle.exe" exit /b 1
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /debug- /codepage:65001 /win32icon:Gauge.ico /resource:Touch.zip,Touch.zip /resource:Display.png,Display.png /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll /reference:System.Web.Extensions.dll /out:AudOBDFlasher.exe Flasher.cs || exit /b 1
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:exe /platform:x64 /reference:AudOBDFlasher.exe /out:WindowTests.exe WindowTests.cs || exit /b 1
WindowTests.exe || exit /b 1
wix\candle.exe -nologo -arch x64 Setup.wxs || exit /b 1
wix\light.exe -nologo -spdb -ext WixUIExtension -ext WixUtilExtension -out AudOBD-Flasher-Windows-x64.msi Setup.wixobj || exit /b 1
