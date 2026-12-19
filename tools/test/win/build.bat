@echo off
rem IceFloe / CIM2 开发测试小工具构建脚本（32 位 MinGW）
setlocal
cd /d "%~dp0"
if not exist bin mkdir bin
set GXX=g++
if exist C:\mingw32\bin\g++.exe set GXX=C:\mingw32\bin\g++.exe
for %%F in (end_black_screen restart_jy_student send_escape) do (
    "%GXX%" -O2 -mwindows -static "%%F.cpp" -o "bin\%%F.exe" || goto :fail
    echo built bin\%%F.exe
)
exit /b 0
:fail
echo build failed
exit /b 1
