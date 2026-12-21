"""Smooth drawing for gui_tk's canvas (2026-12-21: "pixelated and jagged" on a PC).

Tk's canvas draws without antialiasing on Windows and has no transparency: every circle, arc and slanted line of the window is a
staircase. This module stands in for the canvas in the drawing code: the shapes (oval, polygon, line, rectangle, arc) go to
Pillow, drawn at SUPERSAMPLE times the size, premultiplied-averaged down (so an edge's fringe carries its own colour and no dark halo)
and put on the canvas as images with an alpha channel; the lettering (create_text) and everything else go to the real canvas.
Order is kept: shapes called one after another are one image, and a text, an image or any other call ends it.

Also the scale: on Windows the program says it is DPI-aware (set_dpi_awareness) and the window is SCALE times 800 x 600 pixels, so Windows
no longer stretches its bitmap; the drawing code keeps its 800 x 600 coordinates, this module multiplies them.

Without Pillow, or on a Tk before 8.6 (no PNG with alpha), available() is False and gui_tk draws as before."""

import base64
import io
import math
import os
import sys
import tkinter as tk
from tkinter import font as tkfont

try:
    from PIL import Image, ImageChops, ImageDraw, ImageFilter
except Exception:  # (no Pillow: the canvas draws as before)
    Image = ImageChops = ImageDraw = ImageFilter = None


def set_dpi_awareness() -> None:
    """Windows: this program draws at the screen's own scale (system aware: the scale is read once, at the start); call before the first window"""
    if sys.platform != "win32":
        return
    try:
        import ctypes
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except Exception:
            ctypes.windll.user32.SetProcessDPIAware()
    except Exception:
        pass


def available(root) -> bool:
    return Image is not None and float(root.tk.call("info", "patchlevel").rsplit(".", 1)[0]) >= 8.6


def display_scale(root) -> float:
    """device pixels per drawing pixel: Windows' scaling (100%, 125%, ...) from the DPI; 1 elsewhere (Tk's own scaling covers X11 and macOS)"""
    if os.environ.get("KLANG_SCALE"):      # (a test: draw at this scale on any system)
        return max(1.0, min(3.0, float(os.environ["KLANG_SCALE"])))
    if sys.platform != "win32":
        return 1.0
    try:
        return max(1.0, min(3.0, round(root.winfo_fpixels("1i") / 96.0 * 4) / 4))
    except Exception:
        return 1.0


class LogicalFont(tkfont.Font):
    """a font made SCALE times larger for the scaled canvas, measuring in drawing pixels, so the layout code (fit, wrap) stays as it was"""

    def __init__(self, *args, scale=1.0, **kwargs):
        self.scale = scale
        super().__init__(*args, **kwargs)

    def measure(self, text, **kwargs):
        return super().measure(text, **kwargs) / self.scale


def colour(value):
    """'#rrggbb' to (r, g, b, 255); '' and anything else to None"""
    if isinstance(value, str) and len(value) == 7 and value[0] == "#":
        return (int(value[1:3], 16), int(value[3:5], 16), int(value[5:7], 16), 255)
    return None


def numbers(args):
    out = []
    for a in args:
        if isinstance(a, (tuple, list)):
            out.extend(numbers(a))
        else:
            out.append(float(a))
    return out


def pairs(flat):
    return [(flat[i], flat[i + 1]) for i in range(0, len(flat) - 1, 2)]


def quadratic(p0, c, p1, steps=8):
    return [((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * c[0] + t * t * p1[0], (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * c[1] + t * t * p1[1])
            for t in (i / steps for i in range(1, steps + 1))]


def spline(points, closed):
    """Tk's smooth: the points are the control points of a quadratic spline through their midpoints (the ends stay)"""
    n = len(points)
    if n < 3:
        return points

    def mid(a, b):
        return ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    if closed:
        out = [mid(points[-1], points[0])]
        for i in range(n):
            out += quadratic(out[-1], points[i], mid(points[i], points[(i + 1) % n]))
        return out
    out = [points[0]]
    for i in range(1, n - 1):
        out += quadratic(out[-1], points[i], points[-1] if i == n - 2 else mid(points[i], points[i + 1]))
    return out


def lobe_points(c, t0, t1, r0, r1, wmax, n=60):
    """a tapered ribbon round C (gui_tk's ribbon): its outer and inner edges, from angle T0 to T1 degrees"""
    outer, inner = [], []
    for i in range(n + 1):
        u = i / n
        a = math.radians(t0 + (t1 - t0) * u)
        rr = r0 + (r1 - r0) * u
        w = wmax * math.sin(math.pi * u) ** 0.9 / 2
        outer.append((c[0] + (rr + w) * math.cos(a), c[1] + (rr + w) * math.sin(a)))
        inner.append((c[0] + (rr - w) * math.cos(a), c[1] + (rr - w) * math.sin(a)))
    return outer, inner


class RasterCanvas:
    """what gui_tk's drawing code calls on the canvas; see the module's words"""

    def __init__(self, canvas, scale=1.0, supersample=None, keep_png=False):
        self.canvas = canvas
        self.scale = scale
        self.ss = supersample or (3 if scale < 1.5 else 2)
        self.ops, self.tags, self.box = [], None, None
        self.photos = {}                    # (canvas item: its image, kept alive while the item is)
        self.cache = {}                     # (a batch of shapes already made: its image and place)
        self.keep_png = keep_png            # (the test harness: the PNG of each image item, as the replay needs it)
        self.png = {}
        self.zoomed = {}

    # ---- what is not a shape: the real canvas, after the shapes called before it
    def __getattr__(self, name):
        attribute = getattr(self.canvas, name)
        if callable(attribute):
            def call(*args, **kwargs):
                self.flush()
                return attribute(*args, **kwargs)
            return call
        return attribute

    def bind(self, sequence, function, add=None):
        scale = self.scale

        def scaled(event):
            event.x, event.y = int(event.x / scale), int(event.y / scale)
            return function(event)
        return self.canvas.bind(sequence, scaled, add)

    def delete(self, *tags):
        self.flush()
        for tag in tags:
            for item in (self.canvas.find_all() if tag == "all" else self.canvas.find_withtag(tag)):
                self.photos.pop(item, None)
                self.png.pop(item, None)
        return self.canvas.delete(*tags)

    def create_text(self, x, y, **options):
        self.flush()
        return self.canvas.create_text(x * self.scale, y * self.scale, **options)

    def create_image(self, x, y, image=None, **options):
        self.flush()
        if self.scale != 1.0 and image is not None:
            image = self.zoom(image)
        item = self.canvas.create_image(x * self.scale, y * self.scale, image=image, **options)
        self.photos[item] = image
        return item

    def zoom(self, image):
        key = (str(image), self.scale)
        if key not in self.zoomed:
            up, down = {1.25: (5, 4), 1.5: (3, 2), 1.75: (7, 4), 2.0: (2, 1), 2.25: (9, 4), 2.5: (5, 2), 2.75: (11, 4), 3.0: (3, 1)}.get(self.scale, (1, 1))
            self.zoomed[key] = image.zoom(up, up).subsample(down, down) if (up, down) != (1, 1) else image
        return self.zoomed[key]

    # ---- the shapes
    def shape(self, kind, args, options):
        tags = options.get("tags", ())
        tags = (tags,) if isinstance(tags, str) else tuple(tags)
        named = [options.get(k) for k in ("fill", "outline") if options.get(k) and colour(options.get(k)) is None]
        if options.get("dash") or named:     # (a dash, or a colour not given as #rrggbb: the real canvas)
            return self.passthrough(kind, args, options)
        if self.ops and tags != self.tags:
            self.flush()
        self.tags = tags
        flat = numbers(args)
        width = float(options.get("width", 1) or 1)
        if kind == "rectangle" or kind == "oval" or kind == "arc":
            xs, ys = flat[0::2][:2], flat[1::2][:2]
            xs, ys = (min(xs), max(xs)), (min(ys), max(ys))
        else:
            xs, ys = flat[0::2], flat[1::2]
        reach = width / 2 + 1
        box = (min(xs) - reach, min(ys) - reach, max(xs) + reach, max(ys) + reach)
        if kind == "line" and options.get("smooth"):
            box = (box[0] - 2, box[1] - 2, box[2] + 2, box[3] + 2)
        self.box = box if self.box is None else (min(self.box[0], box[0]), min(self.box[1], box[1]), max(self.box[2], box[2]), max(self.box[3], box[3]))
        self.ops.append((kind, tuple(flat), tuple(sorted((k, v if not isinstance(v, (list, tuple)) else tuple(v)) for k, v in options.items() if k != "tags"))))
        return None

    def passthrough(self, kind, args, options):
        """a shape Pillow does not draw here (dashes): the real canvas, scaled"""
        self.flush()
        flat = numbers(args)
        options = dict(options)
        if "width" in options:
            options["width"] = float(options["width"]) * self.scale
        if options.get("dash"):
            options["dash"] = tuple(int(d * self.scale) for d in options["dash"])
        return getattr(self.canvas, "create_" + kind)(*[v * self.scale for v in flat], **options)

    def create_oval(self, *args, **options):
        return self.shape("oval", args, options)

    def create_polygon(self, *args, **options):
        return self.shape("polygon", args, options)

    def create_line(self, *args, **options):
        return self.shape("line", args, options)

    def create_rectangle(self, *args, **options):
        return self.shape("rectangle", args, options)

    def create_arc(self, *args, **options):
        return self.shape("arc", args, options)

    # ---- the batch, drawn
    def flush(self):
        if not self.ops:
            return
        ops, tags, box = tuple(self.ops), self.tags, self.box
        self.ops, self.tags, self.box = [], None, None
        scale = self.scale
        x0, y0 = max(0, math.floor(box[0] * scale)), max(0, math.floor(box[1] * scale))
        x1 = min(math.ceil(self.canvas_width() * 1.0), math.ceil(box[2] * scale))
        y1 = min(math.ceil(self.canvas_height() * 1.0), math.ceil(box[3] * scale))
        if x1 <= x0 or y1 <= y0:
            return
        key = (scale, x0, y0, x1, y1, ops)
        hit = self.cache.get(key)
        if hit is None:
            png = self.render(ops, x0, y0, x1 - x0, y1 - y0)
            if len(self.cache) > 600:
                self.cache.clear()
            hit = self.cache[key] = (self.make_photo(png), png)
        photo, png = hit
        item = self.canvas.create_image(x0, y0, image=photo, anchor="nw", tags=tags)
        self.photos[item] = photo
        if self.keep_png:
            self.png[item] = (x0, y0, png)

    def canvas_width(self):
        return int(float(self.canvas.cget("width")))

    def canvas_height(self):
        return int(float(self.canvas.cget("height")))

    def make_photo(self, png):
        return tk.PhotoImage(data=base64.b64encode(png), format="png") if not self.keep_png else None

    def render(self, ops, x0, y0, w, h):
        ss, scale = self.ss, self.scale
        image = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
        draw = ImageDraw.Draw(image)

        def dev(points):
            return [((x * scale - x0) * ss, (y * scale - y0) * ss) for x, y in points]
        for kind, flat, items in ops:
            o = dict(items)
            fill, outline = colour(o.get("fill")), colour(o.get("outline"))
            line_width = max(1.0, float(o.get("width", 1) or 1) * scale * ss)
            if kind in ("oval", "rectangle", "arc"):
                (ax, ay), (bx, by) = dev([(min(flat[0], flat[2]), min(flat[1], flat[3])), (max(flat[0], flat[2]), max(flat[1], flat[3]))])
            if kind == "oval":
                if fill:
                    draw.ellipse([ax, ay, bx, by], fill=fill)
                if outline:
                    half = line_width / 2
                    draw.ellipse([ax - half, ay - half, bx + half, by + half], outline=outline, width=max(1, round(line_width)))
            elif kind == "rectangle":
                if fill:
                    draw.rectangle([ax, ay, bx, by], fill=fill)
                if outline:
                    half = line_width / 2
                    draw.rectangle([ax - half, ay - half, bx + half, by + half], outline=outline, width=max(1, round(line_width)))
            elif kind == "arc":
                start, extent = float(o.get("start", 0)), float(o.get("extent", 90))
                low, high = min(start, start + extent), max(start, start + extent)
                half = line_width / 2
                if outline:
                    draw.arc([ax - half, ay - half, bx + half, by + half], -high, -low, fill=outline, width=max(1, round(line_width)))
            elif kind == "polygon":
                points = pairs(list(flat))
                if o.get("smooth"):
                    points = spline(points, True)
                points = dev(points)
                if len(points) >= 3 and fill:
                    draw.polygon(points, fill=fill)
                if outline and len(points) >= 2:
                    draw.line(points + [points[0]], fill=outline, width=max(1, round(line_width)), joint="curve")
            else:
                points = pairs(list(flat))
                if o.get("smooth"):
                    points = spline(points, False)
                points = dev(points)
                if fill and len(points) >= 2:
                    width = max(1, round(line_width))
                    draw.line(points, fill=fill, width=width, joint="curve")
                    if o.get("capstyle") == "round" and width > 2:
                        r = width / 2
                        for px, py in (points[0], points[-1]):
                            draw.ellipse([px - r, py - r, px + r, py + r], fill=fill)
        small = image.convert("RGBa").reduce(ss).convert("RGBA") if ss > 1 else image
        out = io.BytesIO()
        small.save(out, "PNG", compress_level=1)
        return out.getvalue()

    # ---- the glass slivers round the orb (the user, 2026-12-21: their translucency and edges); mac/KlangArt.swift's glassLobe draws the same
    def glass_lobe(self, c, orb_r, t0, t1, r0, r1, w, tags=()):
        """a soft translucent band (nested ribbons, clearest at its edges), its edge a thin bright line fading out toward the tips and fainter
        across the orb's face (a disc of radius ORB_R at C), with a soft glow: alpha the canvas cannot do, made here"""
        self.flush()
        tags = (tags,) if isinstance(tags, str) else tuple(tags)
        outer, inner = lobe_points(c, t0, t1, r0, r1, w)
        xs, ys = [p[0] for p in outer + inner], [p[1] for p in outer + inner]
        scale = self.scale
        x0, y0 = max(0, math.floor((min(xs) - 12) * scale)), max(0, math.floor((min(ys) - 12) * scale))
        x1, y1 = min(self.canvas_width(), math.ceil((max(xs) + 12) * scale)), min(self.canvas_height(), math.ceil((max(ys) + 12) * scale))
        if x1 <= x0 or y1 <= y0:
            return
        key = ("lobe", scale, x0, y0, x1, y1, tuple(c), orb_r, t0, t1, r0, r1, w)
        hit = self.cache.get(key)
        if hit is None:
            png = self.render_lobe(c, orb_r, t0, t1, r0, r1, w, x0, y0, x1 - x0, y1 - y0)
            hit = self.cache[key] = (self.make_photo(png), png)
        photo, png = hit
        item = self.canvas.create_image(x0, y0, image=photo, anchor="nw", tags=tags)
        self.photos[item] = photo
        if self.keep_png:
            self.png[item] = (x0, y0, png)

    def render_lobe(self, c, orb_r, t0, t1, r0, r1, w, x0, y0, width, height):
        ss, scale = self.ss, self.scale
        size = (width * ss, height * ss)

        def dev(points):
            return [((x * scale - x0) * ss, (y * scale - y0) * ss) for x, y in points]
        # the glass: ten nested ribbons, each narrower and a little more opaque (alpha adding up as the layers would)
        fill = Image.new("L", size, 0)
        draw = ImageDraw.Draw(fill)
        layers = 10
        for k in range(layers):
            f = 1 - k / layers * 0.92
            outer, inner = lobe_points(c, t0, t1, r0, r1, w * f)
            alpha = 1 - (1 - 0.06) * (1 - 0.036) ** k
            draw.polygon(dev(outer + inner[::-1]), fill=round(alpha * 255))
        # the edge: its line fades out over the last 22% of the length toward each tip
        edge = Image.new("L", size, 0)
        draw = ImageDraw.Draw(edge)
        outer, inner = lobe_points(c, t0, t1, r0, r1, w)
        n = len(outer) - 1
        ring = [(p, i / n) for i, p in enumerate(outer)] + [(p, 1 - i / n) for i, p in enumerate(inner[::-1])]
        points = dev([p for p, _ in ring])
        width_px = max(1, round(1.1 * scale * ss))
        for i in range(len(points)):
            q = (i + 1) % len(points)
            u = (ring[i][1] + ring[q][1]) / 2
            value = round(255 * min(1.0, u / 0.22, (1 - u) / 0.22)) if 0 < u < 1 else 0
            draw.line([points[i], points[q]], fill=max(0, value), width=width_px)
            r = width_px / 2
            draw.ellipse([points[i][0] - r, points[i][1] - r, points[i][0] + r, points[i][1] + r], fill=max(0, round(255 * min(1.0, ring[i][1] / 0.22, (1 - ring[i][1]) / 0.22))))
        # across the orb's face the edge is fainter (0.3 against 0.8)
        orb = Image.new("L", size, 0)
        (cx, cy), = dev([tuple(c)])
        rr = orb_r * scale * ss
        ImageDraw.Draw(orb).ellipse([cx - rr, cy - rr, cx + rr, cy + rr], fill=255)
        inside = ImageChops.multiply(edge, orb)
        outside = ImageChops.subtract(edge, inside)
        edge = ImageChops.add(outside.point(lambda v: v * 0.8), inside.point(lambda v: v * 0.3))
        glow = edge.filter(ImageFilter.GaussianBlur(3 * scale * ss)).point(lambda v: min(255, v * 0.9))
        out = Image.new("RGBA", size, (0, 0, 0, 0))
        for rgb, mask in (((255, 173, 102), fill), ((255, 128, 66), glow), ((255, 199, 153), edge)):
            layer = Image.new("RGBA", size, rgb + (0,))
            layer.putalpha(mask)
            out = Image.alpha_composite(out, layer)
        small = out.convert("RGBa").reduce(ss).convert("RGBA") if ss > 1 else out
        buffer = io.BytesIO()
        small.save(buffer, "PNG", compress_level=1)
        return buffer.getvalue()
