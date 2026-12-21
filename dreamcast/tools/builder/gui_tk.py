#!/usr/bin/env python3
"""KLANG!, the builder's window (phases BLD and BUI) for Windows, Linux, and macOS with a Tk-enabled Python: the same
screens (the main menu, multiplayer and settings wheels; the format, build, update, menu music and disc art panels), states and words as the macOS app's (builder/mac/BuildDisc.swift and KlangArt.swift), drawn on a Tk canvas.
Tkinter only (it comes with Python on Windows, python.org's macOS builds and Linux's python3-tk).

    gui_tk.py [IMAGE]            # the window; the check and the build run in this process (build_disc), its maps in workers

With Pillow (and Tk 8.6) the shapes are drawn smooth: supersampled, with alpha, as images on the canvas (tk_raster.py), and on Windows the
window is DPI-aware and drawn at the screen's scale; KLANG_NO_SMOOTH=1 draws as below. Where Tk falls short of the AppKit window (it has
no transparency, blur or gradient, the canvas no antialiasing): glows are stacked strokes, gradients
are bands, the glass lobes round the orb and the swirls are outlines, and an image cannot be dropped on the window (choose
it, or name it on the command line). Lettering: Orbitron and Exo 2 (SIL Open Font License 1.1, builder/fonts with their
OFL.txt), registered for this process only; Tk's own faces where that fails.
"""

import json
import math
import os
import shutil
import signal
import tempfile
import queue
import subprocess
import sys
import threading
import time
from pathlib import Path

import tkinter as tk
from tkinter import filedialog, messagebox
from tkinter import font as tkfont

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_disc  # noqa: E402
import gdtex  # noqa: E402
import klang_update  # noqa: E402
try:
    import tk_raster  # noqa: E402  (smooth drawing: Pillow)
except Exception:  # (no Pillow: the canvas draws as before)
    tk_raster = None

W, H = 800, 600
AUDIO = [("Audio", "*.mp3 *.m4a *.aac *.wav *.ogg *.flac *.aif *.aiff"), ("Any file", "*")]
PICTURES = [("Pictures", "*.png *.jpg *.jpeg"), ("Any file", "*")]
WHEELS, PANELS = ("home", "menu", "settings"), ("format", "update", "music", "art")
OVERLAYS = ("notice", "updating")     # (the update notification and its steps, over the menu's back)
FORMATS = [("CDI", "GDEMU · CD-R · Flycast", "One file: a .cdi"), ("GDI", "GDEMU · ODEs · emulators", "A folder: disc.gdi")]

# ---------- the palette (the macOS window's), and colours mixed as Tk cannot blend

BASE, HOT, BRIGHT = (0.91, 0.28, 0.11), (1.0, 0.50, 0.26), (1.0, 0.78, 0.60)
DEEP, DEEPER, INK = (0.38, 0.07, 0.02), (0.17, 0.03, 0.01), (0.055, 0.012, 0.004)
CREAM, DIM, GOLD, AMBER, DARK = (1.0, 0.91, 0.82), (0.82, 0.51, 0.38), (1.0, 0.86, 0.42), (1.0, 0.80, 0.25), (0.30, 0.06, 0.015)


def mix(a, b, t):
    """A over B at T (0: B, 1: A)"""
    return tuple(b[i] + (a[i] - b[i]) * t for i in range(3))


def hexed(c) -> str:
    return "#%02x%02x%02x" % tuple(max(0, min(255, round(v * 255))) for v in c)


def clock(seconds: float) -> str:
    s = round(seconds)
    return f"{s // 3600}:{s % 3600 // 60:02d}:{s % 60:02d}" if s >= 3600 else f"{s // 60}:{s % 60:02d}"


def tilde(path: str) -> str:
    home = str(Path.home())
    return "~" + path[len(home):] if path.startswith(home) else path


def size_words(n: float) -> str:
    return f"{n / 1e9:.1f} GB" if n >= 1e9 else f"{n / 1e6:.0f} MB"


# ---------- the fonts, for this process only

def register_fonts() -> None:
    folder = Path(__file__).resolve().parent / "fonts"
    if getattr(sys, "frozen", False):
        folder = Path(getattr(sys, "_MEIPASS", Path(sys.executable).parent)) / "fonts"
    files = [p for p in folder.rglob("*") if p.suffix.lower() in (".ttf", ".otf")]
    try:
        import ctypes
        if sys.platform == "win32":
            for path in files:
                ctypes.windll.gdi32.AddFontResourceExW(str(path), 0x10, 0)             # FR_PRIVATE
        elif sys.platform == "darwin":
            cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
            ct = ctypes.CDLL("/System/Library/Frameworks/CoreText.framework/CoreText")
            cf.CFURLCreateFromFileSystemRepresentation.restype = ctypes.c_void_p
            cf.CFURLCreateFromFileSystemRepresentation.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long, ctypes.c_bool]
            ct.CTFontManagerRegisterFontsForURL.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]
            for path in files:
                raw = str(path).encode()
                url = cf.CFURLCreateFromFileSystemRepresentation(None, raw, len(raw), False)
                ct.CTFontManagerRegisterFontsForURL(url, 1, None)                          # kCTFontManagerScopeProcess
        else:
            fc = ctypes.CDLL("libfontconfig.so.1")
            for path in files:
                fc.FcConfigAppFontAddFile(None, str(path).encode())
    except Exception:  # (no fonts: Tk's own faces)
        pass


class Fonts:
    def __init__(self, root, scale=1.0):
        self.scale = scale        # (the scaled canvas: sizes SCALE times larger, measuring as before: tk_raster.LogicalFont)
        families = set(tkfont.families(root))
        fallback = "Helvetica" if sys.platform == "darwin" else "Segoe UI" if sys.platform == "win32" else "DejaVu Sans"
        self.label_family = "Orbitron" if "Orbitron" in families else fallback
        self.small_family = "Exo 2" if "Exo 2" in families else fallback
        self.mono_family = "Menlo" if sys.platform == "darwin" else "Consolas" if sys.platform == "win32" else "DejaVu Sans Mono"
        self.cache = {}

    def get(self, family, size, bold):
        key = (family, round(size), bold)
        if key not in self.cache:
            if self.scale != 1.0:
                self.cache[key] = tk_raster.LogicalFont(family=family, size=-round(size * self.scale), weight="bold" if bold else "normal",
                                                        scale=self.scale)
            else:
                self.cache[key] = tkfont.Font(family=family, size=-round(size), weight="bold" if bold else "normal")
        return self.cache[key]

    def label(self, size, bold=True):
        return self.get(self.label_family, size, bold)

    def small(self, size, bold=False):
        return self.get(self.small_family, size, bold)

    def mono(self, size):
        return self.get(self.mono_family, size, False)


def fit(text: str, font, width: float, middle=False) -> str:
    if font.measure(text) <= width:
        return text
    chars = list(text)
    while len(chars) > 2:
        if middle:
            del chars[len(chars) // 2]
            t = "".join(chars[:len(chars) // 2]) + "…" + "".join(chars[len(chars) // 2:])
        else:
            chars.pop()
            t = "".join(chars) + "…"
        if font.measure(t) <= width:
            return t
    return "…"


def wrap(text: str, font, width: float, most: int) -> list:
    lines, line = [], ""
    for word in text.split():
        candidate = word if not line else line + " " + word
        if font.measure(candidate) <= width or not line:
            line = candidate
        else:
            lines.append(line)
            line = word
    if line:
        lines.append(line)
    if len(lines) > most:
        lines = lines[:most]
        lines[-1] = fit(lines[-1] + " …", font, width)
    return [fit(x, font, width) for x in lines]


# ---------- drawing on the canvas (KlangArt.swift's shapes, in Tk's terms)

def bezier(p0, p1, p2, p3, n=24):
    out = []
    for i in range(n + 1):
        t = i / n
        u = 1 - t
        out.append((u ** 3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t ** 3 * p3[0],
                    u ** 3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t ** 3 * p3[1]))
    return out


def flat(points):
    return [v for p in points for v in p]


def ribbon(c, t0, t1, r0, r1, wmax, n=60):
    outer, inner = [], []
    for i in range(n + 1):
        u = i / n
        a = math.radians(t0 + (t1 - t0) * u)
        rr = r0 + (r1 - r0) * u
        w = wmax * math.sin(math.pi * u) ** 0.9 / 2
        outer.append((c[0] + (rr + w) * math.cos(a), c[1] + (rr + w) * math.sin(a)))
        inner.append((c[0] + (rr - w) * math.cos(a), c[1] + (rr - w) * math.sin(a)))
    return outer + inner[::-1]


def chamfer(x0, y0, x1, y1, a, b):
    return [x0 + a, y0, x1 - b, y0, x1, y0 + b, x1, y1 - a, x1 - a, y1, x0 + b, y1, x0, y1 - b, x0, y0 + a]


def rounded(x0, y0, x1, y1, r):
    return [x0 + r, y0, x0 + r, y0, x1 - r, y0, x1 - r, y0, x1, y0, x1, y0 + r, x1, y0 + r, x1, y1 - r, x1, y1 - r, x1, y1,
            x1 - r, y1, x1 - r, y1, x0 + r, y1, x0 + r, y1, x0, y1, x0, y1 - r, x0, y1 - r, x0, y0 + r, x0, y0 + r, x0, y0]


class Art:
    """the canvas's painter: every call draws with TAG ("still" for a screen's unchanging parts, "live" for the rest)"""

    def __init__(self, canvas, fonts):
        self.cv = canvas
        self.f = fonts
        self.tag = "live"
        self.fade = 1.0                         # (the menu's far items: their colours mixed toward the dark behind them)
        self.steps = 1                          # (a gradient's rings, times this: smooth drawing draws more, finer ones)

    def col(self, c):
        return hexed(c if self.fade >= 1 else mix(c, (0.09, 0.02, 0.008), self.fade))

    def text(self, s, x, y, font, color=CREAM, anchor="nw", glow=False):
        if glow:
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                self.cv.create_text(x + dx, y + dy, text=s, font=font, fill=self.col(mix(HOT, INK, 0.35)), anchor=anchor, tags=self.tag)
        self.cv.create_text(x, y, text=s, font=font, fill=self.col(color), anchor=anchor, tags=self.tag)
        return font.measure(s)

    def glow_line(self, points, color, width, glow=6, behind=INK, smooth=False):
        for k in (3, 2, 1):
            self.cv.create_line(*points, fill=self.col(mix(HOT, behind, 0.12 * (4 - k))), width=width + glow * k / 3,
                                capstyle="round", joinstyle="round", smooth=smooth, tags=self.tag)
        self.cv.create_line(*points, fill=self.col(color), width=width, capstyle="round", joinstyle="round", smooth=smooth, tags=self.tag)

    def bands(self, c, r, stops, shift=(0.0, 0.0), n=28):
        """a radial gradient as N ovals, from the rim (the last stop) in to the core (the first), its centre moved by SHIFT"""
        n *= self.steps
        for i in range(n, 0, -1):
            t = i / n
            k = 0
            while k < len(stops) - 2 and stops[k + 1][0] < t:
                k += 1
            (t0, c0), (t1, c1) = stops[k], stops[k + 1]
            color = mix(c1, c0, (t - t0) / max(1e-6, t1 - t0))
            rr = r * t
            cx, cy = c[0] + shift[0] * r * (1 - t), c[1] + shift[1] * r * (1 - t)
            self.cv.create_oval(cx - rr, cy - rr, cx + rr, cy + rr, fill=self.col(color), outline="", tags=self.tag)

    # (the back: ink, the haze, the web (clear in the sphere at C, radius R), the swirls (none at 0))
    def background(self, c, r, swirl=1.0):
        self.centre = c
        self.cv.create_rectangle(0, 0, W, H, fill=hexed(INK), outline="", tags=self.tag)
        rings = 48 * self.steps
        for i in range(rings, 0, -1):
            rr = 560 * i / rings
            self.cv.create_oval(c[0] - rr, c[1] - rr, c[0] + rr, c[1] + rr, fill=hexed(self.haze(c[0] + rr, c[1], c)), outline="", tags=self.tag)
        self.mesh(c, r)
        if swirl > 0:
            self.swirls(c, swirl)

    def haze(self, x, y, c):
        """the colour of the deep haze round C at (X, Y)"""
        t = math.hypot(x - c[0], y - c[1]) / 560
        if t < 0.45:
            return mix(mix(DEEPER, DEEP, t / 0.45), INK, 0.95 + (0.8 - 0.95) * t / 0.45)
        return mix(DEEPER, INK, max(0.0, 0.8 * (1 - (t - 0.45) / 0.55)))

    MESH_CENTRE = (228, 262)     # (the web is bent about the menu's orb on every screen, so it never moves between screens)

    def mesh(self, hole, hole_r):
        """the web, clear in the sphere at HOLE (radius HOLE_R): from nothing at half its radius to whole at 1.7 times it"""
        c, cell, reach, S = self.MESH_CENTRE, 34, 900, 400
        self.hole = hole, hole_r

        def displace(x, y):
            return (x + 9 * math.sin(y * 0.0093 + x * 0.0041 + 1.3) + 4 * math.sin(y * 0.0187 - x * 0.0123 + 4.1),
                    y + 9 * math.sin(x * 0.0087 - y * 0.0037 + 2.7) + 4 * math.sin(x * 0.0171 + y * 0.0119 + 0.6))

        def warp(p):
            r = math.hypot(*p) / S
            k = 1 / math.sqrt(1 + 0.26 * r * r)
            t = 0.42 * math.exp(-(r / 1.15) ** 2)
            x, y = p[0] * k, p[1] * k
            return c[0] + x * math.cos(t) - y * math.sin(t), c[1] + x * math.sin(t) + y * math.cos(t)

        n = int(reach / cell)
        for i in range(-n, n + 1):
            for family in (0, 1):
                points = []
                v = -reach
                while v <= reach:
                    u = i * cell
                    q = warp(displace(u, v) if family == 0 else displace(v, u))
                    if -20 <= q[0] <= W + 20 and -20 <= q[1] <= H + 20:
                        points.append(q)
                    elif points:
                        self.mesh_run(points)
                        points = []
                    v += 8
                self.mesh_run(points)

    def mesh_run(self, points):
        (hx, hy), hr = self.hole
        for k in range(0, len(points) - 1, 4):
            chunk = points[k:k + 5]
            if len(chunk) < 2:
                continue
            mx, my = chunk[len(chunk) // 2]
            d = math.hypot(mx - W / 2, my - H / 2)
            fade = 1 if d < 260 else 0.6 if d > 540 else 1 - 0.4 * (d - 260) / 280
            t = (math.hypot(mx - hx, my - hy) / hr - 0.5) / 1.2     # (the hole: 0 at half the radius, 1 at 1.7 times it)
            hole = 0 if t <= 0 else 1 if t >= 1 else 0.35 * t / 0.45 if t < 0.45 else 0.35 + 0.65 * (t - 0.45) / 0.55
            if hole <= 0.01:
                continue
            self.cv.create_line(*flat(chunk), fill=hexed(mix(HOT, self.haze(mx, my, self.centre), (0.16 * fade + 0.03) * hole)),
                                width=1, tags=self.tag)

    def swirls(self, c, k=1.0):
        for shape in (ribbon(c, 135, 300, 150 * k, 236 * k, 52 * k), ribbon(c, 15, 165, 250 * k, 152 * k, 44 * k),
                      ribbon(c, 165, 250, 262 * k, 300 * k, 20 * k), ribbon(c, 300, 345, 236 * k, 280 * k, 16 * k)):
            mx, my = shape[len(shape) // 4]
            behind = self.haze(mx, my, c)
            self.cv.create_polygon(*flat(shape), fill=hexed(mix(HOT, behind, 0.07)), outline=hexed(mix(BRIGHT, behind, 0.12)),
                                   width=1, tags=self.tag)

    def title(self):
        w = self.text("KLANG!", 30, 22, self.f.label(26), CREAM, glow=True)
        self.glow_line([31, 58, 31 + w - 12, 58, 31 + w - 4, 52], HOT, 1.4, glow=4)

    # (the orb, the katanas, the lobes)
    def orb(self, c, r):
        well = 12 * self.steps
        for i in range(well, 0, -1):     # (the dark well round it)
            rr = r * (1 + 0.75 * i / well)
            self.cv.create_oval(c[0] - rr, c[1] - rr, c[0] + rr, c[1] + rr, outline="",
                                fill=hexed(mix(INK, self.haze(c[0] + rr, c[1], c), 0.55 * math.sin(math.pi * i / well))), tags=self.tag)
        for k in range(4, 0, -1):      # (the glow)
            rr = r + k * r / 30
            self.cv.create_oval(c[0] - rr, c[1] - rr, c[0] + rr, c[1] + rr, outline="", fill=hexed(mix(HOT, INK, 0.14 * (5 - k))), tags=self.tag)
        self.bands(c, r, [(0, (1.0, 0.95, 0.74)), (0.3, (1.0, 0.80, 0.44)), (0.62, (1.0, 0.55, 0.20)), (0.86, (0.80, 0.22, 0.06)),
                          (1.0, (0.33, 0.06, 0.015))], shift=(0.12, 0.12))
        shine = ribbon(c, 195, 268, r * 0.84, r * 0.86, r * 0.12, n=30)
        self.cv.create_polygon(*flat(shine), fill=hexed(mix((1, 1, 1), (0.95, 0.45, 0.16), 0.45)), outline="", smooth=True, tags=self.tag)
        self.cv.create_oval(c[0] - r * 0.50, c[1] - r * 0.74, c[0] - r * 0.43, c[1] - r * 0.69, fill=hexed(CREAM), outline="", tags=self.tag)
        for angle in (42, 138):
            self.katana(c, r * 1.45, angle)
        for t0, t1, r0, r1, w in ((-85, 35, 1.02, 1.14, 0.36), (50, 150, 1.12, 1.02, 0.32), (160, 250, 1.03, 1.10, 0.26)):
            if self.steps > 1:     # (smooth drawing: the glass slivers translucent, their edges soft: tk_raster.glass_lobe)
                self.cv.glass_lobe(c, r, t0, t1, r * r0, r * r1, r * w, tags=self.tag)
                continue
            lobe = ribbon(c, t0, t1, r * r0, r * r1, r * w, n=40)
            self.cv.create_polygon(*flat(lobe), fill="", outline=hexed(mix(BRIGHT, INK, 0.6)), width=1.2, tags=self.tag)
        self.cv.create_oval(c[0] - r, c[1] - r, c[0] + r, c[1] + r, outline=hexed(mix(BRIGHT, HOT, 0.7)), width=1.5, tags=self.tag)

    def katana(self, c, L, angle):
        a = math.radians(angle)

        def at(x, y):
            x -= L * 0.5
            return c[0] + x * math.cos(a) - y * math.sin(a), c[1] + x * math.sin(a) + y * math.cos(a)
        handle = L * 0.24
        start = handle + L * 0.025
        curve = L * 0.035
        blade = bezier((start, -L * 0.018), (L * 0.55, -L * 0.02), (L * 0.85, curve * 0.4), (L, curve * 1.6)) + \
            bezier((L, curve * 1.6), (L * 0.9, curve * 1.6 + L * 0.006), (L * 0.55, L * 0.035), (start, L * 0.018))[1:]
        grip = [(L * 0.015, -L * 0.022), (handle - L * 0.005, -L * 0.022), (handle - L * 0.005, L * 0.022), (L * 0.015, L * 0.022)]
        tsuba = [(handle + L * 0.012 * math.cos(t), L * 0.048 * math.sin(t)) for t in [i * math.pi / 8 for i in range(16)]]
        for dx, color in ((1.4, BRIGHT), (0, (0.62, 0.17, 0.05))):
            for shape in (blade, grip, tsuba):
                pts = [at(x, y) for x, y in shape]
                self.cv.create_polygon(*flat([(x + dx, y + dx) for x, y in pts]), fill=hexed(color), outline=hexed(color), tags=self.tag)
        edge = bezier((start + L * 0.02, L * 0.004), (L * 0.55, L * 0.004), (L * 0.82, curve * 0.9), (L * 0.95, curve * 1.5), 16)
        self.cv.create_line(*flat([at(x, y) for x, y in edge]), fill=hexed((0.95, 0.55, 0.25)), width=1, tags=self.tag)

    def ring(self, c, radius, fraction):
        x0, y0, x1, y1 = c[0] - radius, c[1] - radius, c[0] + radius, c[1] + radius
        self.cv.create_oval(x0, y0, x1, y1, outline=hexed(DEEPER), width=7, tags=self.tag)
        self.cv.create_oval(x0, y0, x1, y1, outline=hexed(mix(HOT, DEEPER, 0.5)), width=1, tags=self.tag)
        if fraction > 0:
            extent = -359.9 * min(1, fraction)
            self.cv.create_arc(x0, y0, x1, y1, start=90, extent=extent, style="arc", outline=hexed(mix(HOT, INK, 0.5)), width=11, tags=self.tag)
            self.cv.create_arc(x0, y0, x1, y1, start=90, extent=extent, style="arc", outline=hexed(BRIGHT), width=5, tags=self.tag)

    # (the menu's dial, sockets, bars, helpers)
    def dial(self, c, R, a0=-62, a1=62, phase=None):
        """the band the sockets sit on, from A0 to A1 degrees; with PHASE, notches on its outer edge every 6 degrees from there"""
        n = max(2, int((a1 - a0) / 2))
        ts = [a0 + (a1 - a0) * i / n for i in range(n + 1)]
        outer = [(c[0] + (R + 30) * math.cos(math.radians(t)), c[1] + (R + 30) * math.sin(math.radians(t))) for t in ts]
        inner = [(c[0] + (R - 30) * math.cos(math.radians(t)), c[1] + (R - 30) * math.sin(math.radians(t))) for t in reversed(ts)]
        self.cv.create_polygon(*flat(outer + inner), fill=hexed(mix((0.10, 0.02, 0.006), INK, 0.55)), outline="", tags=self.tag)
        if phase is not None:
            t = a0 + (phase - a0) % 6
            while t < a1:
                r = math.radians(t)
                self.cv.create_line(c[0] + (R + 22) * math.cos(r), c[1] + (R + 22) * math.sin(r), c[0] + (R + 29) * math.cos(r),
                                    c[1] + (R + 29) * math.sin(r), fill=hexed(mix(HOT, INK, 0.25)), tags=self.tag)
                t += 6
        for edge in (outer, inner):
            self.cv.create_line(*flat(edge), fill=hexed(mix(HOT, INK, 0.4)), width=1, tags=self.tag)

    def socket(self, p, r, c, lit):
        self.bands(p, r, [(0, (1, 0.9, 0.6) if lit else BRIGHT), (0.5, BRIGHT if lit else HOT), (1, HOT if lit else BASE)],
                   shift=(-0.4, -0.5), n=10)
        a = math.atan2(c[1] - p[1], c[0] - p[0])
        bc = (p[0] + r * 0.07 * math.cos(a), p[1] + r * 0.07 * math.sin(a))
        self.bands(bc, r * 0.76, [(0, (0.75, 0.30, 0.10) if lit else INK), (0.6, (0.40, 0.09, 0.02) if lit else DEEPER),
                                  (1, (0.62, 0.20, 0.06) if lit else (0.40, 0.09, 0.02))], shift=(0.2, 0.2), n=8)
        ic, ir = (p[0] + r * 0.22 * math.cos(a), p[1] + r * 0.22 * math.sin(a)), r * 0.34
        self.cv.create_oval(ic[0] - ir, ic[1] - ir, ic[0] + ir, ic[1] + ir, outline=self.col(CREAM if lit else HOT), width=1.6, tags=self.tag)
        self.cv.create_oval(p[0] - r, p[1] - r, p[0] + r, p[1] + r, outline=self.col(mix(CREAM, HOT, 0.7)), width=1, tags=self.tag)

    def bar(self, name, value, p, x0, x1, lit, enabled, value_color, k=1.0, thumb=None):
        """an option's bar and its trace, K its scale about the socket P"""
        h = 32 * k
        y0 = p[1] - h / 2 + 6 * k
        y1 = y0 + h
        trace = HOT if enabled else mix(HOT, INK, 0.5)
        self.cv.create_line(p[0] + 18 * k, p[1] - 22 * k, x0 - 10 * k, y0 - 9 * k, x0 + 92 * k, y0 - 9 * k, x0 + 100 * k, y0 - 3 * k,
                            fill=self.col(mix(trace, INK, 0.6)), tags=self.tag)
        self.cv.create_line(x0 - 10 * k, y0 - 9 * k, x0 - 10 * k, y1 - 8 * k, fill=self.col(mix(trace, INK, 0.6)), tags=self.tag)
        if lit:
            self.cv.create_polygon(*rounded(x0 - 3, y0 - 3, x1 + 3, y1 + 3, 7), smooth=True, fill=self.col(mix(BASE, INK, 0.45)), outline="", tags=self.tag)
        fill = (1, 0.64, 0.32) if lit else (0.33, 0.08, 0.025) if enabled else (0.16, 0.035, 0.012)
        self.cv.create_polygon(*rounded(x0, y0, x1, y1, 5 * k), smooth=True, fill=self.col(fill),
                               outline=self.col(CREAM if lit else mix(HOT, INK, 0.75 if enabled else 0.35)), width=1.3, tags=self.tag)
        self.cv.create_line(x0 + 6, y0 + 3 * k, x1 - 6, y0 + 3 * k, fill=self.col(mix((1, 1, 1), fill, 0.35 if lit else 0.12)), tags=self.tag)
        color = DARK if lit else CREAM if enabled else mix(DIM, INK, 0.5)
        lf = self.f.label(17 * k)
        w = self.text(name, x0 + 14 * k, (y0 + y1) / 2, lf, color, anchor="w", glow=enabled and not lit)
        right = x1 - 14 * k
        if thumb is not None and self.fade > 0.5:     # (a picture at the bar's right end: the disc art's cover, small; Tk cannot fade it)
            tx, ty = x1 - 6 * k - 26, (y0 + y1) / 2 - 13
            self.cv.create_image(tx, ty, image=thumb, anchor="nw", tags=self.tag)
            self.cv.create_rectangle(tx - 1, ty - 1, tx + 26, ty + 26, outline=self.col(DARK if lit else CREAM), tags=self.tag)
            right = tx - 8
        if value:
            vf = self.f.small(13 * k)
            shown = fit(value, vf, right - x0 - w - 30 * k, middle="/" in value)
            self.text(shown, right, (y0 + y1) / 2, vf, DARK if lit else (value_color or DIM), anchor="e")
        return x0, y0, x1, y1

    def face_button(self, letter, word, c, r=16, enabled=True):
        self.bands(c, r, [(0, (1, 0.62, 0.32) if enabled else (0.45, 0.14, 0.05)), (0.6, BASE if enabled else DEEP),
                          (1, (0.55, 0.12, 0.03) if enabled else DEEPER)], shift=(-0.2, -0.3), n=8)
        self.cv.create_oval(c[0] - r, c[1] - r, c[0] + r, c[1] + r, outline=hexed(BRIGHT if enabled else mix(HOT, INK, 0.4)), width=1.6, tags=self.tag)
        self.text(letter, c[0], c[1], self.f.label(17), CREAM if enabled else mix(DIM, INK, 0.6), anchor="center")
        w = self.text(word, c[0] + r + 11, c[1], self.f.label(15, bold=False), CREAM if enabled else mix(DIM, INK, 0.6), anchor="w")
        return c[0] - r - 4, c[1] - r - 4, c[0] + r + 15 + w + 8, c[1] + r + 4

    def helpers(self, a, b, b_enabled):
        wf = self.f.label(15, bold=False)
        bx = min(566 + 16 + 11 + wf.measure(a) + 34, W - 28 - wf.measure(b) - 11 - 13)
        ax = min(566, bx - 34 - wf.measure(a) - 11 - 16)
        arc = bezier((ax + 14, 500), (ax + 84, 470), (740, 455), (W + 10, 470))
        self.cv.create_line(*flat(arc), fill=hexed(mix(HOT, INK, 0.25)), tags=self.tag)
        return self.face_button("A", a, (ax, 514)), self.face_button("B", b, (bx, 514), r=13, enabled=b_enabled)

    # (panels, orbs on cords, keys)
    def plate(self, x0, y0, x1, y1, cut=18, lit=False, rivets=True):
        for k in (3, 2, 1):
            self.cv.create_polygon(*chamfer(x0 - k * 2, y0 - k * 2, x1 + k * 2, y1 + k * 2, cut + k, 7 + k), outline="",
                                   fill=hexed(mix(BASE, INK, (0.30 if lit else 0.18) / k)), tags=self.tag)
        self.cv.create_polygon(*chamfer(x0, y0, x1, y1, cut, 7), fill=hexed((0.69, 0.21, 0.07) if lit else (0.35, 0.085, 0.028)),
                               outline=hexed(BRIGHT if lit else HOT), width=1.6, tags=self.tag)
        self.cv.create_polygon(*chamfer(x0 + 7, y0 + 7, x1 - 7, y1 - 7, max(4, cut - 5), 4),
                               fill=hexed((0.35, 0.085, 0.028) if lit else (0.14, 0.03, 0.008)), outline=hexed(mix(HOT, INK, 0.55)), tags=self.tag)
        self.cv.create_line(x0 + cut + 2, y0 + 2.5, x1 - 9, y0 + 2.5, fill=hexed(mix(BRIGHT, HOT, 0.45)), tags=self.tag)
        if rivets and y1 - y0 > 40:
            for x in (x0 + 4, x1 - 4):
                self.bands((x, (y0 + y1) / 2), 3.2, [(0, BRIGHT), (0.5, BASE), (1, DEEPER)], shift=(-0.35, -0.4), n=4)

    def frame(self, x0, y0, x1, y1, cut=22, t=16):
        """a heavy frame: a bevelled band T thick round a sunken face, slots cut in the band, rivets at its sides"""
        for k in (3, 2, 1):
            self.cv.create_polygon(*chamfer(x0 - k * 2, y0 - k * 2, x1 + k * 2, y1 + k * 2, cut + k, 9 + k), outline="",
                                   fill=hexed(mix(BASE, INK, 0.34 / k)), tags=self.tag)
        self.cv.create_polygon(*chamfer(x0, y0, x1, y1, cut, 9), fill=hexed((0.70, 0.20, 0.06)), outline=hexed(BRIGHT), width=1.8, tags=self.tag)
        self.cv.create_polygon(*chamfer(x0 + 4, y0 + 4, x1 - 4, (y0 + y1) / 2, cut - 2, 0), fill=hexed((0.80, 0.27, 0.09)), outline="",
                               tags=self.tag)     # (the band's lit upper half)
        self.cv.create_polygon(*chamfer(x0 + 4, y0 + 4, x1 - 4, y1 - 4, cut - 2, 7), fill="", outline=hexed((1, 0.70, 0.48)), width=1,
                               tags=self.tag)
        fc = max(4, cut - t * 0.55)
        self.cv.create_polygon(*chamfer(x0 + t - 3, y0 + t - 3, x1 - t + 3, y1 - t + 3, fc + 2, 6), fill="", outline=hexed((0.25, 0.05, 0.015)),
                               width=2.5, tags=self.tag)
        self.cv.create_polygon(*chamfer(x0 + t, y0 + t, x1 - t, y1 - t, fc, 5), fill=hexed((0.12, 0.027, 0.007)), outline=hexed(HOT),
                               width=1.3, tags=self.tag)
        for k in (1, 2, 3):
            i = t + 2 + k * 2
            self.cv.create_polygon(*chamfer(x0 + i, y0 + i, x1 - i, y1 - i, max(3, fc - k * 2), 4), fill="",
                                   outline=hexed(mix(HOT, (0.12, 0.027, 0.007), 0.16 / k)), width=2, tags=self.tag)
        for sx0, sy in ((x1 - 74, y0 + t / 2), (x0 + 30, y1 - t / 2)):
            self.cv.create_line(sx0 + 2.5, sy, sx0 + 31.5, sy, fill=hexed(INK), width=5, capstyle="round", tags=self.tag)
        for x in (x0 + t / 2, x1 - t / 2):
            self.bands((x, (y0 + y1) / 2), 3.6, [(0, BRIGHT), (0.5, BASE), (1, DEEPER)], shift=(-0.35, -0.4), n=4)

    def glyph(self, g, c, s, color, width=2):
        x, y = c
        if g == "back":
            self.cv.create_line(x + s * 0.25, y - s * 0.5, x - s * 0.3, y, x + s * 0.25, y + s * 0.5, fill=color, width=width, capstyle="round", joinstyle="round", tags=self.tag)
        elif g == "stop":
            self.cv.create_rectangle(x - s * 0.38, y - s * 0.38, x + s * 0.38, y + s * 0.38, fill=color, outline="", tags=self.tag)
        elif g == "check":
            self.cv.create_line(x - s * 0.45, y, x - s * 0.1, y + s * 0.35, x + s * 0.5, y - s * 0.4, fill=color, width=width, capstyle="round", joinstyle="round", tags=self.tag)
        elif g == "disc":
            self.cv.create_oval(x - s * 0.5, y - s * 0.5, x + s * 0.5, y + s * 0.5, outline=color, width=width, tags=self.tag)
            self.cv.create_oval(x - s * 0.12, y - s * 0.12, x + s * 0.12, y + s * 0.12, outline=color, width=width, tags=self.tag)
        elif g == "folder":
            self.cv.create_polygon(x - s * 0.55, y + s * 0.4, x - s * 0.55, y - s * 0.4, x - s * 0.15, y - s * 0.4, x, y - s * 0.22,
                                   x + s * 0.55, y - s * 0.22, x + s * 0.55, y + s * 0.4, fill="", outline=color, width=width, tags=self.tag)
        elif g == "note":       # (two beamed notes)
            self.cv.create_oval(x - s * 0.5, y + s * 0.18, x - s * 0.2, y + s * 0.42, outline=color, width=width, tags=self.tag)
            self.cv.create_oval(x + s * 0.12, y + s * 0.06, x + s * 0.42, y + s * 0.3, outline=color, width=width, tags=self.tag)
            self.cv.create_line(x - s * 0.2, y + s * 0.3, x - s * 0.2, y - s * 0.42, x + s * 0.42, y - s * 0.54, x + s * 0.42, y + s * 0.18,
                                fill=color, width=width, capstyle="round", joinstyle="round", tags=self.tag)
        elif g == "picture":    # (a frame with a peak and a sun)
            self.cv.create_rectangle(x - s * 0.55, y - s * 0.42, x + s * 0.55, y + s * 0.42, outline=color, width=width, tags=self.tag)
            self.cv.create_line(x - s * 0.45, y + s * 0.3, x - s * 0.1, y - s * 0.1, x + s * 0.1, y + s * 0.1, x + s * 0.25, y - s * 0.02,
                                x + s * 0.45, y + s * 0.3, fill=color, width=width, capstyle="round", joinstyle="round", tags=self.tag)
            self.cv.create_oval(x + s * 0.14, y - s * 0.3, x + s * 0.3, y - s * 0.14, outline=color, width=width, tags=self.tag)

    def orb_button(self, c, letter, word, left, enabled=True, curl=False, r=24):
        """a round button on a cord off the screen's edge, its pad button's LETTER on it and its word under it"""
        start = (c[0] + (-r if left else r), c[1])
        if left:
            path = bezier(start, (start[0] - 60, c[1]), (40, c[1] + 60), (-10, c[1] + 70))
        elif curl:
            loop = (start[0] + 34, c[1] - 26)
            path = bezier(start, (start[0] + 22, c[1]), (loop[0] + 14, loop[1] + 14), (loop[0] + 12, loop[1]), 10)
            path += [(loop[0] + 12 * math.cos(math.radians(-t)), loop[1] + 12 * math.sin(math.radians(-t))) for t in range(0, 301, 15)]
            path += bezier(path[-1], (loop[0] + 30, loop[1] + 30), (W - 30, c[1] + 30), (W + 10, c[1] + 40))
        else:
            path = bezier(start, (start[0] + 60, c[1]), (W - 40, c[1] + 60), (W + 10, c[1] + 70))
        self.glow_line(flat(path), mix(BRIGHT, INK, 0.75), 1.1, glow=3)
        self.glow_line(flat([(x, y + 2.6) for x, y in path]), mix(BRIGHT, INK, 0.35), 1.1, glow=2)
        self.bands(c, r + 6, [(0, mix(BASE, INK, 0.35)), (1, INK)], n=6)
        self.bands(c, r, [(0, BRIGHT if enabled else (0.55, 0.25, 0.15)), (0.3, HOT if enabled else DEEP), (0.75, BASE if enabled else DEEPER),
                          (1, DEEP if enabled else DEEPER)], shift=(-0.25, -0.35), n=12)
        self.cv.create_oval(c[0] - r, c[1] - r, c[0] + r, c[1] + r, outline=hexed(BRIGHT if enabled else mix(HOT, INK, 0.5)), width=1.5, tags=self.tag)
        self.text(letter, c[0], c[1], self.f.label(r * 0.95), DEEPER if enabled else mix(DEEPER, BASE, 0.6), anchor="center")
        self.text(word, c[0], c[1] + r + 8, self.f.label(12.5, bold=False), CREAM if enabled else DIM, anchor="n")
        return c[0] - r - 10, c[1] - r - 6, c[0] + r + 10, c[1] + r + 24

    def key(self, x0, y0, x1, y1, word, g=None, on=False, enabled=True):
        self.cv.create_polygon(*chamfer(x0, y0, x1, y1, 6, 3), fill=hexed((1, 0.6, 0.3) if on else (0.32, 0.08, 0.025) if enabled else (0.18, 0.045, 0.015)),
                               outline=hexed(CREAM if on else mix(HOT, INK, 0.8 if enabled else 0.35)), width=1.3, tags=self.tag)
        color = DEEPER if on else CREAM if enabled else mix(DIM, INK, 0.5)
        if g:
            self.glyph(g, (x0 + 18, (y0 + y1) / 2), 13, hexed(color), width=1.8)
        self.text(word, (x0 + x1) / 2 + (9 if g else 0), (y0 + y1) / 2, self.f.label(11.5), color, anchor="center")


    # (the disc art's screen: the glass ring with its brackets, the page dots)
    def brackets(self, c, R):
        for a in (202, 338, 22, 158):
            ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))

            def at(x, y):
                return c[0] + x * ca - y * sa, c[1] + x * sa + y * ca
            for y in (-9, 9):
                p, q = at(R + 6, y), at(R + 150, y)
                self.cv.create_line(*p, *q, fill=hexed(mix(HOT, self.haze(*q, c), 0.35)), tags=self.tag)
            for d, length in ((R + 52, 76), (R + 134, 80)):
                behind = self.haze(*at(d, 0), c)
                shell = chamfer(d - length / 2, -26, d + length / 2, 26, 6, 3)
                self.cv.create_polygon(*flat(at(shell[k], shell[k + 1]) for k in range(0, len(shell), 2)),
                                       fill=hexed(mix((0.24, 0.05, 0.015), behind, 0.8)), outline=hexed(mix(HOT, behind, 0.8)), width=1.3,
                                       tags=self.tag)
                inner = chamfer(d - length / 2 + 6, -20, d + length / 2 - 6, 20, 4, 2)
                self.cv.create_polygon(*flat(at(inner[k], inner[k + 1]) for k in range(0, len(inner), 2)),
                                       fill="", outline=hexed(mix(HOT, behind, 0.35)), width=0.8, tags=self.tag)

    def ring_well(self, c, R):
        """the dark well round the ring (under the brackets)"""
        for i in range(10, 0, -1):
            rr = R * (1 + 0.35 * i / 10)
            self.cv.create_oval(c[0] - rr, c[1] - rr, c[0] + rr, c[1] + rr, outline="",
                                fill=hexed(mix(INK, self.haze(c[0] + rr, c[1], c), 0.85 * (1 - i / 10) + 0.15)), tags=self.tag)

    def glass_ring(self, c, R):
        for k in range(5, 0, -1):      # (the glow)
            rr = R + k * 3
            self.cv.create_oval(c[0] - rr, c[1] - rr, c[0] + rr, c[1] + rr, outline="", fill=hexed(mix(HOT, INK, 0.12 * (6 - k))), tags=self.tag)
        self.cv.create_oval(c[0] - R, c[1] - R, c[0] + R, c[1] + R, outline="", fill=hexed(DEEPER), tags=self.tag)
        self.bands(c, R - 8, [(0, (0.36, 0.08, 0.02)), (0.62, (0.55, 0.14, 0.04)), (1, (0.88, 0.34, 0.13))], shift=(0.05, 0.05), n=24)
        # (the shine: under what the ring holds, as Tk cannot lay a light over it)
        x0, y0 = c[0] - R * 0.62, c[1] - R * 0.92
        self.cv.create_oval(x0, y0, x0 + R * 0.95, y0 + R * 0.5, outline="", fill=hexed(mix((1, 1, 1), (0.62, 0.18, 0.06), 0.14)),
                            tags=self.tag)
        self.cv.create_oval(c[0] - R + 8, c[1] - R + 8, c[0] + R - 8, c[1] + R - 8, outline=hexed(HOT), width=1.4, tags=self.tag)
        for k, width in ((2, 7), (1, 5)):
            self.cv.create_oval(c[0] - R, c[1] - R, c[0] + R, c[1] + R, outline=hexed(mix(HOT, INK, 0.3 * k)), width=width, tags=self.tag)
        self.cv.create_oval(c[0] - R, c[1] - R, c[0] + R, c[1] + R, outline=hexed(BRIGHT), width=3.2, tags=self.tag)
        r = R + 16
        for a0, a1 in ((196, 204), (207, 215), (218, 226), (229, 237), (240, 246), (158, 166), (169, 177)):
            # (Tk's arcs run counter-clockwise from 3 o'clock with y up: the screen's angle A is Tk's -A)
            self.cv.create_arc(c[0] - r, c[1] - r, c[0] + r, c[1] + r, start=-a1, extent=a1 - a0, style="arc", outline=hexed(mix(HOT, INK, 0.8)),
                               width=5, tags=self.tag)

    def page_dots(self, x0, y0, x1, y1, count, lit):
        self.cv.create_polygon(*chamfer(x0, y0, x1, y1, 6, 6), fill=hexed(DEEPER), outline=hexed(mix(HOT, INK, 0.85)), width=1.2, tags=self.tag)
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        for k in range(count):
            x = cx + (k - (count - 1) / 2) * 14
            s = 3.4 if k == lit else 2.6
            self.cv.create_oval(x - s, cy - s, x + s, cy + s, outline="", fill=hexed(CREAM if k == lit else mix(HOT, DEEPER, 0.6)), tags=self.tag)

    # (the build's screen: the disc being burned, the checklist's lamps)
    def disc(self, c, R, angle, rate, burn, failed, light):
        """a compact disc at a slant in lines (Tk: no transparency or blur, so its clear plastic is a colour mixed with the back
        behind it): ANGLE its turn, RATE its speed (the glints widen), BURN 0-1 orange from the rim in, FAILED dims it, LIGHT 0-1
        the finished disc's glow"""
        k, t = 0.6, 5
        inner, outer = R * 0.34, R * 0.975
        cv, tag = self.cv, self.tag

        def oval(r, dy=0, **kw):
            return cv.create_oval(c[0] - r, c[1] + dy - r * k, c[0] + r, c[1] + dy + r * k, tags=tag, **kw)

        def at(r, a):
            return c[0] + r * math.cos(a), c[1] + r * math.sin(a) * k
        back = self.haze(c[0], c[1], self.centre)
        lit = 0 if failed else burn * 0.5 + light * 0.5
        for i in range(6, 0, -1):           # (the light under it)
            rr = R * (1 + 0.45 * i / 6)
            oval(rr, t, fill=hexed(mix(HOT, self.haze(c[0] + rr, c[1], self.centre), (0.10 + 0.30 * lit) * (1 - i / 7))), outline="")
        ghost = mix(CREAM, back, 0.10)
        burnt = burn > 0.001
        edge = (0.30, 0.07, 0.02) if failed else mix(BASE, back, 0.55 + 0.4 * burn) if burnt else mix((0.45, 0.20, 0.12), back, 0.4)
        oval(R, t, fill=hexed(edge), outline=hexed(AMBER if failed else mix(BRIGHT, back, 0.55 + 0.3 * lit)), width=1.2)
        cv.create_rectangle(c[0] - R, c[1], c[0] + R, c[1] + t, fill=hexed(edge), outline="", tags=tag)
        oval(R, fill=hexed(ghost), outline="")
        front = outer - (outer - inner) * min(1.0, burn)
        hot_ring = (0.42, 0.10, 0.03) if failed else mix((1.0, 0.62, 0.30), BASE, 0.4 + 0.3 * light)
        if burnt:
            oval(outer, fill=hexed(hot_ring), outline="")
            oval(outer - (outer - front) * 0.5, fill=hexed(mix(hot_ring, BASE if not failed else DEEPER, 0.7)), outline="")
            if burn < 0.999:
                oval(front, fill=hexed(ghost), outline="")

        def under(r):
            return hot_ring if burnt and r >= front else ghost
        for f in (0.46, 0.58, 0.70, 0.82, 0.92):
            oval(R * f, outline=hexed(mix(CREAM, under(R * f), 0.20)), width=1)
        spread = min(0.9, 0.16 + abs(rate) * 0.045)
        strength = 0.05 if failed else 0.13 * math.sqrt(0.16 / spread) + 0.05
        for a0 in (angle, angle + math.pi):
            for r0, r1 in ((inner, min(front, outer)), (max(front, inner), outer)) if burnt else ((inner, outer),):
                if r1 - r0 < 1:
                    continue
                arc = [a0 - spread / 2 + spread * i / 12 for i in range(13)]
                cv.create_polygon(*flat([at(r0, a) for a in arc] + [at(r1, a) for a in reversed(arc)]), outline="",
                                  fill=hexed(mix((1, 1, 1), under((r0 + r1) / 2), strength)), tags=tag)
        for i in range(3):
            a = angle + math.pi / 2 + i * 2 * math.pi / 3
            cv.create_line(*at(inner * 1.05, a), *at(outer * 0.97, a), fill=hexed(mix(CREAM, under(R * 0.7), 0.15 if failed else 0.35)), tags=tag)
        if burnt and burn < 0.999:
            oval(front, outline=hexed(AMBER if failed else CREAM), width=2)
        oval(R, outline=hexed(mix(HOT, back, 0.7) if failed else mix(BRIGHT, CREAM, lit)), width=2)
        oval(R * 0.22, fill=hexed(DEEPER), outline=hexed(mix(BRIGHT, DEEPER, 0.85)), width=1.4)
        oval(inner, outline=hexed(mix(BRIGHT, ghost, 0.7)), width=1.2)
        oval(R * 0.09, fill=hexed(INK), outline=hexed(mix(HOT, INK, 0.8)), width=1.2)
        sx, sy = at(R * 0.155, angle + math.pi / 4)
        cv.create_oval(sx - 2.2, sy - 1.6, sx + 2.2, sy + 1.6, fill=hexed(mix(CREAM, DEEPER, 0.3 if failed else 0.75)), outline="", tags=tag)

    def lamp(self, p, state, pulse, behind):
        """a step's lamp: dark (waiting), pulsing (working), lit with a tick (done), amber with a cross (failed)"""
        x, y, r = p[0], p[1], 9
        if state == "waiting":
            self.cv.create_oval(x - r, y - r, x + r, y + r, fill=hexed(DEEPER), outline=hexed(mix(HOT, behind, 0.45)), width=1.2, tags=self.tag)
        elif state == "working":
            rr = r + 5 * pulse
            self.cv.create_oval(x - rr, y - rr, x + rr, y + rr, outline=hexed(mix(HOT, behind, 0.8 * (1 - pulse))), width=1.5, tags=self.tag)
            self.bands(p, r, [(0, CREAM), (0.5, mix(DEEP, HOT, pulse * 0.5)), (1, BASE)], shift=(-0.3, -0.3), n=6)
            self.cv.create_oval(x - r, y - r, x + r, y + r, outline=hexed(BRIGHT), width=1.2, tags=self.tag)
        elif state == "done":
            self.bands(p, r, [(0, BRIGHT), (0.5, HOT), (1, BASE)], shift=(-0.3, -0.3), n=6)
            self.cv.create_oval(x - r, y - r, x + r, y + r, outline=hexed(CREAM), width=1.2, tags=self.tag)
            self.glyph("check", p, 10, hexed(DEEPER), width=2.2)
        else:
            self.cv.create_oval(x - r, y - r, x + r, y + r, fill=hexed((0.40, 0.09, 0.02)), outline=hexed(AMBER), width=1.5, tags=self.tag)
            for dx in (-4, 4):
                self.cv.create_line(x - 4, y - dx, x + 4, y + dx, fill=hexed(AMBER), width=2, capstyle="round", tags=self.tag)

# ---------- the settings kept between runs (a chosen file's path; nothing in the build uses them yet)

def settings_path() -> Path:
    if sys.platform == "win32":
        return Path(os.environ.get("APPDATA", Path.home())) / "KLANG" / "settings.json"
    if sys.platform == "darwin":
        return Path.home() / "Library/Application Support/KLANG/settings.json"
    return Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / "klang" / "settings.json"


def load_settings() -> dict:
    try:
        return json.loads(settings_path().read_text())
    except (OSError, ValueError):
        return {}


def save_settings(settings: dict) -> None:
    try:
        settings_path().parent.mkdir(parents=True, exist_ok=True)
        settings_path().write_text(json.dumps(settings, indent=1))
    except OSError:
        pass


# ---------- the menu music: the window's own (never on the disc), played by the system's player (Tk has no sound)

class Music:
    """one looping track: Windows' MCI (winmm), macOS's afplay, or the first of ffplay / mpv / paplay found elsewhere;
    paused with the process stopped (SIGSTOP) where it is a process"""

    def __init__(self):
        self.path, self.process, self.playing, self.error, self.volume, self.mci = None, None, False, None, 0.7, False

    def command(self, path, volume):
        if sys.platform == "darwin":
            return ["afplay", "-v", f"{volume:.2f}", path]
        for name, args in (("ffplay", ["-nodisp", "-autoexit", "-loglevel", "quiet", "-loop", "0", "-volume", str(round(volume * 100))]),
                           ("mpv", ["--no-video", "--really-quiet", "--loop=inf", f"--volume={round(volume * 100)}"]),
                           ("paplay", [f"--volume={round(volume * 65536)}"])):
            if shutil.which(name):
                return [name] + args + [path]
        return None

    def mci_send(self, text):
        import ctypes
        return ctypes.windll.winmm.mciSendStringW(text, None, 0, None)

    def stop(self):
        if self.mci:
            self.mci_send("close klang")
            self.mci = False
        if self.process:
            try:
                self.process.send_signal(signal.SIGCONT) if hasattr(signal, "SIGCONT") else None
                self.process.terminate()
            except OSError:
                pass
            self.process = None
        self.playing = False

    def sync(self, path, on, volume, wanted):
        """the track PATH at VOLUME, playing when ON and WANTED (not on the build's screen)"""
        if path != self.path or (volume != self.volume and self.process is not None):
            self.stop()
            self.path, self.error = path, None
            if path and not os.path.isfile(path):
                self.error = "The file is not there any more."
        self.volume = volume
        if not path or self.error:
            return
        play = on and wanted
        if sys.platform == "win32":
            if not self.mci:
                if self.mci_send(f'open "{path}" type mpegvideo alias klang') != 0:
                    self.error = "This file can't be played here: try MP3 or WAV."
                    return
                self.mci = True
            self.mci_send(f"setaudio klang volume to {round(volume * 1000)}")
            if play and not self.playing:
                self.mci_send("play klang repeat")
            elif not play and self.playing:
                self.mci_send("pause klang")
            self.playing = play
            return
        if self.process is None or self.process.poll() is not None:     # (the loop: started again when it ends)
            if self.process is not None and self.process.returncode not in (0, None, -signal.SIGTERM):
                self.error = "This file can't be played here: try MP3, M4A or WAV."
                self.process = None
                return
            if not play:
                self.process, self.playing = None, False
                return
            command = self.command(path, volume)
            if not command:
                self.error = "No sound player found (ffplay, mpv or paplay)."
                return
            self.process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            self.playing = True
        elif play != self.playing:
            self.process.send_signal(signal.SIGCONT if play else signal.SIGSTOP)
            self.playing = play


def as_png(path) -> str:
    """the disc art as a PNG for gdtex (it reads PNG only): the file, or a JPEG converted by the system"""
    if Path(path).suffix.lower() == ".png":
        return path
    out = os.path.join(tempfile.gettempdir(), "klang-cover.png")
    if sys.platform == "darwin":
        command = ["sips", "-s", "format", "png", path, "--out", out]
    elif sys.platform == "win32":
        script = ("Add-Type -AssemblyName System.Drawing; $i = [System.Drawing.Image]::FromFile($args[0]); "
                  "$i.Save($args[1], [System.Drawing.Imaging.ImageFormat]::Png); $i.Dispose()")
        command = ["powershell", "-NoProfile", "-Command", script, path, out]
    else:
        tool = shutil.which("magick") or shutil.which("convert")
        if not tool:
            raise gdtex.CoverError("Save the picture as a PNG: this system has nothing to convert a JPEG.")
        command = [tool, path, out]
    try:
        subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        raise gdtex.CoverError(f"{os.path.basename(path)} could not be read: save it as a PNG.")
    return out


def payload_recipe() -> dict:
    try:
        return json.loads((build_disc.default_payload() / "recipe.json").read_text())
    except (OSError, ValueError):
        return {}


def version() -> str:
    """this builder's release version (YYYY.MM.DD, from its payload's recipe), or None from a checkout: a checkout never checks"""
    if not getattr(build_disc, "FROZEN", False):
        return None
    return payload_recipe().get("release") if klang_update.parse_version(payload_recipe().get("release")) else None


def release() -> str:
    """this builder's release: its version, its payload's commit, or none from a checkout"""
    if version():
        return version()
    commit = payload_recipe().get("commit", "")
    return commit[:8] if commit and getattr(build_disc, "FROZEN", False) else "from a checkout"


# ---------- the window

class Window:
    MENU_CENTRE, DIAL = (228, 262), 182
    # (the menu's dial, as the Xbox dashboard's (the user, 2026-12-21): the items are a fixed strip along an arc about the orb, SPACING degrees
    # apart, that slides so the focused item rests at 0 degrees, just right of the orb: no wrap, nothing above the first item or below the last;
    # items more than REACH places from the focus are gone, the farther ones fading as the strip slides; the slide eases as a critically damped
    # spring of STIFFNESS, within 2% of a one-item step in about 200 ms)
    SPACING, REACH, STIFFNESS = 22, 3, 29.0

    def __init__(self, root: tk.Tk, image: str = None, after_update: bool = False):
        self.root = root
        root.title("KLANG!")
        root.resizable(False, False)
        # (smooth drawing where Pillow is: shapes as supersampled images with alpha, the window at the screen's scale: tk_raster.py)
        self.smooth = bool(tk_raster and tk_raster.available(root) and not os.environ.get("KLANG_NO_SMOOTH"))
        self.scale = tk_raster.display_scale(root) if self.smooth else 1.0
        real = tk.Canvas(root, width=round(W * self.scale), height=round(H * self.scale), highlightthickness=0, bd=0, bg=hexed(INK))
        real.pack()
        self.cv = tk_raster.RasterCanvas(real, self.scale) if self.smooth else real
        self.fonts = Fonts(root, self.scale)
        self.art = Art(self.cv, self.fonts)
        self.art.steps = 3 if self.smooth else 1
        self.events = queue.Queue()
        # (what the player chose; the build; where the player is)
        self.image, self.check, self.gdi = None, ("none", None), False
        self.out = str(Path.home() / "KLANG")
        self.run, self.rows, self.reading, self.writing, self.fraction, self.seconds_left = ("idle", None), [], None, False, 0.0, None
        self.log, self.log_file, self.build, self.thread = [], None, None, None
        self.screen, self.focus, self.show_log = "home", 1, False
        self.focus_of = {"home": 1, "menu": 0, "settings": 0}     # (each wheel's focus while another screen is shown)
        self.settings, self.update_note, self.release = load_settings(), None, release()
        # (the update check and flow: an internal note)
        self.version = version()                       # (None from a checkout: no check)
        self.update_release, self.update_status, self.update_later = None, None, False
        self.update_steps, self.update_cancel, self.update_failed, self.notice_from = [], threading.Event(), None, "home"
        self.update_fraction = 0.0
        self.music, self.preview = Music(), {}
        self.targets, self.drawn_still = [], None
        self.build_highlight, self.animating, self.anim_last = None, False, 0.0
        self.disc = {"angle": 0.6, "rate": 0.5, "burn": 0.0, "light": 0.0}
        self.now = time.monotonic     # (the clock the disc and lamps move by; a harness sets it)
        self.wheel, self.spin, self.ticking, self.last_tick, self.wheel_shown, self.scrolled = 0.0, 0.0, False, 0.0, None, 0.0
        self.cv.bind("<Button-1>", self.click)
        self.cv.bind("<Motion>", self.motion)
        self.cv.bind("<MouseWheel>", lambda e: self.scroll(e.delta / 120 if sys.platform == "win32" else e.delta / 3))
        self.cv.bind("<Button-4>", lambda e: self.scroll(1))
        self.cv.bind("<Button-5>", lambda e: self.scroll(-1))
        for key, action in (("<Up>", lambda e: self.move(-1)), ("<Down>", lambda e: self.move(1)),
                            ("<Left>", lambda e: self.nudge(-1)), ("<Right>", lambda e: self.nudge(1)), ("<Return>", lambda e: self.activate("select")),
                            ("<space>", lambda e: self.activate("select")), ("a", lambda e: self.activate("select")),
                            ("<Escape>", lambda e: self.back()), ("b", lambda e: self.back()), ("<BackSpace>", lambda e: self.back())):
            root.bind(key, action)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.redraw()
        root.after(200, self.pump)
        if image:
            root.after(100, lambda: self.set_image(image))
        target = klang_update.frozen_target()
        if after_update:
            self.resume_after_update(target)
        elif target:
            self.update_note = klang_update.pending_error(target)
        if self.version and self.settings.get("update_check", True) and not after_update:
            root.after(2500, self.begin_check)

    # ---------- state

    @property
    def building(self):
        return self.run[0] == "running"

    @property
    def image_ok(self):
        return self.check[0] == "ok"

    def bars(self):
        kind, detail = self.check
        image = {"none": ("none", None), "checking": ("checking…", None), "ok": (f"{detail}  ✓", GOLD), "bad": ("not usable", AMBER)}[kind]
        action = {"running": ("BUILDING", f"{int(self.fraction * 100)}%", True), "done": ("SHOW", None, True),
                  "failed": ("RETRY", None, self.image_ok), "idle": ("BUILD", None, self.image_ok)}[self.run[0]]
        art = self.settings.get("disc_art")
        items = [("IMAGE", image[0], image[1], not self.building), ("FORMAT", "GDI" if self.gdi else "CDI", CREAM, not self.building),
                 ("SAVE TO", tilde(self.out), CREAM, not self.building)]
        if build_disc.DISC_ART:     # (off in 0.1: no DISC ART item, and a cover left in the settings is never read)
            items.append(("DISC ART", os.path.basename(art) if art else "none", CREAM, not self.building, self.cover_thumb()))
        return items + [(action[0], action[1], CREAM, action[2])]

    BUILD_BAR = 4 if build_disc.DISC_ART else 3     # (the multiplayer menu's BUILD / SHOW / RETRY item, after IMAGE, FORMAT, SAVE TO and DISC ART)

    def cover_thumb(self):
        """the chosen cover as GD Menu shows it (cropped or letterboxed), 26 x 26, for the multiplayer menu's DISC ART item"""
        path, letterbox = self.settings.get("disc_art"), self.settings.get("art_letterbox", False)
        if not path:
            return None
        key = ("thumb", path, letterbox, os.path.getmtime(path) if os.path.isfile(path) else None)
        if key not in self.preview:
            try:
                width, height, rows = gdtex.read_png(as_png(path))
                square = gdtex.squared(width, height, rows, "letterbox" if letterbox else "crop")
                image = tk.PhotoImage(width=26, height=26)
                pick = [x * 256 // 26 + 4 for x in range(26)]
                image.put(" ".join("{" + " ".join("#%02x%02x%02x" % square[y][x] for x in pick) + "}" for y in pick))
                self.preview[key] = image
            except (OSError, ValueError, gdtex.CoverError):
                self.preview[key] = None
        return self.preview[key]

    def home_items(self):
        """the main menu: campaign and extras greyed (later discs), multiplayer, settings"""
        return [("CAMPAIGN", "later", None, False), ("MULTIPLAYER", None, None, True), ("EXTRAS", "later", None, False),
                ("SETTINGS", "update ready" if self.update_release else None, GOLD if self.update_release else None, True)]

    def settings_items(self):
        name = lambda key: os.path.basename(self.settings[key]) if self.settings.get(key) else "none"
        music = name("menu_music") if self.music_on or not self.settings.get("menu_music") else "off"
        return [("UPDATE", "update ready" if self.update_release else self.release, GOLD if self.update_release else CREAM, True),
                ("MENU MUSIC", music, CREAM, True)]

    @property
    def music_on(self):
        return self.settings.get("music_on", True)

    @property
    def music_volume(self):
        return self.settings.get("music_volume", 0.7)

    def set_volume(self, v):
        self.settings["music_volume"] = max(0.1, min(1.0, round(v * 10) / 10))
        self.settings["music_on"] = True
        save_settings(self.settings)

    def nudge(self, step):
        """left and right: the music's volume, on its row; the disc art's keys"""
        if self.screen in ("art", "build"):
            self.focus = max(0, min(2, self.focus + step))
            self.redraw()
        elif self.screen == "music" and self.focus == 1:
            self.set_volume(self.music_volume + step / 10)
            self.redraw()

    def wheel_items(self):
        return {"home": self.home_items, "settings": self.settings_items}.get(self.screen, self.bars)()

    def go(self, screen, focus=None):
        """to SCREEN, its focus FOCUS or, for a wheel, where it was left"""
        if self.screen in WHEELS:
            self.focus_of[self.screen] = self.focus
        self.screen = screen
        self.focus = focus if focus is not None else self.focus_of.get(screen, 0)
        if screen in WHEELS:
            self.focus_of[screen] = self.focus

    def set_menu_focus(self, focus):
        """multiplayer's focus, whether or not it is the shown screen"""
        if self.screen == "menu":
            self.focus = focus
        else:
            self.focus_of["menu"] = focus

    def home_answer(self):
        """the main menu's plate: the build's state (multiplayer's bar has no room for it)"""
        kind, detail = self.run
        if kind == "running":
            return "BUILDING", f"{int(self.fraction * 100)}%", CREAM
        if kind == "done":
            return "READY", self.disc_line(detail), CREAM
        if kind == "failed":
            return None, detail, AMBER
        return None

    def answer(self):
        if self.check[0] == "bad":
            return None, self.check[1], AMBER
        if self.run[0] == "failed":
            return None, self.run[1], AMBER
        if self.run[0] == "done":
            return "READY", self.disc_line(self.run[1]), CREAM
        return None

    def disc_line(self, disc):
        path = Path(disc)
        try:
            size = path.stat().st_size if path.suffix == ".cdi" else sum(p.stat().st_size for p in path.parent.iterdir() if p.is_file())
        except OSError:
            size = 0
        name = path.name if path.suffix == ".cdi" else path.parent.name
        return f"{name} · {size_words(size)}" if size else name

    def next_focus(self):
        return self.BUILD_BAR if self.image_ok or self.building else 0

    # ---------- drawing

    def redraw(self):
        still = "wheel" if self.screen in WHEELS or self.screen in OVERLAYS else "art" if self.screen == "art" else "panel" if self.screen in PANELS else "build"
        if self.drawn_still != still:
            self.cv.delete("all")
            self.art.tag = "still"
            if still == "art":     # (the disc art: the back without swirls, the brackets, the glass ring)
                self.art.background(self.ART_CENTRE, self.ART_RING, 0)
                self.art.ring_well(self.ART_CENTRE, self.ART_RING)
                self.art.brackets(self.ART_CENTRE, self.ART_RING)
                self.art.glass_ring(self.ART_CENTRE, self.ART_RING)
            else:
                centre = {"wheel": self.MENU_CENTRE, "panel": (150, 215), "build": self.DISC_CENTRE}[still]
                self.art.background(centre, {"wheel": 120, "panel": 72, "build": self.DISC_RADIUS}[still],
                                    {"wheel": 1, "panel": 0.6, "build": 0.85}[still])
                if still == "wheel":
                    self.art.tag = ("still", "orb")     # (the turning band goes in under it)
                if still != "build":
                    self.art.orb(centre, {"wheel": 120, "panel": 72}[still])
            self.art.tag = "still"
            self.art.title()
            self.drawn_still = still
        if self.screen not in WHEELS:
            self.wheel_shown = None
        self.music.sync(self.settings.get("menu_music"), self.music_on, self.music_volume, self.screen != "build")
        self.cv.delete("live")
        self.art.tag = "live"
        self.targets = []
        {"music": self.draw_setting, "art": self.draw_setting, "home": self.draw_wheel, "menu": self.draw_wheel,
         "settings": self.draw_wheel}.get(self.screen, lambda: getattr(self, "draw_" + self.screen)())()
        if self.smooth:
            self.cv.flush()

    def wheel_target(self):
        """the item at the arc's middle (0 degrees): the focused one, always (a fixed strip: nothing wraps)"""
        return float(max(0, min(self.focus, len(self.wheel_items()) - 1)))

    def turn(self, dt):
        """move the dial DT seconds toward its target; True while it still moves"""
        target, w = self.wheel_target(), self.STIFFNESS
        e0, v0, decay = self.wheel - target, self.spin, math.exp(-w * dt)
        self.wheel = target + (e0 + (v0 + w * e0) * dt) * decay
        self.spin = (v0 - w * (v0 + w * e0) * dt) * decay
        if abs(self.wheel - target) < 0.002 and abs(self.spin) < 0.02:
            self.wheel, self.spin = target, 0.0
            return False
        return True

    def tick(self):
        now = time.monotonic()
        moving = self.turn(min(now - self.last_tick, 0.05))
        self.last_tick = now
        self.redraw()
        if moving and self.screen in WHEELS:
            self.root.after(16, self.tick)
        else:
            self.ticking = False

    def draw_wheel(self):
        c, art, R = self.MENU_CENTRE, self.art, self.DIAL
        if self.wheel_shown != self.screen:     # (a new screen: no turn)
            self.wheel, self.spin, self.wheel_shown = self.wheel_target(), 0.0, self.screen
        if not self.ticking and (self.wheel != self.wheel_target() or self.spin):
            self.ticking, self.last_tick = True, time.monotonic()
            self.root.after(16, self.tick)
        angle = lambda k: (k - self.wheel) * self.SPACING
        art.tag = ("live", "band")
        bars = self.wheel_items()
        first, last = max(0.0, self.wheel - self.REACH), min(len(bars) - 1.0, self.wheel + self.REACH)     # (the band spans the items that show)
        art.dial(c, R, angle(first) - 26, angle(last) + 26, phase=angle(0))
        art.tag = "live"
        self.cv.tag_lower("band", "orb")
        crumb = {"menu": "MULTIPLAYER", "settings": "SETTINGS"}.get(self.screen)
        if crumb:
            art.text(crumb, 33, 68, self.fonts.label(12, bold=False), DIM)
        # (far items first, so the nearer one lies on top where they cross; the focused item's target last, so it wins)
        for k in sorted(range(len(bars)), key=lambda k: -abs(k - self.wheel)):
            name, value, color, enabled = bars[k][:4]
            # (outside the four rows: gone, faded as the dial turns it out; the focus is the one lit item, and every other item is
            # drawn alike, whatever its distance from it: one size and one dimness, no gradient (the user, 2026-12-21))
            out = max(0.0, abs(k - self.wheel) - self.REACH)
            if out > 0.6:
                continue
            d = 0 if k == self.focus else 1
            a = math.radians(angle(k))
            p = (c[0] + R * math.cos(a), c[1] + R * math.sin(a))
            lit = self.focus == k and enabled
            scale, art.fade = 1 - 0.04 * d, (1 - out) * (1 - 0.15 * d)
            shift = 16 if lit else 0
            art.socket(p, 25 * scale, c, lit)
            x0, y0, x1, y1 = art.bar(name, value, p, p[0] + 48 * scale + shift, p[0] + (min(684, p[0] + 309) - p[0]) * scale + shift,
                                     lit, enabled, color, scale, thumb=bars[k][4] if len(bars[k]) > 4 else None)
            art.fade = 1.0
            self.targets.append(((p[0] - 26 * scale, y0 - 6 * scale, x1, y1 + 6 * scale), ("bar", k)))
        self.targets.sort(key=lambda t: t[1] == ("bar", self.focus))
        answer = self.answer() if self.screen == "menu" else self.home_answer() if self.screen == "home" else None
        if answer:
            word, line, color = answer
            x0, y0, x1, y1 = (380, 414, 684, 468) if word else (380, 404, 684, 484)
            art.plate(x0, y0, x1, y1, cut=12, lit=bool(word), rivets=False)
            x = x0 + 22
            if word:
                x += art.text(word, x, (y0 + y1) / 2, self.fonts.label(14), CREAM, anchor="w", glow=True) + 12
                vf = self.fonts.small(13.5)
                art.text(fit(line, vf, x1 - 20 - x), x, (y0 + y1) / 2, vf, color, anchor="w")
            else:
                vf = self.fonts.small(12.5)
                lines = wrap(line, vf, x1 - x0 - 40, 3)
                top = (y0 + y1) / 2 - len(lines) * 8.5
                for k, text in enumerate(lines):
                    art.text(text, x, top + k * 17 + 8.5, vf, color, anchor="w")
                self.targets.append(((x0, y0, x1, y1), ("message",)))
        a, b = art.helpers("SELECT", "BACK", self.screen != "home")
        self.targets.append((a, ("select",)))
        if self.screen != "home":
            self.targets.append((b, ("back",)))

    def draw_panels(self, header, note, rows, info, level=None):
        """a panel screen: the header, a panel a row (name, value, lit, glyph), the read-out (a word, two lines), BACK, SELECT"""
        art, f = self.art, self.fonts
        art.plate(300, 70, 760, 136, cut=14)
        art.text(header, 336, 103, f.label(20), CREAM, anchor="w", glow=True)
        if note:
            sf = f.small(13)
            w = art.text(note[1], 724, 103, sf, CREAM, anchor="e")
            art.text(note[0], 716 - w, 103, sf, DIM, anchor="e")
        for k, (name, value, on, g) in enumerate(rows):
            x0, y0 = 340, 160 + k * 92
            x1, y1 = x0 + 420, y0 + 78
            self.cv.create_polygon(*chamfer(x0 + 30, y0 - 2, x0 + 230, y0 + 22, 0, 10), fill=hexed(mix(BRIGHT, INK, 0.9) if on else mix(BASE, INK, 0.55)),
                                   outline="", tags="live")
            art.plate(x0, y0, x1, y1, cut=16, lit=on)
            if self.focus == k and not on:
                self.cv.create_polygon(*chamfer(x0 - 3, y0 - 3, x1 + 3, y1 + 3, 19, 9), fill="", outline=hexed(mix(BRIGHT, INK, 0.7)), width=1.2, tags="live")
            art.text(name, x0 + 56, y0 + 14, f.label(21 if on else 18), CREAM if on else DIM, glow=on)
            art.text(fit(value, f.small(13.5), 340, middle="/" in value), x0 + 56, y0 + 46, f.small(13.5), CREAM if on else DIM)
            oc = (x0 - 4, (y0 + y1) / 2)
            art.bands(oc, 30, [(0, CREAM), (0.5, BRIGHT), (1, HOT)] if on else [(0, (0.5, 0.18, 0.08)), (0.5, DEEP), (1, DEEPER)],
                      shift=(-0.2, -0.3), n=10)
            self.cv.create_oval(oc[0] - 30, oc[1] - 30, oc[0] + 30, oc[1] + 30, outline=hexed(HOT if on else mix(HOT, INK, 0.6)),
                                width=3 if on else 1.5, tags="live")
            art.glyph(g, oc, 26, hexed(DEEP if on else DIM), width=2.4)
            self.targets.append(((oc[0] - 30, y0 - 4, x1, y1 + 4), ("row", k)))
            if level is not None and level[0] == k:     # (ten steps of volume at the row's right; each a target)
                for i in range(10):
                    cx0, cy0 = x1 - 196 + i * 17, y0 + 16 - i * 1.2
                    lit = i < round(level[1] * 10)
                    self.cv.create_polygon(*chamfer(cx0, cy0, cx0 + 12, cy0 + 22 + i * 1.2, 0, 4),
                                           fill=hexed((BRIGHT if on else mix(HOT, INK, 0.6)) if lit else DEEPER),
                                           outline=hexed(mix(HOT, INK, 0.9 if lit else 0.4)), tags="live")
                    self.targets.append(((cx0 - 2, cy0 - 4, cx0 + 14, cy0 + 26 + i * 1.2), ("level", i)))
        if info:
            art.plate(40, 330, 280, 422, cut=14)
            art.text(info[0], 68, 346, f.label(18), CREAM, glow=True)
            for k, line in enumerate(info[1][:2]):
                art.text(fit(line, f.small(13), 184), 68, 382 + k * 18, f.small(13), CREAM)
        self.targets.append((art.orb_button((120, 525), "B", "BACK", left=True), ("back",)))
        self.targets.append((art.orb_button((680, 525), "A", "SELECT", left=False, curl=True), ("select",)))

    def draw_format(self):
        chosen = FORMATS[1 if self.gdi else 0]
        self.draw_panels("FORMAT", ("Image:", self.check[1] if self.image_ok else "none"),
                         [(FORMATS[0][0], FORMATS[0][1], not self.gdi, "disc"), (FORMATS[1][0], FORMATS[1][1], self.gdi, "disc"),
                          ("SAVE TO", tilde(self.out), self.focus == 2, "folder")], (chosen[0], [chosen[2]]))

    def update_rows(self):
        """the UPDATE screen's rows: this release, the new one (or CHECK NOW), CHECK ON LAUNCH"""
        new = self.update_release
        rows = [("THIS RELEASE", self.release, False, "disc")]
        if new:
            rows.append(("NEW RELEASE", f"{new['version']}, {size_words(new['asset']['size'])}: SELECT to update", self.focus == 1, "disc"))
        else:
            rows.append(("CHECK NOW", self.update_note or self.update_status_words(), False, "check"))
        on = self.settings.get("update_check", True)
        rows.append(("CHECK ON LAUNCH", "on: one look at the release page" if on else "off: only CHECK NOW looks", False, "check"))
        return rows

    def update_status_words(self):
        status = self.update_status
        if not self.version:
            return "Updates are for the installed builder"
        if not klang_update.settings_file().get("repo"):
            return "Not set up yet"
        return {None: "Look for a newer release", "up to date": "You have the newest release", "no connection": "No connection",
                "newer": "A new release is out"}.get(status, status.capitalize() if status else "Look for a newer release")

    def draw_update(self):
        new = self.update_release
        info = (new["version"], [n for n in new["notes"][:1]] + ([f"And {len(new['notes']) - 1} more."] if len(new["notes"]) > 1 else [])) if new else \
            ("NOT SET UP" if self.version and not klang_update.settings_file().get("repo") else "UPDATES",
             ["A new release is offered here", "when one is published."] if self.version else ["Updates are for the", "installed builder."])
        self.draw_panels("UPDATE", None, self.update_rows(), info)

    # ---------- the update: the notification, its steps (an internal note)

    def draw_notice(self):
        """the new release over the menu's back: the version, the signed notes, what the update costs, B LATER and A UPDATE"""
        art, f, cv = self.art, self.fonts, self.cv
        new = self.update_release
        if not new:
            return
        art.tag = "live"
        art.frame(168, 96, 632, 468, cut=24, t=16)
        art.plate(196, 72, 466, 116, cut=12, lit=True, rivets=False)
        art.text("NEW RELEASE", 222, 94, f.label(17), CREAM, anchor="w", glow=True)
        x0, x1 = 196, 604
        vf = f.label(30)
        w = art.text(new["version"], x0, 142, vf, CREAM, glow=True)
        art.text(f"you have {self.release}", x0 + w + 16, 163, f.small(13.5), DIM)
        cv.create_line(x0, 196, x1, 196, fill=hexed(mix(HOT, INK, 0.5)), width=1, tags="live")
        art.text("WHAT'S NEW", x0, 208, f.label(11.5, bold=False), DIM)
        nf, y = f.small(14), 232
        for note in new["notes"]:
            for k, line in enumerate(wrap(note, nf, x1 - x0 - 22, 2)):
                if k == 0:
                    cv.create_oval(x0 + 2, y + 5, x0 + 8, y + 11, fill=hexed(HOT), outline="", tags="live")
                art.text(line, x0 + 18, y, nf, CREAM)
                y += 21
            y += 5
        cv.create_polygon(*chamfer(x0 - 6, 362, x1 + 6, 436, 8, 4), fill=hexed((0.04, 0.008, 0.002)), outline=hexed(mix(HOT, INK, 0.45)), width=1, tags="live")
        lf = f.small(13)
        for k, (g, line, color) in enumerate(self.update_cost()):
            cy = 386 + k * 28
            art.glyph(g, (x0 + 16, cy), 13, hexed(HOT), width=1.6)
            art.text(fit(line, lf, x1 - x0 - 30), x0 + 36, cy, lf, color, anchor="w")
        self.targets.append((art.orb_button((120, 525), "B", "LATER", left=True), ("back",)))
        self.targets.append((art.orb_button((680, 525), "A", "UPDATE", left=False, curl=True), ("select",)))

    def update_cost(self):
        """the notification's well: the download's size, whether the maps are kept, the network rule"""
        new = self.update_release
        mine = payload_recipe().get("maps_key")
        kept = bool(mine) and mine == new["asset"].get("maps_key")
        minutes = self.settings.get("last_build_minutes")
        first = f"{size_words(new['asset']['size'])}. " + ("Your maps are kept: a new disc in about a minute." if kept else
                 f"Every map is built again: about {round(minutes)} minutes." if minutes else "Every map is built again: it takes a while.")
        return [("disc", first, GOLD), ("check", "Online and System Link need everyone on the same release.", CREAM)]

    STEP_NAMES = ["DOWNLOAD", "CHECK SIGNATURE", "INSTALL", "RESTART", "BUILD THE NEW DISC"]

    def draw_updating(self):
        """the update's five steps as lamps (the build's checklist style), the download's bar, or why it stopped"""
        art, f, cv = self.art, self.fonts, self.cv
        art.tag = "live"
        failed = self.update_failed
        art.frame(168, 96, 632, 468, cut=24, t=16)
        art.plate(196, 72, 466, 116, cut=12, lit=not failed, rivets=False)
        art.text("NOT INSTALLED" if failed else "UPDATING", 222, 94, f.label(17), AMBER if failed else CREAM, anchor="w", glow=True)
        pulse = (self.now() * 1.4) % 1
        nf, df = f.label(13.5), f.small(13.5)
        for k, name in enumerate(self.STEP_NAMES):
            state, detail = self.update_steps[k] if k < len(self.update_steps) else ("waiting", "")
            y0 = 136 + k * 44
            mid = y0 + 19
            if state in ("working", "failed"):
                cv.create_polygon(*chamfer(190, y0, 610, y0 + 38, 8, 4), fill=hexed(mix(HOT, INK, 0.14)), outline=hexed(mix(BRIGHT, INK, 0.75)), width=1.2, tags="live")
            art.lamp((212, mid), state, pulse, INK)
            color = AMBER if state == "failed" else DIM if state == "waiting" else CREAM
            art.text(name, 236, mid, nf, color, anchor="w", glow=state == "working")
            if detail:
                art.text(detail, 596, mid, df, HOT if state == "working" else GOLD if state == "done" else AMBER if state == "failed" else DIM, anchor="e")
        y = 136 + 5 * 44 + 14
        if failed:
            for k, line in enumerate(wrap(failed, f.small(13), 408, 3)):
                art.text(line, 196, y + k * 18, f.small(13), AMBER)
        else:
            cv.create_polygon(*chamfer(196, y, 604, y + 14, 5, 2), fill=hexed(DEEPER), outline=hexed(mix(HOT, INK, 0.5)), width=1, tags="live")
            if self.update_fraction > 0.01:
                cv.create_polygon(*chamfer(196, y, 196 + 408 * min(1, self.update_fraction), y + 14, 5, 2), fill=hexed(HOT), outline="", tags="live")
            art.text("The disc you built stays until the new one is made.", 196, y + 26, f.small(13), DIM)
        self.targets.append((art.orb_button((120, 525), "B", "CLOSE" if failed else "CANCEL", left=True), ("back",)))
        if failed:
            self.targets.append((art.orb_button((680, 525), "A", "RELEASE PAGE", left=False, curl=True), ("select",)))

    # the check (once a launch, a background thread) and the flow

    def begin_check(self, manual=False):
        repo = klang_update.settings_file().get("repo", "")
        if not self.version or not repo:
            return

        def work():
            release, status = klang_update.check(self.version, repo, klang_update.release_key())
            self.events.put({"event": "update-checked", "release": release, "status": status, "manual": manual})
        threading.Thread(target=work, daemon=True).start()

    def maybe_notice(self):
        """the notification, unless it was put off (LATER) or a build is on: it comes after the build"""
        if self.update_release and not self.update_later and not self.building and self.screen not in ("build", "notice", "updating"):
            self.notice_from = self.screen
            self.go("notice")

    def set_step(self, index, state, detail=""):
        self.events.put({"event": "update-step", "index": index, "state": state, "detail": detail})

    def start_update(self):
        new, target = self.update_release, klang_update.frozen_target()
        self.update_steps = [("working", "")] + [("waiting", "")] * 3 + [("waiting", "you press BUILD")]
        self.update_failed, self.update_fraction = None, 0.0
        self.update_cancel.clear()
        self.go("updating")
        if not target:
            self.update_failed = "This builder runs from a checkout, so it cannot replace itself. Download the release from its page."
            self.update_steps[0] = ("failed", "")
            return
        asset = new["asset"]

        def work():
            try:
                staging = klang_update.staging_for(target)
                try:
                    staging.mkdir(parents=True, exist_ok=True)
                except OSError:
                    raise klang_update.UpdateError("The builder's folder cannot be written here: download the release from its page "
                                                   "and unpack it where you like.")

                def progress(done, total):
                    self.events.put({"event": "update-progress", "fraction": done / max(1, total), "detail": f"{size_words(done)} of {size_words(total)}"})
                archive = klang_update.download(asset["url"], staging / asset["name"], asset["size"], asset["sha256"], progress,
                                                self.update_cancel.is_set)
                self.set_step(0, "done", size_words(asset["size"]))
                self.set_step(1, "done", "matches")
                self.set_step(2, "working")
                klang_update.begin_install(archive, target)
                self.set_step(2, "done")
                self.set_step(3, "working")
                self.events.put({"event": "update-restart"})
            except klang_update.UpdateError as problem:
                self.events.put({"event": "update-failed", "message": str(problem)})
            except Exception as error:  # (a bug: shown, not swallowed)
                self.events.put({"event": "update-failed", "message": f"Something went wrong: {error!r}"})
        threading.Thread(target=work, daemon=True).start()

    def resume_after_update(self, target):
        """the relaunch after an update: tidy, then the multiplayer menu on BUILD with the last build's choices, waiting for A"""
        if target:
            klang_update.after_update(target)
        last = self.settings.get("last_build") or {}
        self.out, self.gdi = last.get("out") or self.out, bool(last.get("gdi"))
        if last.get("image") and os.path.isfile(last["image"]):
            self.set_image(last["image"])
        else:
            self.go("menu")
            self.set_menu_focus(0)
            self.update_note = "Choose your disc image to build the new release."

    def draw_setting(self):
        """the menu music (file, volume, clear; it plays in this window only) or the disc art (file, fit, clear, preview)"""
        if self.screen == "art":
            return self.draw_art()
        path = self.settings.get("menu_music")
        self.draw_panels("KLANG! MENU MUSIC", None,
                         [("CHOOSE", self.music.error or (tilde(path) if path else "No music: silence"), bool(path), "note"),
                          ("VOLUME", "On  ·  ← → to set" if self.music_on else "Off  ·  A turns it on", self.music_on, "note"),
                          ("CLEAR", "Back to silence" if path else "Nothing to clear", False, "stop")],
                         None, level=(1, self.music_volume))

    ART_CENTRE, ART_RING = (400, 196), 140

    def draw_art(self):
        """the disc art, in the done screen's layout: the cover GD Menu will show in the glass ring (crop or letterbox), the panel
        (the file, the fit, what it is), the page dots (the settings' three), CHOOSE / FIT / CLEAR keys, BACK and SELECT"""
        path, letterbox = self.settings.get("disc_art"), self.settings.get("art_letterbox", False)
        art, f, cv = self.art, self.fonts, self.cv
        c = self.ART_CENTRE
        x0, y0, x1, y1 = c[0] - 75, c[1] - 75, c[0] + 75, c[1] + 75
        image = self.preview_image(path, letterbox) if path else None
        if image:
            cv.create_rectangle(x0 - 3, y0 - 3, x1 + 3, y1 + 3, fill=hexed(mix(HOT, INK, 0.35)), outline="", tags="live")
            cv.create_image(x0, y0, image=image, anchor="nw", tags="live")
            cv.create_rectangle(x0 - 1, y0 - 1, x1 + 1, y1 + 1, outline=hexed(mix(BRIGHT, HOT, 0.85)), width=1.5, tags="live")
        else:
            # (no art: an empty frame, dashed, with a picture in it and its words)
            cv.create_rectangle(x0, y0, x1, y1, fill=hexed((0.15, 0.035, 0.012)), outline=hexed(HOT), width=1.5, dash=(9, 6), tags="live")
            for x, y, dx, dy in ((x0, y0, 1, 1), (x1, y0, -1, 1), (x0, y1, 1, -1), (x1, y1, -1, -1)):
                cv.create_line(x, y + 16 * dy, x, y, x + 16 * dx, y, fill=hexed(BRIGHT), width=2.5, tags="live")
            art.glyph("picture", (c[0], c[1] - 14), 46, hexed(DIM), width=3)
            art.text("NO ART" if not path else "CAN'T READ IT", c[0], c[1] + 33, f.label(12), CREAM, anchor="center")
        # (the panel: the file, the fit, what it becomes)
        px0, py0, px1, py1 = 220, 368, 580, 508
        art.plate(px0, py0, px1, py1, cut=16)
        art.text("MULTIPLAYER", px0 + 34, py0 + 12, f.label(9.5), DIM)
        for sx0, sy0 in ((px1 - 48, py0 + 13), (px0 + 18, py1 - 17)):
            cv.create_rectangle(sx0, sy0, sx0 + 26, sy0 + 4, fill=hexed(INK), outline="", tags="live")
        art.text("DISC ART", (px0 + px1) / 2, py0 + 42, f.label(21), CREAM, anchor="center", glow=True)
        lf, vf = f.small(13.5), f.small(13.5, bold=True)
        lines = [("File:", Path(path).name if path else "none: the disc as before"),
                 ("Fit:", "Letterbox: all of it, on black" if letterbox else "Crop: the centre square"),
                 ("Shows as:", "GD Menu cover, 256 × 256")]
        for k, (name, value) in enumerate(lines):
            y = py0 + 72 + k * 21
            art.text(name, px0 + 116, y, lf, DIM, anchor="e")
            art.text(fit(value, vf, px1 - 28 - (px0 + 126), middle=k == 0), px0 + 126, y, vf, CREAM, anchor="w")
        art.page_dots((px0 + px1) / 2 - 48, py1 - 4, (px0 + px1) / 2 + 48, py1 + 16, 5, 3)     # (multiplayer's five, DISC ART's lit)
        # (the keys, under the panel; the focused one lit)
        for k, (word, g) in enumerate((("CHOOSE", "picture"), ("FIT", None), ("CLEAR", "stop"))):
            kx0 = 213 + k * 128
            art.key(kx0, 540, kx0 + 118, 572, word, g, on=self.focus == k, enabled=k != 2 or bool(path))
            self.targets.append(((kx0 - 4, 536, kx0 + 122, 576), ("row", k)))
        self.targets.append((art.orb_button((120, 525), "B", "BACK", left=True), ("back",)))
        self.targets.append((art.orb_button((680, 525), "A", "SELECT", left=False, curl=True), ("select",)))

    def preview_image(self, path, letterbox):
        """the cover's square at 150 x 150 (the ring's), made by the same code as the disc's (gdtex), kept per file and fit"""
        key = (path, letterbox, os.path.getmtime(path) if os.path.isfile(path) else None)
        if key not in self.preview:
            try:
                width, height, rows = gdtex.read_png(as_png(path))
                square = gdtex.squared(width, height, rows, "letterbox" if letterbox else "crop")
                image = tk.PhotoImage(width=150, height=150)
                pick = [x * 256 // 150 for x in range(150)]
                image.put(" ".join("{" + " ".join("#%02x%02x%02x" % square[y][x] for x in pick) + "}" for y in pick))
                self.preview[key] = image
            except (OSError, ValueError, gdtex.CoverError):
                self.preview[key] = None
        return self.preview[key]

    # ---------- the build's checklist: its steps (name, lamp, detail, what it does)

    @property
    def phase(self):
        """the step the build is on (5: all done); a build whose maps were all kept goes straight to writing"""
        if self.run[0] == "done":
            return 5
        if self.writing:
            return 4
        if self.rows:
            return 3
        if self.reading is not None and self.reading >= 1:
            return 2
        return 1

    @property
    def shown_step(self):
        return self.build_highlight if self.build_highlight is not None else min(self.phase, 4)

    def steps(self):
        p, failed, idle = self.phase, self.run[0] == "failed", self.run[0] == "idle"
        kept = p >= 4 and not self.rows

        def lamp(k):
            return "done" if k < p else "waiting" if k > p or idle else "failed" if failed else "working"
        done = sum(1 for r in self.rows if r["step"] == "done")
        active = [r["name"] for r in self.rows if r["step"] and r["step"] not in ("done", "failed")]
        kept_about = "Kept from your last build: nothing to do again."
        return [
            ("CHECK THE IMAGE", "done", self.check[1] if self.image_ok else "",
             "Your Xbox disc image, checked before the build: the right release, with every map in it."),
            ("READ THE MAPS", lamp(1), "kept" if kept else f"{int((self.reading or 0) * 100)}%" if p == 1 else "",
             kept_about if kept else "The maps are copied out of the image, each checked byte for byte against the release."),
            ("BAKE TEXTURES AND SKIES", lamp(2), "kept" if kept else "",
             kept_about if kept else "The weapons' first-person textures and the skies are drawn from your disc's own maps."),
            ("CONVERT THE MAPS", lamp(3), "kept" if kept else f"{done} of {len(self.rows)}" if self.rows else "",
             kept_about if kept else "Each map is rebuilt for the Dreamcast, a few at a time." +
             (f" Now: {', '.join(active)}." if p == 3 and active else "")),
            ("WRITE THE DISC", lamp(4), "writing" if p == 4 and not failed else "",
             "The maps, the program and any disc art go into the disc image: " + ("a GDI folder." if self.gdi else "one CDI file.")),
        ]

    # (the disc: its turn, speed, burn shown and glow, eased each frame toward the build's state)
    DISC_CENTRE, DISC_RADIUS = (620, 172), 116

    def disc_target(self):
        return {"running": (7.0, 0.7), "done": (0.0, 1.1), "failed": (0.0, 0.25)}.get(self.run[0], (0.5, 0.8))

    def spin_disc(self, dt):
        """advance the disc DT seconds; True while anything on the build's screen still moves"""
        d = self.disc
        target, tau = self.disc_target()
        d["rate"] = target + (d["rate"] - target) * math.exp(-dt / tau)
        if target == 0 and d["rate"] < 0.02:
            d["rate"] = 0.0
        d["angle"] = (d["angle"] + d["rate"] * dt) % (2 * math.pi)
        d["burn"] += (self.fraction - d["burn"]) * (1 - math.exp(-dt / 0.35))
        finished = 1.0 if self.run[0] == "done" else 0.0
        d["light"] += (finished - d["light"]) * (1 - math.exp(-dt / 0.6))
        return d["rate"] > 0 or self.building or abs(d["burn"] - self.fraction) > 0.002 or abs(d["light"] - finished) > 0.01

    def draw_disc(self):
        """the disc and the working lamp, redrawn alone each frame (tags "disc" and "pulse")"""
        self.cv.delete("disc")
        self.cv.delete("pulse")
        d = self.disc
        self.art.tag = ("live", "disc")
        self.art.disc(self.DISC_CENTRE, self.DISC_RADIUS, d["angle"], d["rate"], d["burn"], self.run[0] == "failed", d["light"])
        self.cv.tag_lower("disc", "cable")     # (under the cable and the panels, over the back)
        if not self.show_log:
            self.art.tag = ("live", "pulse")
            pulse = (self.now() * 1.4) % 1
            for k, (_, state, _, _) in enumerate(self.steps()):
                if state == "working":
                    y = 170 + k * 46     # (draw_build's rows: the frame's face at 112 + 34, a row 46 down, its lamp 20 into it)
                    face = (0.12, 0.027, 0.007)
                    self.art.lamp((92, y), state, pulse, mix(HOT, face, 0.14) if k == self.shown_step else face)
        self.art.tag = "live"
        if self.smooth:
            self.cv.flush()

    def animate(self):
        """the build's screen moving: about 25 frames a second while the disc turns or a lamp pulses"""
        if self.screen != "build":
            self.animating = False
            return
        t = self.now()
        moving = self.spin_disc(min(t - self.anim_last, 0.1))
        self.anim_last = t
        self.draw_disc()
        if moving:
            self.root.after(40, self.animate)
        else:
            self.animating = False

    def draw_build(self):
        """the build: a framed checklist (a lamp a step) wired by a cable to the disc being burned, the step's side panel, the
        tabs on the panel's edge, BACK and SELECT"""
        art, f, cv = self.art, self.fonts, self.cv
        c, R = self.DISC_CENTRE, self.DISC_RADIUS
        art.text("MULTIPLAYER", 33, 68, f.label(12, bold=False), DIM)
        failed = self.run[1] if self.run[0] == "failed" else None
        finished = self.run[0] == "done"
        cable = bezier((432, 112), (446, 24), (500, 70), (c[0] - R + 2, c[1] - 6), 30)
        for width, color in ((6, DEEPER), (4, mix(BASE, INK, 0.9)), (1.3, mix(BRIGHT, BASE, 0.8))):
            cv.create_line(*flat(cable), fill=hexed(color), width=width, capstyle="round", smooth=True, tags=("live", "cable"))
        cv.create_rectangle(426, 103, 438, 113, fill=hexed(HOT), outline="", tags=("live", "cable"))
        # (the framed checklist: a heavy frame, the rows, the tabs in a well along its bottom; the disc, redrawn each frame, goes in
        # under the cable)
        art.tag = ("live", "panel")
        fx0, fy0, fx1, fy1 = 46, 112, 474, 448
        art.frame(fx0, fy0, fx1, fy1, cut=24, t=16)
        art.plate(74, 88, 324, 132, cut=12, lit=finished, rivets=False)
        art.text("STOPPED" if failed else "DONE" if finished else "BUILDING", 100, 110, f.label(17), AMBER if failed else CREAM,
                 anchor="w", glow=True)
        ix0, iy0, ix1, iy1 = fx0 + 24, fy0 + 34, fx1 - 24, fy0 + 270
        face = (0.12, 0.027, 0.007)
        if self.show_log:
            lf = f.mono(11)
            fits = int((iy1 - iy0 - 8) / 18)
            shown_lines = []
            for k in range(len(self.log) - 1, -1, -1):
                newest = k >= len(self.log) - 2
                shown_lines[:0] = [(x, newest) for x in wrap(self.log[k], lf, ix1 - ix0 - 16, 4)]
                if len(shown_lines) >= fits:
                    break
            for k, (line, newest) in enumerate(shown_lines[-fits:]):
                art.text(line, ix0 + 8, iy0 + 6 + k * 18, lf, CREAM if newest else DIM)
        else:
            nf, df = f.label(13.5), f.small(13.5)
            for k, (name, state, detail, _) in enumerate(self.steps()):
                y0, y1 = iy0 + 4 + k * 46, iy0 + 44 + k * 46
                mid = (y0 + y1) / 2
                behind = face
                if k == self.shown_step:
                    behind = mix(HOT, face, 0.14)
                    cv.create_polygon(*chamfer(ix0, y0, ix1, y1, 8, 4), fill=hexed(behind), outline=hexed(mix(BRIGHT, face, 0.75)),
                                      width=1.2, tags=art.tag)
                if state != "working":
                    art.lamp((ix0 + 22, mid), state, 0, behind)
                color = AMBER if state == "failed" else mix(DIM, INK, 0.6) if state == "waiting" else CREAM
                art.text(name, ix0 + 46, mid, nf, color, anchor="w", glow=state == "working")
                if detail:
                    art.text(fit(detail, df, 110), ix1 - 14, mid, df, HOT if state == "working" else GOLD if state == "done" else DIM, anchor="e")
                self.targets.append(((ix0, y0, ix1, y1), ("row", k)))
        # (the tabs in their well inside the frame's bottom: LOG, CANCEL, DONE; DONE lit when the build has ended)
        cv.create_polygon(*chamfer(fx0 + 24, fy1 - 64, fx1 - 24, fy1 - 24, 8, 4), fill=hexed((0.05, 0.01, 0.003)),
                          outline=hexed(mix(HOT, INK, 0.45)), tags=art.tag)
        for k, (word, target, on, enabled) in enumerate((("LOG", "log", self.show_log, True), ("CANCEL", "stop", False, self.building),
                                                         ("DONE", "finish", finished, not self.building))):
            x0, ty = fx0 + 37 + k * 122, fy1 - 44
            art.key(x0, ty - 15, x0 + 110, ty + 15, word, None, on=on, enabled=enabled)
            if self.focus == k:
                cv.create_polygon(*chamfer(x0 - 4, ty - 19, x0 + 114, ty + 19, 9, 5), fill="", outline=hexed(CREAM), width=1.4, tags=art.tag)
            self.targets.append(((x0 - 3, ty - 18, x0 + 113, ty + 18), (target,)))
        # (the side panel: the shown step, what it does, the progress and the time left; or the error, or the disc)
        sx0, sy0, sx1, sy1 = 500, 316, 762, 488
        art.plate(sx0, sy0, sx1, sy1, cut=14)
        tf, bf = f.label(13), f.small(12.5)
        x0, width = sx0 + 24, sx1 - sx0 - 48
        if failed:
            art.text("STOPPED", x0, sy0 + 20, tf, AMBER, glow=True)
            for k, line in enumerate(wrap(failed, bf, width, 6)):
                art.text(line, x0, sy0 + 46 + k * 17, bf, CREAM)
            self.targets.append(((sx0, sy0, sx1, sy1), ("log",)))
        elif finished and self.build_highlight is None:
            art.text("READY", x0, sy0 + 20, tf, CREAM, glow=True)
            art.text(fit(self.disc_line(self.run[1]), bf, width), x0, sy0 + 46, bf, GOLD)
            for k, line in enumerate(wrap("DONE goes back to the menu, where SHOW opens the disc's folder.", bf, width, 3)):
                art.text(line, x0, sy0 + 70 + k * 17, bf, CREAM)
            art.text("100%", x0, sy1 - 46, f.label(22), CREAM, glow=True)
        else:
            name, _, _, about = self.steps()[self.shown_step]
            art.text(name, x0, sy0 + 20, tf, CREAM, glow=True)
            for k, line in enumerate(wrap(about, bf, width, 4)):
                art.text(line, x0, sy0 + 46 + k * 17, bf, CREAM)
            art.text(f"{int(self.fraction * 100)}%", x0, sy1 - 46, f.label(22), CREAM, glow=True)
            if self.building:
                left = (clock(self.seconds_left) if self.seconds_left is not None else "–:––") + " left"
                art.text(left, sx1 - 24, sy1 - 41, f.label(14, bold=False), CREAM, anchor="ne")
        art.tag = "live"
        self.targets.append((art.orb_button((120, 540), "B", "BACK", left=True), ("back",)))
        self.targets.append((art.orb_button((680, 540), "A", "SELECT", left=False, curl=True), ("select",)))
        self.draw_disc()
        if not self.animating:
            self.animating, self.anim_last = True, self.now()
            self.root.after(40, self.animate)

    # ---------- input

    def target_at(self, x, y):
        for (x0, y0, x1, y1), target in reversed(self.targets):
            if x0 <= x <= x1 and y0 <= y <= y1:
                return target
        return None

    def click(self, event):
        target = self.target_at(event.x, event.y)
        if target:
            self.activate(*target)

    def motion(self, event):
        target = self.target_at(event.x, event.y)
        self.cv.configure(cursor="hand2" if target else "")
        if self.screen in PANELS and target and target[0] == "row" and self.focus != target[1]:
            self.focus = target[1]
            self.redraw()
        elif self.screen == "build" and target and target[0] == "row" and self.build_highlight != target[1]:
            self.build_highlight = target[1]
            self.redraw()

    def activate(self, kind, index=None):
        screen = self.screen
        if screen == "notice":     # (the notification: A updates, B is LATER; it comes back at the next launch)
            if kind == "select":
                self.start_update()
            elif kind == "back":
                self.update_later = True
                self.go(self.notice_from if self.notice_from not in OVERLAYS else "home")
            self.redraw()
            return
        if screen == "updating":
            if kind == "select" and self.update_failed and self.update_release:
                import webbrowser
                webbrowser.open(self.update_release.get("page") or "")
            elif kind == "back":
                if self.update_failed:
                    self.update_later = True
                    self.go(self.notice_from if self.notice_from not in OVERLAYS else "home")
                else:
                    self.update_cancel.set()
            self.redraw()
            return
        if screen in WHEELS and kind == "bar" and index != self.focus:     # (a click on another item moves the focus to it)
            if self.wheel_items()[index][3]:
                self.focus = index
        elif screen == "home":
            if kind == "select":
                kind, index = "bar", self.focus
            if kind == "bar" and index == 1:
                self.go("menu")
            elif kind == "bar" and index == 3:
                self.go("settings")
            elif kind == "message" and self.run[0] == "failed":
                self.go("build")
                self.show_log = True
        elif screen == "menu":
            if kind == "select" and self.focus != self.BUILD_BAR:
                kind, index = "bar", self.focus
            if kind == "bar" and index == 0 and not self.building:
                self.choose_image()
            elif kind == "bar" and index == 1 and not self.building:
                self.go("format", 1 if self.gdi else 0)
            elif kind == "bar" and index == 2 and not self.building:
                self.choose_out()
            elif kind == "bar" and index == 3 and not self.building and build_disc.DISC_ART:
                self.go("art", 0)
            elif kind in ("select", "bar") and (kind == "select" or index == self.BUILD_BAR):
                if self.building:
                    self.go("build")
                elif self.run[0] == "done":
                    self.reveal(self.run[1])
                elif self.image_ok:
                    self.start()
            elif kind == "message" and self.run[0] == "failed":
                self.go("build")
                self.show_log = True
            elif kind == "back":
                self.go("home", 1)
        elif screen == "settings":
            if kind == "select":
                kind, index = "bar", self.focus
            if kind == "bar" and index == 0:
                self.update_note = None
                self.go("update", 1)
            elif kind == "bar" and index == 1:
                self.go("music", 0)
            elif kind == "back":
                self.go("home", 3)
        elif screen == "format":
            if kind == "row":
                if index < 2:
                    self.gdi, self.focus = index == 1, index
                else:
                    self.choose_out()
            elif kind == "select":
                if self.focus == 2:
                    self.choose_out()
                else:
                    self.gdi = self.focus == 1
                    self.go("menu", 1)
            elif kind == "back":
                self.go("menu", 1)
        elif screen in ("update", "music", "art"):
            if kind == "select":
                kind, index = "row", self.focus
            if kind == "level" and screen == "music":
                self.focus = 1
                self.set_volume((index + 1) / 10)
            elif kind == "row":
                self.focus = index
                if screen == "update" and index == 1:
                    if self.update_release:
                        self.notice_from = "update"
                        self.go("notice")
                    elif self.version and klang_update.settings_file().get("repo"):
                        self.update_note = "Looking…"
                        self.begin_check(manual=True)
                    else:
                        self.update_note = "Not set up yet: nothing to check against." if self.version else "Updates are for the installed builder."
                elif screen == "update" and index == 2:
                    self.settings["update_check"] = not self.settings.get("update_check", True)
                    save_settings(self.settings)
                elif screen != "update" and index == 0:
                    self.choose_setting()
                elif screen != "update" and index == 1:
                    key = "music_on" if screen == "music" else "art_letterbox"
                    self.settings[key] = not self.settings.get(key, screen == "music")
                    save_settings(self.settings)
                elif screen != "update":
                    self.settings.pop("menu_music" if screen == "music" else "disc_art", None)
                    save_settings(self.settings)
            elif kind == "back":
                if screen == "art":
                    self.go("menu", 3)
                else:
                    self.go("settings", {"update": 0, "music": 1}[screen])
        elif screen == "build":
            if kind == "select":
                kind = ("log", "stop", "finish")[min(2, self.focus)]
            if kind == "stop":
                self.focus = 1
                self.cancel()
            elif kind == "back":
                self.go("menu", self.BUILD_BAR)
            elif kind == "row":
                self.build_highlight, self.show_log = index, False
            elif kind == "log":
                self.focus, self.show_log = 0, not self.show_log
            elif kind == "finish" and not self.building:
                self.go("menu", self.BUILD_BAR)
        self.redraw()

    def back(self):
        """Escape, B, BackSpace: one screen back (the main menu has none)"""
        if self.screen != "home":
            self.activate("back")

    def move(self, step):
        if self.screen in WHEELS:
            enabled = [k for k, item in enumerate(self.wheel_items()) if item[3]]
            here = enabled.index(self.focus) if self.focus in enabled else 0
            self.focus = enabled[max(0, min(len(enabled) - 1, here + step))]     # (greyed items skipped; the dial stops at its ends)
        elif self.screen == "format":
            self.focus = (self.focus + step) % 3
        elif self.screen == "update":
            self.focus = (self.focus + step) % 3
        elif self.screen in OVERLAYS:
            return
        elif self.screen in PANELS:
            self.focus = (self.focus + step) % 3
        else:
            self.build_highlight, self.show_log = max(0, min(4, self.shown_step + step)), False
        self.redraw()

    def scroll(self, notches):
        """the mouse wheel: one item a notch (up: the item above); a trackpad's small steps add up to a notch"""
        if self.screen not in WHEELS:
            return
        self.scrolled += notches
        while abs(self.scrolled) >= 1:
            self.move(-1 if self.scrolled > 0 else 1)
            self.scrolled -= 1 if self.scrolled > 0 else -1

    # ---------- choosing

    def choose_image(self):
        path = filedialog.askopenfilename(title="Your Xbox Halo disc image", filetypes=[("Xbox disc image", "*.iso *.xiso"), ("Any file", "*")])
        if path:
            self.set_image(path)

    def choose_out(self):
        path = filedialog.askdirectory(title="Save the disc in", mustexist=False, initialdir=self.out if os.path.isdir(self.out) else str(Path.home()))
        if path:
            self.out = path
            self.redraw()

    def choose_setting(self):
        """the menu music's or the disc art's file, remembered (nothing in the build reads it yet)"""
        music = self.screen == "music"
        path = filedialog.askopenfilename(title="Music for the disc's menu" if music else "Art for the disc",
                                          filetypes=AUDIO if music else PICTURES)
        if path:
            self.settings["menu_music" if music else "disc_art"] = path
            save_settings(self.settings)
            self.redraw()

    def set_image(self, path):
        if self.building:
            return
        self.image, self.check = path, ("checking", None)
        if self.run[0] in ("done", "failed"):
            self.run = ("idle", None)
        self.go("menu")
        self.set_menu_focus(0)
        self.redraw()

        def work():
            answer = ("bad", "The image could not be checked.")

            def say(event):
                nonlocal answer
                if event.get("event") == "checked":
                    answer = ("ok", event.get("short", "Halo"))
            try:
                build_disc.check(build_disc.parse([path, "--check"]), say)
            except build_disc.Failure as failure:
                answer = ("bad", str(failure))
            except Exception as error:  # (a bug: shown, not swallowed)
                answer = ("bad", f"Something went wrong: {error!r}")
            self.events.put({"event": "checked-answer", "path": path, "answer": answer})
        threading.Thread(target=work, daemon=True).start()

    # ---------- the build

    def start(self):
        if not self.image or self.building:
            return
        os.makedirs(self.out, exist_ok=True)
        args = [self.image, "--out", self.out, "--gdi" if self.gdi else "--cdi"]
        art = self.settings.get("disc_art") if build_disc.DISC_ART else None
        if art:
            try:
                args += ["--cover", as_png(art), "--cover-fit", "letterbox" if self.settings.get("art_letterbox") else "crop"]
            except gdtex.CoverError as error:
                self.run = ("failed", f"The disc art: {error} Choose it again, or clear it.")
                self.redraw()
                return
        self.settings["last_build"] = {"image": self.image, "out": self.out, "gdi": self.gdi}
        save_settings(self.settings)
        options = build_disc.parse(args)
        self.build = build_disc.Build(options, self.events.put)
        self.rows, self.log, self.reading, self.writing, self.fraction, self.seconds_left = [], [], 0.0, False, 0.0, None
        self.run, self.show_log, self.build_highlight = ("running", None), False, None
        self.go("build", 0)
        try:
            self.log_file = open(os.path.join(self.out, "halo-dc-build.log"), "w", encoding="utf-8")
        except OSError:
            self.log_file = None

        def work():
            try:
                self.build.run()
            except build_disc.Failure as failure:
                self.events.put({"event": "error", "message": str(failure)})
            except Exception as error:  # (a bug: shown, not swallowed)
                self.events.put({"event": "error", "message": f"Something went wrong: {error!r}"})
            self.events.put({"event": "finished"})
        self.thread = threading.Thread(target=work, daemon=True)
        self.thread.start()

    def write(self, line):
        self.log.append(line)
        del self.log[:-2000]
        if self.log_file:
            self.log_file.write(line + "\n")
            self.log_file.flush()

    def pump(self):
        changed = False
        try:
            while True:
                self.handle(self.events.get_nowait())
                changed = True
        except queue.Empty:
            pass
        if changed or (self.screen == "updating" and not self.update_failed):
            self.redraw()
        elif self.music.process is not None and self.music.process.poll() is not None:
            self.music.sync(self.settings.get("menu_music"), self.music_on, self.music_volume, self.screen != "build")
        self.root.after(200, self.pump)

    def handle(self, event):
        kind = event.get("event")
        if kind == "checked-answer":
            if event["path"] == self.image:
                self.check = event["answer"]
                self.set_menu_focus(self.next_focus())
        elif kind == "update-checked":
            self.update_status = event["status"]
            self.update_release = event["release"] if event["release"] and event["release"].get("asset") else None
            self.update_note = None
            if self.update_release and not event["manual"]:
                self.maybe_notice()
            elif self.update_release and event["manual"]:
                self.maybe_notice()
        elif kind == "update-step":
            while len(self.update_steps) <= event["index"]:
                self.update_steps.append(("waiting", ""))
            self.update_steps[event["index"]] = (event["state"], event["detail"])
        elif kind == "update-progress":
            self.update_fraction = event["fraction"]
            self.update_steps[0] = ("working", event["detail"])
        elif kind == "update-failed":
            self.update_failed = "The update stopped: " + event["message"] if event["message"] != "stopped" else "Stopped. Nothing was changed."
            for k, (state, detail) in enumerate(self.update_steps):
                if state == "working":
                    self.update_steps[k] = ("failed", "")
                    break
        elif kind == "update-restart":
            self.music.stop()
            self.root.after(300, self.root.destroy)
        elif kind == "log":
            self.write((f"[{event['map']}] " if event.get("map") else "") + event["text"])
        elif kind == "read":
            self.reading = event["done"] / max(1, event["total"])
        elif kind == "start":
            self.rows = [{"name": m["name"], "step": "", "seconds": None} for m in event["maps"]]
            self.reading = None
        elif kind == "step":
            name, step = event.get("map"), event["step"]
            if step == "disc":
                self.writing = True
            else:
                for row in self.rows:
                    if row["name"] == name:
                        row["step"], row["seconds"] = step, event.get("seconds")
        elif kind == "eta":
            self.fraction, self.seconds_left = event["fraction"], event.get("seconds_left")
        elif kind == "done":
            self.write(f"Your disc is at {event['disc']} ({event['minutes']:.0f} minutes).")
            self.settings["last_build_minutes"] = event["minutes"]
            save_settings(self.settings)
            self.fraction, self.run = 1.0, ("done", event["disc"])
        elif kind == "error":
            self.write(event["message"])
            self.run = ("failed", event["message"])
        elif kind == "finished":
            if self.building:
                self.run = ("idle", None)
            if self.log_file:
                self.log_file.close()
                self.log_file = None
            if self.screen == "build":     # (the finished build stays on its screen; DONE lights)
                self.focus = 2
            self.set_menu_focus(self.next_focus())
            self.maybe_notice()

    def cancel(self):
        if self.build and self.building:
            self.build.cancel()
            self.write("Stopping…")

    def reveal(self, path, folder=False):
        if sys.platform == "win32":
            os.startfile(path if folder else str(Path(path).parent))
        elif sys.platform == "darwin":
            subprocess.run(["open", path] if folder else ["open", "-R", path])
        else:
            subprocess.run(["xdg-open", path if folder else str(Path(path).parent)])

    def close(self):
        if self.thread and self.thread.is_alive():
            if not messagebox.askyesno("KLANG!", "A disc is being built. Stop it and quit? (The maps made so far are kept: "
                                                 "building again carries on.)"):
                return
            self.build.cancel()
            time.sleep(0.5)
        self.music.stop()
        self.root.destroy()


def selftest_smooth(arguments: list) -> int:
    """--selftest-smooth OUT.txt (the windowed program in CI, win/build_windows.ps1): the window, the home screen drawn, one line to OUT.txt:
    'ok' and what was drawn (the scale, the images made on the canvas) or what is wrong"""
    out = arguments[0] if arguments else None

    def say(text):
        if out:
            Path(out).write_text(text + "\n")
        return 0 if text.startswith("ok") else 1
    try:
        register_fonts()
        if tk_raster:
            tk_raster.set_dpi_awareness()
        root = tk.Tk()
        window = Window(root)
        window.redraw()
        root.update_idletasks()
        images = [i for i in window.cv.find_all() if window.cv.type(i) == "image"]
        wide = max((int(root.tk.call("image", "width", window.cv.itemcget(i, "image"))) for i in images), default=0)
        patch = str(root.tk.call("info", "patchlevel"))
        root.destroy()
    except Exception as error:
        return say(f"failed: {error!r}")
    if not window.smooth:
        return say(f"not smooth (Pillow {'there' if tk_raster and tk_raster.Image else 'missing'}, Tk {patch})")
    if len(images) < 5 or wide < 700:
        return say(f"too little drawn: {len(images)} images, the widest {wide} pixels")
    return say(f"ok: scale {window.scale}, {len(images)} images on the canvas, the widest {wide} pixels")


def main() -> int:
    register_fonts()
    if tk_raster and not os.environ.get("KLANG_NO_SMOOTH"):
        tk_raster.set_dpi_awareness()     # (before the window: Windows then does not stretch its bitmap at 125% and more)
    root = tk.Tk()
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    Window(root, args[0] if args else None, after_update="--after-update" in sys.argv)
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
