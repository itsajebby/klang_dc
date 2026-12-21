#!/usr/bin/env python3
"""The baked sky's textures (phase N65): each map's sky, drawn by the game in Flycast at its own depth, baked into
the dome's texture (convert_map/sky_dome.py), once a sky model, kept with the maps.

    sky_bake.py MAP_NAME... [--width 1024 2048] [--force] [--shots DIR]

For each map (bloodgulch, sidewinder, ...): its sky model's textures are maps/sky/<model>-<width>.png (8-bit RGB,
the dome's (u, v); at 2048 the two 1024-wide halves side by side). A model already baked is skipped (the five skies
serve the 13 maps). To bake, the map is built with build.py --sky-look 17 (the sky sent at its own depth, so its
textures are perspective-correct as the Xbox drew them; its maps at time 0, so the clouds and stars hold still; the
hidden-sky test off) and the structure, models, HUD and lens flares off, and 84 shots of the sky alone (12 headings
by 7 pitches from the first player's eye, sky_capture.py) are sampled for each texel, from the shot whose centre is
nearest it. The sky is drawn at the eye (render_sky.c: 1/1024 of the camera's travel), so one bake is the sky from
anywhere on the map. Baking rebuilds build/dreamcast with the probe: rebuild the program after it.

The bake is the map's own data rendered: it stays on this machine with the maps (never committed). The converter
reads it (convert_map/plugins/bitmaps.py, --sky-panorama-width)."""

import argparse
import math
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_map import sky_dome  # noqa: E402
from image_diff import read_png  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SKY_DIR = ROOT / "maps" / "sky"
SHOTS_DIR = ROOT / "build" / "sky-shots"
CAMERA = re.compile(r"sky look: camera shot (\d+) forward (\S+) (\S+) (\S+) up (\S+) (\S+) (\S+) vfov (\S+) "
                    r"view (-?\d+) (-?\d+) (-?\d+) (-?\d+)")
# (the frame is drawn 70 degrees across a 4:3 view: 1.176 x tan(vfov / 2) x 4 / 3 at render_camera's 0.8397, the
# stitch's measure; sky_options.py)
FOV_SCALE = 1.176
MARGIN = 6
HIDE = "show_hud false\nset rasterizer_environment false\nset rasterizer_models false\nset rasterizer_lens_flares false"


def slug(name: str) -> str:
    return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")


def sky_models(map_name: str) -> list:
    """the map's sky models' tag names (the sky tags' model references)"""
    from convert_map.xbox_map import XboxMap
    from convert_map.sky_mean import reference
    unpacked = ROOT / "build" / "dreamcast" / "maps" / f"{map_name}.map"
    if not unpacked.exists():
        sys.exit(f"sky_bake: {unpacked} is not there: make_disc.sh --convert maps/{map_name}.map unpacks it")
    xmap = XboxMap(unpacked)
    names = []
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index != -1:
            names.append(xmap.tags[index].name)
    return names


class Camera:
    def __init__(self, forward, up, vfov, view):
        f = _unit(forward)
        r = _unit(_cross(f, up))
        self.f, self.r, self.u = f, r, _cross(r, f)
        self.x0, self.y0, self.x1, self.y1 = view
        self.w, self.h = self.x1 - self.x0, self.y1 - self.y0
        self.tv = math.tan(vfov / 2.0) * FOV_SCALE
        self.th = self.tv * self.w / self.h

    def project(self, d):
        z = _dot(d, self.f)
        if z <= 0.05:
            return None
        sx = (_dot(d, self.r) / z / self.th + 1.0) * self.w / 2.0 - 0.5
        sy = (1.0 - _dot(d, self.u) / z / self.tv) * self.h / 2.0 - 0.5
        if MARGIN <= sx <= self.w - 1 - MARGIN and MARGIN <= sy <= self.h - 1 - MARGIN:
            return sx, sy, z
        return None


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _unit(a):
    length = math.sqrt(_dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length)


class Shot:
    def __init__(self, path: Path, camera: Camera):
        width, height, channels, rows = read_png(path)
        self.camera, self.width, self.channels = camera, width, channels
        self.rows = rows

    def sample(self, sx, sy):
        """bilinear RGB at (sx, sy) in the view"""
        c = self.camera
        x, y = sx + c.x0, sy + c.y0
        x0, y0 = int(x), int(y)
        fx, fy = x - x0, y - y0
        n = self.channels
        r0, r1 = self.rows[y0], self.rows[y0 + 1]
        a, b = x0 * n, (x0 + 1) * n
        return tuple((r0[a + k] * (1 - fx) + r0[b + k] * fx) * (1 - fy) + (r1[a + k] * (1 - fx) + r1[b + k] * fx) * fy
                     for k in range(3))


def load_shots(folder: Path) -> list:
    text = (folder / "log.txt").read_text(errors="replace")
    cameras = {}
    for match in CAMERA.finditer(text):
        g = match.groups()
        cameras.setdefault(int(g[0]), Camera([float(v) for v in g[1:4]], [float(v) for v in g[4:7]], float(g[7]),
                                             [int(v) for v in g[8:12]]))
    shots = []
    for path in sorted(folder.glob("shot-*.png")):
        number = int(re.search(r"(\d+)$", path.stem).group(1))
        if number in cameras:
            shots.append(Shot(path, cameras[number]))
    return shots


def nearest_table(shots: list, step: float = 2.0) -> dict:
    """for directions on a grid of step degrees, the shots in order of how near their centre is"""
    table = {}
    for ei in range(int(180 / step) + 1):
        e = math.radians(-90 + ei * step)
        for ai in range(int(360 / step)):
            a = math.radians(ai * step)
            d = (math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e))
            order = sorted(range(len(shots)), key=lambda k: -_dot(d, shots[k].camera.f))
            table[ei, ai] = order[:6]
    return table


def bake(shots: list, width: int, height: int) -> bytes:
    """the dome's texture, rows of RGB bytes, each texel the mean of a few samples of its area"""
    table = nearest_table(shots)
    # (samples a texel: enough that each shot pixel is used, about 9 pixels a degree in a full-screen shot)
    su = max(1, round(9.0 * 360.0 / width))
    sv = max(1, round(9.0 * (90.0 - sky_dome.BOTTOM) / height))
    out = bytearray()
    for y in range(height):
        row = bytearray()
        for x in range(width):
            total = [0.0, 0.0, 0.0]
            count = 0
            for j in range(sv):
                for i in range(su):
                    u = (x + (i + 0.5) / su) / width
                    v = (y + (j + 0.5) / sv) / height
                    d = sky_dome.direction(u, v)
                    e = math.degrees(math.asin(max(-1.0, min(1.0, d[2]))))
                    a = math.degrees(math.atan2(d[1], d[0])) % 360.0
                    for k in table[int(round((e + 90) / 2.0)), int(round(a / 2.0)) % 180]:
                        projected = shots[k].camera.project(d)
                        if projected:
                            rgb = shots[k].sample(projected[0], projected[1])
                            total[0] += rgb[0]
                            total[1] += rgb[1]
                            total[2] += rgb[2]
                            count += 1
                            break
            row += bytes(min(255, int(t / max(count, 1) + 0.5)) for t in total)
        out += row
    return bytes(out)


def write_png(path: Path, width: int, height: int, rgb: bytes) -> None:
    raw = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def capture(map_name: str, folder: Path, still: bool) -> None:
    command = [sys.executable, str(ROOT / "dreamcast/tools/sky_capture.py"), map_name, "1", "49" if still else "17",
               str(folder),
               "--build", "--start", HIDE.replace("\n", "\\n")]
    print(f"sky_bake: {map_name}: the sweep ({' '.join(command[2:6])})", flush=True)
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if result.returncode or "84 shots" not in result.stdout:
        sys.exit(f"sky_bake: {map_name}: the sweep failed:\n{result.stdout[-2000:]}{result.stderr[-2000:]}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("maps", nargs="+")
    parser.add_argument("--width", type=int, nargs="+", default=[1024, 2048], choices=(1024, 2048))
    parser.add_argument("--force", action="store_true", help="bake again a sky already baked")
    parser.add_argument("--shots", type=Path, help="bake from this sweep's shots (sky_capture.py's folder): no build")
    parser.add_argument("--clouds", action="store_true",
                        help="the bake without the sky's moving layers (--sky-look +32), <model>-still-<width>.png, "
                             "for --sky-panorama-clouds, which draws them over the dome")
    args = parser.parse_args()
    SKY_DIR.mkdir(parents=True, exist_ok=True)
    for map_name in args.maps:
        for model in sky_models(map_name):
            targets = {w: SKY_DIR / f"{slug(model)}{'-still' if args.clouds else ''}-{w}.png" for w in args.width}
            if not args.force and all(t.exists() for t in targets.values()):
                print(f"sky_bake: {model}: baked ({', '.join(t.name for t in targets.values())})")
                continue
            folder = args.shots or SHOTS_DIR / (map_name + ("-still" if args.clouds else ""))
            if not args.shots:
                capture(map_name, folder, args.clouds)
            shots = load_shots(folder)
            if len(shots) < 80:
                sys.exit(f"sky_bake: {folder}: {len(shots)} shots, not the sweep's 84")
            for w, target in targets.items():
                height = 512
                rgb = bake(shots, w, height)
                write_png(target, w, height, rgb)
                print(f"sky_bake: {model}: {target}", flush=True)


if __name__ == "__main__":
    main()
