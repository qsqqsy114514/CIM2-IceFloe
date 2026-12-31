@echo off
setlocal
rem IceFloe build script (32-bit MinGW-w64, C:\mingw32)
rem 多文件结构：
rem   ..\src\client  = CIM2 / IceFloe 共用客户端
rem   ..\src\fx      = 自研视觉特效引擎（真终端 / 假蓝屏 / 上帝之鞭）
rem   ..\src\icefloe = 浮冰服务端
set "MINGW=C:\mingw32\bin"
set "PATH=%MINGW%;%PATH%"
set "GPP=%MINGW%\g++.exe"
set "WINDRES=%MINGW%\windres.exe"
set "SRC=%~dp0"
set "ROOT=%SRC%.."
set "OUT=%SRC%build"
set "GCCDIR=C:\mingw32\lib\gcc\i686-w64-mingw32\16.2.0"
set "CRT2=C:\mingw32\i686-w64-mingw32\lib\crt2.o"

set "CLIENT_SRCS=%ROOT%\src\client\c01_core.cpp %ROOT%\src\client\c02_filescreen.cpp %ROOT%\src\client\c03_input_invert.cpp %ROOT%\src\client\c04_overlay.cpp %ROOT%\src\client\c05_wrath.cpp %ROOT%\src\client\c06_escape_proc.cpp %ROOT%\src\client\c07_pranks.cpp %ROOT%\src\client\c08_chat_main.cpp %ROOT%\src\client\c09_black_guard.cpp"
set "FX_SRCS=%ROOT%\src\fx\fx_art.cpp %ROOT%\src\fx\fx_bsod.cpp %ROOT%\src\fx\fx_wrath.cpp"
set "ICEFLOE_SRCS=%ROOT%\src\icefloe\s01_core.cpp %ROOT%\src\icefloe\s02_net_base.cpp %ROOT%\src\icefloe\s03_jy_protocol.cpp %ROOT%\src\icefloe\s04_tcp.cpp %ROOT%\src\icefloe\s05_delivery.cpp %ROOT%\src\icefloe\s06_file_proc.cpp %ROOT%\src\icefloe\s07_chat.cpp %ROOT%\src\icefloe\s08_screen.cpp %ROOT%\src\icefloe\s09_settings.cpp %ROOT%\src\icefloe\s10_ui.cpp %ROOT%\src\icefloe\s11_entry.cpp"
set "LIBS=-lws2_32 -liphlpapi -lwindowscodecs -lwinmm -lgdiplus -lole32 -loleaut32 -luuid -lcomctl32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -lshlwapi -ladvapi32 -lmsimg32 -static -static-libgcc -static-libstdc++"

if not exist "%OUT%" mkdir "%OUT%"

echo [1/4] Compiling client resources ...
"%WINDRES%" "%SRC%res_client.rc" -O coff -o "%OUT%\client_res.o"
if errorlevel 1 goto fail

echo [2/4] Building client (src\client + src\fx) ...
"%GPP%" -std=c++17 -O2 -Wall -DICEFLOE_CLIENT -mwindows -nostartfiles "%CRT2%" "%GCCDIR%\crtbegin.o" %CLIENT_SRCS% %FX_SRCS% -I"%ROOT%" -I"%SRC%." "%OUT%\client_res.o" -o "%OUT%\IceFloeClient.exe" %LIBS% "%GCCDIR%\crtend.o"
if errorlevel 1 goto fail

echo [3/4] Compiling server resources ...
"%WINDRES%" "%SRC%res_server.rc" -O coff -o "%OUT%\server_res.o"
if errorlevel 1 goto fail

echo [4/4] Building server (src\icefloe + src\fx) ...
"%GPP%" -std=c++17 -O2 -Wall -mwindows -nostartfiles "%CRT2%" "%GCCDIR%\crtbegin.o" %ICEFLOE_SRCS% %FX_SRCS% -I"%ROOT%" -I"%SRC%." "%OUT%\server_res.o" -o "%OUT%\IceFloeServer.exe" %LIBS% "%GCCDIR%\crtend.o"
if errorlevel 1 goto fail

echo.
echo Build OK: %OUT%
echo   IceFloeServer.exe [port]
echo   IceFloeClient.exe [server-ip] [port]
exit /b 0

:fail
echo.
echo Build FAILED
exit /b 1
