@echo off
setlocal
cd /d "%~dp0native"
if not defined ZIG set "ZIG=%LOCALAPPDATA%\Temp\PulseCompiler0141\ziglang\zig.exe"
if not exist "%ZIG%" set "ZIG=zig"
"%ZIG%" rc /fo pulse.res pulse.rc || exit /b 1
"%ZIG%" cc -std=c17 -O2 -Wall -Wextra -s -Wl,--subsystem,console test.c pulse.res -luser32 -lgdi32 -lcomctl32 -lshlwapi -luxtheme -lntdll -lpsapi -ladvapi32 -lshell32 -ldxgi -ldxguid -lpdh -ldwmapi -o ..\PulseTest.exe

if errorlevel 1 exit /b 1
cd ..
PulseTest.exe %*
