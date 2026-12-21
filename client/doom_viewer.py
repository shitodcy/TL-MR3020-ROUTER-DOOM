#!/usr/bin/env python3
"""
Native 320x200 RGB565 DOOM Viewer for TL-MR3020 v1 (DOOM-OS)
Connects to router TCP port 6666, displays crisp 960x720 (4:3) pixel-art window,
and sends real KeyPress/KeyRelease events back to the router.
"""

import socket
import sys
import threading
import time
import tkinter as tk
import numpy as np
from PIL import Image, ImageTk

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.10.254"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 6666
W, H = 320, 200
WIN_W, WIN_H = 960, 720  # True 4:3 CRT aspect ratio

# Doom keycodes from doomkeys.h
KEYMAP = {
    "Up": 0xAD,
    "w": 0xAD,
    "W": 0xAD,
    "Down": 0xAF,
    "s": 0xAF,
    "S": 0xAF,
    "Left": 0xAC,
    "Right": 0xAE,
    "a": 0xA0,  # Strafe Left
    "A": 0xA0,
    "d": 0xA1,  # Strafe Right
    "D": 0xA1,
    "Control_L": 0xA3,  # Fire
    "Control_R": 0xA3,
    "f": 0xA3,
    "F": 0xA3,
    "z": 0xA3,
    "Z": 0xA3,
    "space": 0xA2,  # Use / Open Door
    "e": 0xA2,
    "E": 0xA2,
    "Shift_L": 0xB6,  # Run
    "Shift_R": 0xB6,
    "Return": 13,
    "Escape": 27,
    "Tab": 9,
    "BackSpace": 0x7F,
    "minus": 0x2D,
    "equal": 0x3D,
}
for ch in "1234567890ynYN":
    KEYMAP[ch] = ord(ch.lower())


def recv_exact(sock, n):
    buf = bytearray(n)
    mv = memoryview(buf)
    got = 0
    while got < n:
        r = sock.recv_into(mv[got:], n - got)
        if r == 0:
            raise EOFError("Router closed connection")
        got += r
    return bytes(buf)


class DoomViewer:
    def __init__(self, host, port):
        self.host = host
        self.port = port
        self.sock = None
        self.running = True
        self.latest_rgb = None
        self.lock = threading.Lock()
        self.pressed_keys = set()
        self.frame_count = 0
        self.fps = 0.0
        self.last_fps_t = time.time()

        self.root = tk.Tk()
        self.root.title(f"DOOM on TL-MR3020 v1 ({host}:{port}) — Connecting...")
        self.root.configure(bg="black")
        self.root.resizable(True, True)

        self.label = tk.Label(self.root, bg="black", bd=0)
        self.label.pack(fill=tk.BOTH, expand=True)

        self.root.bind("<KeyPress>", self.on_key_down)
        self.root.bind("<KeyRelease>", self.on_key_up)
        self.root.protocol("WM_DELETE_WINDOW", self.on_close)

        # Start black placeholder
        blank = Image.new("RGB", (WIN_W, WIN_H), (0, 0, 0))
        self.tk_img = ImageTk.PhotoImage(blank)
        self.label.configure(image=self.tk_img)

        self.net_thread = threading.Thread(target=self.net_loop, daemon=True)
        self.net_thread.start()
        self.ui_tick()

    def send_key(self, pressed, keycode):
        s = self.sock
        if s is not None:
            try:
                s.sendall(bytes([1 if pressed else 0, keycode & 0xFF]))
            except OSError:
                pass

    def on_key_down(self, event):
        code = KEYMAP.get(event.keysym)
        if code is not None and code not in self.pressed_keys:
            self.pressed_keys.add(code)
            self.send_key(1, code)

    def on_key_up(self, event):
        code = KEYMAP.get(event.keysym)
        if code is not None and code in self.pressed_keys:
            self.pressed_keys.discard(code)
            self.send_key(0, code)

    def net_loop(self):
        frame_bytes = W * H * 2
        while self.running:
            try:
                s = socket.create_connection((self.host, self.port), timeout=5)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                self.sock = s
                while self.running:
                    hdr = recv_exact(s, 4)
                    if hdr != b"DMFB":
                        raise ValueError(f"Bad frame magic: {hdr!r}")
                    raw = recv_exact(s, frame_bytes)
                    # Fast vectorized RGB565_LE -> RGB888
                    arr = np.frombuffer(raw, dtype="<u2").reshape((H, W))
                    r = ((arr >> 11) & 0x1F) << 3
                    g = ((arr >> 5) & 0x3F) << 2
                    b = (arr & 0x1F) << 3
                    rgb = np.stack((r, g, b), axis=-1).astype(np.uint8)
                    with self.lock:
                        self.latest_rgb = rgb
                        self.frame_count += 1
            except Exception:
                if self.sock:
                    try:
                        self.sock.close()
                    except OSError:
                        pass
                    self.sock = None
                time.sleep(0.5)

    def ui_tick(self):
        if not self.running:
            return
        rgb = None
        with self.lock:
            if self.latest_rgb is not None:
                rgb = self.latest_rgb
                self.latest_rgb = None

        now = time.time()
        dt = now - self.last_fps_t
        if dt >= 1.0:
            self.fps = self.frame_count / dt
            self.frame_count = 0
            self.last_fps_t = now
            status = f"{self.fps:.1f} FPS" if self.sock else "Reconnecting..."
            self.root.title(
                f"DOOM on TL-MR3020 v1 (320x200 Native) — {status} | WASD/Arrows, Ctrl/F=Fire, Space/E=Use"
            )

        if rgb is not None:
            tw = max(320, self.label.winfo_width())
            th = max(200, self.label.winfo_height())
            if tw < 50 or th < 50:
                tw, th = WIN_W, WIN_H
            img = Image.fromarray(rgb, mode="RGB").resize((tw, th), Image.NEAREST)
            self.tk_img = ImageTk.PhotoImage(img)
            self.label.configure(image=self.tk_img)

        self.root.after(12, self.ui_tick)

    def on_close(self):
        self.running = False
        if self.sock:
            try:
                self.sock.close()
            except OSError:
                pass
        self.root.destroy()

    def run(self):
        self.root.mainloop()


if __name__ == "__main__":
    DoomViewer(HOST, PORT).run()
