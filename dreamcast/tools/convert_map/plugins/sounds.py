"""SNDS: every permutation of the map's sound tags in a format the AICA
plays itself, laid out as a blob the game's sound cache can hold in place
of the Xbox samples (FORMAT.md, "SNDS").

For each permutation:
- its Xbox samples (Xbox ADPCM or 16-bit PCM) are decoded as dsound_sdl.c
  decodes them, at the rate the game plays it (22.05 or 44.1 kHz);
- each channel is encoded as the AICA's 4-bit Yamaha ADPCM (aica_adpcm.py),
  nearest-sample first and by a trellis search where that falls short, and
  kept if its SNR against the Xbox decode is at least --adpcm-min-snr;
  otherwise it is 8-bit PCM if that is as good, else 16-bit PCM;
- a chain of permutations (next_permutation_index: the game plays them on
  one voice, one after the other) is encoded as one stream, each piece from
  the state its predecessor ends in, so the AICA plays across the joins as
  the pieces are queued; a chain's first piece starts from the decoder's
  state at key-on (or its first sample, at quant 127, if that is loud);
- an ADPCM blob carries the decoder's state every SEEK_INTERVAL frames and
  at its end, with the quant path to each: the runtime starts a sound part
  way in, or after something else, from those (dc_aica_sound.c bridges).
"""

import math
import os
import struct
from concurrent.futures import ProcessPoolExecutor

from .. import aica_adpcm as adpcm
from .. import xbox_sounds
from ..container import align, pad
from ..registry import Plugin, Result, register

HEADER = struct.Struct("<8I")                   # 32 bytes
RECORD = struct.Struct("<HHHHIIIIIBBH")         # 32 bytes
INDEX = struct.Struct("<IIII")                  # 16 bytes
BLOB_HEADER = struct.Struct("<4sBBHIIIIIIIHHIIHHHH8x")  # 64 bytes
SEEK = struct.Struct("<hH8s")                   # 12 bytes

BLOB_MAGIC = b"SND1"
FORMAT_PCM16, FORMAT_PCM8, FORMAT_ADPCM = 0, 1, 2     # the AICA's (AICA_SM_*)
FORMAT_NAMES = ("pcm16", "pcm8", "adpcm")
SEEK_INTERVAL = 1024
ADPCM_UNIT_FRAMES = 64           # 32 bytes, a store queue's
ADPCM_MINIMUM_SNR = 20.0
# noise this quiet passes whatever the SNR (-60 dBFS RMS): a fade's quiet
# tail has a low SNR against the AICA's least step, but nothing to hear
NOISE_FLOOR_DBFS = -60.0
HEAD_LOUD = 256                  # a chain's first sample from which it starts at that sample

FLAG_FITS = 0x0001               # the blob is no larger than the Xbox samples
FLAG_HEAD = 0x0002               # a chain's first piece (nothing before it)
FLAG_CONTINUES = 0x0004          # encoded on from its predecessor's end
FLAG_SHARED = 0x0008             # its blob is an earlier record's
FLAG_XBOX_PCM = 0x0010           # the Xbox's samples were 16-bit PCM


def quality(reference: list, decoded: list) -> tuple:
    """(SNR in dB, the noise's RMS in dBFS) of decoded against reference"""
    signal = sum(x * x for x in reference)
    noise = sum((x - y) * (x - y) for x, y in zip(reference, decoded))
    count = max(len(reference), 1)
    noise_dbfs = 10 * math.log10(max(noise / count, 1e-3) / (32768.0 * 32768.0))
    if not noise:
        return 99.0, noise_dbfs
    return min(99.0, 10 * math.log10(max(signal, 1) / noise)), noise_dbfs


def good_enough(measure: tuple, min_snr: float) -> bool:
    return measure[0] >= min_snr or measure[1] <= NOISE_FLOOR_DBFS


def _pcm8(samples: list) -> tuple:
    data = bytes(((max(-128, min(127, (x + 128) >> 8))) & 0xFF) for x in samples)
    decoded = [(b - 256 if b > 127 else b) << 8 for b in data]
    return data, decoded


def _pcm16(samples: list) -> bytes:
    return struct.pack(f"<{len(samples)}h", *samples)


def encode_permutation(channels: list, start_states: list, settings: dict) -> dict:
    """the format, each channel's data, decoder states and quality"""
    frames = len(channels[0])
    result = {"frames": frames}
    if frames % ADPCM_UNIT_FRAMES == 0:
        datas, ends, seeks, measures, method = [], [], [], [], "nearest"
        for samples, state in zip(channels, start_states):
            data = adpcm.encode(samples, state)
            decoded, end, seek = adpcm.decode(data, frames, state, SEEK_INTERVAL)
            measure = quality(samples, decoded)
            if not good_enough(measure, settings["min_snr"]) and settings["trellis"]:
                better = adpcm.encode_trellis(samples, state, settings["trellis"])
                decoded, better_end, better_seek = adpcm.decode(better, frames, state, SEEK_INTERVAL)
                better_measure = quality(samples, decoded)
                if better_measure[0] > measure[0]:
                    data, end, seek, measure, method = better, better_end, better_seek, better_measure, "trellis"
            datas.append(data)
            ends.append(end)
            seeks.append(seek + [end])
            measures.append(measure)
        worst = min(measures)
        result.update(format=FORMAT_ADPCM, data=datas, end_states=ends, seeks=seeks, snr=worst[0],
                      noise_dbfs=max(m[1] for m in measures), method=method, adpcm_snr=worst[0])
        if all(good_enough(m, settings["min_snr"]) for m in measures):
            return result
    pcm8 = [_pcm8(samples) for samples in channels]
    measures8 = [quality(samples, decoded) for samples, (_, decoded) in zip(channels, pcm8)]
    if all(good_enough(m, settings["min_snr"]) for m in measures8) and min(measures8)[0] >= result.get("snr", -1e9):
        result.update(format=FORMAT_PCM8, data=[data for data, _ in pcm8], snr=min(measures8)[0],
                      noise_dbfs=max(m[1] for m in measures8), method="pcm8", end_states=None, seeks=None)
    else:
        result.update(format=FORMAT_PCM16, data=[_pcm16(samples) for samples in channels], snr=99.0,
                      noise_dbfs=-99.0, method="pcm16", end_states=None, seeks=None)
    return result


def make_blob(permutation, encoded: dict, flags: int) -> bytes:
    channels = len(encoded["data"])
    seeks = encoded["seeks"] or []
    seek_count = len(seeks[0]) if seeks else 0
    seek_offset = BLOB_HEADER.size
    channel_offset = align(seek_offset + SEEK.size * seek_count * channels)
    stride = align(max(len(data) for data in encoded["data"]))
    size = channel_offset + stride * channels
    if size <= permutation.size:
        flags |= FLAG_FITS
    out = bytearray(BLOB_HEADER.pack(
        BLOB_MAGIC, encoded["format"], channels, SEEK_INTERVAL if seeks else 0, encoded["frames"], permutation.rate,
        permutation.file_offset, permutation.size, channel_offset, stride, seek_offset, seek_count, SEEK.size,
        0, encoded["frames"], permutation.tag_index, permutation.pitch_range, permutation.index, flags))
    for channel_seeks in seeks:
        for previous, quant in channel_seeks:
            out += SEEK.pack(previous, quant, adpcm.pack_path(adpcm.quant_path(quant)))
    out += bytes(channel_offset - len(out))
    for data in encoded["data"]:
        out += pad(data)
    return bytes(out)


# ---------- a chain (in a worker process)

_map_data = None


def _load_map(path: str) -> None:
    global _map_data
    with open(path, "rb") as source:
        _map_data = source.read()


def convert_chain(job: dict) -> list:
    """each permutation of a chain: (blob, report entry)"""
    out, ends = [], None
    for position, permutation in enumerate(job["chain"]):
        if permutation is None:
            # (a piece converted with another chain: what follows starts over)
            ends = None
            continue
        channels = xbox_sounds.decode(permutation, _map_data)
        frames = len(channels[0])
        if ends and frames % ADPCM_UNIT_FRAMES == 0:
            starts, flags = ends, FLAG_CONTINUES
        else:
            starts = [(sample if abs(sample) >= HEAD_LOUD else 0, adpcm.QUANT_MINIMUM)
                      for sample in (samples[0] if samples else 0 for samples in channels)]
            flags = FLAG_HEAD if position == 0 else 0
        if permutation.compression == xbox_sounds.COMPRESSION_NONE:
            flags |= FLAG_XBOX_PCM
        encoded = encode_permutation(channels, starts, job["settings"])
        blob = make_blob(permutation, encoded, flags)
        _, fmt, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, blob_flags = BLOB_HEADER.unpack_from(blob)
        # a PCM blob larger than the Xbox's samples has no room in the
        # sound cache (dc_sounds_redirect reads a blob only in their place):
        # the Xbox samples are then decoded on the SH-4 as they play, late
        # for a sound played rapidly (the rifles' ejects, every shot).
        # ADPCM, whatever its SNR, is smaller than Xbox ADPCM, and the AICA
        # plays it
        if not blob_flags & FLAG_FITS and fmt != FORMAT_ADPCM and frames % ADPCM_UNIT_FRAMES == 0:
            encoded = encode_permutation(channels, starts, dict(job["settings"], min_snr=-1.0e9))
            blob = make_blob(permutation, encoded, flags)
            _, fmt, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, blob_flags = BLOB_HEADER.unpack_from(blob)
            encoded["method"] += " (pcm had no room)"
        ends = encoded["end_states"]
        out.append((blob, {
            "tag": permutation.tag_name, "tag_index": permutation.tag_index, "pitch_range": permutation.pitch_range,
            "permutation": permutation.index, "name": permutation.name, "class": permutation.sound_class,
            "channels": permutation.channels, "rate": permutation.rate, "frames": frames,
            "xbox": "pcm16" if permutation.compression == xbox_sounds.COMPRESSION_NONE else "xbox-adpcm",
            "format": FORMAT_NAMES[fmt], "method": encoded["method"], "snr": round(encoded["snr"], 2), "noise_dbfs": round(encoded["noise_dbfs"], 1),
            "adpcm_snr": round(encoded.get("adpcm_snr", 0.0), 2), "xbox_bytes": permutation.size,
            "bytes": len(blob), "fits": bool(blob_flags & FLAG_FITS), "flags": blob_flags,
        }))
    return out


def chains_of(permutations: list) -> list:
    """the permutations as the chains the game plays them in: each pitch
    range's, from the pieces nothing leads to"""
    by_range = {}
    for permutation in permutations:
        by_range.setdefault((permutation.tag_index, permutation.pitch_range), []).append(permutation)
    chains = []
    for pieces in by_range.values():
        led_to = {p.next_index for p in pieces if 0 <= p.next_index < len(pieces) and p.next_index != p.index}
        seen = set()
        for start in [p for p in pieces if p.index not in led_to] + pieces:
            chain, piece = [], start
            while piece is not None and piece.index not in seen:
                seen.add(piece.index)
                chain.append(piece)
                piece = pieces[piece.next_index] if 0 <= piece.next_index < len(pieces) else None
            if chain:
                chains.append(chain)
    return chains


@register
class Sounds(Plugin):
    name = "sounds"
    section_id = b"SNDS"
    version = 1
    order = 20

    @classmethod
    def add_arguments(cls, parser) -> None:
        group = parser.add_argument_group("sounds")
        group.add_argument("--adpcm-min-snr", type=float, default=ADPCM_MINIMUM_SNR,
                           help="the least SNR (dB) against the Xbox decode a sound may have as AICA ADPCM; "
                                "under it, 8 or 16-bit PCM (default %(default)s)")
        group.add_argument("--trellis", type=int, default=8,
                           help="paths the trellis search keeps for ADPCM short of the SNR (0: none; default 8)")

    def convert(self, xmap, options) -> Result:
        permutations, problems = [], []
        for permutation in xbox_sounds.permutations_of(xmap):
            problem = permutation.problem(len(xmap.data))
            if problem:
                problems.append(f"{permutation.tag_name}[{permutation.pitch_range}][{permutation.index}]: {problem}")
            else:
                permutations.append(permutation)
        settings = {"min_snr": options.adpcm_min_snr, "trellis": options.trellis}
        # samples the map shares are converted once, with the first chain that plays them
        first = {}
        jobs = []
        for chain in chains_of(permutations):
            own = [p if first.setdefault((p.file_offset, p.size), p) is p else None for p in chain]
            if any(own):
                jobs.append({"chain": own, "settings": settings})
        jobs.sort(key=lambda job: -sum(p.size for p in job["chain"] if p))
        jobs_count = getattr(options, "jobs", os.cpu_count() or 1)
        if jobs_count > 1 and len(jobs) > 1:
            with ProcessPoolExecutor(jobs_count, initializer=_load_map, initargs=(str(options.source),)) as pool:
                results = list(pool.map(convert_chain, jobs, chunksize=1))
        else:
            _load_map(str(options.source))
            results = [convert_chain(job) for job in jobs]
        converted = {}
        for job, result in zip(jobs, results):
            for permutation, entry in zip([p for p in job["chain"] if p], result):
                converted[(permutation.file_offset, permutation.size)] = entry

        # the blobs, 32-byte aligned; then the records by tag, pitch range
        # and permutation, and the index by the Xbox samples' offset
        data, placed = bytearray(), {}
        records, report = [], []
        for permutation in sorted(permutations, key=lambda p: (p.tag_index, p.pitch_range, p.index)):
            key = (permutation.file_offset, permutation.size)
            blob, entry = converted[key]
            shared = key in placed
            if not shared:
                placed[key] = len(data)
                data += pad(blob)
            flags = entry["flags"] | (FLAG_SHARED if shared else 0)
            records.append((permutation, placed[key], len(blob), entry["frames"], FORMAT_NAMES.index(entry["format"]),
                            flags))
            report.append(dict(entry, tag=permutation.tag_name, tag_index=permutation.tag_index,
                               pitch_range=permutation.pitch_range, permutation=permutation.index,
                               shared=shared))
        # (room for a read rounded up to the disc's sectors past the last blob)
        data += bytes(2048)

        records_offset = HEADER.size
        index_offset = align(records_offset + RECORD.size * len(records))
        data_offset = align(index_offset + INDEX.size * len(records))
        out = bytearray()
        for permutation, offset, size, frames, fmt, flags in records:
            out += RECORD.pack(permutation.tag_index, permutation.tag_datum >> 16 & 0xFFFF, permutation.pitch_range,
                               permutation.index, permutation.file_offset, permutation.size, offset, size, frames, fmt,
                               permutation.channels, flags)
        index = sorted(range(len(records)), key=lambda i: (records[i][0].file_offset, i))
        index_bytes = b"".join(INDEX.pack(records[i][0].file_offset, records[i][0].size, records[i][1], records[i][2])
                               for i in index)
        xbox_bytes = sum({p.file_offset: p.size for p in permutations}.values())
        header = HEADER.pack(len(records), RECORD.size, records_offset, index_offset, data_offset, len(data),
                             xbox_bytes, SEEK_INTERVAL)
        payload = bytearray(header) + out
        payload += bytes(index_offset - len(payload)) + index_bytes
        payload += bytes(data_offset - len(payload)) + data

        counts = {name: sum(1 for e in report if e["format"] == name and not e["shared"]) for name in FORMAT_NAMES}
        blob_bytes = sum(e["bytes"] for e in report if not e["shared"])
        fits = sum(1 for e in report if e["fits"])
        worst = min((e["snr"] for e in report if e["noise_dbfs"] > NOISE_FLOOR_DBFS), default=99.0)
        summary = (f"{len(records)} permutations ({', '.join(f'{v} {k}' for k, v in counts.items() if v)}; "
                   f"{fits} fit the sound cache): Xbox {xbox_bytes} bytes, AICA {blob_bytes} bytes; "
                   f"worst SNR {worst:.1f} dB (noise over {NOISE_FLOOR_DBFS:.0f} dBFS)")
        if problems:
            summary += f"; {len(problems)} not converted"
        return Result(pad(payload), count=len(records),
                      report={"xbox_bytes": xbox_bytes, "aica_bytes": blob_bytes, "sounds": report,
                              "problems": problems},
                      summary=summary)
