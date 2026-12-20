@echo off
cd /d "%~dp0"
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /out:Pulse.exe /r:System.Windows.Forms.dll /r:System.Drawing.dll /resource:..\vendor\AMDFamily17.bin,AMDFamily17.bin Ryzen.cs Sensors.cs Pulse.cs


