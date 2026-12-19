@echo off
setlocal
rem CIM2 build script (32-bit MinGW-w64, C:\mingw32)
set "MINGW=C:\mingw32\bin"
set "PATH=%MINGW%;%PATH%"
set "GPP=%MINGW%\g++.exe"
set "WINDRES=%MINGW%\windres.exe"
set "SRC=%~dp0"
set "OUT=%~dp0build"
set "GCCDIR=C:\mingw32\lib\gcc\i686-w64-mingw32\16.2.0"
set "CRT2=C:\mingw32\i686-w64-mingw32\lib\crt2.o"
set "PFX=%SRC%vendor\prankfx\src"
set "PFOBJ=%PFX%\core\common.cpp %PFX%\core\config.cpp %PFX%\core\font57.cpp %PFX%\desktop\desk.cpp %PFX%\desktop\iconfx.cpp %PFX%\fake\fakewin.cpp %PFX%\overlay\overlay.cpp %PFX%\post\magfx.cpp %PFX%\app\scenes.cpp %PFX%\app\director.cpp"

if not exist "%OUT%" mkdir "%OUT%"

echo [1/4] Compiling client resources ...
"%WINDRES%" "%SRC%res_client.rc" -O coff -o "%OUT%\client_res.o"
if errorlevel 1 goto fail

echo [2/4] Building client (shared source: src_pkg\Shared\client.cpp) ...
"%GPP%" -std=c++17 -O2 -Wall -mwindows -nostartfiles "%CRT2%" "%GCCDIR%\crtbegin.o" "%SRC%..\Shared\client.cpp" "%SRC%vendor\prankfx_bridge.cpp" %PFOBJ% -I"%SRC%." -I"%PFX%" "%OUT%\client_res.o" -o "%OUT%\CIM2Client.exe" -lws2_32 -lgdiplus -lole32 -loleaut32 -luuid -lcomctl32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -lshlwapi -ladvapi32 -lmsimg32 -static "%GCCDIR%\crtend.o"
if errorlevel 1 goto fail

echo [3/4] Compiling server resources (embeds CIM2Client.exe) ...
"%WINDRES%" "%SRC%res_server.rc" -O coff -o "%OUT%\server_res.o"
if errorlevel 1 goto fail

echo [4/4] Building server (GUI) ...
"%GPP%" -std=c++17 -O2 -Wall -mwindows -nostartfiles "%CRT2%" "%GCCDIR%\crtbegin.o" "%SRC%server.cpp" "%OUT%\server_res.o" -o "%OUT%\CIM2Server.exe" -lws2_32 -lgdiplus -lole32 -loleaut32 -luuid -lcomctl32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -lshlwapi -ladvapi32 -lmsimg32 -static "%GCCDIR%\crtend.o"
if errorlevel 1 goto fail

echo.
echo Build OK: %OUT%
echo   CIM2Server.exe [port]   (default 6600)
echo   CIM2Client.exe [server-ip] [port]
exit /b 0

:fail
echo.
echo Build FAILED
exit /b 1
