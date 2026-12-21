"""ANIM: every uncompressed animation's frame data, encoded for the
Dreamcast (animation_codec.py, dreamcast/include/dc_animations.h).

An animation the codec takes gets a record keyed by its graph's tag index
and its index in the graph's animations block, and a blob that decodes to
its Xbox frames. Xbox-compressed animations (keyframed already, and few:
none in a multiplayer map) are left to the game's own decoder; the trim
plug-in drops the uncompressed frames they keep but never read.

Nothing reads this section: the game reads the blobs the trim plug-in puts
in the tag data (--trim-animations), through animation_get_frame_data
(dc_animations.h).
"""

import struct

from .. import animation_codec as codec
from .. import xbox_animations
from ..container import align, pad
from ..registry import Plugin, Result, register

HEADER = struct.Struct("<8I")          # 32 bytes
RECORD = struct.Struct("<HHHHII")      # 16 bytes


def codec_options(options) -> codec.Options:
    return codec.Options(segment_shift=options.anim_segment_shift, rotation_shift=options.anim_rotation_shift,
                         translation_shift_max=options.anim_translation_shift,
                         rotation_components=3 if options.anim_drop_w else 4)


def encode_all(xmap, options) -> tuple:
    """[(animation, blob)] for the animations the codec takes, and
    {reason: count} for those it doesn't"""
    settings = codec_options(options)
    encoded, skipped = [], {}
    for animation in xbox_animations.animations_of(xmap):
        reason = xbox_animations.encodable(animation)
        if reason:
            skipped[reason] = skipped.get(reason, 0) + 1
            continue
        frames = xbox_animations.read_frames(xmap, animation)
        blob = codec.encode(animation, frames, settings)
        if len(blob) >= animation.frame_count * animation.frame_size:
            skipped["no smaller encoded"] = skipped.get("no smaller encoded", 0) + 1
            continue
        encoded.append((animation, blob))
    return encoded, skipped


@register
class Animations(Plugin):
    name = "animations"
    section_id = b"ANIM"
    version = 1
    order = 30  # (after SNDS, 20)
    default = False

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("animations")
        group.add_argument("--anim-rotation-shift", type=int, default=11,
                           help="quaternion components are kept in steps of 2^-N (11)")
        group.add_argument("--anim-translation-shift", type=int, default=11,
                           help="translations in steps of at most 2^-N world units (11)")
        group.add_argument("--anim-segment-shift", type=int, default=4,
                           help="a restart point every 2^N frames (4)")
        group.add_argument("--anim-no-drop-w", dest="anim_drop_w", action="store_false",
                           help="keep every rotation's four components")

    def convert(self, xmap, options) -> Result:
        encoded, skipped = encode_all(xmap, options)
        encoded.sort(key=lambda item: (item[0].tag_index, item[0].index))
        records_offset = HEADER.size
        data_offset = align(records_offset + RECORD.size * len(encoded))
        records, data = bytearray(), bytearray()
        xbox_bytes = 0
        for animation, blob in encoded:
            records += RECORD.pack(animation.tag_index, animation.tag_datum >> 16 & 0xFFFF, animation.index,
                                   animation.frame_count, len(data), len(blob))
            data += blob + bytes(-len(blob) % 4)
            xbox_bytes += animation.frame_count * animation.frame_size
        header = HEADER.pack(len(encoded), RECORD.size, records_offset, data_offset, len(data), xbox_bytes,
                             sum(len(blob) for _, blob in encoded), 0)
        payload = header + records
        payload += bytes(data_offset - len(payload))
        payload = pad(payload + data)
        ratio = xbox_bytes / max(1, len(data))
        return Result(payload, count=len(encoded),
                      report={"animations": len(encoded), "xbox_bytes": xbox_bytes, "encoded_bytes": len(data),
                              "skipped": skipped},
                      summary=f"{len(encoded)} animations, {xbox_bytes} bytes of Xbox frames in {len(data)} "
                              f"({ratio:.2f}x); skipped {skipped or 'none'}")


def records_of(payload: bytes) -> list:
    count, record_size, records_offset, data_offset = HEADER.unpack_from(payload, 0)[:4]
    out = []
    for index in range(count):
        tag_index, salt, animation_index, frames, offset, size = RECORD.unpack_from(
            payload, records_offset + index * record_size)
        out.append((tag_index, salt, animation_index, frames,
                    payload[data_offset + offset:data_offset + offset + size]))
    return out
