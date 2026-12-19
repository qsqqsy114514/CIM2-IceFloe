#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================================
#  IceFloe 浮冰 · 集体控制 —— 开发测试工具
#  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
#  本源码以 MIT License 发布（见仓库根目录/LICENSE 文件）。
#
#  仅用于本地联调 / 实机验证，不参与正式构建，也不随客户端投递。
# ============================================================================
"""
fake_server.py —— 模拟 IceFloe / CIM2 服务端（TCP 6600）

用途：
  - 不启动正式服务端，单独观察学生机上的客户端行为；
  - 收 MSG_HELLO 看主机名与客户端自报的「本机IP」；
  - 下发 MSG_SCREEN_START 让客户端回传 JPEG 帧，存到 frames/frame_<ip>.jpg；
  - 通过向 cmd.txt 写命令，给学生机注入按键（MSG_INPUT）、发脱控动作
    （MSG_ESCAPE）或断开（MSG_BYE）。

使用：
    python fake_server.py
    python fake_server.py --port 6600 --interval 200 --quality 50 --maxw 1280

cmd.txt 支持的命令（每改一次文件内容执行一次其中的所有非空行）：
    esc [ip]                  注入 ESC 按下+抬起（测试黑屏窗口 全屏置顶<->窗口化 切换）
    escape <action> [ip]      发送 MSG_ESCAPE，action 见 protocol.h EscapeAction
    screen <iv> <q> <maxw> [ip]  重发 MSG_SCREEN_START
    bye [ip]                  发 MSG_BYE（客户端会退出进程）
    stop                      给所有客户端发 MSG_BYE 并结束模拟服务端

[ip] 省略时发给所有已连接客户端；填 IP 时按客户端自报 IP 或 TCP 对端 IP 匹配。
"""

import argparse
import os
import re
import socket
import struct
import sys
import threading
import time
from datetime import datetime

# ---- 与 IceFloe/protocol.h、CIM2/protocol.h 保持一致 ----
MAGIC = 0x324D4943  # 'CIM2'
MSG_HELLO = 1
MSG_SCREEN_START = 30
MSG_SCREEN_STOP = 31
MSG_SCREEN_FRAME = 32
MSG_INPUT = 40
MSG_ESCAPE = 71
MSG_BYE = 90

EV_KEY_DOWN = 7
EV_KEY_UP = 8
VK_ESCAPE = 0x1B
SCAN_ESCAPE = 0x01


def log(msg):
    print(f"{datetime.now().strftime('%H:%M:%S.%f')[:-3]} {msg}", flush=True)


def pack_msg(msg_type, payload=b""):
    # struct MsgHeader { uint32 magic; uint32 length; uint8 type; uint8 reserved[3]; }
    return struct.pack("<IIB3x", MAGIC, len(payload), msg_type) + payload


def pack_u32(v):
    return struct.pack("<I", v & 0xFFFFFFFF)


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return bytes(buf)


def make_input_key(key_type, vk, scan=0, extra=0):
    # [u8 type][u16 a=vk][u16 b=scan][u32 extra]
    return pack_msg(MSG_INPUT, struct.pack("<BHH I".replace(" ", ""), key_type, vk, scan, extra))


class Client:
    def __init__(self, sock, peer):
        self.sock = sock
        self.peer = peer
        self.real_ip = ""
        self.hostname = ""
        self.name = peer[0]
        self.send_lock = threading.Lock()
        self.alive = True
        self.frames = 0
        self.last_logged_size = -1

    def send(self, data):
        with self.send_lock:
            try:
                self.sock.sendall(data)
                return True
            except OSError:
                self.alive = False
                return False

    def send_msg(self, msg_type, payload=b""):
        return self.send(pack_msg(msg_type, payload))

    def matches(self, ip):
        if not ip:
            return True
        return ip == self.real_ip or ip == self.peer[0]

    def close(self, bye=False):
        if bye:
            self.send_msg(MSG_BYE)
            time.sleep(0.05)
        self.alive = False
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass


class FakeServer:
    def __init__(self, args):
        self.args = args
        self.clients = []
        self.lock = threading.Lock()
        self.stop_event = threading.Event()
        self.frames_dir = args.frames
        os.makedirs(self.frames_dir, exist_ok=True)
        self.cmd_path = args.cmd
        self._last_cmd_sig = None

    # ---- 连接处理 ----
    def handle_client(self, sock, peer):
        c = Client(sock, peer)
        sock.settimeout(None)
        with self.lock:
            self.clients.append(c)
        log(f"[connect] {peer[0]}:{peer[1]}")

        # 连上就请求屏幕流，便于观察学生机画面
        self.send_screen_start(c, self.args.interval, self.args.quality, self.args.maxw)

        try:
            while c.alive and not self.stop_event.is_set():
                hdr = recv_exact(sock, 12)
                if hdr is None:
                    break
                magic, length, mtype = struct.unpack("<IIB3x", hdr)
                if magic != MAGIC or length > 64 * 1024 * 1024:
                    log(f"[warn] {c.name} 非法帧头 magic=0x{magic:08x} len={length}")
                    break
                payload = recv_exact(sock, length) if length else b""
                if payload is None:
                    break
                self.on_message(c, mtype, payload)
        except OSError:
            pass
        finally:
            c.alive = False
            with self.lock:
                if c in self.clients:
                    self.clients.remove(c)
            try:
                sock.close()
            except OSError:
                pass
            log(f"[disconnect] {c.name} ({c.peer[0]}:{c.peer[1]})")

    def on_message(self, c, mtype, payload):
        if mtype == MSG_HELLO:
            text = payload.decode("utf-8", "replace")
            lines = text.split("\n", 1)
            host = lines[0].strip() if lines else ""
            sysinfo = lines[1] if len(lines) > 1 else ""
            m = re.search(r"本机IP:\s*([0-9]{1,3}(?:\.[0-9]{1,3}){3})", sysinfo)
            real_ip = m.group(1) if m else ""
            if real_ip:
                c.real_ip = real_ip
                c.name = real_ip
            c.hostname = host
            log(f"[client] host={host!r} ip={real_ip or '(未上报)'} peer={c.peer} "
                f"sysinfo={sysinfo.replace(chr(10), ' | ')[:180]}")
        elif mtype == MSG_SCREEN_FRAME:
            c.frames += 1
            path = os.path.join(self.frames_dir, f"frame_{c.name}.jpg")
            tmp = path + ".tmp"
            try:
                with open(tmp, "wb") as f:
                    f.write(payload)
                os.replace(tmp, path)
            except OSError as e:
                log(f"[frame] 写文件失败 {path}: {e}")
                return
            if c.last_logged_size < 0 or c.frames % 50 == 0:
                c.last_logged_size = len(payload)
                log(f"[frame] {c.name} #{c.frames} {len(payload)} bytes -> {path}")
        elif mtype == 99:  # MSG_ERROR
            log(f"[error] {c.name}: {payload.decode('utf-8', 'replace')}")
        # 其它消息（文件/进程/聊天等）按需扩展

    # ---- 主动下发 ----
    def send_screen_start(self, c, interval, quality, maxw):
        c.send_msg(MSG_SCREEN_START, struct.pack("<III", interval, quality, maxw))

    def targets(self, ip):
        with self.lock:
            return [c for c in self.clients if c.matches(ip)]

    def cmd_esc(self, ip=""):
        targets = self.targets(ip)
        if not targets:
            log(f"[cmd] esc {ip}: 没有匹配的客户端")
            return
        for c in targets:
            c.send(make_input_key(EV_KEY_DOWN, VK_ESCAPE, SCAN_ESCAPE))
            time.sleep(0.05)
            c.send(make_input_key(EV_KEY_UP, VK_ESCAPE, SCAN_ESCAPE))
            log(f"[cmd] esc -> {c.name}")

    def cmd_escape(self, action, ip=""):
        targets = self.targets(ip)
        for c in targets:
            c.send_msg(MSG_ESCAPE, bytes([action & 0xFF]))
            log(f"[cmd] escape({action}) -> {c.name}")

    def cmd_screen(self, iv, q, mw, ip=""):
        for c in self.targets(ip):
            self.send_screen_start(c, iv, q, mw)
            log(f"[cmd] screen({iv},{q},{mw}) -> {c.name}")

    def cmd_bye(self, ip=""):
        for c in self.targets(ip):
            log(f"[cmd] bye -> {c.name}")
            c.close(bye=True)

    # ---- cmd.txt 轮询 ----
    def watch_cmd(self):
        while not self.stop_event.is_set():
            try:
                if os.path.exists(self.cmd_path):
                    st = os.stat(self.cmd_path)
                    with open(self.cmd_path, "r", encoding="utf-8", errors="replace") as f:
                        text = f.read()
                    sig = (st.st_mtime_ns, st.st_size, text)
                    if text.strip() and sig != self._last_cmd_sig:
                        self._last_cmd_sig = sig
                        self.run_cmd_text(text)
            except OSError:
                pass
            time.sleep(0.25)

    def run_cmd_text(self, text):
        for raw in text.splitlines():
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split()
            op = parts[0].lower()
            try:
                if op == "esc":
                    self.cmd_esc(parts[1] if len(parts) > 1 else "")
                elif op == "escape":
                    self.cmd_escape(int(parts[1], 0), parts[2] if len(parts) > 2 else "")
                elif op == "screen":
                    ip = parts[4] if len(parts) > 4 else ""
                    self.cmd_screen(int(parts[1]), int(parts[2]), int(parts[3]), ip)
                elif op == "bye":
                    self.cmd_bye(parts[1] if len(parts) > 1 else "")
                elif op == "stop":
                    log("[cmd] stop")
                    self.shutdown()
                else:
                    log(f"[cmd] 未知命令: {line}")
            except (ValueError, IndexError) as e:
                log(f"[cmd] 解析失败 {line!r}: {e}")

    def shutdown(self):
        self.stop_event.set()
        with self.lock:
            clients = list(self.clients)
        for c in clients:
            c.close(bye=True)

    # ---- 主循环 ----
    def run(self):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind((self.args.host, self.args.port))
        srv.listen(16)
        srv.settimeout(0.5)
        log(f"fake_server listening {self.args.host}:{self.args.port} "
            f"frames={self.frames_dir} cmd={self.cmd_path}")
        threading.Thread(target=self.watch_cmd, daemon=True).start()
        try:
            while not self.stop_event.is_set():
                try:
                    sock, peer = srv.accept()
                except socket.timeout:
                    continue
                threading.Thread(target=self.handle_client, args=(sock, peer), daemon=True).start()
        except KeyboardInterrupt:
            log("Ctrl+C")
        finally:
            self.shutdown()
            try:
                srv.close()
            except OSError:
                pass


def main():
    base = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="IceFloe 模拟服务端（开发测试用）")
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=6600)
    ap.add_argument("--frames", default=os.path.join(base, "frames"),
                    help="JPEG 帧输出目录（默认 ./frames）")
    ap.add_argument("--cmd", default=os.path.join(base, "cmd.txt"),
                    help="命令文件路径（默认 ./cmd.txt）")
    ap.add_argument("--interval", type=int, default=200, help="屏幕帧间隔 ms")
    ap.add_argument("--quality", type=int, default=50, help="JPEG 质量 10-95")
    ap.add_argument("--maxw", type=int, default=1280, help="最大宽度 px")
    args = ap.parse_args()
    try:
        FakeServer(args).run()
    except OSError as e:
        log(f"启动失败: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
