@echo off
cd /d "%~dp0"
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /platform:x64 /out:Test.exe /resource:..\vendor\AMDFamily17.bin,AMDFamily17.bin Ryzen.cs Sensors.cs Test.cs && Test.exe


