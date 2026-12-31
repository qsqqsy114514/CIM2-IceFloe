#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================================
#  IceFloe 浮冰 · 集体控制 —— 开发测试工具
#  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
#  MIT License
# ============================================================================
"""
send_jy_blackscreen.py —— 给指定学生机单播极域「黑屏」测试包（CMD 0x06）

用于验证客户端 c09_black_guard.cpp 的「教师黑屏自动窗口化 + ESC 切换」：
本脚本只负责触发黑屏；画面验证用 fake_server.py 取 JPEG 帧，或直接看学生机。
测试结束请用 win/end_black_screen 销毁黑屏窗口，或用 win/restart_jy_student 重启极域。

依赖：本机存在极域逆向控制台 jy_attack（默认 D:\\极域系列\\极域逆向\\01_工具与套件\\极域控制台，
可用 --jy-dir 或环境变量 JY_ATTACK_DIR 指定），仅借用其中的 actions.sysctl 组包。

用法:
    python send_jy_blackscreen.py 192.168.75.128 192.168.75.129
    python send_jy_blackscreen.py 192.168.75.128 --timeout 120 --text "ESC 切换测试"
"""

import argparse
import os
import socket
import sys
import time


def main():
    ap = argparse.ArgumentParser(description="单播发送极域黑屏测试包")
    ap.add_argument("targets", nargs="+", help="学生机 IP")
    ap.add_argument("--jy-dir", default=os.environ.get("JY_ATTACK_DIR", r"D:\极域系列\极域逆向\01_工具与套件\极域控制台"))
    ap.add_argument("--timeout", type=int, default=120, help="黑屏超时秒（本地计时）")
    ap.add_argument("--lock-input", action="store_true", help="同时锁定学生键鼠（默认不锁）")
    ap.add_argument("--no-local-timer", action="store_true",
                    help="禁用学生端本地计时（默认启用本地计时，到期自动解除）")
    ap.add_argument("--text", default="ESC 切换测试", help="黑屏上显示的文字（空串表示不显示）")
    ap.add_argument("--count", type=int, default=2, help="每个目标发送次数")
    ap.add_argument("--udp-port", type=int, default=4988, help="极域 UDP 端口")
    args = ap.parse_args()

    if not os.path.isdir(args.jy_dir):
        print(f"找不到 jy_attack 目录: {args.jy_dir}（用 --jy-dir 指定）", file=sys.stderr)
        return 1
    sys.path.insert(0, args.jy_dir)
    try:
        from actions import sysctl
    except Exception as e:  # noqa: BLE001
        print(f"导入 actions.sysctl 失败: {e}", file=sys.stderr)
        return 1

    pkt = sysctl.blackscreen(
        lock_input=args.lock_input,
        timeout=args.timeout,
        text=args.text or None,
        local_timer=not args.no_local_timer,
    )

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        for ip in args.targets:
            for i in range(max(1, args.count)):
                s.sendto(pkt, (ip, args.udp_port))
                if i + 1 < args.count:
                    time.sleep(0.08)
            print(f"sent blackscreen ({len(pkt)} bytes) -> {ip}:{args.udp_port} x{args.count}")
    finally:
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
