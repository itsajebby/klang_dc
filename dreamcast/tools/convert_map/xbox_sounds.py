"""The sounds of an Xbox map ('snd!' tags), read for the sounds plug-in.

A sound tag (sound_definitions.h, struct sound_definition) has pitch ranges,
and each pitch range a block of permutations. A permutation's samples are a
tag_data in the map file (size, flags, file offset): the game's sound cache
reads them from there into its cache (xbox_sound_cache.c) and queues them to
DirectSound in packets (sound_dsound_xbox.c).

- The tag's compression says how: 0 16-bit PCM, 1 Xbox ADPCM (the IMA
  variant: 36-byte blocks of 64 samples a channel).
- Its encoding: 0 mono, 1 stereo. Its sample rate: 0 22.05 kHz, 1 44.1 kHz.
- A long sound is cut into permutations chained by next_permutation_index:
  the game queues a permutation's next as the same voice goes on, so a
  chain is one stream (the music's pieces).
"""

import struct
from dataclasses import dataclass

SOUND_DEFINITION_SIZE = 164
PITCH_RANGE_SIZE = 72
PERMUTATION_SIZE = 124

SAMPLE_RATES = (22050, 44100)
COMPRESSION_NONE, COMPRESSION_XBOX_ADPCM = 0, 1
XBOX_ADPCM_BLOCK_BYTES = 36
XBOX_ADPCM_BLOCK_SAMPLES = 64


@dataclass
class Permutation:
    tag_index: int
    tag_datum: int
    tag_name: str
    sound_class: int
    pitch_range: int
    index: int
    name: str
    next_index: int          # in the pitch range, -1 for none
    compression: int
    channels: int
    rate: int
    file_offset: int
    size: int

    @property
    def frames(self) -> int:
        if self.compression == COMPRESSION_XBOX_ADPCM:
            return self.size // (XBOX_ADPCM_BLOCK_BYTES * self.channels) * XBOX_ADPCM_BLOCK_SAMPLES
        return self.size // (2 * self.channels)

    def problem(self, file_length: int) -> str:
        if self.compression not in (COMPRESSION_NONE, COMPRESSION_XBOX_ADPCM):
            return f"compression {self.compression}"
        if self.size <= 0 or self.file_offset < 0 or self.file_offset + self.size > file_length:
            return f"samples of {self.size} bytes at {self.file_offset:#x}, outside the map"
        if not self.frames:
            return "no whole frames"
        return ""


def permutations_of(xmap) -> list:
    """every permutation of every sound tag, in tag, pitch range and
    permutation order"""
    result = []
    for tag in xmap.tags_of("snd!"):
        _, sound_class, rate = xmap.unpack("Ihh", tag.offset)
        encoding, compression = xmap.unpack("hh", tag.offset + 108)
        channels = 2 if encoding == 1 else 1
        rate_hz = SAMPLE_RATES[1] if rate == 1 else SAMPLE_RATES[0]
        for range_index, pitch_range in enumerate(xmap.block(tag.offset + 152, PITCH_RANGE_SIZE)):
            for index, permutation in enumerate(xmap.block(pitch_range + 60, PERMUTATION_SIZE)):
                name = xmap.data[permutation:permutation + 32].split(b"\0")[0].decode("latin-1")
                _, next_index = xmap.unpack("hh", permutation + 40)
                size, _, file_offset = xmap.unpack("iIi", permutation + 64)
                result.append(Permutation(tag.index, tag.datum, tag.name, sound_class, range_index, index, name,
                                          next_index, compression, channels, rate_hz, file_offset, size))
    return result


# ---------- decoding (as dsound_sdl.c's decode_adpcm and decode_pcm)

_IMA_INDEX = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)
_IMA_STEPS = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767,
)


def decode_xbox_adpcm(data: bytes, channels: int) -> list:
    """each channel's 16-bit samples. A block's 4-byte header per channel is
    its first sample and step index; nibble n of the 4-byte groups (eight
    nibbles, low first, alternating between channels) codes sample n + 1, and
    the 64th only pads the block."""
    block_bytes = XBOX_ADPCM_BLOCK_BYTES * channels
    blocks = len(data) // block_bytes
    out = [[0] * (blocks * XBOX_ADPCM_BLOCK_SAMPLES) for _ in range(channels)]
    steps, index_table = _IMA_STEPS, _IMA_INDEX
    for block in range(blocks):
        base = block * block_bytes
        for channel in range(channels):
            samples = out[channel]
            at = block * XBOX_ADPCM_BLOCK_SAMPLES
            header = base + channel * 4
            predictor = struct.unpack_from("<h", data, header)[0]
            index = min(data[header + 2], 88)
            samples[at] = predictor
            sample = 1
            for group in range(8):
                start = base + 4 * channels + (group * channels + channel) * 4
                for byte in data[start:start + 4]:
                    for nibble in (byte & 0xF, byte >> 4):
                        if sample >= XBOX_ADPCM_BLOCK_SAMPLES:
                            break
                        step = steps[index]
                        difference = step >> 3
                        if nibble & 1:
                            difference += step >> 2
                        if nibble & 2:
                            difference += step >> 1
                        if nibble & 4:
                            difference += step
                        if nibble & 8:
                            difference = -difference
                        predictor += difference
                        if predictor > 32767:
                            predictor = 32767
                        elif predictor < -32768:
                            predictor = -32768
                        index += index_table[nibble]
                        if index < 0:
                            index = 0
                        elif index > 88:
                            index = 88
                        samples[at + sample] = predictor
                        sample += 1
    return out


def decode_pcm(data: bytes, channels: int) -> list:
    frames = len(data) // (2 * channels)
    values = struct.unpack_from(f"<{frames * channels}h", data)
    return [list(values[channel::channels]) for channel in range(channels)]


def decode(permutation: Permutation, data: bytes) -> list:
    samples = data[permutation.file_offset:permutation.file_offset + permutation.size]
    if permutation.compression == COMPRESSION_XBOX_ADPCM:
        return decode_xbox_adpcm(samples, permutation.channels)
    return decode_pcm(samples, permutation.channels)
