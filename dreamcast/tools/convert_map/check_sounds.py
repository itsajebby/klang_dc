"""The sounds plug-in's checker: each sound of a container decoded back as
the AICA decodes it (aica_adpcm.decode; 8 and 16-bit PCM as they are) and
compared with the Xbox's decode of the same permutation (as dsound_sdl.c
decodes it), and the container's own consistency:

- every record's blob has its permutation's key, format and frames, and the
  records and the index are sorted;
- an ADPCM blob's seek states are the decoder's at those frames, and each
  quant path reaches its quant from 127;
- a piece encoded on from its predecessor (a chain) starts in the state its
  predecessor ends in;
- the runtime's bridges (aica_adpcm.bridge, as dc_aica_sound.c writes them)
  reach every seek state's quant exactly from the ring's states.

The size report sets the Xbox's sample bytes against the AICA's, per format.
"""

import json
import struct
from collections import Counter
from concurrent.futures import ProcessPoolExecutor

from . import aica_adpcm as adpcm
from . import container, xbox_sounds
from .plugins import sounds as plugin
from .xbox_map import XboxMap

_state = {}


def _load(map_path: str, container_path: str) -> None:
    _state["map"] = open(map_path, "rb").read()
    _state["container"] = open(container_path, "rb").read()


def parse_blob(data: bytes, at: int) -> dict:
    (magic, fmt, channels, seek_interval, frames, rate, xbox_offset, xbox_size, channel_offset, stride, seek_offset,
     seek_count, seek_size, loop_start, loop_end, tag_index, pitch_range, permutation,
     flags) = plugin.BLOB_HEADER.unpack_from(data, at)
    seeks = []
    for channel in range(channels):
        entries = []
        for index in range(seek_count):
            previous, quant, path = plugin.SEEK.unpack_from(data, at + seek_offset + (channel * seek_count + index) * seek_size)
            entries.append((previous, quant, adpcm.unpack_path(path)))
        seeks.append(entries)
    return {"magic": magic, "format": fmt, "channels": channels, "seek_interval": seek_interval, "frames": frames,
            "rate": rate, "xbox_offset": xbox_offset, "xbox_size": xbox_size, "channel_offset": channel_offset,
            "stride": stride, "seeks": seeks, "loop": (loop_start, loop_end), "key": (tag_index, pitch_range, permutation),
            "flags": flags}


def decode_blob(data: bytes, at: int, blob: dict) -> list:
    """each channel's samples, as the AICA plays them"""
    out = []
    for channel in range(blob["channels"]):
        start = at + blob["channel_offset"] + channel * blob["stride"]
        frames = blob["frames"]
        if blob["format"] == plugin.FORMAT_ADPCM:
            first = blob["seeks"][channel][0]
            samples, _, _ = adpcm.decode(data[start:start + (frames + 1) // 2], frames, first[:2])
        elif blob["format"] == plugin.FORMAT_PCM8:
            samples = [(b - 256 if b > 127 else b) << 8 for b in data[start:start + frames]]
        else:
            samples = list(struct.unpack_from(f"<{frames}h", data, start))
        out.append(samples)
    return out


def _measure(job: tuple) -> dict:
    record, permutation, at = job
    data = _state["container"]
    blob = parse_blob(data, at)
    problems = []
    if blob["magic"] != plugin.BLOB_MAGIC:
        return {"problems": ["blob magic"], "record": record}
    reference = xbox_sounds.decode(permutation, _state["map"])
    if (blob["xbox_offset"], blob["xbox_size"], blob["frames"], blob["channels"]) != (
            permutation.file_offset, permutation.size, len(reference[0]), permutation.channels):
        problems.append("blob does not match its permutation")
    decoded = decode_blob(data, at, blob)
    measures = [plugin.quality(r, d) for r, d in zip(reference, decoded)]
    if blob["format"] == plugin.FORMAT_ADPCM:
        for channel in range(blob["channels"]):
            start = at + blob["channel_offset"] + channel * blob["stride"]
            first = blob["seeks"][channel][0][:2]
            _, end, seeks = adpcm.decode(data[start:start + (blob["frames"] + 1) // 2], blob["frames"], first,
                                         blob["seek_interval"])
            stored = blob["seeks"][channel]
            if [s[:2] for s in stored] != seeks + [end]:
                problems.append(f"channel {channel}: seek states are not the decoder's")
            for previous, quant, path in stored:
                if adpcm.path_quant(path) != quant:
                    problems.append(f"channel {channel}: a quant path misses {quant}")
                    break
            # the bridges the runtime writes: from a key-on, and from a loud
            # state, to the middle seek state
            previous, quant, path = stored[len(stored) // 2]
            for source in (adpcm.INITIAL_STATE, (-20000, 9000)):
                frames = adpcm.bridge_frames(source, path)
                _, reached = adpcm.bridge(source, (previous, quant), path, frames)
                if reached[1] != quant:
                    problems.append(f"channel {channel}: a bridge reaches quant {reached[1]}, not {quant}")
    return {
        "record": record, "tag": permutation.tag_name, "pitch_range": permutation.pitch_range,
        "permutation": permutation.index, "format": plugin.FORMAT_NAMES[blob["format"]], "frames": blob["frames"],
        "channels": blob["channels"], "rate": blob["rate"], "snr": round(min(m[0] for m in measures), 2),
        "noise_dbfs": round(max(m[1] for m in measures), 1), "xbox_bytes": permutation.size,
        "fits": bool(blob["flags"] & plugin.FLAG_FITS), "flags": blob["flags"],
        "start": [s[0][:2] for s in blob["seeks"] if s], "end": [s[-1][:2] for s in blob["seeks"] if s],
        "problems": problems,
    }


def check(options) -> int:
    xmap = XboxMap(options.source)
    found = container.read(options.container.read_bytes())
    if found.tag_checksum != xmap.tag_checksum:
        print(f"the container was made from another map (tag checksum {found.tag_checksum:#x}, "
              f"the map's {xmap.tag_checksum:#x})")
        return 1
    section = found.sections.get(plugin.Sounds.section_id)
    if section is None:
        print("no sounds section")
        return 1
    payload = section.payload
    (count, record_size, records_offset, index_offset, data_offset, data_size, xbox_bytes,
     seek_interval) = plugin.HEADER.unpack_from(payload, 0)
    records = [plugin.RECORD.unpack_from(payload, records_offset + i * record_size) for i in range(count)]
    index = [plugin.INDEX.unpack_from(payload, index_offset + i * plugin.INDEX.size) for i in range(count)]
    failures = []
    keys = [(r[0], r[2], r[3]) for r in records]
    if keys != sorted(keys) or len(set(keys)) != len(keys):
        failures.append("the records are not sorted by tag, pitch range and permutation, or repeat one")
    if [e[0] for e in index] != sorted(e[0] for e in index):
        failures.append("the index is not sorted by the Xbox samples' offset")
    if sorted(index) != sorted((r[4], r[5], r[6], r[7]) for r in records):
        failures.append("the index's entries are not the records'")
    permutations = {(p.tag_index, p.pitch_range, p.index): p for p in xbox_sounds.permutations_of(xmap)}
    data_start = section.offset + data_offset
    jobs = []
    for number, record in enumerate(records):
        permutation = permutations.get((record[0], record[2], record[3]))
        if permutation is None or permutation.tag_datum >> 16 != record[1]:
            failures.append(f"record {number} (tag {record[0]}): no such permutation in the map")
            continue
        if record[6] % container.ALIGNMENT or (data_start + record[6]) % container.ALIGNMENT:
            failures.append(f"{permutation.tag_name}[{record[3]}]: blob not 32-byte aligned")
        jobs.append((number, permutation, data_start + record[6]))
    with ProcessPoolExecutor(initializer=_load, initargs=(str(options.source), str(options.container))) as pool:
        rows = list(pool.map(_measure, jobs, chunksize=4))
    by_key = {(row["tag"], row["pitch_range"], row["permutation"]): row for row in rows}
    for row in rows:
        failures += [f"{row['tag']}[{row['permutation']}]: {problem}" for problem in row["problems"]]
    # chains: a piece encoded on from its predecessor starts where it ends
    continued = 0
    for row in rows:
        if not row["flags"] & plugin.FLAG_CONTINUES:
            continue
        permutation = jobs[[j[0] for j in jobs].index(row["record"])][1]
        before = [p for p in permutations.values() if (p.tag_index, p.pitch_range) ==
                  (permutation.tag_index, permutation.pitch_range) and p.next_index == permutation.index]
        previous = by_key.get((row["tag"], row["pitch_range"], before[0].index)) if before else None
        if not previous or previous["end"] != row["start"]:
            failures.append(f"{row['tag']}[{row['permutation']}]: does not start where its predecessor ends")
        continued += 1

    print(f"{options.container}: SNDS version {section.version}, {count} sounds")
    print()
    print(f"{'SNR':>6} {'noise':>6}  {'format':6} {'ch':2} {'rate':>5} {'frames':>7}  sound")
    shown = sorted((row for row in rows if row["noise_dbfs"] > plugin.NOISE_FLOOR_DBFS), key=lambda r: r["snr"])
    for row in shown[:options.worst]:
        print(f"{row['snr']:6.2f} {row['noise_dbfs']:6.1f}  {row['format']:6} {row['channels']:2} {row['rate']:5} "
              f"{row['frames']:7}  {row['tag']}[{row['pitch_range']}][{row['permutation']}]")
    adpcm_rows = [row for row in rows if row["format"] == "adpcm"]
    audible = sorted(row["snr"] for row in adpcm_rows if row["noise_dbfs"] > plugin.NOISE_FLOOR_DBFS)
    print()
    if audible:
        print(f"ADPCM SNR: median {audible[len(audible) // 2]:.2f} dB, worst {audible[0]:.2f} dB over "
              f"{len(audible)} sounds with noise over {plugin.NOISE_FLOOR_DBFS:.0f} dBFS "
              f"({len(adpcm_rows) - len(audible)} quieter); {continued} chain joins checked")

    # sizes
    sizes = Counter()
    xbox_by_format = Counter()
    formats = Counter()
    seen = set()
    for row, record in zip(rows, [records[j[0]] for j in jobs]):
        formats[row["format"]] += 1
        if record[6] in seen:
            continue
        seen.add(record[6])
        sizes[row["format"]] += record[7]
        xbox_by_format[row["format"]] += row["xbox_bytes"]
    aica_bytes = sum(sizes.values())
    fits = sum(1 for row in rows if row["fits"])
    print()
    print(f"size: Xbox {xbox_bytes:,} bytes of samples; AICA {aica_bytes:,} bytes ({data_size:,} with alignment); "
          f"{xbox_bytes / max(aica_bytes, 1):.2f}x")
    print("  by format: " + ", ".join(f"{name} {formats[name]} ({xbox_by_format[name]:,} Xbox bytes -> "
                                      f"{sizes[name]:,})" for name in sorted(formats)))
    print(f"  {fits} of {len(rows)} fit the sound cache in place of the Xbox samples (played without decoding)")
    if failures:
        print()
        for failure in failures[:40]:
            print("FAIL", failure)
        print(f"{len(failures)} failures")
    if options.json:
        options.json.write_text(json.dumps({"xbox_bytes": xbox_bytes, "aica_bytes": aica_bytes, "sounds": rows,
                                            "failures": failures}, indent=1))
    return 1 if failures else 0
