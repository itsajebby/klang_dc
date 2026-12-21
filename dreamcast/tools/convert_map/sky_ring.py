"""The sky's ring as its own strip over the baked dome (phase SRB; an internal note, SR's option B;
the project plan D203): the file format the converter reads, shared with the tool that makes it (dreamcast/tools/sky_ring_strip.py,
which needs numpy) and with the console's reader (dc_sky_dome.c).

A sky model whose model has a ring part (the afternoon sky, the dusk, Sidewinder's) is drawn on the console as the baked
dome and, over it, the ring as a ribbon of about 48 vertices along the ring's half circle, its own 256 x 256 ARGB4444 VQ
texture alpha-blended in the translucent list. The ribbon's cross-sections are chosen by the tool from the ring model's
silhouette; its texture is baked through the ribbon's own flat facets (each texel's direction ray-cast into the ring's
86 triangles and its texture, as the dome's bake is), so the picture is the ring's own and the ribbon is only a cheap
carrier. The dome's bake has the ring taken out under it (a row-wise fill across the ring's pixels), so it is not drawn
twice: maps/sky/ring/<slug>-<width>-noring.png.

The strip is one BITM record keyed to the sky model's tag, bitmap_index STRIP_BITMAP_INDEX, class sky, beside the dome's
(bitmap_index 0, layers 0 and 1). Its data is the texture (VQ: the codebook entries, then the indices), padded to 32
bytes, then GEOM_BYTES of geometry, the last bytes of the record: the texture's loader takes the whole record into video
memory, so the geometry costs 1 KB of it, and the game reads it from the file once (dc_sky_dome.c).

The geometry block (little endian, GEOM_BYTES long, zero padded):
    +0  u32 magic 'SRGG'
    +4  u16 vertex_count, u16 triangle_count
    +8  8 bytes reserved
    +16 vertex_count x 5 floats: x, y, z (a unit direction from the eye), u, v
    then triangle_count x 3 u8 vertex indices (a triangle list)

maps/sky/ring/<slug>-ring.bin (the tool's, one a sky model): a header (below) then the record's data. A sky whose model
has no ring part has the file with ring 0 and no data, so the converter knows the tool has seen it."""

import struct
from pathlib import Path

from . import sky_panorama

RING_DIR = sky_panorama.SKY_DIR / "ring"
STRIP_BITMAP_INDEX = 1
STRIP_SIZE = 256
GEOM_BYTES = 1152
GEOM_MAGIC = 0x47475253            # 'SRGG'
MAXIMUM_VERTICES = 48
FILE_MAGIC = b"SRS1"
FILE_HEADER = struct.Struct("<4sIIIIfII")   # magic, ring (0 or 1), texture_word, skip, texture_bytes, psnr, vertices, triangles


def strip_path(model_name: str) -> Path:
    return RING_DIR / f"{sky_panorama.slug(model_name)}-ring.bin"


def noring_path(model_name: str, width: int, still: bool = False) -> Path:
    """still (phase CLB): the ring-less version of the cloudless bake a cloud deck's dome is drawn from"""
    return RING_DIR / f"{sky_panorama.slug(model_name)}{'-still' if still else ''}-{width}-noring.png"


def pack_geometry(vertices: list, triangles: list) -> bytes:
    """vertices: [(x, y, z, u, v)]; triangles: [(a, b, c)] indices"""
    if len(vertices) > MAXIMUM_VERTICES or len(triangles) > 2 * MAXIMUM_VERTICES:
        raise ValueError(f"{len(vertices)} vertices, {len(triangles)} triangles: more than the ring's block holds")
    out = bytearray(struct.pack("<IHH8x", GEOM_MAGIC, len(vertices), len(triangles)))
    for vertex in vertices:
        out += struct.pack("<5f", *vertex)
    for triangle in triangles:
        out += bytes(triangle)
    if len(out) > GEOM_BYTES:
        raise ValueError(f"the ring's geometry is {len(out)} bytes, over {GEOM_BYTES}")
    return bytes(out) + bytes(GEOM_BYTES - len(out))


def unpack_geometry(block: bytes) -> tuple:
    magic, vertex_count, triangle_count = struct.unpack_from("<IHH", block, 0)
    if magic != GEOM_MAGIC:
        raise ValueError("not a ring geometry block")
    vertices = [struct.unpack_from("<5f", block, 16 + 20 * i) for i in range(vertex_count)]
    at = 16 + 20 * vertex_count
    triangles = [tuple(block[at + 3 * i:at + 3 * i + 3]) for i in range(triangle_count)]
    return vertices, triangles


def write_strip(path: Path, texture: bytes, word: int, skip: int, psnr: float, geometry: bytes,
                vertex_count: int, triangle_count: int) -> None:
    padded = texture + bytes(-len(texture) % 32)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(FILE_HEADER.pack(FILE_MAGIC, 1, word, skip, len(padded), psnr, vertex_count, triangle_count) +
                     padded + geometry)


def write_no_ring(path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(FILE_HEADER.pack(FILE_MAGIC, 0, 0, 0, 0, 0.0, 0, 0))


def read_strip(path: Path):
    """None if the sky has no ring (the tool has seen it); else (word, skip, data, psnr): the record's data is the
    padded texture and the geometry block"""
    blob = path.read_bytes()
    magic, ring, word, skip, texture_bytes, psnr, _, _ = FILE_HEADER.unpack_from(blob, 0)
    if magic != FILE_MAGIC:
        raise SystemExit(f"{path}: not a ring strip file")
    if not ring:
        return None
    data = blob[FILE_HEADER.size:]
    if len(data) != texture_bytes + GEOM_BYTES:
        raise SystemExit(f"{path}: {len(data)} bytes of data, not {texture_bytes} + {GEOM_BYTES}")
    return word, skip, data, psnr


def strip_for(model_name: str, width: int, still: bool = False):
    """(word, skip, data, psnr, noring PNG) of a sky model's strip, or None where its model has no ring; a sky the tool
    has not seen is an error (a silent skip would leave a ring undrawn or drawn twice)"""
    path = strip_path(model_name)
    if not path.exists():
        raise SystemExit(f"--trim-sky-ring-strip: {model_name} has no {path.name}: run dreamcast/tools/sky_ring_strip.py "
                         f"(numpy; a venv) once for the map")
    found = read_strip(path)
    if found is None:
        return None
    png = noring_path(model_name, width, still)
    if not png.exists():
        raise SystemExit(f"--trim-sky-ring-strip: {png.name} is missing: run dreamcast/tools/sky_ring_strip.py" +
                         (" --still (the cloud deck's cloudless bake without its ring)" if still else ""))
    return found + (png,)
