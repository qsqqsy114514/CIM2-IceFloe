# IceFloe / CIM2 开发测试工具

本目录保存联调、实机验证时用到的脚本和小工具，**不参与正式构建，也不会被投递到学生机**。
源码仍遵循仓库根目录的署名与 MIT License 约定。

## 目录一览

| 文件 | 类型 | 用途 |
| --- | --- | --- |
| `fake_server.py` | Python 3 | 模拟服务端（TCP 6600）：收 `MSG_HELLO` 显示客户端自报 `本机IP`，下发 `MSG_SCREEN_START` 把学生机 JPEG 帧存到 `frames/frame_<ip>.jpg`；通过 `cmd.txt` 注入 ESC、发 `MSG_ESCAPE` / `MSG_BYE`。 |
| `udp_diag_logger.py` | Python 3 | UDP 诊断日志接收器（默认 `:9999`），把临时埋点的 `sendto` 文本带时间戳落盘并打印。 |
| `send_jy_blackscreen.py` | Python 3 | 单播极域黑屏包（CMD 0x06，借 `jy_attack/actions/sysctl.py` 组包），用于触发教师黑屏来验证客户端「黑屏窗口化 + ESC 切换」。 |
| `win/end_black_screen.cpp` | C++ (Win32) | 在学生机上销毁测试用黑屏窗口（`HiddenMenuAdded` 走 `WM_SYSCOMMAND 0xFF00`，否则投递 ESC）。 |
| `win/restart_jy_student.cpp` | C++ (Win32) | 结束并重新拉起极域学生端，清理测试现场。 |
| `win/send_escape.cpp` | C++ (Win32) | 对前台窗口 `SendInput` 发送 N 次 ESC（本机直接验证用）。 |
| `win/build.bat` | 批处理 | 用 32 位 MinGW（`C:\mingw32\bin\g++.exe`，不存在则用 PATH 中的 `g++`）把上面三个工具编译到 `win/bin/`。 |

运行产物（`frames/`、`cmd.txt`、`diag.log`、`win/bin/`）已写进 `.gitignore`，不会污染仓库。

## 典型用法

### 1. 验证客户端上报真实 IP / 远程取帧

```bash
# 宿主机（需先把客户端内嵌的 RCDCFG 指向本机 6600，或让正式服务端临时不占端口）
python tools/test/fake_server.py
# 观察输出：
#   [client] host='DESKTOP-XXXX' ip=192.168.75.128 peer=('192.168.75.128', 50064)
#   [frame] 192.168.75.128 #1 19xxx bytes -> tools/test/frames/frame_192.168.75.128.jpg
```

`cmd.txt` 支持的行：

```text
esc [ip]                      注入 ESC 按下 + 抬起（MSG_INPUT，EV_KEY_DOWN/UP + VK_ESCAPE）
escape <action> [ip]          发送 MSG_ESCAPE，动作编号见 IceFloe/protocol.h 的 EscapeAction
screen <iv> <q> <maxw> [ip]   重发 MSG_SCREEN_START
bye [ip]                      发 MSG_BYE（客户端收到后彻底退出，避免投递时 exe 被占用）
stop                          给所有客户端发 MSG_BYE 并结束模拟服务端
```

`[ip]` 省略时对所有已连接客户端生效。每次修改 `cmd.txt` 内容（含同样内容重写）会执行其中全部非空行。

### 2. 验证教师黑屏 → 自动窗口化 → ESC 切换

```bash
# 1) 宿主机起模拟服务端取帧
python tools/test/fake_server.py
# 2) 触发学生机黑屏（local_timer 默认开启）
python tools/test/send_jy_blackscreen.py 192.168.75.128 192.168.75.129 --timeout 120
# 3) 看 frames/*.jpg：黑屏应先是普通窗口（带标题栏、桌面可见）
# 4) 写 cmd.txt 注入 ESC：
#    echo esc > tools/test/cmd.txt      # 全屏置顶
#    echo esc > tools/test/cmd.txt      # 切回窗口化
# 5) 清理现场：投递并运行 win/bin/end_black_screen.exe，或用 win/bin/restart_jy_student.exe 重启极域
```

### 3. 临时诊断日志

需要在客户端/服务端临时打 UDP 诊断点时，往 `g_host:9999` 发文本，宿主机运行：

```bash
python tools/test/udp_diag_logger.py --port 9999 --out diag.log
```

正式代码中不要保留诊断 `sendto`；验证完后剥离。

## 编译 Windows 小工具

```bat
cd tools\test\win
build.bat
```

或手动：

```bash
/c/mingw32/bin/g++.exe -O2 -mwindows -static end_black_screen.cpp -o bin/end_black_screen.exe
/c/mingw32/bin/g++.exe -O2 -mwindows -static restart_jy_student.cpp -o bin/restart_jy_student.exe
/c/mingw32/bin/g++.exe -O2 -mwindows -static send_escape.cpp -o bin/send_escape.exe
```

## 对应验证过的功能/提交

- 客户端 `GetSysInfo()` 上报真实 IP（`getsockname`）：用 `fake_server.py` 的 `[client] ... ip=` 行验证。
- 客户端 `src/client/c09_black_guard.cpp` 黑屏窗口化 + ESC 切换：`fake_server.py` 帧 + `esc` + `send_jy_blackscreen.py` / `end_black_screen` / `restart_jy_student`（提交 `13d0f3d`）。
- 注意：`fake_server.py` 的帧回调按**当前协议**校验 12 字节 `MsgHeader`，协议改动时同步更新文件顶部的常量。

## 注意事项

- `send_jy_blackscreen.py` 依赖本机极域逆向工具 `jy_attack`（默认 `D:\极域系列\极域逆向\01_工具与套件\极域控制台`），可通过 `--jy-dir` 或环境变量 `JY_ATTACK_DIR` 改路径。
- VMware 的 `vmrun captureScreen` 需要 guest 账号密码，无法使用时用 `fake_server.py` 取 JPEG 帧观察学生机画面。
- 测试结束后务必用 `end_black_screen` / `restart_jy_student` 清理学生机黑屏，并删除临时的内嵌了 6600 回连地址的客户端副本。
