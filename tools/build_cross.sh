#!/bin/bash
# Linux 下用 MinGW-w64 交叉编译 32 位 Windows 程序（静态链接 libgcc / libstdc++）
# 用法：tools/build_cross.sh [输出目录]
#   CXX / WINDRES 可用环境变量覆盖，默认 i686-w64-mingw32-g++ / i686-w64-mingw32-windres
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/dist}"
CXX="${CXX:-i686-w64-mingw32-g++}"
WINDRES="${WINDRES:-i686-w64-mingw32-windres}"
CXXFLAGS="-std=c++17 -O2 -mwindows -DWINVER=0x0601 -D_WIN32_WINNT=0x0601 -static -static-libgcc -static-libstdc++ -s"
LIBS="-lws2_32 -liphlpapi -lwindowscodecs -lwinmm -lgdiplus -lole32 -loleaut32 -luuid -lcomctl32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -lshlwapi -ladvapi32 -lmsimg32"
CLIENT="$ROOT/src/client/c01_core.cpp $ROOT/src/client/c02_filescreen.cpp $ROOT/src/client/c03_input_invert.cpp \
$ROOT/src/client/c04_overlay.cpp $ROOT/src/client/c05_wrath.cpp $ROOT/src/client/c06_escape_proc.cpp \
$ROOT/src/client/c07_pranks.cpp $ROOT/src/client/c08_chat_main.cpp $ROOT/src/client/c09_black_guard.cpp"
FX="$ROOT/src/fx/fx_art.cpp $ROOT/src/fx/fx_bsod.cpp $ROOT/src/fx/fx_wrath.cpp"
ICEFLOE="$ROOT/src/icefloe/s01_core.cpp $ROOT/src/icefloe/s02_net_base.cpp $ROOT/src/icefloe/s03_jy_protocol.cpp \
$ROOT/src/icefloe/s04_tcp.cpp $ROOT/src/icefloe/s05_delivery.cpp $ROOT/src/icefloe/s06_file_proc.cpp \
$ROOT/src/icefloe/s07_chat.cpp $ROOT/src/icefloe/s08_screen.cpp $ROOT/src/icefloe/s09_settings.cpp \
$ROOT/src/icefloe/s10_ui.cpp $ROOT/src/icefloe/s11_entry.cpp"
CIM2="$ROOT/src/cim2/s01_core.cpp $ROOT/src/cim2/s02_util_theme.cpp $ROOT/src/cim2/s03_client_net.cpp \
$ROOT/src/cim2/s04_fx_bridge.cpp $ROOT/src/cim2/s05_prank_escape.cpp $ROOT/src/cim2/s06_deploy_http.cpp \
$ROOT/src/cim2/s07_file.cpp $ROOT/src/cim2/s08_screen_main.cpp $ROOT/src/cim2/s09_tutorial_proc.cpp"

mkdir -p "$OUT/icefloe" "$OUT/cim2"

echo "[1/4] IceFloe client ..."
$WINDRES "$ROOT/IceFloe/res_client.rc" -O coff -o "$OUT/icefloe/client_res.o"
$CXX $CXXFLAGS -DICEFLOE_CLIENT $CLIENT $FX -I"$ROOT" -I"$ROOT/IceFloe" \
     "$OUT/icefloe/client_res.o" -o "$OUT/icefloe/IceFloeClient.exe" $LIBS

echo "[2/4] IceFloe server ..."
# 资源脚本引用刚编出的客户端（不能继续用 res_server.rc 里的 build/...，
# 那是 build.bat 的输出位置，交叉编译时会把旧客户端嵌进服务端）。
cat > "$OUT/icefloe/embed_server.rc" <<EOF
#include <windows.h>
1 24 "$(cygpath -m "$ROOT/IceFloe/server.manifest")"
1 ICON "$(cygpath -m "$ROOT/IceFloe/icefloe.ico")"
ICEFLOECLIENT RCDATA "IceFloeClient.exe"
EOF
$WINDRES "$OUT/icefloe/embed_server.rc" -O coff -o "$OUT/icefloe/server_res.o"
rm -f "$OUT/icefloe/embed_server.rc"
$CXX $CXXFLAGS $ICEFLOE $FX -I"$ROOT" -I"$ROOT/IceFloe" \
     "$OUT/icefloe/server_res.o" -o "$OUT/icefloe/IceFloeServer.exe" $LIBS

echo "[3/4] CIM2 client ..."
$WINDRES "$ROOT/CIM2/res_client.rc" -O coff -o "$OUT/cim2/client_res.o"
$CXX $CXXFLAGS -DCIM2_CLIENT $CLIENT $FX -I"$ROOT" -I"$ROOT/CIM2" \
     "$OUT/cim2/client_res.o" -o "$OUT/cim2/CIM2Client.exe" $LIBS

echo "[4/4] CIM2 server ..."
cat > "$OUT/cim2/embed_server.rc" <<EOF
#include <windows.h>
1 24 "$(cygpath -m "$ROOT/CIM2/server.manifest")"
1 ICON "$(cygpath -m "$ROOT/CIM2/cim2.ico")"
CIM2CLIENT RCDATA "CIM2Client.exe"
EOF
$WINDRES "$OUT/cim2/embed_server.rc" -O coff -o "$OUT/cim2/server_res.o"
rm -f "$OUT/cim2/embed_server.rc"
$CXX $CXXFLAGS $CIM2 $FX -I"$ROOT" -I"$ROOT/CIM2" \
     "$OUT/cim2/server_res.o" -o "$OUT/cim2/CIM2Server.exe" $LIBS

echo "Build OK: $OUT"
ls -la "$OUT/icefloe" "$OUT/cim2"
