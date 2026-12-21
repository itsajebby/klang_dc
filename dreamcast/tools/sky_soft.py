#!/usr/bin/env python3
"""The skies' bakes drawn in software (phase BLD; the user's pick, 2026-12-02: "let's try our own software renderer for the
sky bake"): every file the converter's sky reads, made from the map's own sky model, with no game build, no Flycast and
no numpy, the same bytes on every system. It replaces sky_bake.py's Flycast shots, sky_rebake.py's 8-bit textures,
sky_ring_strip.py's numpy and sky_vq_fit.py's numpy fit, for the port's disc and the builder's alike.

    sky_soft.py UNPACKED_MAP... [--out maps/sky] [--jobs N]

For each sky model of the maps (the five skies serve the 13 maps), into OUT (default maps/sky, sky_panorama.SKY_DIR):
  <slug>-1024.png                 the dome's texture (sky_dome.py's (u, v)): every part of the model drawn
  deck/<slug>-still-1024.png      a sky with a cloud deck (sky_deck.find): its moving layers left out (the deck draws them)
  ring/<slug>-ring.bin            the ring strip (sky_ring.py's file), or the mark that the sky has none
  ring/<slug>[-still]-1024-noring.png   a sky with a ring strip: its dome without the ring part (the strip draws it)
  and the encodings the shipping recipe reads (--sky-vq-fit fit-dither: sky_panorama._halves, the fit host/vq_fit.c)

The drawing is host/sky_render.c's: each texel's directions (sky_bake.py's 3 x 2 a texel, each four rays half a shot
pixel apart) cast into the parts in the model's order, each part's maps sampled bilinearly at the level a shot's pixel
would take (the Xbox's own levels, decoded here), its pixel shader evaluated (nv2a_combiners.py's), blended over the frame
(the sky tag's outdoor fog colour behind) and rounded to 8 bits a layer. The maps at time 0, as the bake's were.

The ring strip's ribbon (its corners, the texture's columns) is the one sky_ring_strip.py chose from the ring's
silhouette, kept in sky_soft_rings.json keyed to the ring part and its map (the silhouette's arithmetic is the C
library's sines and arcsines, which systems round differently: the chosen corners are carried instead, about 1 KB a
ring); its texture is baked here through the ribbon as sky_ring_strip.py's was, and encoded by the fit."""

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from convert_map import host_tool, images, pvr, sky_deck, sky_dome, sky_panorama, sky_ring, vq  # noqa: E402
from convert_map import geometry as G  # noqa: E402
from convert_map import materials as M  # noqa: E402
from convert_map.sky_mean import SKY_OUTDOOR_FOG_COLOR, reference  # noqa: E402
from convert_map.xbox_bitmaps import bitmaps_of, decode_level  # noqa: E402
from convert_map.xbox_map import XboxMap, group_name  # noqa: E402

HERE = Path(__file__).resolve().parent
RINGS = HERE / "sky_soft_rings.json"
WIDTH, HEIGHT = 1024, sky_panorama.HEIGHT
SAMPLES_U = max(1, round(9.0 * 360.0 / WIDTH))
SAMPLES_V = max(1, round(9.0 * (90.0 - -30.0) / HEIGHT))
DRAWN_GROUPS = ("sotr", "schi", "scex")
# (the skies the port bakes: the multiplayer maps' five (sky_bake.py's, phase N65); the menu's sky (ui.map's sky_ui) is
# drawn by the game, unbaked)
BAKED = ("sky\\mp clear afternoon\\mp clear afternoon", "sky\\sky_sidewinder\\sky_sidewinder", "sky\\mp_dusk\\mp_dusk",
         "sky\\sky_x10\\sky_x10", "sky\\space\\space")
FUNCTION_ONE, FUNCTION_ZERO, FUNCTION_SLIDE = 0, 1, 6
# (a map's flags: generic's unfiltered, u-clamped, v-clamped; chicago's unfiltered, alpha replicate, u-clamped, v-clamped.
# Unfiltered is drawn filtered, as the console's sky and the Flycast bake drew it)
CLAMPED = {True: (1 << 1, 1 << 2), False: (1 << 2, 1 << 3)}
MODEL_BASE_MAP_SCALE = 0x30     # (struct model's: a vertex's texture coordinate is its pair over 32767 times it)


def refuse(why: str):
    raise SystemExit(f"sky_soft: {why}")


# ---------- the sky model's parts

def _animated_offset(function: int, period: float, phase: float, scale: float, name: str) -> float:
    """the animation's term at time 0 (shaders.c's shader_texture_animation_evaluate: the function of (phase + 0) /
    period, times the scale); only the functions the skies use"""
    period = period or 1.0
    if function == FUNCTION_ONE:
        return scale
    if function == FUNCTION_ZERO:
        return 0.0
    if function == FUNCTION_SLIDE:
        x = phase / period
        return (x - int(x // 1)) * scale
    if scale == 0.0:
        return 0.0
    refuse(f"{name}: a map animated by function {function}, which the software sky does not draw")


class Part:
    def __init__(self, xmap, tag, source, textures):
        d = xmap.data
        group = group_name(tag.group)
        generic = group == "sotr"
        self.name = tag.name
        self.shader = M.read_transparent(xmap, tag, generic)
        if self.shader.first_map_type or self.shader.flags & (M.TRANSPARENT_FLAG_FIRST_MAP_SCREEN |
                                                              M.TRANSPARENT_FLAG_SCALE_FIRST_MAP_WITH_DISTANCE):
            refuse(f"{tag.name}: its first map is not a plain 2D map")
        if self.shader.fade_mode:
            refuse(f"{tag.name}: faded by the angle it is seen at")
        self.config = M.generic_config(xmap, self.shader, False)[0] if generic else M.chicago_config(xmap, self.shader, tag)
        size, bitmap_at = (M.GENERIC_MAP_SIZE, M.GENERIC_MAP_BITMAP) if generic else (M.CHICAGO_MAP_SIZE, M.CHICAGO_MAP_BITMAP)
        scale_at, animation_at = (M.GENERIC_MAP_SCALE, M.GENERIC_MAP_ANIMATION) if generic else (
            M.CHICAGO_MAP_SCALE, M.CHICAGO_MAP_ANIMATION)
        self.maps, self.moving, self.widths = [], False, []
        for m in xmap.block(tag.offset + M.TRANSPARENT_MAPS, size)[:4]:
            flags = struct.unpack_from("<H", d, m)[0]
            u_scale, v_scale, u_offset, v_offset, rotation = struct.unpack_from("<5f", d, m + scale_at)
            animation = struct.unpack_from("<hhfffhhfffhhfff", d, m + animation_at)
            bitmap = reference(xmap, m + bitmap_at)
            u_offset += _animated_offset(*animation[1:5], tag.name)
            v_offset += _animated_offset(*animation[6:10], tag.name)
            angle = _animated_offset(*animation[11:15], tag.name) + rotation
            if angle % 360.0:
                refuse(f"{tag.name}: a map turned {angle} degrees at time 0")
            for k in (0, 5, 10):
                function, period, scale = animation[k + 1], animation[k + 2], animation[k + 4]
                if function >= 2 and scale != 0.0 and period != 0.0 and bitmap != -1 and textures.width(bitmap) >= 128:
                    # (dc_xbox_native.c's sky_part_moving: a map of 128 texels or more that slides or turns)
                    self.moving = True
            u_clamped, v_clamped = CLAMPED[generic]
            self.maps.append((textures.index(bitmap) if bitmap != -1 else -1, bool(flags & u_clamped),
                              bool(flags & v_clamped), u_scale or 1.0, v_scale or 1.0, u_offset, v_offset))
        self.ring = tag.name.rsplit("\\", 1)[-1].startswith("ring")
        self.positions, self.uvs, self.triangles = source

    def pack(self) -> bytes:
        c = self.config

        def word(name, i=None):
            value = c.get(name, 0)
            return (value[i] if isinstance(value, list) else 0) if i is not None else value
        out = bytearray(struct.pack("<I", self.shader.blend))
        maps = self.maps + [(-1, False, False, 1.0, 1.0, 0.0, 0.0)] * (4 - len(self.maps))
        for texture, clamp_u, clamp_v, us, vs, uo, vo in maps:
            out += struct.pack("<iII4d", texture, clamp_u, clamp_v, us, vs, uo, vo)
        out += struct.pack("<5I", word("combiner_count"), word("final_combiner_inputs_abcd"),
                           word("final_combiner_inputs_efg"), word("final_combiner_constant_0"),
                           word("final_combiner_constant_1"))
        for i in range(8):
            out += struct.pack("<6I", word("rgb_inputs", i), word("rgb_outputs", i), word("alpha_inputs", i),
                               word("alpha_outputs", i), word("constant_0", i), word("constant_1", i))
        out += struct.pack("<I", len(self.triangles))
        for triangle in self.triangles:
            for corner in triangle:
                out += struct.pack("<5d", *self.positions[corner], *self.uvs[corner])
        return bytes(out)


class Textures:
    """the maps the parts sample: every level of each, as the Xbox's own (decode_level), RGBA bytes"""

    def __init__(self, xmap):
        self.xmap = xmap
        self.bitmaps = {b.tag_index: b for b in bitmaps_of(xmap) if b.bitmap_index == 0}
        self.order, self.levels = [], []

    def width(self, tag_index: int) -> int:
        return self.bitmaps[tag_index].width if tag_index in self.bitmaps else 0

    def index(self, tag_index: int) -> int:
        if tag_index not in self.order:
            bitmap = self.bitmaps.get(tag_index)
            if bitmap is None or bitmap.layers != 1:
                refuse(f"{self.xmap.tags[tag_index].name}: not a 2D bitmap")
            levels = []
            for level in range(bitmap.levels):
                w, h, texels = decode_level(self.xmap.data, bitmap, level)
                levels.append((w, h, b"".join(struct.pack("<4B", t >> 16 & 255, t >> 8 & 255, t & 255, t >> 24 & 255)
                                               for t in texels)))
            self.order.append(tag_index)
            self.levels.append(levels)
        return self.order.index(tag_index)

    def pack(self) -> bytes:
        out = bytearray(struct.pack("<I", len(self.levels)))
        for levels in self.levels:
            out += struct.pack("<I", len(levels))
            for w, h, rgba in levels:
                out += struct.pack("<II", w, h) + rgba
        return bytes(out)


class Sky:
    """a sky model: its parts in the model's order (each geometry's parts), their maps"""

    def __init__(self, xmap, model_index: int, fog):
        self.xmap = xmap
        self.index = model_index
        self.model = xmap.tags[model_index]
        self.name = self.model.name
        self.slug = sky_panorama.slug(self.name)
        self.clear = [min(max(int(round(c * 255.0)), 0), 255) for c in fog]
        self.textures = Textures(xmap)
        self.parts, self.left_out = [], []
        reader = G.Reader(xmap)
        d = xmap.data
        shaders = reader.block(0, self.model.offset + G.MODEL_SHADERS, G.SHADER_REFERENCE_SIZE)
        scale_u, scale_v = (s or 1.0 for s in struct.unpack_from("<2f", d, self.model.offset + MODEL_BASE_MAP_SCALE))
        for geometry in reader.block(0, self.model.offset + G.MODEL_GEOMETRIES, G.GEOMETRY_SIZE):
            for at in reader.block(0, geometry + G.GEOMETRY_PARTS, G.PART_SIZE):
                source = reader.part(self.model, at, shaders, set())
                shader_index = struct.unpack_from("<h", d, at + G.PART_SHADER_INDEX)[0]
                tag = reader.tag(G.u32(d, shaders[shader_index] + 12)) if 0 <= shader_index < len(shaders) else None
                if tag is None or source.reason:
                    refuse(f"{self.name}: a part that cannot be read ({source.reason or 'no shader'})")
                if group_name(tag.group) not in DRAWN_GROUPS:
                    # (the dusk sky's water, shader_transparent_water: the console's sky does not draw it, and the
                    # Flycast bake showed the fog colour there)
                    self.left_out.append(f"{tag.name.rsplit(chr(92), 1)[-1]} ({group_name(tag.group)})")
                    continue
                uvs = [(u / 32767.0 * scale_u, v / 32767.0 * scale_v) for u, v in source.uvs]
                self.parts.append(Part(xmap, tag, (source.positions, uvs, source.triangles), self.textures))
        # (phase SKV: a sky reaching below the dome's lowest ring is drawn on the sphere; the converter finds the same,
        # sky_dome.layout_of_model)
        self.layout = sky_dome.layout_for(min(sky_dome.lowest_elevation(part.positions) for part in self.parts))
        if self.layout is not sky_dome.layout_of_model(xmap, model_index):
            refuse(f"{self.name}: the converter's layout is not the parts'")

    def scene(self, path: Path) -> None:
        body = b"".join(part.pack() for part in self.parts)
        path.write_bytes(b"SKS1" + self.textures.pack() + struct.pack("<I", len(self.parts)) + body)

    def ring_part(self):
        rings = [k for k, part in enumerate(self.parts) if part.ring]
        if len(rings) > 1:
            refuse(f"{self.name}: two ring parts")
        return rings[0] if rings else None

    def ring_key(self) -> str:
        """the ring part's geometry and map, hashed: what the carried ribbon was chosen from"""
        part = self.parts[self.ring_part()]
        digest = hashlib.sha256(self.name.encode() + b"\0")
        digest.update(struct.pack(f"<{len(part.positions) * 3}d", *(c for p in part.positions for c in p)))
        digest.update(struct.pack(f"<{len(part.uvs) * 2}d", *(c for uv in part.uvs for c in uv)))
        digest.update(struct.pack(f"<{len(part.triangles) * 3}I", *(i for t in part.triangles for i in t)))
        for w, h, rgba in self.textures.levels[part.maps[0][0]][:1]:
            digest.update(struct.pack("<II", w, h) + rgba)
        return digest.hexdigest()[:40]


def sky_model_names(xmap) -> list:
    """the map's baked sky models' tag names (no part read)"""
    out = []
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index != -1 and xmap.tags[index].offset >= 0 and xmap.tags[index].name in BAKED and \
                xmap.tags[index].name not in out:
            out.append(xmap.tags[index].name)
    return out


def skies_of(xmap) -> list:
    out, seen = [], set()
    for sky in xmap.tags_of("sky "):
        index = reference(xmap, sky.offset)
        if index == -1 or index in seen or xmap.tags[index].offset < 0 or xmap.tags[index].name not in BAKED:
            continue
        seen.add(index)
        out.append(Sky(xmap, index, struct.unpack_from("<3f", xmap.data, sky.offset + SKY_OUTDOOR_FOG_COLOR)))
    return out


# ---------- drawing

def dome(sky: Sky, scene: Path, parts: list) -> list:
    """the dome's texture with these parts drawn: texels (0xFFRRGGBB), raster order"""
    with tempfile.TemporaryDirectory(prefix="sky-soft-") as tmp:
        out = Path(tmp) / "dome.rgb"
        subprocess.run([str(host_tool.built("sky_render")), "dome", str(scene), str(out), str(WIDTH), str(HEIGHT),
                        str(SAMPLES_U), str(SAMPLES_V), *map(str, sky.clear), ",".join(map(str, parts)),
                        sky.layout.name], check=True)
        rgb = out.read_bytes()
    return [0xFF000000 | rgb[i] << 16 | rgb[i + 1] << 8 | rgb[i + 2] for i in range(0, len(rgb), 3)]


def write_png(path: Path, texels: list, layout=sky_dome.HEMISPHERE) -> None:
    """the bake's PNG; one on a layout other than the hemisphere names it (sky_dome.png_chunk, after IHDR)"""
    import sky_bake
    path.parent.mkdir(parents=True, exist_ok=True)
    rgb = b"".join(struct.pack("<3B", t >> 16 & 255, t >> 8 & 255, t & 255) for t in texels)
    partial = path.with_name(f".{path.name}.part")
    sky_bake.write_png(partial, WIDTH, HEIGHT, rgb)
    chunk = sky_dome.png_chunk(layout)
    if chunk:
        blob = partial.read_bytes()
        partial.write_bytes(blob[:33] + chunk + blob[33:])
    os.replace(partial, path)


def strip(sky: Sky, scene: Path, ribbon: dict) -> bytes:
    """the ring strip's file: its texture baked through the carried ribbon (host/sky_render.c strip) and encoded by the
    fit, ARGB4444 VQ (sky_ring_strip.py's encode_strip), and the ribbon's geometry block"""
    block = bytes.fromhex(ribbon["geometry"])
    block = block + bytes(sky_ring.GEOM_BYTES - len(block))
    vertices, triangles = sky_ring.unpack_geometry(block)
    corners = [v[:3] for v in vertices]
    bounds = [round(v[3] * sky_ring.STRIP_SIZE) for v in vertices[::2]]
    with tempfile.TemporaryDirectory(prefix="sky-soft-") as tmp:
        geometry = Path(tmp) / "ribbon.bin"
        geometry.write_bytes(struct.pack("<I", len(corners)) +
                             b"".join(struct.pack("<3d", *c) for c in corners) +
                             struct.pack(f"<I{len(bounds)}i", len(bounds), *bounds))
        out = Path(tmp) / "strip.rgba"
        subprocess.run([str(host_tool.built("sky_render")), "strip", str(scene), str(out), str(sky.ring_part()),
                        str(geometry)], check=True)
        rgba = out.read_bytes()
    size = sky_ring.STRIP_SIZE
    texels = [rgba[i + 3] << 24 | rgba[i] << 16 | rgba[i + 1] << 8 | rgba[i + 2] for i in range(0, len(rgba), 4)]
    blocks = pvr.vq_blocks(size, size, texels)
    word = pvr.texture_word(pvr.ARGB4444, True, False)
    codebook, indices = vq.quantize_fit(blocks, pvr.ARGB4444)
    data, skip = pvr.encode_vq(codebook, [indices], pvr.ARGB4444)
    decoded = pvr.decode(data, word, size, size, skip)[0][2]
    psnr = images.psnr(decoded, texels, True)
    padded = data + bytes(-len(data) % 32)
    return sky_ring.FILE_HEADER.pack(sky_ring.FILE_MAGIC, 1, word, skip, len(padded), psnr, len(vertices),
                                     len(triangles)) + padded + block


def make(sky: Sky, out: Path, rings: dict) -> list:
    """every file of the sky into out; [(file, seconds)]"""
    made = []
    with tempfile.TemporaryDirectory(prefix="sky-soft-") as tmp:
        scene = Path(tmp) / "scene.bin"
        sky.scene(scene)
        every = list(range(len(sky.parts)))
        still = [k for k in every if not sky.parts[k].moving]
        deck = sky_deck.find(sky.xmap, sky.index) is not None
        ring = sky.ring_part()
        ribbon = None
        if ring is not None:
            ribbon = rings.get(sky.name)
            if ribbon is None:
                refuse(f"{sky.name}: a ring part and no carried ribbon for it ({RINGS.name})")
            if ribbon.get("key") != sky.ring_key():
                refuse(f"{sky.name}: the ring part is not the one the carried ribbon was chosen from")
            if not ribbon.get("strip"):
                ribbon = None
        targets = [(out / f"{sky.slug}-{WIDTH}.png", every)]
        if deck:
            targets.append((out / "deck" / f"{sky.slug}-still-{WIDTH}.png", still))
        if ribbon:
            targets.append((out / "ring" / f"{sky.slug}-{WIDTH}-noring.png", [k for k in every if k != ring]))
            if deck:
                targets.append((out / "ring" / f"{sky.slug}-still-{WIDTH}-noring.png", [k for k in still if k != ring]))
        for path, parts in targets:
            started = time.time()
            write_png(path, dome(sky, scene, parts), sky.layout)
            made.append((path, time.time() - started))
        started = time.time()
        strip_file = out / "ring" / f"{sky.slug}-ring.bin"
        strip_file.parent.mkdir(parents=True, exist_ok=True)
        if ribbon:
            strip_file.write_bytes(strip(sky, scene, ribbon))
        else:
            strip_file.write_bytes(sky_ring.FILE_HEADER.pack(sky_ring.FILE_MAGIC, 0, 0, 0, 0, 0.0, 0, 0))
        made.append((strip_file, time.time() - started))
    # (the encoding the shipping recipe's dome reads, --sky-vq-fit fit-dither: made once here, not by each conversion)
    used = out / "ring" / f"{sky.slug}{'-still' if deck else ''}-{WIDTH}-noring.png" if ribbon else \
        out / "deck" / f"{sky.slug}-still-{WIDTH}.png" if deck else out / f"{sky.slug}-{WIDTH}.png"
    started = time.time()
    sky_panorama._halves(used, fit=True, dither=sky_panorama.DITHER_AMPLITUDE)
    made.append((sky_panorama.cache_path(used, fit=True, dither=sky_panorama.DITHER_AMPLITUDE), time.time() - started))
    return made


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("maps", nargs="+", type=Path, help="unpacked Xbox maps")
    parser.add_argument("--out", type=Path, default=None, help="the skies' folder (default: maps/sky)")
    options = parser.parse_args()
    out = options.out or sky_panorama.SKY_DIR
    if options.out:
        # (sky_panorama's paths, which _halves writes the encodings by)
        sky_panorama.SKY_DIR = out
    rings = json.loads(RINGS.read_text()) if RINGS.exists() else {}
    done = set()
    for path in options.maps:
        xmap = XboxMap(path)
        for sky in skies_of(xmap):
            if sky.name in done:
                continue
            done.add(sky.name)
            started = time.time()
            made = make(sky, out, rings)
            note = f"; left out: {', '.join(sky.left_out)}" if sky.left_out else ""
            print(f"sky_soft: {sky.name}: {len(sky.parts)} parts, the {sky.layout.name}{note}; " +
                  ", ".join(f"{p.relative_to(out)} ({s:.0f} s)" for p, s in made) +
                  f" ({time.time() - started:.0f} s)", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
