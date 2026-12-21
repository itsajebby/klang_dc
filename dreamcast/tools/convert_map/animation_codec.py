"""The Dreamcast's animation encoding (dreamcast/include/dc_animations.h):
an uncompressed Xbox animation's frame data, quantised and delta-coded,
decoded forward as it plays.

What it keeps is what the game reads: each frame, decoded, is the Xbox frame
it replaces, byte for byte in layout (8-byte quaternions, float translations
and scales, in the node flags' order), so every reader of
animation_get_frame_data stays as it is.

The encoding, per animation (FORMAT.md, ANIM):

- Each channel the node flags set is constant (it never moves: its Xbox
  bytes are kept once) or streamed.
- A streamed channel is quantised to integer components:
  - a rotation to its four quaternion components times 2^rotation_shift
    (12: a step of 1/4096, three times finer than the Xbox's own 6-byte
    keyframes), each frame's sign chosen nearest the frame before, so that
    the components move smoothly; the decoder normalises;
  - a translation's three components, and a scale, times 2^shift, the
    channel's own shift: the finest step (up to 2^-translation_shift_max)
    at which its largest value still fits 16 bits.
- Frames are cut into segments of 2^segment_shift frames (16). A segment
  starts with every component's value, as int16, so the decoder can start
  at any segment. Each later frame stores, for each component, its
  residual from a linear prediction from the two frames before (the frame
  before, for a segment's second frame), zigzagged and packed in a width
  of bits that is the component's for the segment (0 for a component that
  is still). A width of 15 means the component's values are stored as
  they are (16 bits each), for a jump no prediction follows.
- Bits are packed least significant first, frame after frame, component
  after component.

The reference decoder here is the one the C decoder (dc_animations.c) must
match; dreamcast/tools/test_animations.py checks that it does.
"""

import math
import struct
from dataclasses import dataclass

from .xbox_animations import CHANNEL_SIZES, ROTATION, SCALE, TRANSLATION

MAGIC = 0x4144    # 'DA'
VERSION = 1
HEADER = struct.Struct("<HBBHHBBBBHHIII")      # 28 bytes
CHANNEL = struct.Struct("<BBbB")                # kind | constant bit, node, shift, components
CONSTANT_BIT = 0x80
RAW_BIT = 0x40
RAW_WIDTH = 15
COMPONENTS = {ROTATION: 4, TRANSLATION: 3, SCALE: 1}


@dataclass
class Options:
    segment_shift: int = 4
    rotation_shift: int = 11
    translation_shift_max: int = 11
    translation_shift_min: int = 8    # a channel that would need a coarser step is kept as floats (raw)
    scale_shift_max: int = 12
    rotation_components: int = 3      # 3: w is left out (w >= 0) and remade, where it may be; 4: never
    rotation_w_minimum: float = 0.5   # a rotation keeps all four components if w (>= 0) ever falls below this


def zigzag(value: int) -> int:
    return (value << 1) ^ (value >> 31) if value >= 0 else ((-value) << 1) - 1


def unzigzag(value: int) -> int:
    return (value >> 1) ^ -(value & 1)


class BitWriter:
    def __init__(self):
        self.out = bytearray()
        self.buffer = 0
        self.count = 0

    def write(self, value: int, width: int) -> None:
        if not width:
            return
        self.buffer |= (value & ((1 << width) - 1)) << self.count
        self.count += width
        while self.count >= 8:
            self.out.append(self.buffer & 0xFF)
            self.buffer >>= 8
            self.count -= 8

    def finish(self) -> bytes:
        if self.count:
            self.out.append(self.buffer & 0xFF)
        self.buffer = self.count = 0
        return bytes(self.out)


class BitReader:
    def __init__(self, data: bytes, offset: int):
        self.data, self.offset = data, offset
        self.buffer = 0
        self.count = 0

    def read(self, width: int) -> int:
        if not width:
            return 0
        while self.count < width:
            self.buffer |= self.data[self.offset] << self.count
            self.offset += 1
            self.count += 8
        value = self.buffer & ((1 << width) - 1)
        self.buffer >>= width
        self.count -= width
        return value


def _shift_for(maximum: float, limit: int) -> int:
    """the largest shift at most limit at which maximum * 2^shift fits int16"""
    shift = limit
    while shift > -16 and abs(maximum) * (1 << shift if shift >= 0 else 1.0 / (1 << -shift)) > 32767:
        shift -= 1
    return shift


def _scale(shift: int) -> float:
    return float(1 << shift) if shift >= 0 else 1.0 / (1 << -shift)


def _w_magnitude(value) -> float:
    length = math.sqrt(sum(c * c for c in value)) or 1.0
    return abs(value[3]) / length


def _quantise_rotations(values: list, shift: int, components: int) -> list:
    out = []
    previous = None
    scale = _scale(shift)
    for i, j, k, w in values:
        q = [i / 32767.0, j / 32767.0, k / 32767.0, w / 32767.0]
        length = math.sqrt(sum(c * c for c in q)) or 1.0
        q = [c / length for c in q]
        if components == 3:
            if q[3] < 0:
                q = [-c for c in q]
        elif previous is not None and sum(a * b for a, b in zip(q, previous)) < 0:
            q = [-c for c in q]
        previous = q
        out.append([max(-32767, min(32767, round(c * scale))) for c in q[:components]])
    return out


def encode(animation, frames: list, options: Options = Options()) -> bytes:
    """frames: xbox_animations.read_frames' values for every frame"""
    channels = animation.channels
    frame_count = len(frames)
    entries = []           # (kind, node, shift, component count, constant bytes or None)
    streams = []           # per streamed component: its values per frame
    constants = bytearray()
    raw_channels = []      # the Xbox bytes of each raw channel, per frame
    for index, (kind, node) in enumerate(channels):
        values = [frame[index] for frame in frames]
        packed = [_pack_channel(kind, v) for v in values]
        if all(p == packed[0] for p in packed):
            entries.append((kind | CONSTANT_BIT, node, 0, 0))
            constants += packed[0]
            continue
        if kind == ROTATION:
            shift = options.rotation_shift
            components = options.rotation_components
            if components == 3 and min(_w_magnitude(v) for v in values) < options.rotation_w_minimum:
                components = 4
            quantised = _quantise_rotations(values, shift, components)
        else:
            limit = options.translation_shift_max if kind == TRANSLATION else options.scale_shift_max
            shift = _shift_for(max(abs(c) for v in values for c in v), limit)
            if shift < options.translation_shift_min:
                entries.append((kind | RAW_BIT, node, 0, 0))
                raw_channels.append(packed)
                continue
            scale = _scale(shift)
            quantised = [[max(-32767, min(32767, round(c * scale))) for c in v] for v in values]
        if kind != ROTATION:
            components = COMPONENTS[kind]
        entries.append((kind, node, shift, components))
        for component in range(components):
            streams.append([q[component] for q in quantised])

    segment_frames = 1 << options.segment_shift
    segment_count = (frame_count + segment_frames - 1) // segment_frames
    segments = []
    for segment in range(segment_count):
        first = segment * segment_frames
        last = min(frame_count, first + segment_frames)
        out = bytearray()
        for stream in streams:
            out += struct.pack("<h", stream[first])
        widths = []
        residuals = []
        for stream in streams:
            rs = []
            for frame in range(first + 1, last):
                prediction = stream[frame - 1] if frame == first + 1 else 2 * stream[frame - 1] - stream[frame - 2]
                rs.append(zigzag(stream[frame] - prediction))
            width = max((r.bit_length() for r in rs), default=0)
            if width >= RAW_WIDTH:
                width = RAW_WIDTH
                rs = [stream[frame] & 0xFFFF for frame in range(first + 1, last)]
            widths.append(width)
            residuals.append(rs)
        for index in range(0, len(widths), 2):
            low = widths[index]
            high = widths[index + 1] if index + 1 < len(widths) else 0
            out.append(low | high << 4)
        bits = BitWriter()
        for row in range(last - first - 1):
            for stream_index, width in enumerate(widths):
                bits.write(residuals[stream_index][row], 16 if width == RAW_WIDTH else width)
        out += bits.finish()
        out += bytes(-len(out) % 4)
        segments.append(bytes(out))

    channel_table = b"".join(CHANNEL.pack(*entry) for entry in entries)
    constants_offset = HEADER.size + len(channel_table)
    raw_offset = constants_offset + len(constants) + (-(constants_offset + len(constants)) % 4)
    raw = b"".join(b"".join(channel[frame] for channel in raw_channels) for frame in range(frame_count))
    segments_offset = raw_offset + len(raw)
    position = segments_offset + 4 * segment_count
    table = bytearray()
    for segment in segments:
        table += struct.pack("<I", position)
        position += len(segment)
    header = HEADER.pack(MAGIC, VERSION, options.segment_shift, frame_count, animation.frame_size,
                         animation.node_count, len(entries), options.rotation_shift,
                         0, len(streams),
                         segment_count, constants_offset, raw_offset, segments_offset)
    blob = header + channel_table + constants
    blob += bytes(raw_offset - len(blob)) + raw
    blob += table + b"".join(segments)
    return blob


def _pack_channel(kind: int, value) -> bytes:
    if kind == ROTATION:
        return struct.pack("<4h", *value)
    if kind == TRANSLATION:
        return struct.pack("<3f", *value)
    return struct.pack("<f", *value)


class Decoder:
    """the reference decoder: a cursor that moves forward through a blob,
    restarting at a segment when asked for a frame behind it or in another
    segment"""

    def __init__(self, blob: bytes):
        self.blob = blob
        (magic, version, self.segment_shift, self.frame_count, self.frame_size, self.node_count, channel_count,
         self.rotation_shift, _, self.component_count, self.segment_count, self.constants_offset,
         self.raw_offset, self.segments_offset) = HEADER.unpack_from(blob, 0)
        if magic != MAGIC or version != VERSION:
            raise ValueError("not a Dreamcast animation")
        self.channels = [CHANNEL.unpack_from(blob, HEADER.size + i * CHANNEL.size) for i in range(channel_count)]
        self.raw_frame_size = sum(CHANNEL_SIZES[c[0] & 0x3F] for c in self.channels if c[0] & RAW_BIT)
        self.frame = -1
        self.values = [0] * self.component_count
        self.previous = [0] * self.component_count
        self.widths = [0] * self.component_count
        self.reader = None

    def _start_segment(self, segment: int) -> None:
        at = struct.unpack_from("<I", self.blob, self.segments_offset + 4 * segment)[0]
        count = self.component_count
        self.values = list(struct.unpack_from(f"<{count}h", self.blob, at))
        self.previous = list(self.values)
        at += 2 * count
        for index in range(count):
            byte = self.blob[at + index // 2]
            self.widths[index] = (byte >> 4) if index & 1 else (byte & 15)
        at += (count + 1) // 2
        self.reader = BitReader(self.blob, at)
        self.frame = segment << self.segment_shift

    def _step(self) -> None:
        first_in_segment = (self.frame & ((1 << self.segment_shift) - 1)) == 0
        for index in range(self.component_count):
            width = self.widths[index]
            value, previous = self.values[index], self.previous[index]
            if width == RAW_WIDTH:
                new = self.reader.read(16)
                new = new - 0x10000 if new & 0x8000 else new
            else:
                prediction = value if first_in_segment else 2 * value - previous
                new = prediction + unzigzag(self.reader.read(width))
            self.previous[index] = value
            self.values[index] = new
        self.frame += 1

    def seek(self, frame: int) -> None:
        frame = max(0, min(frame, self.frame_count - 1))
        segment = frame >> self.segment_shift
        if self.frame < 0 or self.frame > frame or (self.frame >> self.segment_shift) != segment:
            self._start_segment(segment)
        while self.frame < frame:
            self._step()

    def frame_bytes(self, frame: int) -> bytes:
        """the Xbox frame (frame_size bytes) for frame"""
        self.seek(frame)
        out = bytearray()
        constant_at = self.constants_offset
        raw_at = self.raw_offset + self.frame * self.raw_frame_size
        component = 0
        for kind_bits, node, shift, components in self.channels:
            kind = kind_bits & 0x3F
            if kind_bits & RAW_BIT:
                size = CHANNEL_SIZES[kind]
                out += self.blob[raw_at:raw_at + size]
                raw_at += size
                continue
            if kind_bits & CONSTANT_BIT:
                size = CHANNEL_SIZES[kind]
                out += self.blob[constant_at:constant_at + size]
                constant_at += size
                continue
            values = self.values[component:component + components]
            component += components
            if kind == ROTATION:
                scale = 1.0 / (1 << self.rotation_shift)
                q = [v * scale for v in values]
                if components == 3:
                    q.append(math.sqrt(max(0.0, 1.0 - q[0] * q[0] - q[1] * q[1] - q[2] * q[2])))
                norm = math.sqrt(sum(c * c for c in q))
                inverse = 1.0 / norm if norm > 0 else 0.0
                out += struct.pack("<4h", *(int(c * inverse * 32767.0) for c in q))
            else:
                scale = 1.0 / _scale(shift)
                out += struct.pack(f"<{components}f", *(v * scale for v in values))
        return bytes(out)


def blob_frames(blob: bytes) -> int:
    return HEADER.unpack_from(blob, 0)[3]
