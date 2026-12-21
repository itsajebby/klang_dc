"""The animations of an Xbox map's animation graphs ('antr'), read for the
converter (source/models/model_animation_definitions.h, model_animations.c).

An animation graph's `animations` block holds 0xB4-byte animations. Each
has node flags (64 bits each) for which nodes it moves: rotation,
translation, scale. Its frame data (`data`) is frame_count frames of
frame_size bytes; a frame holds, node by node, the channels its flags set:

- rotation: a quaternion as four int16 (i, j, k, w) over 32767
  (quaternion_decompress_8byte), 8 bytes;
- translation: three floats, 12 bytes;
- scale: a float, 4 bytes.

Its default data holds, node by node, the channels the flags don't set, in
the same encodings: the node's pose when the animation doesn't move it.

An animation with the compressed flag (bit 0) is read from
`data + compressed_data_offset` instead (keyframes, 6-byte quaternions), and
the frames before that offset are never read while compression is enabled
(hs_model_animation_compression_enabled, TRUE). The Xbox maps keep most of
their animations uncompressed: none of a multiplayer map's.
"""

import struct
from dataclasses import dataclass, field

ANIMATION_GRAPH_ANIMATIONS = 0x74
ANIMATION_SIZE = 0xB4
ROTATION, TRANSLATION, SCALE = 0, 1, 2
CHANNEL_SIZES = {ROTATION: 8, TRANSLATION: 12, SCALE: 4}
CHANNEL_NAMES = {ROTATION: "rotation", TRANSLATION: "translation", SCALE: "scale"}
COMPRESSED_BIT = 1


@dataclass
class Animation:
    tag_index: int
    tag_datum: int
    tag_name: str
    index: int            # in the graph's animations block
    name: str
    offset: int           # of the animation element in the map file
    type: int
    frame_count: int
    frame_size: int
    node_count: int
    flags: int
    rotation_flags: int
    translation_flags: int
    scale_flags: int
    compressed_data_offset: int
    default_size: int
    default_offset: int   # in the file, or -1
    data_size: int
    data_offset: int      # in the file, or -1
    channels: list = field(default_factory=list)   # (kind, node) in frame order

    @property
    def compressed(self) -> bool:
        return bool(self.flags & COMPRESSED_BIT)

    def frame_bytes(self) -> int:
        return sum(CHANNEL_SIZES[kind] for kind, _ in self.channels)


def channels_of(node_count: int, rotation: int, translation: int, scale: int) -> list:
    out = []
    for node in range(node_count):
        if rotation >> node & 1:
            out.append((ROTATION, node))
        if translation >> node & 1:
            out.append((TRANSLATION, node))
        if scale >> node & 1:
            out.append((SCALE, node))
    return out


def animations_of(xmap) -> list:
    out = []
    data = xmap.data
    for tag in xmap.tags_of("antr"):
        for index, element in enumerate(xmap.block(tag.offset + ANIMATION_GRAPH_ANIMATIONS, ANIMATION_SIZE)):
            name = data[element:element + 32].split(b"\0")[0].decode("latin-1")
            kind, frame_count, frame_size = struct.unpack_from("<hhh", data, element + 0x20)
            node_count = struct.unpack_from("<h", data, element + 0x2C)[0]
            flags = struct.unpack_from("<H", data, element + 0x3A)[0]
            translation = struct.unpack_from("<Q", data, element + 0x5C)[0]
            rotation = struct.unpack_from("<Q", data, element + 0x6C)[0]
            scale = struct.unpack_from("<Q", data, element + 0x7C)[0]
            compressed_offset = struct.unpack_from("<i", data, element + 0x88)[0]
            default_size, default_address = struct.unpack_from("<i8xI", data, element + 0x8C)
            data_size, data_address = struct.unpack_from("<i8xI", data, element + 0xA0)
            default_offset = xmap.offset(default_address) if default_size > 0 and xmap.contains(default_address) else -1
            data_offset = xmap.offset(data_address) if data_size > 0 and xmap.contains(data_address) else -1
            animation = Animation(tag.index, tag.datum, tag.name, index, name, element, kind, frame_count,
                                  frame_size, node_count, flags, rotation, translation, scale, compressed_offset,
                                  default_size, default_offset, data_size, data_offset)
            animation.channels = channels_of(node_count, rotation, translation, scale)
            out.append(animation)
    return out


def read_frames(xmap, animation: Animation) -> list:
    """an uncompressed animation's frames: for each frame, a list of channel
    values in frame order (rotation: four ints over 32767; translation:
    three floats; scale: a float, as a 1-tuple)"""
    data = xmap.data
    frames = []
    for frame in range(animation.frame_count):
        at = animation.data_offset + frame * animation.frame_size
        values = []
        for kind, _ in animation.channels:
            if kind == ROTATION:
                values.append(struct.unpack_from("<4h", data, at))
            elif kind == TRANSLATION:
                values.append(struct.unpack_from("<3f", data, at))
            else:
                values.append(struct.unpack_from("<f", data, at))
            at += CHANNEL_SIZES[kind]
        frames.append(values)
    return frames


def frame_bytes(xmap, animation: Animation, frame: int) -> bytes:
    at = animation.data_offset + frame * animation.frame_size
    return xmap.data[at:at + animation.frame_size]


def encodable(animation: Animation) -> str:
    """'' if the codec can take the animation; otherwise why not"""
    if animation.compressed:
        return "Xbox-compressed"
    if animation.frame_count <= 0 or animation.data_offset < 0:
        return "no frames"
    if animation.frame_size != animation.frame_bytes():
        return "frame size is not its flags'"
    if animation.frame_count * animation.frame_size > animation.data_size:
        return "frames run past its data"
    if animation.node_count > 64:
        return "too many nodes"
    return ""
