#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================================
#  IceFloe 浮冰 · 集体控制 —— 开发测试工具
#  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
#  MIT License
# ============================================================================
"""
udp_diag_logger.py —— 通用 UDP 诊断日志接收器

客户端排查时可临时在代码里把诊断字符串 UDP 发到本机固定端口
（例如 c09_black_guard.cpp 验证黑屏接管/ESC 钩子时用的 :9999），
本脚本负责落盘并实时打印，带毫秒时间戳和对端 IP。

用法:
    python udp_diag_logger.py
    python udp_diag_logger.py --port 9999 --out diag.log
"""

import argparse
import os
import socket
import sys
from datetime import datetime


def main():
    ap = argparse.ArgumentParser(description="UDP 诊断日志监听器")
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=9999)
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "diag.log"))
    args = ap.parse_args()

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((args.host, args.port))
    print(f"udp_diag_logger listening {args.host}:{args.port} -> {args.out}", flush=True)
    with open(args.out, "a", encoding="utf-8") as f:
        while True:
            data, addr = s.recvfrom(4096)
            ts = datetime.now().strftime("%H:%M:%S.%f")[:-3]
            text = data.decode("utf-8", "replace").strip()
            line = f"{ts} {addr[0]}:{addr[1]} {text}"
            print(line, flush=True)
            f.write(line + "\n")
            f.flush()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        pass
