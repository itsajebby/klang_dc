"""The material classifier: every shader of a map, offline, as one of the
console's material types (dreamcast/include/dc_material_types.h).

The Xbox builds each transparent shader's pixel shader from its tag when it
draws it (shader_transparent_generic_preprocessor.c and _chicago_
preprocessor.c, then the fade stage rasterizer_xbox_transparent_geometry.c
adds). Here the same words are built from the tag, and the material compiler
(dreamcast/tools/host/dc_materials.c, run on the host as build/materials_host)
makes the PowerVR passes from them once, offline: the recipe the console
draws. The other shader groups have one fixed form each (the structure's
lightmap, a model's lit base map, glass's tint, ...): their type follows
from their tag's flags and maps, and the compiler's verdict on that form is
reported beside it.

    python3 -m convert_map materials MAP [MAP ...]      # the coverage report

Every shader tag gets an entry; an entry whose type the runtime lacks draws
as the flat magenta placeholder (dc_xbox_native.c), and the report counts
it as unclassified. FORMAT.md, "MATL", has the section's layout.
"""

import json
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

from .xbox_map import group_name

ROOT = Path(__file__).resolve().parents[3]
HOST = ROOT / "build/materials_host"
HOST_SOURCES = [ROOT / "dreamcast/tools/host/materials_host.c", ROOT / "dreamcast/tools/host/dc_materials.c",
                ROOT / "dreamcast/src/dc_material_passes.c", ROOT / "dreamcast/include/dc_materials.h"]

# ---------- the console's material types (dc_material_types.h)

TYPES = [
    "placeholder",
    "environment", "environment alpha tested", "environment self-illuminated", "planar fog",
    "model",
    "transparent one map", "transparent layered", "glass", "water", "plasma", "camouflage", "shield", "meter",
    "effect sprite", "effect strip", "decal", "glow",
    "screen one map", "screen layered", "text", "screen flat",
]
TYPE = {name: index for index, name in enumerate(TYPES)}

# entry flags (dc_material_types.h)
FLAG_APPROXIMATE = 1 << 0
FLAG_ALPHA_TESTED = 1 << 1
FLAG_TWO_SIDED = 1 << 2
FLAG_SECONDARY = 1 << 3       # the recipe builds a colour in the PVR's secondary buffer
FLAG_INTERLEAVE = 1 << 4      # its passes are drawn a triangle at a time
FLAG_ANIMATED = 1 << 5        # a stage's c0 animates: read as v1 (recipe_input below)
FLAG_SKY = 1 << 6
FLAG_MODEL_MASKS = 1 << 7     # (a model shader) its third and fourth means are model_masks's

# why an entry approximates (dc_material_types.h, DC_MATERIAL_REASON_*)
REASONS = [
    "",
    "maps sampled at their average colour",
    "a clamp the PVR cannot apply",
    "a framebuffer operation the PVR lacks (subtract, min, max)",
    "no form in passes (a mux on a texel, a dot product)",
    "bump, secondary and micro detail maps, specular left out",
    "detail map, the multipurpose map's masks and reflection left out",
    "reflection left out",
    "the plasma's two-map compare drawn as one map",
    "per-vertex density in place of the density maps",
    "a stage's animated colour frozen at rest",
    "the self-illumination plasma's compare drawn as the map's channel",
]
REASON = {text: index for index, text in enumerate(REASONS)}

SHADER_GROUPS = ("senv", "soso", "sotr", "schi", "scex", "sgla", "smet", "spla", "swat")

# ---------- the tags' layouts (the game's structures, by offset)

SHADER_TYPE = 0x24            # struct shader_base: type
SHADER_HEAD = 0x28            # sizeof(struct shader)
TAG_REFERENCE_INDEX = 12      # struct tag_reference: group, name, name length, index

# shader_transparent_generic and _chicago (rasterizer_xbox_transparent_geometry.c)
TRANSPARENT_FLAGS = 0x29
TRANSPARENT_FIRST_MAP_TYPE = 0x2A
TRANSPARENT_BLEND = 0x2C
TRANSPARENT_FADE_MODE = 0x2E
TRANSPARENT_FADE_SOURCE = 0x30
TRANSPARENT_MAPS = 0x54
GENERIC_STAGES = 0x60
GENERIC_MAP_SIZE = 0x64
GENERIC_MAP_BITMAP = 0x1C
GENERIC_STAGE_SIZE = 0x70
CHICAGO_MAP_SIZE = 0xDC
CHICAGO_MAP_BITMAP = 0x6C
TRANSPARENT_FLAG_ALPHA_TESTED = 1 << 0
TRANSPARENT_FLAG_DECAL = 1 << 1
TRANSPARENT_FLAG_TWO_SIDED = 1 << 2
TRANSPARENT_FLAG_FIRST_MAP_SCREEN = 1 << 3
TRANSPARENT_FLAG_DRAW_BEFORE_WATER = 1 << 4
TRANSPARENT_FLAG_IGNORE_EFFECT = 1 << 5
TRANSPARENT_FLAG_SCALE_FIRST_MAP_WITH_DISTANCE = 1 << 6
TRANSPARENT_FLAG_NUMERIC = 1 << 7
GENERIC_STAGE_COLOR_MUX = 1 << 0
GENERIC_STAGE_ALPHA_MUX = 1 << 1
GENERIC_STAGE_A_OUT_CONTROLS_COLOR0 = 1 << 2

# the framebuffer's blend functions (rasterizer_set_framebuffer_blend_function):
# (name, source, destination, operation) as dc_materials.h names them
BLEND_ZERO, BLEND_ONE, BLEND_SOURCE_COLOR, BLEND_SOURCE_ALPHA, BLEND_INVERSE_SOURCE_ALPHA, \
    BLEND_DESTINATION_COLOR = 0, 1, 2, 4, 5, 8
OPERATION_ADD, OPERATION_REVERSE_SUBTRACT, OPERATION_MIN, OPERATION_MAX = 0, 2, 3, 4
FRAMEBUFFER = [
    ("alpha blend", BLEND_SOURCE_ALPHA, BLEND_INVERSE_SOURCE_ALPHA, OPERATION_ADD),
    ("multiply", BLEND_DESTINATION_COLOR, BLEND_ZERO, OPERATION_ADD),
    ("double multiply", BLEND_DESTINATION_COLOR, BLEND_SOURCE_COLOR, OPERATION_ADD),
    ("add", BLEND_ONE, BLEND_ONE, OPERATION_ADD),
    ("subtract", BLEND_ONE, BLEND_ONE, OPERATION_REVERSE_SUBTRACT),
    ("min", BLEND_ONE, BLEND_ONE, OPERATION_MIN),
    ("max", BLEND_ONE, BLEND_ONE, OPERATION_MAX),
    ("alpha multiply add", BLEND_ONE, BLEND_INVERSE_SOURCE_ALPHA, OPERATION_ADD),
]

# the compiler's flags (dc_materials.h)
ALLOW_SECONDARY, ALLOW_SAMPLED, ALLOW_UNCLAMPED, ALLOW_APPROXIMATE = 1, 2, 4, 8
QUALITY_SAMPLED, QUALITY_UNCLAMPED, QUALITY_OTHER = 1, 2, 4

# ---------- the transparent preprocessors, as the game has them

GENERIC_COLOR_INPUT_REGISTERS = [None] * 5 + [8, 9, 10, 11, 4, 5, 12, 13, 1, 2, 24, 25, 26, 27, 20, 21, 28, 29, 17, 18]
GENERIC_ALPHA_INPUT_REGISTERS = [None] * 5 + [24, 25, 26, 27, 20, 21, 28, 29, 17, 18, 8, 9, 10, 11, 4, 5, 12, 13, 1, 2]
GENERIC_INPUT_MAPPINGS = [0x00, 0x20, 0x40, 0x60, 0x80, 0xa0, 0xc0, 0xe0]
GENERIC_CONSTANT_INPUTS = [
    [0x00, 0x20, 0x40, 0x20, 0x80, 0xa0, 0x00, 0x00],
    [0x20, 0x00, 0x20, 0x40, 0xa0, 0x80, 0x20, 0x40],
    [0xa0, 0xa0, 0x00, 0x00, 0x00, 0x00, 0xa0, 0x80],
    [0x00, 0x20, 0x40, 0x20, 0x80, 0xa0, 0x40, 0x20],
    [0x00, 0x20, 0x40, 0x20, 0x80, 0xa0, 0x80, 0xa0],
]
GENERIC_COLOR_OUTPUTS = [0, 12, 13, 4, 5, 8, 9, 10, 11]
GENERIC_ALPHA_OUTPUTS = [0, 28, 29, 20, 21, 24, 25, 26, 27]
GENERIC_OUTPUT_MAPPINGS = [0x00, 0x30, 0x10, 0x20, 0x08, 0x18]
GENERIC_MAXIMUM_STAGES = 7
REGISTER_MASK = 0x0F
REGISTER_C0 = 1

CHICAGO_RGB = [
    [0x0c200000, 0x08200000, 0x080c0000, 0x080c080c, 0x08200c20, 0x08204c20, 0x0c204820, 0x08200c40, 0x0c200840,
     0x081c0c3c, 0x0c1c083c, 0x08180c38, 0x0c180838],
    [0x0c200000, 0x18200000, 0x180c0000, 0x180c180c, 0x18200c20, 0x18204c20, 0x0c205820, 0x18200c40, 0x0c201840,
     0x181c0c3c, 0x0c1c183c, 0x18180c38, 0x0c181838]]
CHICAGO_ALPHA = [0x1c200000, 0x18200000, 0x181c0000, 0x181c181c, 0x18201c20, 0x18205c20, 0x1c205820, 0x18201c40,
                 0x1c201840, 0x181c1c3c, 0x1c1c183c, 0x18181c38, 0x1c181838]
CHICAGO_INCREMENT = [0x00000000, 0x01000000, 0x01000000, 0x01000100, 0x01000000, 0x01000000, 0x00000100, 0x01000000,
                     0x00000100, 0x01000000, 0x00000100, 0x01010001, 0x00010101]
CHICAGO_FUNCTIONS = 13
CHICAGO_MAXIMUM_MAPS = 4
CHICAGO_MAP_ALPHA_REPLICATE = 1 << 1

# the fade stage's input by fade mode: none v0.a, perpendicular v1.a, parallel
# v1's blue (the transparent vertex programs put the eye's angle there)
FADE_CONSTANT = {0: 0x14, 1: 0x15, 2: 0x05}


def pixel32(color):
    """real_argb_color_to_pixel32: (a, r, g, b) floats to a word"""
    channels = [min(max(int(value * 255.0 + 0.5), 0), 255) for value in color]
    return channels[0] << 24 | channels[1] << 16 | channels[2] << 8 | channels[3]


def shader_config(**fields):
    config = {"alpha_inputs": [0] * 8, "alpha_outputs": [0] * 8, "rgb_inputs": [0] * 8, "rgb_outputs": [0] * 8,
              "constant_0": [0] * 8, "constant_1": [0] * 8}
    config.update(fields)
    return config


def generic_input(table, register, mapping):
    if not (0 <= register < len(table)) or not (0 <= mapping < 8):
        return 0
    value = table[register]
    if value is None:
        return GENERIC_CONSTANT_INPUTS[register][mapping]
    return value | GENERIC_INPUT_MAPPINGS[mapping]


def generic_output(table, register):
    return table[register] if 0 <= register < len(table) else 0


def fade_stage(config, stage, function, fade_mode):
    """the fade stage rasterizer_xbox_transparent_geometry.c adds after a
    generic or chicago shader's own stages"""
    k = FADE_CONSTANT.get(fade_mode, 0x14)
    if function == 0:
        config["alpha_inputs"][stage], config["alpha_outputs"][stage] = (k | 0x1C00) << 16, 0xC00
    elif function in (1, 5):
        config["rgb_inputs"][stage], config["rgb_outputs"][stage] = ((k ^ 0x20) | (k << 16)) | 0x0C002000, 0xC00
    elif function == 2:
        config["rgb_inputs"][stage], config["rgb_outputs"][stage] = ((k ^ 0x20) | (k << 16)) | 0x0C00A000, 0xC00
    elif function in (3, 4, 6):
        config["rgb_inputs"][stage], config["rgb_outputs"][stage] = (k | 0x0C00) << 16, 0xC00
    elif function == 7:
        config["alpha_inputs"][stage], config["alpha_outputs"][stage] = (k | 0x1C00) << 16, 0xC00
        config["rgb_inputs"][stage], config["rgb_outputs"][stage] = (k | 0x0C00) << 16, 0xC00


def framebuffer(config, function, alpha_tested):
    _, source, destination, operation = FRAMEBUFFER[function if 0 <= function < len(FRAMEBUFFER) else 0]
    config.update(blend_enable=1, source_blend=source, destination_blend=destination, blend_operation=operation,
                  color_write=0x07, alpha_test=1 if alpha_tested else 0, alpha_reference=0x7F if alpha_tested else 0)


@dataclass
class Transparent:
    """what a generic or chicago tag says, read once"""
    flags: int
    first_map_type: int
    blend: int
    fade_mode: int
    fade_source: int
    maps: list            # bitmap tag indices (or -1)
    stages: list = field(default_factory=list)   # generic: the stage elements' offsets


def read_transparent(xmap, tag, generic: bool) -> Transparent:
    d, o = xmap.data, tag.offset
    flags = d[o + TRANSPARENT_FLAGS]
    first_map_type, blend, fade_mode, fade_source = struct.unpack_from("<hhhh", d, o + TRANSPARENT_FIRST_MAP_TYPE)
    map_size, bitmap_offset = (GENERIC_MAP_SIZE, GENERIC_MAP_BITMAP) if generic else (CHICAGO_MAP_SIZE, CHICAGO_MAP_BITMAP)
    maps = [struct.unpack_from("<i", d, m + bitmap_offset + TAG_REFERENCE_INDEX)[0]
            for m in xmap.block(o + TRANSPARENT_MAPS, map_size)]
    stages = xmap.block(o + GENERIC_STAGES, GENERIC_STAGE_SIZE) if generic else []
    return Transparent(flags, first_map_type, blend, fade_mode, fade_source, maps, stages)


def generic_config(xmap, shader: Transparent, animated_as_v1: bool):
    """shader_transparent_generic_create and the fade stage. A stage's c0 is
    the lerp of its two colours by its animation (constant_color0 and _1 at
    0x0C and 0x1C): at rest its first; where it animates and v1 is free,
    the stage reads v1 in its place (the runtime puts the colour there)"""
    d = xmap.data
    count = len(shader.maps)
    config = shader_config()
    config["texture_modes"] = (((((count > 3) << 5 | (count > 2)) << 5 | (count > 1)) << 5) |
                               ((3 if shader.first_map_type else 1) if count else 0))
    stages = shader.stages[:GENERIC_MAXIMUM_STAGES]
    config["combiner_count"] = (max(len(stages), 1) + 1) | 0x11100
    animated = []
    for index, s in enumerate(stages):
        words = struct.unpack_from("<26h", d, s + 0x3C)
        (cA, cAm, cB, cBm, cC, cCm, cD, cDm, cAB, cABf, cCD, cCDf, cSum, cMap,
         aA, aAm, aB, aBm, aC, aCm, aD, aDm, aOA, aOB, aOC, aMap) = words
        stage_flags = struct.unpack_from("<H", d, s)[0]
        source, function_, period = struct.unpack_from("<hhf", d, s + 4)
        color0 = struct.unpack_from("<4f", d, s + 0x0C)
        color1 = struct.unpack_from("<4f", d, s + 0x1C)
        static_c1 = struct.unpack_from("<4f", d, s + 0x2C)
        moves = color0 != color1 or 0 < source < 5 or stage_flags & GENERIC_STAGE_A_OUT_CONTROLS_COLOR0
        config["constant_0"][index] = pixel32(color0)
        config["constant_1"][index] = pixel32(static_c1)
        rgb = [generic_input(GENERIC_COLOR_INPUT_REGISTERS, r, m) for r, m in ((cA, cAm), (cB, cBm), (cC, cCm), (cD, cDm))]
        alpha = [generic_input(GENERIC_ALPHA_INPUT_REGISTERS, r, m) for r, m in ((aA, aAm), (aB, aBm), (aC, aCm), (aD, aDm))]
        if moves:
            animated.append(index)
        config["rgb_inputs"][index] = rgb[0] << 24 | rgb[1] << 16 | rgb[2] << 8 | rgb[3]
        config["alpha_inputs"][index] = alpha[0] << 24 | alpha[1] << 16 | alpha[2] << 8 | alpha[3]
        color_flags = GENERIC_OUTPUT_MAPPINGS[cMap] if 0 <= cMap < 6 else 0
        if cABf == 1:
            color_flags |= 2
        if cCDf == 1:
            color_flags |= 1
        if stage_flags & GENERIC_STAGE_COLOR_MUX:
            color_flags |= 4
        alpha_flags = (GENERIC_OUTPUT_MAPPINGS[aMap] if 0 <= aMap < 6 else 0) | (4 if stage_flags & GENERIC_STAGE_ALPHA_MUX else 0)
        config["rgb_outputs"][index] = (((color_flags << 4 | (generic_output(GENERIC_COLOR_OUTPUTS, cSum) & REGISTER_MASK)) << 4 |
                                         (generic_output(GENERIC_COLOR_OUTPUTS, cAB) & REGISTER_MASK)) << 4 |
                                        (generic_output(GENERIC_COLOR_OUTPUTS, cCD) & REGISTER_MASK))
        config["alpha_outputs"][index] = (((alpha_flags << 4 | (generic_output(GENERIC_ALPHA_OUTPUTS, aOC) & REGISTER_MASK)) << 4 |
                                           (generic_output(GENERIC_ALPHA_OUTPUTS, aOA) & REGISTER_MASK)) << 4 |
                                          (generic_output(GENERIC_ALPHA_OUTPUTS, aOB) & REGISTER_MASK))
    if not stages:
        config["rgb_inputs"][0], config["rgb_outputs"][0] = 0x08200000, 0xC0
        config["alpha_inputs"][0], config["alpha_outputs"][0] = 0x18200000, 0xC0
    fade_stage(config, max(len(stages), 1), shader.blend, shader.fade_mode)
    config["final_combiner_inputs_abcd"], config["final_combiner_inputs_efg"] = 12, 0x1C00
    framebuffer(config, shader.blend, shader.flags & TRANSPARENT_FLAG_ALPHA_TESTED)
    for stage in range(min(count, 4)):
        config[f"texture_bound{stage}"] = 1
    reads_c0 = [i for i in animated if reads_register(config, i, REGISTER_C0)]
    return config, reads_c0


def chicago_config(xmap, shader: Transparent, tag):
    """shader_transparent_chicago_create and the fade stage"""
    d = xmap.data
    maps = xmap.block(tag.offset + TRANSPARENT_MAPS, CHICAGO_MAP_SIZE)[:CHICAGO_MAXIMUM_MAPS]
    count = len(maps)
    config = shader_config(combiner_count=(count + 1) | 0x11000)
    if count:
        config["texture_modes"] = ((((count > 3) << 5 | (count > 2)) << 5 | (count > 1)) << 5) | \
            (2 * (shader.first_map_type != 0) + 1)
    for index, m in enumerate(maps):
        map_flags = struct.unpack_from("<H", d, m)[0]
        color_function, alpha_function = struct.unpack_from("<hh", d, m + 44)
        if index != count - 1:
            if 0 <= color_function < CHICAGO_FUNCTIONS and 0 <= alpha_function < CHICAGO_FUNCTIONS:
                config["alpha_inputs"][index + 1] = (CHICAGO_INCREMENT[alpha_function] * (index + 1) +
                                                     CHICAGO_ALPHA[alpha_function]) & 0xFFFFFFFF
                config["rgb_inputs"][index + 1] = (CHICAGO_INCREMENT[color_function] * (index + 1) +
                                                   CHICAGO_RGB[1 if map_flags & CHICAGO_MAP_ALPHA_REPLICATE else 0][color_function]) & 0xFFFFFFFF
        else:
            config["alpha_inputs"][0], config["rgb_inputs"][0] = 0x18200000, 0x08200000
        config["alpha_outputs"][index] = config["rgb_outputs"][index] = 0xC00
    fade_stage(config, count, shader.blend, shader.fade_mode)
    config["final_combiner_inputs_abcd"], config["final_combiner_inputs_efg"] = 12, 0x1C00
    framebuffer(config, shader.blend, shader.flags & TRANSPARENT_FLAG_ALPHA_TESTED)
    for stage in range(count):
        config[f"texture_bound{stage}"] = 1
    return config


def reads_register(config, stage, register):
    """whether a stage's inputs (rgb or alpha portion) read a register"""
    for word in (config["rgb_inputs"][stage], config["alpha_inputs"][stage]):
        for shift in (24, 16, 8, 0):
            if (word >> shift) & REGISTER_MASK == register:
                return True
    return False


# ---------- the host compiler

def host_build():
    # port: (phase BLD) no fused multiply-adds, as fp_unseen's library (every system computes the same floats); this file
    # is among the sources, so a change of flags builds it again
    if HOST.exists() and all(HOST.stat().st_mtime >= source.stat().st_mtime for source in HOST_SOURCES + [Path(__file__)]):
        return
    HOST.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O1", "-ffp-contract=off", f"-I{ROOT / 'dreamcast/include'}", str(HOST_SOURCES[0]), "-o",
                    str(HOST)], check=True)


def config_line(config, flags):
    fields = []
    for name, value in config.items():
        if isinstance(value, list):
            fields += [f"{name}{i}=0x{v:x}" for i, v in enumerate(value) if v]
        else:
            fields.append(f"{name}={int(value):#x}")
    fields.append(f"flags={flags:#x}")
    return "config " + " ".join(fields) + "\nend\n"


def compile_all(requests):
    """each (config, flags) through the host compiler: its JSON results"""
    host_build()
    process = subprocess.run([str(HOST)], input="".join(config_line(c, f) for c, f in requests),
                             capture_output=True, text=True)
    if process.returncode:
        sys.exit(f"materials_host failed: {process.stderr}")
    results = [json.loads(line) for line in process.stdout.splitlines() if line.startswith("{")]
    if len(results) != len(requests):
        sys.exit(f"materials_host answered {len(results)} of {len(requests)}")
    return results


# ---------- the maps' bitmaps: what the compiler is told of each stage

def bitmap_facts(xmap):
    """per bitmap tag index, of its first bitmap: (opaque, white, mean ARGB,
    detail). Opaque: every texel's alpha 1 (in a level of 64 texels a side or
    fewer), as the bitmaps plug-in then draws it RGB565, which the device
    told the compiler; white: the Xbox's A8; the mean, from the smallest
    level, is a sampled stage's colour at every vertex; detail, log2 of its
    texels (the compiler's texture_detail: the sampled plan draws the most
    detailed per pixel)"""
    from .xbox_bitmaps import FORMATS, bitmaps_of, decode_level
    facts = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.bitmap_index or bitmap.tag_index in facts or bitmap.problem(len(xmap.data)):
            continue
        name = FORMATS[bitmap.format][0]
        white = name == "a8"
        detail = max(bitmap.width * bitmap.height, 1).bit_length() - 1
        try:
            _, _, texels = decode_level(xmap.data, bitmap, bitmap.levels - 1)
            count = max(len(texels), 1)
            mean = [sum((t >> shift) & 0xFF for t in texels) / count / 255.0 for shift in (16, 8, 0, 24)]
            level = next((level for level in range(bitmap.levels)
                          if max(bitmap.level_size(level)[:2]) <= 64), bitmap.levels - 1)
            _, _, texels = decode_level(xmap.data, bitmap, level)
            opaque = all(t >> 24 == 0xFF for t in texels)
        except (ValueError, IndexError, StopIteration):
            mean, opaque = [0.5, 0.5, 0.5, 1.0], False
        facts[bitmap.tag_index] = (opaque, white, mean, detail)
    return facts


def stage_facts(config, maps, facts):
    """the compiler's texture_opaque, _white and _detail for each bound stage"""
    for stage, bitmap in enumerate(maps[:4]):
        fact = facts.get(bitmap & 0xFFFF) if bitmap not in (-1, 0xFFFFFFFF) else None
        if fact:
            config[f"texture_opaque{stage}"] = 1 if fact[0] else 0
            config[f"texture_white{stage}"] = 1 if fact[1] else 0
            config[f"texture_detail{stage}"] = fact[3]


def device_pixel_stage(config):
    """the map a sampled recipe draws per pixel, as the device's emulation
    chose it (dc_xbox_pvr.c's textured_stage_choose, until phase 3): each 2D
    stage tried at black, white and grey with the others and the vertex
    colours grey, scored by how far black to white moves the colour less
    twice how far grey is from their mean; the lowest stage within a fifth
    of the best. The compiler's pixel_stage, plus 1 (0: none)"""
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    import nv2a_combiners as nv2a
    modes = config.get("texture_modes", 0)
    candidates = [stage for stage in range(4) if ((modes >> (5 * stage)) & 0x1F) in (1, 2) and
                  config.get(f"texture_bound{stage}")]
    if len(candidates) < 2:
        return candidates[0] + 1 if candidates else 0
    grey = [0.5, 0.5, 0.5, 0.5]
    scores = {}
    for stage in candidates:
        results = []
        for level in (0.0, 1.0, 0.5):
            texels = [list(grey) for _ in range(4)]
            texels[stage] = [level] * 4
            results.append(nv2a.evaluate(config, grey, grey, texels))
        score = 0.0
        for channel in range(4):
            black, white, middle = (clamp01(results[k][channel]) for k in range(3))
            score += (0.5 if channel == 3 else 1.0) * (abs(white - black) - 2.0 * abs(middle - 0.5 * (black + white)))
        scores[stage] = score
    best = max(scores.values())
    if best <= 0.0:
        return candidates[0] + 1
    return next(stage for stage in candidates if scores[stage] >= 0.8 * best) + 1


def clamp01(x):
    return 0.0 if x < 0.0 else 1.0 if x > 1.0 else x


# ---------- the classifier

@dataclass
class Entry:
    tag_index: int
    tag_salt: int
    group: str
    name: str
    type: int
    flags: int = 0
    reason: int = 0
    blend: int = 0
    fade_mode: int = 0
    recipe: bytes = b""
    recipe_animated: bytes = b""
    recipe_sky: bytes = b""                      # drawn as the sky: the planar fog's stage for the fade's
    animated_stage: int = 0xFF
    animated_words: tuple = (0, 0)               # the stage's c0 the two recipes were compiled at
    means: list = field(default_factory=list)   # 4 ARGB words: each stage's mean texel (sampled stages)
    quality: str = ""
    passes: int = 0
    shield_colours: tuple = ()                   # the shield type's colour and offset (shield_colours), if it is one
    composite_band: bool = False                 # the composite a band program (CMPB: band_plan)
    composite: bytes = b""                       # (--transparent-composite) its composite record, final recipe apart
    composite_recipe: bytes = b""                # the composite's one-map recipe
    source: tuple = ()                           # (transparent groups) the tag, generic or not, its config, its shader


def tag_reference_index(data, offset):
    return struct.unpack_from("<i", data, offset + TAG_REFERENCE_INDEX)[0]


def u16(data, offset):
    return struct.unpack_from("<H", data, offset)[0]


# shader_environment (rasterizer_xbox_environment.c's layout)
SENV_FLAGS = 0x28
SENV_ALPHA_TESTED = 1 << 0
SENV_BUMP_MAP = 0x6C + 0xBC
SENV_SELF_ILLUMINATION_MAP = 0x6C + 0x114 + 0xD4
SENV_REFLECTION_CUBE_MAP = 0x254 + 0x2C + 0x50   # specular (0x254, 0x58 bytes), then reflection's cube map at 0x50
# shader_model (dc_xbox_native.c's layout)
SOSO_FLAGS = 0x28
SOSO_TWO_SIDED, SOSO_NOT_ALPHA_TESTED = 1 << 1, 1 << 2
SOSO_MULTIPURPOSE_MAP, SOSO_DETAIL_MAP, SOSO_REFLECTION_CUBE_MAP = 0xBC, 0xDC, 0x164
SOSO_SELF_ILLUMINATION_LOWER, SOSO_SELF_ILLUMINATION_UPPER = 0x78, 0x84
# glass (rasterizer_xbox_transparent_geometry.c's layout)
SGLA_FLAGS, SGLA_REFLECTION_TYPE = 0x28, 0x8A
SGLA_REFLECTION_MAP = 0xAC


SHIELD_SAMPLES = 400


def shield_colours(xmap, shader: Transparent, config, means) -> tuple:
    """the shield type's colour and offset (ARGB words): its stand-in draws the
    first map, a noise, times the colour plus the offset, added, where the
    Xbox's seven stages build swirls from all four maps and the stages'
    animated colours. The stages are emulated (nv2a_combiners) at texels
    drawn from each map at random, their colours at random points of their
    animation (a colour its stage's alpha lerps per pixel at its first) and
    the eye's angle from a third to square on; the colour is
    their mean over the first map's mean (the noise's streaks kept), and
    what that cannot reach (a colour over 1) the offset"""
    import random
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    import nv2a_combiners as nv2a
    from .xbox_bitmaps import bitmaps_of, decode_level
    wanted = {m & 0xFFFF for m in shader.maps[:4] if m != -1}
    pools = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index in wanted and bitmap.tag_index not in pools and not bitmap.bitmap_index and \
                not bitmap.problem(len(xmap.data)):
            pools[bitmap.tag_index] = decode_level(xmap.data, bitmap, 0, 0)[2]
    maps = [pools.get(m & 0xFFFF, [0xFF808080]) if m != -1 else [0] for m in shader.maps[:4]]
    maps += [[0]] * (4 - len(maps))
    # (a stage whose colour its alpha output lerps, per pixel, keeps its
    # first: the base the bright streaks are drawn over; one that animates in
    # time, at a random point of its animation)
    colours = [(struct.unpack_from("<4f", xmap.data, s + 0x0C), struct.unpack_from("<4f", xmap.data, s + 0x1C))
               if not struct.unpack_from("<H", xmap.data, s)[0] & GENERIC_STAGE_A_OUT_CONTROLS_COLOR0 else (None, None)
               for s in shader.stages[:GENERIC_MAXIMUM_STAGES]]
    rng = random.Random(len(shader.stages) * 7919 + len(maps[0]))
    total = [0.0, 0.0, 0.0]
    for _ in range(SHIELD_SAMPLES):
        trial = dict(config, constant_0=list(config["constant_0"]))
        phase = rng.random()
        for index, (c0, c1) in enumerate(colours):
            if c0 is not None and c0 != c1:
                trial["constant_0"][index] = pixel32([a + (b - a) * phase for a, b in zip(c0, c1)])
        texels = [[(t >> 16 & 255) / 255, (t >> 8 & 255) / 255, (t & 255) / 255, (t >> 24) / 255]
                  for t in (rng.choice(pool) for pool in maps)]
        view = rng.uniform(0.3, 1.0)
        out = nv2a.evaluate(trial, [0.0, 0.0, 0.0, 1.0], [view, view, view, 1.0 - view], texels)
        for channel in range(3):
            total[channel] += out[channel] / SHIELD_SAMPLES
    first = means[0]
    first_rgb = [(first >> 16 & 255) / 255, (first >> 8 & 255) / 255, (first & 255) / 255]
    colour, offset = [], []
    for channel in range(3):
        scale = total[channel] / first_rgb[channel] if first_rgb[channel] > 0.02 else 0.0
        colour.append(min(scale, 1.0))
        offset.append(max(total[channel] - colour[-1] * first_rgb[channel], 0.0))
    return pixel32([1.0] + colour), pixel32([0.0] + offset)


def classify_transparent(xmap, tag, generic, facts, requests):
    shader = read_transparent(xmap, tag, generic)
    entry = Entry(tag.index, tag.salt, group_name(tag.group), tag.name, TYPE["transparent one map"],
                  blend=shader.blend, fade_mode=shader.fade_mode)
    if shader.flags & TRANSPARENT_FLAG_ALPHA_TESTED:
        entry.flags |= FLAG_ALPHA_TESTED
    if shader.flags & TRANSPARENT_FLAG_TWO_SIDED:
        entry.flags |= FLAG_TWO_SIDED
    if generic:
        config, animated = generic_config(xmap, shader, False)
    else:
        config, animated = chicago_config(xmap, shader, tag), []
    stage_facts(config, shader.maps, facts)
    config["pixel_stage"] = device_pixel_stage(config)
    entry.source = (tag, generic, config, shader)
    entry.means = []
    for bitmap in shader.maps[:4]:
        fact = facts.get(bitmap & 0xFFFF) if bitmap != -1 else None
        entry.means.append(pixel32([fact[2][3], fact[2][0], fact[2][1], fact[2][2]]) if fact else 0xFF808080)
    entry.means += [0] * (4 - len(entry.means))
    # (the shield family's colours, should the compiler find no pass: 4 maps
    # and 7 stages, transparent_finish)
    if generic and len(shader.maps) == 4 and len(shader.stages) >= 7:
        entry.shield_colours = shield_colours(xmap, shader, config, entry.means)
    # the flags tried, as the runtime drew them (dc_xbox_native.c
    # transparent_recipe): the secondary buffer allowed but a recipe kept only
    # if it builds its colour in the frame (Flycast, and KOS's presorted
    # translucent list, honour the buffer only per pixel sorted); then
    # sampled, unclamped, approximate
    tries = TRIES
    first = len(requests)
    requests += [(config, flags) for flags in tries]
    animated_requests = []
    if animated:
        # a stage's c0 at a quarter and three quarters of its animation: the
        # runtime lerps the two recipes' coefficients by its function
        stage = animated[0]
        s = shader.stages[stage]
        color0 = struct.unpack_from("<4f", xmap.data, s + 0x0C)
        color1 = struct.unpack_from("<4f", xmap.data, s + 0x1C)
        if color0 == color1:
            # (one colour, scaled by an object's: its colour from black to itself)
            color0, color1 = (color1[0], 0.0, 0.0, 0.0), color1
        words = []
        for t in (0.25, 0.75):
            moved = {name: (list(value) if isinstance(value, list) else value) for name, value in config.items()}
            moved["constant_0"][stage] = pixel32([a + (b - a) * t for a, b in zip(color0, color1)])
            words.append(moved["constant_0"][stage])
            animated_requests.append(len(requests))
            requests += [(moved, flags) for flags in tries]
        entry.animated_stage = stage
        entry.animated_words = tuple(words)
    sky_first = None
    if shader.blend == 0:
        # drawn as the sky (an alpha blend), the fade stage is the sky's planar
        # fog in its place, lerp(r0, c0, c0.a) (rasterizer_xbox_transparent_
        # geometry.c), its c0 the fog's density and colour: at none, the
        # stage passes r0 on and the alpha is not faded
        fade = max(min(len(shader.stages), GENERIC_MAXIMUM_STAGES), 1) if generic else min(len(shader.maps), 4)
        sky = {name: (list(value) if isinstance(value, list) else value) for name, value in config.items()}
        sky["rgb_inputs"][fade], sky["rgb_outputs"][fade] = 0x310C1101, 0xC00
        sky["alpha_inputs"][fade], sky["alpha_outputs"][fade] = 0, 0
        sky["constant_0"][fade] = 0
        sky_first = len(requests)
        requests += [(sky, flags) for flags in tries]
    return entry, first, animated_requests, sky_first


TRIES = [ALLOW_SECONDARY | ALLOW_SAMPLED, ALLOW_SAMPLED, ALLOW_SAMPLED | ALLOW_UNCLAMPED,
         ALLOW_SAMPLED | ALLOW_UNCLAMPED | ALLOW_APPROXIMATE]


def uses_secondary(result):
    return any(p["source_secondary"] or p["destination_secondary"] for p in result["passes"])


def recipe_choose(results, first):
    for index in range(first, first + len(TRIES)):
        if results[index]["matched"] and not uses_secondary(results[index]):
            return results[index]
    return None


QUALITY_REASON = [(QUALITY_SAMPLED, "maps sampled at their average colour"),
                  (QUALITY_UNCLAMPED, "a clamp the PVR cannot apply"),
                  (QUALITY_OTHER, "no form in passes (a mux on a texel, a dot product)")]


def transparent_finish(entry, results, first, animated_requests, sky_first):
    if sky_first is not None:
        sky = recipe_choose(results, sky_first)
        if sky:
            entry.recipe_sky = bytes.fromhex(sky["packed"])
    result = recipe_choose(results, first)
    if result is None:
        entry.type = TYPE["placeholder"]
        entry.quality = "none: " + results[first + len(TRIES) - 1].get("reason", "?")
        return
    entry.recipe = bytes.fromhex(result["packed"])
    entry.passes = len(result["passes"])
    textured = [p for p in result["passes"] if p["stage"] >= 0]
    if not textured and result["quality"]:
        # the shield family (4 maps, 7 stages: the overshield, camouflage,
        # needler cores, shield generators): no pass of the compiler's draws a
        # map; its own type draws the first map, added
        entry.type = TYPE["shield"]
        entry.flags |= FLAG_APPROXIMATE
        entry.reason = REASON["no form in passes (a mux on a texel, a dot product)"]
        entry.quality = "shield"
        # (its colour and offset in the third and fourth means, which no
        # recipe samples: FORMAT.md, MATL)
        if entry.shield_colours:
            entry.means[2], entry.means[3] = entry.shield_colours
        return
    if entry.passes > 1:
        entry.type = TYPE["transparent layered"]
    if result.get("interleave"):
        entry.flags |= FLAG_INTERLEAVE
    quality = result["quality"]
    entry.quality = "exact" if not quality else "+".join(name for bit, name in
                                                         ((1, "sampled"), (2, "unclamped"), (4, "other")) if quality & bit)
    for bit, reason in QUALITY_REASON:
        if quality & bit:
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = REASON[reason]
            break
    if entry.blend in (4, 5, 6):
        entry.flags |= FLAG_APPROXIMATE
        entry.reason = entry.reason or REASON["a framebuffer operation the PVR lacks (subtract, min, max)"]
    if animated_requests:
        a = recipe_choose(results, animated_requests[0])
        b = recipe_choose(results, animated_requests[1])
        same = a and b and len(a["packed"]) == len(b["packed"]) and len(a["packed"]) == len(result["packed"]) and \
            [p["color"] for p in a["passes"]] and \
            [[[t[1:] for t in channel] for channel in p["color"] + p["offset_color"]] for p in a["passes"]] == \
            [[[t[1:] for t in channel] for channel in p["color"] + p["offset_color"]] for p in b["passes"]]
        if same:
            entry.recipe = bytes.fromhex(a["packed"])
            entry.recipe_animated = bytes.fromhex(b["packed"])
            entry.flags |= FLAG_ANIMATED
        else:
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = entry.reason or REASON["a stage's animated colour frozen at rest"]
            entry.animated_stage = 0xFF


def classify(xmap, composite=False, band=False):
    """every shader tag of the map: its entry (types, recipes compiled); with
    composite, each sampled transparent shader's composite planned where one
    is exact (composites_plan)"""
    facts = bitmap_facts(xmap)
    entries, pending, requests = [], [], []
    d = xmap.data
    for tag in xmap.tags:
        group = group_name(tag.group)
        if group not in SHADER_GROUPS or tag.offset < 0:
            continue
        o = tag.offset
        if group in ("sotr", "schi", "scex"):
            entry, first, animated, sky = classify_transparent(xmap, tag, group == "sotr", facts, requests)
            pending.append((entry, first, animated, sky))
            entries.append(entry)
            continue
        entry = Entry(tag.index, tag.salt, group, tag.name, TYPE["placeholder"])
        if group == "senv":
            flags = u16(d, o + SENV_FLAGS)
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = REASON["bump, secondary and micro detail maps, specular left out"]
            if flags & SENV_ALPHA_TESTED:
                entry.type, entry.flags = TYPE["environment alpha tested"], entry.flags | FLAG_ALPHA_TESTED
            elif tag_reference_index(d, o + SENV_SELF_ILLUMINATION_MAP) != -1:
                entry.type = TYPE["environment self-illuminated"]
            else:
                entry.type = TYPE["environment"]
            entry.quality = "lightmap exact; diffuse sampled"
        elif group == "soso":
            flags = u16(d, o + SOSO_FLAGS)
            entry.type = TYPE["model"]
            if not flags & SOSO_NOT_ALPHA_TESTED:
                entry.flags |= FLAG_ALPHA_TESTED
            if flags & SOSO_TWO_SIDED:
                entry.flags |= FLAG_TWO_SIDED
            if any(tag_reference_index(d, o + at) != -1 for at in (SOSO_MULTIPURPOSE_MAP, SOSO_DETAIL_MAP,
                                                                    SOSO_REFLECTION_CUBE_MAP)):
                entry.flags |= FLAG_APPROXIMATE
                entry.reason = REASON["detail map, the multipurpose map's masks and reflection left out"]
            entry.quality = "base map exact; others sampled" if entry.flags & FLAG_APPROXIMATE else "exact"
            # (the multipurpose map's mean as the second stage's: its green, the
            # self-illumination mask's coverage, which the runtime's model type
            # weighs the shader's animated self-illumination by, at every
            # vertex: dc_xbox_native.c, dc_native_model_draw)
            multipurpose = tag_reference_index(d, o + SOSO_MULTIPURPOSE_MAP)
            fact = facts.get(multipurpose & 0xFFFF) if multipurpose != -1 else None
            entry.means = [0, pixel32([fact[2][3], fact[2][0], fact[2][1], fact[2][2]]) if fact else 0]
        elif group == "sgla":
            entry.type = TYPE["glass"]
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = REASON["reflection left out"]
            entry.quality = "tint exact; reflection none"
        elif group == "swat":
            entry.type = TYPE["water"]
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = REASON["reflection left out"]
            entry.quality = "base exact; opacity sampled; reflection none"
        elif group == "smet":
            entry.type = TYPE["meter"]
            entry.quality = "exact (palette fill)"
        elif group == "spla":
            entry.type = TYPE["plasma"]
            entry.flags |= FLAG_APPROXIMATE
            entry.reason = REASON["the plasma's two-map compare drawn as one map"]
            entry.quality = "approximate"
        entries.append(entry)
    if requests:
        results = compile_all(requests)
        for entry, first, animated, sky in pending:
            transparent_finish(entry, results, first, animated, sky)
        if composite or band:
            composites_plan(xmap, [entry for entry, _, _, _ in pending] if composite else
                            [entry for entry, _, _, _ in pending if entry.type == TYPE["shield"]], band)
    model_masks(xmap, entries)
    return entries


# ---------- a model shader's masks over its own triangles (phase VIS)
#
# The Xbox's model shader (an internal note 2.4) draws
#     t0 v0 lerp(1, change colour, t2.b) + t3 v1.rgb v1.a t2.r
# (t0 the base map, t2 the multipurpose map, t3 the reflection cube map, v1
# the view's lerp from the parallel's colour and brightness to the
# perpendicular's). The native path draws t0 v0 alone, and tinted all of a
# part by the change colour: a Spartan in the profile colour black drew as a
# black silhouette, its undersuit black too, and the visor, whose gold is all
# reflection over a near-black base, black (the playtest of 2026-11-13).
#
# For each model shader with a change colour or a reflection, its maps are
# sampled over the triangles of the parts drawn with it (each triangle by its
# area, MASK_SAMPLES points in it). The trim measures them on the source map
# (whose model vertices the trimmed map no longer has: measure_model_masks)
# and writes them into the shader's reserved bytes (MASKS_OFFSET, zero in
# every retail model shader; the game never reads them); the entry's third
# and fourth means are read back from there (model_masks, FLAG_MODEL_MASKS):
#   third: alpha the change colour's share of the base's brightness
#          (mean t0 t2.b / mean t0, by luminance); RGB the reflection the
#          Xbox adds seen face on, but for the lighting's reflection tint:
#          the cube map's mean x mean t2.r x the perpendicular's colour
#          times its brightness
#   fourth: RGB the base map's mean over the triangles; alpha 0xFF where the
#          reflection outweighs the base's lit share (its luminance over the
#          base's), so the part is the reflection's colour, not its texture's
# The runtime (dc_xbox_native.c, model_masks_entry) tints a part by
# lerp(1, change colour, share), adds a dark change colour's share of the
# reflection as the pass's offset colour (model_reflection_offset), and draws
# a part the reflection outweighs untextured, the base's mean lit plus the
# reflection (model_reflection_lights). Cut tier 2: the
# reflection a constant colour, the mask a part's share, not a texel's.

MASK_SAMPLES = 4
SOSO_CHANGE_COLOR_SOURCE, SOSO_BASE_MAP = 0x4C, 0xA4
SOSO_PERPENDICULAR = 0x144                              # brightness, then the tint's three floats
MODEL_BASE_MAP_SCALE = 0x30                            # struct model's base_map_scale
MASK_DOMINANT = 1.0                                    # the reflection's luminance over the base's, and above
MASKS_OFFSET = 0x50                                    # shader_model's reserved26 (0x4E-0x6B), 12 bytes of it
MASKS = struct.Struct("<4sII")
MASKS_MAGIC = b"VMSK"


def _luma(rgb) -> float:
    return 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]


def model_masks(xmap, entries) -> None:
    """the entries' third and fourth means from their shaders' records (the trim's)"""
    for entry in entries:
        if entry.group != "soso" or entry.type != TYPE["model"]:
            continue
        magic, third, fourth = MASKS.unpack_from(xmap.data, xmap.tags[entry.tag_index].offset + MASKS_OFFSET)
        if magic != MASKS_MAGIC:
            continue
        entry.means = (entry.means + [0, 0, 0, 0])[:2] + [third, fourth]
        entry.flags |= FLAG_MODEL_MASKS


def measure_model_masks(xmap) -> dict:
    """tag index -> (third, fourth) of each model shader with a change colour
    or a reflection, measured over its parts' triangles in the source map"""
    import random
    from . import geometry
    from .xbox_bitmaps import bitmaps_of, decode_level
    d = xmap.data
    wanted, out = {}, {}
    for tag in xmap.tags_of("soso"):
        o = tag.offset
        source = struct.unpack_from("<h", d, o + SOSO_CHANGE_COLOR_SOURCE)[0]
        base = tag_reference_index(d, o + SOSO_BASE_MAP)
        multipurpose = tag_reference_index(d, o + SOSO_MULTIPURPOSE_MAP)
        cube = tag_reference_index(d, o + SOSO_REFLECTION_CUBE_MAP)
        if base == -1 or multipurpose == -1 or (source <= 0 and cube == -1):
            continue
        wanted[tag.index] = (None, base & 0xFFFF, multipurpose & 0xFFFF, cube, o)
    if not wanted:
        return out
    first = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.bitmap_index == 0 and bitmap.tag_index not in first and not bitmap.problem(len(d)):
            first[bitmap.tag_index] = bitmap
    decoded = {}

    def texels(index):
        if index not in decoded:
            bitmap = first.get(index)
            try:
                decoded[index] = decode_level(d, bitmap, 0) if bitmap else None
            except (ValueError, IndexError, StopIteration):
                decoded[index] = None
        return decoded[index]

    def sample(level, u, v):
        width, height, values = level
        texel = values[(int((v % 1.0) * height) % height) * width + int((u % 1.0) * width) % width]
        return ((texel >> 16 & 255) / 255.0, (texel >> 8 & 255) / 255.0, (texel & 255) / 255.0)

    sums = {index: [0.0] * 10 for index in wanted}   # weight; t0 rgb; t0 b rgb; t2.r
    rng = random.Random(1)
    scales = {}
    for source in geometry.Reader(xmap).models():
        shader = source.shader
        if shader is None or shader.index not in wanted or not source.triangles:
            continue
        _, base, multipurpose, _, _ = wanted[shader.index]
        base_level, multipurpose_level = texels(base), texels(multipurpose)
        if not base_level or not multipurpose_level:
            continue
        if source.name not in scales:
            model = next((t for t in xmap.tags if t.name == source.name and group_name(t.group) == "mode"), None)
            scales[source.name] = struct.unpack_from("<ff", d, model.offset + MODEL_BASE_MAP_SCALE) if model else (1, 1)
        su, sv = scales[source.name]
        total = sums[shader.index]
        for a, b, c in source.triangles:
            p = [source.positions[i] for i in (a, b, c)]
            e1 = [p[1][k] - p[0][k] for k in range(3)]
            e2 = [p[2][k] - p[0][k] for k in range(3)]
            cross = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
            area = (cross[0] ** 2 + cross[1] ** 2 + cross[2] ** 2) ** 0.5 / 2.0
            if area <= 0.0:
                continue
            # (a model vertex's coordinates are the Xbox's int16 pair: (2n + 1) / 65535)
            uv = [((2 * source.uvs[i][0] + 1) / 65535.0, (2 * source.uvs[i][1] + 1) / 65535.0) for i in (a, b, c)]
            weight = area / MASK_SAMPLES
            for _ in range(MASK_SAMPLES):
                s1, s2 = rng.random(), rng.random()
                if s1 + s2 > 1.0:
                    s1, s2 = 1.0 - s1, 1.0 - s2
                u = (uv[0][0] + s1 * (uv[1][0] - uv[0][0]) + s2 * (uv[2][0] - uv[0][0])) * su
                v = (uv[0][1] + s1 * (uv[1][1] - uv[0][1]) + s2 * (uv[2][1] - uv[0][1])) * sv
                t0, t2 = sample(base_level, u, v), sample(multipurpose_level, u, v)
                total[0] += weight
                for k in range(3):
                    total[1 + k] += weight * t0[k]
                    total[4 + k] += weight * t0[k] * t2[2]
                total[7] += weight * t2[0]
    facts = None
    for index, (_, _, _, cube, o) in wanted.items():
        total = sums[index]
        if total[0] <= 0.0:
            continue
        mean_base = [total[1 + k] / total[0] for k in range(3)]
        mean_tinted = [total[4 + k] / total[0] for k in range(3)]
        share = _luma(mean_tinted) / _luma(mean_base) if _luma(mean_base) > 0.004 else 0.0
        reflection = [0.0, 0.0, 0.0]
        if cube != -1:
            if facts is None:
                facts = bitmap_facts(xmap)
            fact = facts.get(cube & 0xFFFF)
            if fact:
                perpendicular = struct.unpack_from("<4f", d, o + SOSO_PERPENDICULAR)
                mask = total[7] / total[0]
                # (seen face on, the perpendicular's: a visor or a Spartan's armour is mostly looked at square)
                for k in range(3):
                    reflection[k] = clamp01(fact[2][k] * mask * perpendicular[0] * perpendicular[1 + k])
        dominant = _luma(reflection) >= MASK_DOMINANT * _luma(mean_base)
        out[index] = (pixel32([clamp01(share)] + reflection), pixel32([1.0 if dominant else 0.0] + mean_base))
    return out


def masks_record(third: int, fourth: int) -> bytes:
    return MASKS.pack(MASKS_MAGIC, third, fourth)


# ---------- the composite (--transparent-composite)
#
# A transparent shader whose maps the PVR cannot combine in one pass (its
# recipe samples all but one at their average colour) composed instead, once
# a frame, into one texture the console renders (dc_xbox_native.c's
# composites): the maps drawn over the texture's square in turn, each through
# its map's transform at the frame's time, combined by the PVR's blend (the
# combiner stages that read the maps, as blends), then the shader drawn as
# one map, the composite, through the stages left (its constants, the
# vertex colours, the fade). A plan is kept only where it gives the
# combiners' colour (the emulator's, nv2a_combiners) at random texels and
# vertex colours.

# the PVR's blend factors (KOS's PVR_BLEND_*): a source factor's OTHER is the
# frame's colour, a destination factor's the source's
PVR_ZERO, PVR_ONE, PVR_OTHER, PVR_INVERSE_OTHER, PVR_SOURCE_ALPHA, PVR_INVERSE_SOURCE_ALPHA, \
    PVR_DESTINATION_ALPHA, PVR_INVERSE_DESTINATION_ALPHA = range(8)
# a layer's blends after the first: multiply, double multiply, add, multiply
# by its alpha (an alpha-replicated map's), add weighed by the composite's
# alpha or its own, alpha blend, blend by the composite's alpha, replace
COMPOSITE_BLENDS = [(PVR_OTHER, PVR_ZERO), (PVR_OTHER, PVR_OTHER), (PVR_ONE, PVR_ONE),
                    (PVR_ZERO, PVR_SOURCE_ALPHA), (PVR_DESTINATION_ALPHA, PVR_ONE), (PVR_SOURCE_ALPHA, PVR_ONE),
                    (PVR_SOURCE_ALPHA, PVR_INVERSE_SOURCE_ALPHA), (PVR_INVERSE_DESTINATION_ALPHA, PVR_DESTINATION_ALPHA),
                    (PVR_ONE, PVR_ZERO)]
COMPOSITE_WHITE = -1                 # a layer of white (before an alpha-replicated first map)
COMPOSITE_LAYERS = 4
COMPOSITE_LEAST, COMPOSITE_MOST = 32, 128   # its texture's side (a tile; its room in video memory)
COMPOSITE_SAMPLES = 48
COMPOSITE_RECORD = struct.Struct("<4sHBBBBBB" + "bBBx" * COMPOSITE_LAYERS)   # 28 bytes
COMPOSITE_ALPHA, COMPOSITE_PERIODIC, COMPOSITE_INTERLEAVE = 1, 2, 4
CHICAGO_MAP_SCALE, CHICAGO_MAP_ANIMATION = 0x54, 0xA4
GENERIC_MAP_SCALE, GENERIC_MAP_ANIMATION = 0x04, 0x2C
TEXTURE_REGISTERS = (0x8, 0x9, 0xA, 0xB)


def composite_factor(code, source, destination, other, channel):
    return [0.0, 1.0, other[channel], 1.0 - other[channel], source[3], 1.0 - source[3], destination[3],
            1.0 - destination[3]][code]


def composite_texel(plan, texels):
    """the composite's texel from the maps' (each [r, g, b, a]), as the PVR blends its layers"""
    frame = [0.0, 0.0, 0.0, 0.0]
    for index, (map_index, source_factor, destination_factor) in enumerate(plan):
        source = [1.0] * 4 if map_index == COMPOSITE_WHITE else texels[map_index]
        frame = [clamp01(source[c] * composite_factor(source_factor, source, frame, frame, c) +
                         frame[c] * composite_factor(destination_factor, source, frame, source, c))
                 for c in range(4)]
    return frame


def stage_reads_textures(config, stage):
    for word in (config["rgb_inputs"][stage], config["alpha_inputs"][stage]):
        for shift in (24, 16, 8, 0):
            if (word >> shift) & REGISTER_MASK in TEXTURE_REGISTERS:
                return True
    return False


def composite_final(config, prefix):
    """the shader drawn as one map, the composite: stage 0 its texel, the
    stages before prefix (those that read the maps) passing r0 on"""
    final = {name: (list(value) if isinstance(value, list) else value) for name, value in config.items()}
    final["rgb_inputs"][0], final["rgb_outputs"][0] = 0x08200000, 0xC00
    final["alpha_inputs"][0], final["alpha_outputs"][0] = 0x18200000, 0xC00
    for stage in range(1, prefix):
        final["rgb_inputs"][stage], final["rgb_outputs"][stage] = 0x0C200000, 0xC00
        final["alpha_inputs"][stage], final["alpha_outputs"][stage] = 0x1C200000, 0xC00
    final["texture_modes"] = config.get("texture_modes", 0) & 0x1F
    for stage in range(1, 4):
        final[f"texture_bound{stage}"] = 0
        final.pop(f"texture_opaque{stage}", None)
        final.pop(f"texture_white{stage}", None)
        final.pop(f"texture_detail{stage}", None)
    final["pixel_stage"] = 1
    return final


def composite_plans(count):
    """the layer orders tried: each map once (the first as it is, or its
    alpha over white), each later one by any blend"""
    import itertools
    for order in itertools.permutations(range(count)):
        for replicate in (False, True):
            first = [(COMPOSITE_WHITE, PVR_ONE, PVR_ZERO), (order[0], PVR_ZERO, PVR_SOURCE_ALPHA)] if replicate else \
                [(order[0], PVR_ONE, PVR_ZERO)]
            if len(first) + count - 1 > COMPOSITE_LAYERS:
                continue
            for blends in itertools.product(COMPOSITE_BLENDS, repeat=count - 1):
                yield first + [(m, s, d) for m, (s, d) in zip(order[1:], blends)]


def composite_find(config, final, count, alpha, animated_stage=None):
    """the first plan whose composite, drawn through the final stages, gives
    the shader's colour (and alpha, where the blend reads it). An animated
    stage among those the composite takes must not move the colour (its c0
    multiplies an unbound map's 0): else None"""
    import random
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    import nv2a_combiners as nv2a
    rng = random.Random(count * 7919 + config["rgb_inputs"][1])
    samples = []
    for _ in range(COMPOSITE_SAMPLES):
        texels = [[rng.random() for _ in range(4)] for _ in range(count)] + [[0.0] * 4] * (4 - count)
        v0, v1 = [rng.random() for _ in range(4)], [rng.random() for _ in range(4)]
        noise = [[rng.random() for _ in range(4)] for _ in range(3)]
        samples.append((texels, v0, v1, noise, nv2a.evaluate(config, v0, v1, texels)))
    channels = 4 if alpha else 3
    if animated_stage is not None:
        for texels, v0, v1, _, wanted in samples:
            moved = dict(config, constant_0=list(config["constant_0"]))
            moved["constant_0"][animated_stage] = pixel32([rng.random() for _ in range(4)])
            got = nv2a.evaluate(moved, v0, v1, texels)
            if any(abs(got[c] - wanted[c]) > 1.5 / 255.0 for c in range(channels)):
                return None
    for plan in composite_plans(count):
        for texels, v0, v1, noise, wanted in samples:
            got = nv2a.evaluate(final, v0, v1, [composite_texel(plan, texels)] + noise)
            if any(abs(got[c] - wanted[c]) > 1.5 / 255.0 for c in range(channels)):
                break
        else:
            return plan
    return None


def composite_maps(xmap, tag, generic, count):
    """each map's (bitmap tag index, u scale, v scale, rotation, sources):
    the transform the composite draws it through, the runtime's at the
    frame's time"""
    d = xmap.data
    size, scale_at, animation_at = (GENERIC_MAP_SIZE, GENERIC_MAP_SCALE, GENERIC_MAP_ANIMATION) if generic else \
        (CHICAGO_MAP_SIZE, CHICAGO_MAP_SCALE, CHICAGO_MAP_ANIMATION)
    bitmap_at = GENERIC_MAP_BITMAP if generic else CHICAGO_MAP_BITMAP
    found = []
    for m in xmap.block(tag.offset + TRANSPARENT_MAPS, size)[:count]:
        u_scale, v_scale, _, _, rotation = struct.unpack_from("<5f", d, m + scale_at)
        animation = struct.unpack_from("<hhfffhhfffhhfff", d, m + animation_at)
        sources = (animation[0], animation[5], animation[10])
        rotates = rotation != 0.0 or (animation[11] != 0 and animation[14] != 0.0)
        found.append((tag_reference_index(d, m + bitmap_at), u_scale, v_scale, rotates, sources))
    return found


def composites_plan(xmap, entries, band=False):
    """each sampled transparent entry's composite, where a plan is exact: its
    record and its final recipe (a second compile); with band, each shield-type
    entry's band composite where its form fits (band_plan)"""
    from .xbox_bitmaps import bitmaps_of
    sizes = {}
    for bitmap in bitmaps_of(xmap):
        if not bitmap.bitmap_index and bitmap.tag_index not in sizes:
            sizes[bitmap.tag_index] = (bitmap.width, bitmap.height)
    planned, requests = [], []
    for entry in entries:
        if band and entry.source and entry.type == TYPE["shield"] and entry.source[1]:
            tag, generic, config, shader = entry.source
            found, why = band_plan(xmap, config, shader)
            if found is None:
                entry.quality += f"; no band composite ({why})"
                continue
            layers, db = found
            stages = (config.get("combiner_count", 0) & 0xFF) - 1
            prefix = max((s for s in range(stages) if stage_reads_textures(config, s)), default=-1) + 1
            maps = composite_maps(xmap, tag, generic, 4)
            width = height = COMPOSITE_LEAST
            for bitmap, u_scale, v_scale, _, _ in maps:
                w, h = sizes.get(bitmap & 0xFFFF, (COMPOSITE_LEAST, COMPOSITE_LEAST))
                while width < min(w * abs(u_scale), COMPOSITE_MOST):
                    width *= 2
                while height < min(h * abs(v_scale), COMPOSITE_MOST):
                    height *= 2
            periodic = all(float(u).is_integer() and float(v).is_integer() and not rotates
                           for _, u, v, rotates, _ in maps)
            # (ARGB4444: in an RGB565 texture scene Flycast's tile buffer reads back an alpha of 1, which the
            # program's destination-alpha layers need kept; the console's tile buffer is 8 bits a channel either way)
            planned.append((entry, layers, width, height, True, periodic, len(requests), db))
            requests += [(composite_final(config, prefix), flags) for flags in TRIES]
            continue
        if not entry.source or not entry.flags & FLAG_APPROXIMATE or \
                entry.reason != REASON["maps sampled at their average colour"]:
            continue
        tag, generic, config, shader = entry.source
        count = min(len(shader.maps), 4)
        if count < 2 or shader.first_map_type or any(m == -1 for m in shader.maps[:count]) or \
                shader.flags & (TRANSPARENT_FLAG_FIRST_MAP_SCREEN | TRANSPARENT_FLAG_SCALE_FIRST_MAP_WITH_DISTANCE |
                                TRANSPARENT_FLAG_NUMERIC):
            continue
        maps = composite_maps(xmap, tag, generic, count)
        if any(any(sources) for _, _, _, _, sources in maps):
            continue
        stages = (config.get("combiner_count", 0) & 0xFF) - 1
        prefix = max((s for s in range(stages) if stage_reads_textures(config, s)), default=-1) + 1
        if prefix < 1 or any(stage_reads_textures(config, s) for s in range(prefix, 8)) or \
                any((config.get(name, 0) >> shift) & REGISTER_MASK in TEXTURE_REGISTERS
                    for name in ("final_combiner_inputs_abcd", "final_combiner_inputs_efg") for shift in (24, 16, 8, 0)):
            continue
        # (an animated stage: one the composite takes, where it moves nothing;
        # the final recipe is then not animated)
        animated_stage = None
        if entry.flags & FLAG_ANIMATED or entry.animated_stage != 0xFF:
            if entry.animated_stage >= prefix:
                continue
            animated_stage = entry.animated_stage
        final = composite_final(config, prefix)
        alpha = entry.blend in (0, 7) or bool(entry.flags & FLAG_ALPHA_TESTED)
        plan = composite_find(config, final, count, alpha, animated_stage)
        if plan is None:
            entry.quality += "; no composite"
            continue
        width = height = COMPOSITE_LEAST
        for bitmap, u_scale, v_scale, _, _ in maps:
            w, h = sizes.get(bitmap & 0xFFFF, (COMPOSITE_LEAST, COMPOSITE_LEAST))
            while width < min(w * abs(u_scale), COMPOSITE_MOST):
                width *= 2
            while height < min(h * abs(v_scale), COMPOSITE_MOST):
                height *= 2
        periodic = all(float(u).is_integer() and float(v).is_integer() and not rotates
                       for _, u, v, rotates, _ in maps)
        planned.append((entry, plan, width, height, alpha, periodic, len(requests), None))
        requests += [(final, flags) for flags in TRIES]
    if not requests:
        return
    results = compile_all(requests)
    for entry, plan, width, height, alpha, periodic, first, band_db in planned:
        result = recipe_choose(results, first)
        if result is None or result["quality"] & QUALITY_SAMPLED:
            entry.quality += "; no composite (its final recipe)"
            continue
        passes = len(result["passes"])
        flags = (COMPOSITE_ALPHA if alpha else 0) | (COMPOSITE_PERIODIC if periodic else 0) | \
            (COMPOSITE_INTERLEAVE if result.get("interleave") else 0)
        if band_db is not None:
            entry.composite_recipe = bytes.fromhex(result["packed"])
            entry.composite = (passes, flags, width.bit_length() - 1, height.bit_length() - 1, len(plan),
                               TYPE["transparent layered"] if passes > 1 else TYPE["transparent one map"], plan)
            entry.composite_band = True
            entry.quality += f"; band composite {width}x{height} ARGB4444, {len(plan)} layers, {band_db:.1f} dB" + \
                ("" if periodic else " (exact inside [0, 1])")
            continue
        layers = list(plan) + [(0, 0, 0)] * (COMPOSITE_LAYERS - len(plan))
        entry.composite_recipe = bytes.fromhex(result["packed"])
        entry.composite = (passes, flags, width.bit_length() - 1, height.bit_length() - 1, len(plan),
                           TYPE["transparent layered"] if passes > 1 else TYPE["transparent one map"],
                           [value for layer in layers for value in layer])
        entry.quality += f"; composite {width}x{height} {'ARGB4444' if alpha else 'RGB565'}" + \
            ("" if periodic else " (exact inside [0, 1])")


# ---------- the band composite (phase WPB's B, --shield-band; the project plan D200)
#
# The shield family's stand-in (TYPE shield: no pass of the compiler's draws a
# map) draws one map times a mean colour, still. Where the shader's colour has
# the band form, it is instead composed by the PVR once a frame (D48's texture
# scene) by a longer layer program, a CMPB record (FORMAT.md, "MATL"):
#   D = 0.5 + (1 - a_w) (E - 0.5),  E = K + sum_i w_i a_i
#   out = colour map's rgb x (band(D) + c0)
# a_i the maps' alphas, a_w the colour map's alpha (the band's width), band the
# Xbox's bright ridge where D = 0.5. The form is found by probing the combiners'
# emulator, not by the shader's name: the one map whose colour scales the
# result, the others read by their alpha (gradient ratios), c0 where the band
# is dark, and the gain and centre fitted to the band's profile. The PVR has no
# subtraction, so E is summed in the tile buffer's alpha (each map at vertex
# colour (0, 0, 0, w), the texture's alpha used), the negative terms added
# between two complements; the width by two layers of the colour map; then the
# alpha copied to the colour and shaped by flat layers (D(1 - D), doublings,
# complements, squares). The plan is kept only where its texel, the PVR's
# blends at 8 bits a layer, gives the emulator's colour at texels drawn from
# the maps themselves within BAND_LEAST_DB.
BAND_MAGIC = b"CMPB"
BAND_LAYERS = 24
BAND_LAYER = struct.Struct("<bBBxI")         # 8 bytes: map (-1 flat), source, destination factor, vertex ARGB
BAND_DOUBLINGS = 2                           # Q doubled after 4 D (1 - D): the profile's best with two squares
BAND_SAMPLES = 600
BAND_LEAST_DB = 32.0


def band_quantise(x):
    return round(min(max(x, 0.0), 1.0) * 255) / 255


def band_shape(d):
    """the PVR's band from D (as band_layers' flat layers draw it), at 8 bits a step"""
    q = band_quantise
    d = q(d)
    p = q(q(q(d * (1 - d)) * 2) * 2)
    p = q(1 - p)
    for _ in range(BAND_DOUBLINGS):
        p = q(p * 2)
    b = q(1 - p)
    b = q(b * b)
    return q(b * b)


def band_argb(alpha, red=0.0, green=0.0, blue=0.0):
    return round(alpha * 255) << 24 | round(red * 255) << 16 | round(green * 255) << 8 | round(blue * 255)


def band_layers(weights, constant, width, c0, colour):
    """the layer program: (map or -1, source factor, destination factor, vertex ARGB)"""
    white = 0xFFFFFFFF
    positive = [(i, x) for i, x in weights.items() if x > 0] + ([(-1, constant)] if constant > 0 else [])
    negative = [(i, -x) for i, x in weights.items() if x < 0] + ([(-1, -constant)] if constant < 0 else [])
    # (sums kept under 1: halved as needed, doubled back before the copy)
    most = max(sum(x for _, x in positive), sum(x for _, x in negative), 1e-6)
    halvings = 0
    while most / (1 << halvings) > 1.0:
        halvings += 1
    scale = 1.0 / (1 << halvings)
    layers = []
    for i, x in positive:
        layers.append((i, PVR_ONE, PVR_ZERO if not layers else PVR_ONE, band_argb(min(x * scale, 1.0))))
    if not layers:
        layers.append((-1, PVR_ZERO, PVR_ZERO, white))
    if negative:
        layers.append((-1, PVR_INVERSE_OTHER, PVR_ZERO, white))
        for i, x in negative:
            layers.append((i, PVR_ONE, PVR_ONE, band_argb(min(x * scale, 1.0))))
        layers.append((-1, PVR_INVERSE_OTHER, PVR_ZERO, white))
    if width is not None:
        layers.append((width, PVR_ZERO, PVR_INVERSE_SOURCE_ALPHA, white))
        layers.append((width, PVR_ONE, PVR_ONE, band_argb(0.5 * scale)))
    layers += [(-1, PVR_OTHER, PVR_ONE, white)] * halvings
    layers.append((-1, PVR_DESTINATION_ALPHA, PVR_ZERO, white))       # D in every channel
    layers.append((-1, PVR_ZERO, PVR_INVERSE_DESTINATION_ALPHA, white))  # D (1 - D)
    layers += [(-1, PVR_OTHER, PVR_ONE, white)] * 2                   # 4 D (1 - D)
    layers.append((-1, PVR_INVERSE_OTHER, PVR_ZERO, white))           # Q = (2D - 1)^2
    layers += [(-1, PVR_OTHER, PVR_ONE, white)] * BAND_DOUBLINGS
    layers.append((-1, PVR_INVERSE_OTHER, PVR_ZERO, white))
    layers += [(-1, PVR_ZERO, PVR_DESTINATION_ALPHA, white)] * 2      # squared twice
    layers.append((colour, PVR_ZERO, PVR_OTHER, white))               # x the colour map
    layers.append((colour, PVR_ONE, PVR_ONE, band_argb(1.0, *c0)))    # + c0 x the colour map
    return layers


def band_texel(layers, texels):
    """the composite's texel from the maps' (each [r, g, b, a]), as the PVR blends the layers at 8 bits"""
    frame = [0.0, 0.0, 0.0, 0.0]
    for map_index, source_factor, destination_factor, argb in layers:
        vertex = [(argb >> 16 & 255) / 255, (argb >> 8 & 255) / 255, (argb & 255) / 255, (argb >> 24) / 255]
        if map_index < 0:
            source = vertex
        else:
            texel = texels[map_index]
            source = [vertex[c] * texel[c] for c in range(4)]
        frame = [band_quantise(source[c] * composite_factor(source_factor, source, frame, frame, c) +
                               frame[c] * composite_factor(destination_factor, source, frame, source, c))
                 for c in range(4)]
    return frame


def band_plan(xmap, config, shader):
    """the band composite's layers and its PSNR against the emulator, or (None, why)"""
    import math
    import random
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    import nv2a_combiners as nv2a
    from .xbox_bitmaps import bitmaps_of, decode_level
    count = len(shader.maps)
    if count != 4 or any(m == -1 for m in shader.maps):
        return None, "not 4 maps"
    pools = {}
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index in {m & 0xFFFF for m in shader.maps} and bitmap.tag_index not in pools and \
                not bitmap.bitmap_index and not bitmap.problem(len(xmap.data)):
            pools[bitmap.tag_index] = [[(t >> 16 & 255) / 255, (t >> 8 & 255) / 255, (t & 255) / 255, (t >> 24) / 255]
                                       for t in decode_level(xmap.data, bitmap, 0, 0)[2]]
    if any(m & 0xFFFF not in pools for m in shader.maps):
        return None, "a map not decoded"
    pools = [pools[m & 0xFFFF] for m in shader.maps]
    v0, v1 = [0.0, 0.0, 0.0, 1.0], [1.0, 1.0, 1.0, 0.0]

    def evaluate(texels):
        return nv2a.evaluate(config, v0, v1, texels)

    def white(alphas):
        return evaluate([[1.0, 1.0, 1.0, a] for a in alphas])

    rng = random.Random(len(shader.stages) * 7919 + count)
    # the colour map: the one whose colour scales the result; the others' colours read nothing
    linear = []
    for c in range(count):
        tried = good = 0
        for _ in range(60):
            texels = [[rng.random() for _ in range(4)] for _ in range(count)]
            out = evaluate(texels)
            if not 0.05 < max(out[:3]) < 0.95:
                continue
            halved = [list(t) for t in texels]
            halved[c][:3] = [x * 0.5 for x in halved[c][:3]]
            again = evaluate(halved)
            tried += 1
            good += all(abs(again[k] - 0.5 * out[k]) < 0.01 for k in range(3))
        if tried and good == tried:
            linear.append(c)
    if len(linear) != 1:
        return None, "no single colour map"
    colour = linear[0]
    others = [i for i in range(count) if i != colour]
    for _ in range(40):
        texels = [[rng.random() for _ in range(4)] for _ in range(count)]
        moved = [list(t) for t in texels]
        for i in others:
            moved[i][:3] = [rng.random() for _ in range(3)]
        if any(abs(a - b) > 1e-4 for a, b in zip(evaluate(texels)[:3], evaluate(moved)[:3])):
            return None, "a map's colour read beside the colour map's"
    samples = []
    for _ in range(BAND_SAMPLES):
        alphas = [rng.choice(pools[i])[3] for i in range(count)]
        samples.append((alphas, white(alphas)))
    c0 = [min(out[k] for _, out in samples) for k in range(3)]
    channel = min(range(3), key=lambda k: c0[k])
    # the weights' ratios: the result's gradients by each alpha where the band is lit, the colour map's alpha at 0
    ratios = {i: [] for i in others}
    for alphas, _ in samples + [([rng.random() for _ in range(count)], None) for _ in range(BAND_SAMPLES)]:
        alphas = list(alphas)
        alphas[colour] = 0.0
        lit = white(alphas)[channel] - c0[channel]
        if not 0.1 < lit < 0.9:
            continue
        gradient = {}
        for i in others:
            up, down = list(alphas), list(alphas)
            up[i], down[i] = min(1.0, alphas[i] + 0.003), max(0.0, alphas[i] - 0.003)
            gradient[i] = (white(up)[channel] - white(down)[channel]) / (up[i] - down[i])
        largest = max(others, key=lambda i: abs(gradient[i]))
        if abs(gradient[largest]) < 0.3:
            continue
        for i in others:
            ratios[i].append(gradient[i] / gradient[largest])
        if len(ratios[others[0]]) >= 60:
            break
    if len(ratios[others[0]]) < 20:
        return None, "no lit band"
    ratio = {i: sorted(v)[len(v) // 2] for i, v in ratios.items()}
    lead = max(others, key=lambda i: abs(ratio[i]))
    ratio = {i: x / ratio[lead] for i, x in ratio.items()}
    if any(max(v) - min(v) > 0.05 * max(1.0, abs(ratio[i])) for i, v in
           ((i, [r / sorted(ratios[lead])[len(ratios[lead]) // 2] for r in ratios[i]]) for i in others)):
        return None, "the band's input not a sum of the alphas"
    span = sum(abs(x) for x in ratio.values())
    low = -sum(abs(x) for x in ratio.values() if x < 0)
    fitting = samples[:200]

    def error(gain, centre, width):
        total = 0.0
        for alphas, out in fitting:
            e = 0.5 + gain * (sum(ratio[i] * alphas[i] for i in others) - centre)
            d = (1 - alphas[colour]) * e + 0.5 * alphas[colour] if width else e
            total += (band_shape(d) - (out[channel] - c0[channel])) ** 2
        return total

    best = None
    for width in (True, False):
        for gi in range(2, 61):
            for mi in range(0, 51):
                trial = (error(gi / 20, low + span * mi / 50, width), gi / 20, low + span * mi / 50, width)
                if best is None or trial < best:
                    best = trial
    _, gain, centre, width = best
    for step_gain, step_centre in ((0.025, span / 200), (0.00625, span / 800)):
        _, g0, m0, _ = best
        for gi in range(-4, 5):
            for mi in range(-4, 5):
                g, m = g0 + gi * step_gain, m0 + mi * step_centre
                if g > 0:
                    trial = (error(g, m, width), g, m, width)
                    if trial < best:
                        best = trial
    _, gain, centre, width = best
    weights = {i: gain * ratio[i] for i in others}
    layers = band_layers(weights, 0.5 - gain * centre, colour if width else None, c0, colour)
    if len(layers) > BAND_LAYERS:
        return None, f"{len(layers)} layers"
    squared = 0.0
    for _ in range(BAND_SAMPLES):
        texels = [list(rng.choice(pools[i])) for i in range(count)]
        want, got = evaluate(texels), band_texel(layers, texels)
        squared += sum((want[k] - got[k]) ** 2 for k in range(3))
    mse = squared / (3 * BAND_SAMPLES)
    db = 99.0 if mse == 0 else 10 * math.log10(1.0 / mse)
    if db < BAND_LEAST_DB:
        return None, f"{db:.1f} dB"
    return (layers, db), None


# ---------- the section (FORMAT.md, "MATL")

MATL_HEADER = struct.Struct("<8I")                    # 32 bytes
# (version 3) the effects tier's record, between the header and the entries
# (tiers.py's EFFECTS; FORMAT.md, "MATL"): what the console decides per frame
MATL_EFFECTS = struct.Struct("<4sHHf4BfffI")          # 32 bytes; the last word the map's flags (0 before 2026-12-12)
# (phase GT, the project plan D287: the user, 2026-12-12) the record's flags: the map's structure glass not drawn at 3-4 views
MATL_EFFECTS_GLASS_CUT_MANY_VIEWS = 1 << 0
MATL_EFFECTS_MAGIC = b"EFTR"
MATL_ENTRY = struct.Struct("<HHBBBBBBHHBB4IHH")       # 36 bytes
MATL_NONE = 0xFFFF


# ---------- the meters (the material type meter)

METER_RECORD = struct.Struct("<HHHHHHHHHHI")         # 24 bytes
SMET_MAP = 0x4C                                     # shader_transparent_meter's map


@dataclass
class Meter:
    tag_index: int
    tag_salt: int
    bitmap_index: int
    width: int
    height: int
    x0: int
    y0: int
    crop_width: int
    crop_height: int
    plane: bytes
    kind: int = 0          # (the record's reserved field) 0 a meter; GRADIENT_ROWS or GRADIENT_COLUMNS a gradient


def meters(xmap) -> list:
    """every bitmap a HUD meter draws (a reference labelled meter_bitmap:
    the unit's shield, health and auxiliary meters, the weapons' ammo
    meters), as its sweep and alpha at the Xbox's own size (each texel's
    blue and alpha, two bytes, in rows), cropped to its texels of any
    alpha: the pixel shader the game draws a meter with
    (rasterizer_xbox_dynavobgeom.c) compares the blue with the fill, so
    the console bakes the fill from these, exact, where the PVR texture's
    4 bits would step it"""
    from . import tag_walk
    from .xbox_bitmaps import bitmaps_of, decode_level

    tags = set()
    for _, label, datum, _, _ in tag_walk.walk(xmap, bsps=False).references:
        target = datum & 0xFFFF
        if label.endswith("meter_bitmap") and datum != 0xFFFFFFFF and target < len(xmap.tags) and \
                group_name(xmap.tags[target].group) == "bitm":
            tags.add(target)
    # (and every meter shader's map: a meter on a model, the plasma pistol's
    # and plasma rifle's gauges, draws by the same pixel shader as the HUD's,
    # dc_xbox_native.c's meter_model_draw)
    for tag in xmap.tags_of("smet"):
        target = tag_reference_index(xmap.data, tag.offset + SMET_MAP)
        if target != -1 and (target & 0xFFFF) < len(xmap.tags) and \
                group_name(xmap.tags[target & 0xFFFF].group) == "bitm":
            tags.add(target & 0xFFFF)
    found = []
    for bitmap in bitmaps_of(xmap):
        if bitmap.tag_index not in tags or bitmap.layers != 1 or bitmap.problem(len(xmap.data)):
            continue
        width, height, texels = decode_level(xmap.data, bitmap, 0, 0)
        lit = [i for i, texel in enumerate(texels) if texel >> 24]
        if not lit:
            continue
        x0, x1 = min(i % width for i in lit), max(i % width for i in lit)
        y0, y1 = min(i // width for i in lit), max(i // width for i in lit)
        plane = bytearray()
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                texel = texels[y * width + x]
                plane += bytes((texel & 0xFF, texel >> 24 & 0xFF))
        found.append(Meter(bitmap.tag_index, bitmap.tag_datum >> 16 & 0xFFFF, bitmap.bitmap_index, width, height,
                           x0, y0, x1 - x0 + 1, y1 - y0 + 1, bytes(plane)))
    return sorted(found, key=lambda m: (m.tag_index, m.bitmap_index))


# ---------- the interface gradients (phase VIS)
#
# A menu or HUD bitmap with a region of one colour a row, from more than 4 bits
# a channel (the Carnage Report's panel in ui\shell\bitmaps\postgame_carnage_report,
# the menus' gradient, the pause box's centre), went to the PVR as ARGB4444:
# about five blues, bands (the playtest of 2026-11-13); dithered down its
# rows it read as thin stripes (the user, 2026-11-14). The region's profile
# down the rows is kept here instead, at 8 bits, as points the colour is
# linear between (each channel within GRADIENT_TOLERANCE of the rows; the
# texture's bilinear filter is linear between rows too). The console draws
# the part of a quad inside the region untextured, cut into strips at the
# points, each corner's colour the profile's at its coordinate, the PVR's
# Gouraud shading exact between them, and the rest of the quad from the
# texture (dc_xbox_native.c, screen_gradient_draw). A record as a meter's
# (MATL's meters list): kind GRADIENT_ROWS in its reserved field; x0, y0,
# crop_width and crop_height the region in the bitmap's texels; its plane a
# u32, the points' count, then each point: a float, the coordinate down the
# bitmap (0 to 1), and the ARGB.

GRADIENT_ROWS = 1
GRADIENT_TOLERANCE = 1.0
GRADIENT_POINT = struct.Struct("<fI")
GRADIENT_ROW_TOLERANCE = 4          # a texel's channels from its row's first (DXT's noise)
GRADIENT_LEAST = 16                 # a region's least columns (or the bitmap's width)
GRADIENT_LEAST_ROWS = 128           # its least rows: a gradient tall enough for 4 bits to band
GRADIENT_RANGE = 32                 # its least change down the rows, in levels of a channel


def gradient_points(profile: list, tolerance: float = GRADIENT_TOLERANCE) -> list:
    """indices into the profile (a channel list each) such that the colour
    linear between consecutive ones is within tolerance of every row"""
    points, i = [0], 0
    while i < len(profile) - 1:
        j = i + 1
        while j + 1 < len(profile) and all(
                abs(profile[i][k] + (profile[j + 1][k] - profile[i][k]) * (m - i) / (j + 1 - i) - profile[m][k]) <= tolerance
                for m in range(i + 1, j + 1) for k in range(4)):
            j += 1
        points.append(j)
        i = j
    return points


def _near(a: int, b: int, tolerance: int) -> bool:
    return all(abs((a >> shift & 255) - (b >> shift & 255)) <= tolerance for shift in (24, 16, 8, 0))


def gradient_region(width: int, height: int, texels: list):
    """the largest rectangle (x0, y0, x1, y1, inclusive) whose rows are each one colour, or None"""
    least_width = min(GRADIENT_LEAST, width)
    runs = []
    for y in range(height):
        row, found, x = texels[y * width:(y + 1) * width], [], 0
        while x < width:
            end = x
            while end + 1 < width and _near(row[end + 1], row[x], GRADIENT_ROW_TOLERANCE):
                end += 1
            if end - x + 1 >= least_width:
                found.append((x, end))
            x = end + 1
        runs.append(found)
    best, best_area = None, 0
    for top in range(height):
        for a, b in runs[top]:
            lo, hi, y = a, b, top
            while y + 1 < height:
                overlap = [(max(lo, c), min(hi, d)) for c, d in runs[y + 1] if min(hi, d) - max(lo, c) + 1 >= least_width]
                if not overlap:
                    break
                lo, hi = max(overlap, key=lambda r: r[1] - r[0])
                y += 1
            area = (hi - lo + 1) * (y - top + 1)
            if y - top + 1 >= GRADIENT_LEAST_ROWS and area > best_area:
                best, best_area = (lo, top, hi, y), area
    return best


def gradients(xmap) -> list:
    """every menu bitmap's region of one colour a row that changes down it, as a Meter of kind GRADIENT_ROWS (not
    the HUD's, ui\\hud\\: the native HUD's atlas and the zoom mask draw those)"""
    from .plugins import bitmaps as bitmaps_plugin
    from .xbox_bitmaps import bitmaps_of, decode_level

    found = []
    for bitmap in bitmaps_of(xmap):
        if bitmap.layers != 1 or bitmap.problem(len(xmap.data)) or bitmap.width * bitmap.height > 1024 * 512 or \
                bitmaps_plugin.CLASSES[bitmaps_plugin.classify(bitmap)][0] != "interface" or \
                bitmap.tag_name.lower().startswith("ui\\hud\\"):
            continue
        width, height, texels = decode_level(xmap.data, bitmap, 0, 0)
        region = gradient_region(width, height, texels)
        if not region:
            continue
        x0, y0, x1, y1 = region
        profile = [[sum((t >> shift) & 0xFF for t in texels[y * width + x0:y * width + x1 + 1]) / (x1 - x0 + 1)
                    for shift in (24, 16, 8, 0)] for y in range(y0, y1 + 1)]
        if max(max(p[k] for p in profile) - min(p[k] for p in profile) for k in range(4)) < GRADIENT_RANGE:
            continue
        indices = gradient_points(profile)
        plane = bytearray(struct.pack("<I", len(indices)))
        for i in indices:
            argb = 0
            for k, shift in enumerate((24, 16, 8, 0)):
                argb |= min(255, int(profile[i][k] + 0.5)) << shift
            plane += GRADIENT_POINT.pack((y0 + i + 0.5) / height, argb)
        found.append(Meter(bitmap.tag_index, bitmap.tag_datum >> 16 & 0xFFFF, bitmap.bitmap_index, width, height,
                           x0, y0, x1 - x0 + 1, y1 - y0 + 1, bytes(plane), GRADIENT_ROWS))
    return found


def effects_record(effects: dict) -> bytes:
    """the effects tier's record (tiers.effects): the particle budget at
    birth, its share per view count in percent, and the decals' range"""
    from .tiers import VIEW_SHARE
    shares = [round(100 * share) if effects["per_view"] else 100 for share in VIEW_SHARE]
    return MATL_EFFECTS.pack(MATL_EFFECTS_MAGIC, effects["particles_maximum"], effects["particles_thinning"],
                             effects["particles_minimum_pixels"], *shares, effects["decal_range_per_radius"],
                             effects["decal_nearest"], effects["decal_farthest"], effects.get("flags", 0))


def payload(entries, meter_list=(), effects=None) -> bytes:
    """the header, the effects tier's record (version 3, when given), the
    entries by tag index, then the recipes (each 4-byte aligned; an entry's
    offsets in 4-byte units from the recipes' start), then the meters'
    records and their planes"""
    entries = sorted(entries, key=lambda e: e.tag_index)
    # (a composite's offset is never 0: a reader of an older container, whose
    # field is 0, finds no record's magic there)
    recipes = bytearray(4 if any(e.composite for e in entries) else 0)
    offsets = {}

    def place(blob):
        if not blob:
            return MATL_NONE
        if blob not in offsets:
            while len(recipes) % 4:
                recipes.append(0)
            offsets[blob] = len(recipes) // 4
            recipes.extend(blob)
        return offsets[blob]

    rows = bytearray()
    for e in entries:
        group_index = SHADER_GROUPS.index(e.group)
        means = (e.means + [0] * 4)[:4]
        # (an animated entry's second recipe follows the two c0 words its
        # recipes were compiled at: the runtime finds where the game's c0 lies)
        animated = place(struct.pack("<II", *e.animated_words) + e.recipe_animated) + 2 if e.recipe_animated \
            else MATL_NONE
        composite = MATL_NONE
        if e.composite:
            passes, flags, width_log2, height_log2, layer_count, kind, layers = e.composite
            if e.composite_band:
                composite = place(COMPOSITE_RECORD.pack(BAND_MAGIC, place(e.composite_recipe), passes, flags, width_log2,
                                                        height_log2, layer_count, kind, *([0] * 3 * COMPOSITE_LAYERS))
                                  [:12] + b"".join(BAND_LAYER.pack(*layer) for layer in layers))
            else:
                composite = place(COMPOSITE_RECORD.pack(b"CMPS", place(e.composite_recipe), passes, flags, width_log2,
                                                        height_log2, layer_count, kind, *layers))
        rows += MATL_ENTRY.pack(e.tag_index, e.tag_salt, e.type, e.flags, e.reason, e.blend & 0xFF,
                                e.fade_mode & 0xFF, group_index, place(e.recipe), animated,
                                e.animated_stage, e.passes, *means, place(e.recipe_sky), composite)
    while len(recipes) % 32:
        recipes.append(0)
    record = effects_record(effects) if effects else b""
    entries_offset = MATL_HEADER.size + len(record)
    recipes_offset = entries_offset + len(rows)
    meters_offset = recipes_offset + len(recipes)
    planes_offset = meters_offset + METER_RECORD.size * len(meter_list)
    records, planes = bytearray(), bytearray()
    for m in meter_list:
        records += METER_RECORD.pack(m.tag_index, m.tag_salt, m.bitmap_index, m.width, m.height, m.x0, m.y0,
                                     m.crop_width, m.crop_height, m.kind, planes_offset + len(planes))
        planes += m.plane
        planes += bytes(-len(planes) % 4)
    header = MATL_HEADER.pack(len(entries), entries_offset, MATL_ENTRY.size, recipes_offset, len(recipes),
                              len(TYPES), len(meter_list), meters_offset if meter_list else 0)
    data = header + record + bytes(rows) + bytes(recipes) + bytes(records) + bytes(planes)
    return data + bytes(-len(data) % 32)


def report(entries, map_name="") -> dict:
    """the coverage report: entries by group and type, approximations by
    reason, and the unclassified"""
    by_type, by_reason, unclassified = {}, {}, []
    for e in entries:
        key = TYPES[e.type]
        by_type[key] = by_type.get(key, 0) + 1
        if e.flags & FLAG_APPROXIMATE:
            by_reason[REASONS[e.reason]] = by_reason.get(REASONS[e.reason], 0) + 1
        if e.type == TYPE["placeholder"]:
            unclassified.append(f"{e.group} {e.name}: {e.quality}")
    return {"map": map_name, "shaders": len(entries), "types": by_type, "approximate": by_reason,
            "unclassified": unclassified,
            "entries": [{"tag": e.tag_index, "group": e.group, "name": e.name, "type": TYPES[e.type],
                         "approximate": REASONS[e.reason] if e.flags & FLAG_APPROXIMATE else "",
                         "quality": e.quality, "passes": e.passes,
                         "animated": bool(e.flags & FLAG_ANIMATED)} for e in entries]}


def report_text(result: dict) -> str:
    lines = [f"== {result['map']}: {result['shaders']} shaders, {len(result['unclassified'])} unclassified"]
    for name in TYPES:
        if name in result["types"]:
            lines.append(f"  {result['types'][name]:4d}  {name}")
    for reason, count in sorted(result["approximate"].items(), key=lambda item: -item[1]):
        lines.append(f"  {count:4d}  approximate: {reason}")
    for line in result["unclassified"]:
        lines.append(f"  unclassified: {line}")
    return "\n".join(lines)


def run(options) -> int:
    """convert_map materials: the coverage report of each map; 1 if any
    shader is unclassified"""
    from .split_measure import load_map
    results, unclassified = [], 0
    for path in options.maps:
        xmap = load_map(path)
        result = report(classify(xmap, getattr(options, "composite", False)), path.stem)
        results.append(result)
        unclassified += len(result["unclassified"])
        print(report_text(result))
        if options.entries:
            for e in result["entries"]:
                print(f"    {e['type']:28s} {e['quality']:24s} {e['group']} {e['name']}")
    if options.json:
        options.json.write_text(json.dumps(results, indent=1))
    return 1 if unclassified else 0
