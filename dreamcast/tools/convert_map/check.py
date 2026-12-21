"""The bitmaps plug-in's checker: each texture of a container decoded back
to RGBA (pvr.decode, which reads the layout as the hardware does) and
compared with the Xbox's decode of the same bitmap at the same size.

PSNR is over red, green and blue (and alpha, for a texture with alpha), of
the largest level; it measures the encoding (16-bit rounding, VQ), not the
size cap, which the report gives separately. The size report sets the
Xbox's pixel bytes (each bitmap's, once) against the PVR textures' bytes.
"""

import json
import struct
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from . import container, images, pvr
from .plugins import bitmaps as plugin
from .xbox_bitmaps import bitmaps_of
from .xbox_map import XboxMap

_state = {}


def _load(map_path: str, container_path: str) -> None:
    _state["map"] = Path(map_path).read_bytes()
    _state["container"] = Path(container_path).read_bytes()


def _measure(job: tuple) -> dict:
    record, bitmap, data_start, dump = job
    (tag_index, salt, bitmap_index, layer, kind, word, width, height, offset, size, source_width, source_height,
     levels, skip, flags) = record
    blob = _state["container"][data_start + offset:data_start + offset + size]
    decoded = pvr.decode(blob, word, width, height, skip)
    xbox_level = flags >> plugin.FLAG_LEVEL_SHIFT
    reference = plugin.reference_levels(_state["map"], bitmap, layer, xbox_level, width, height, len(decoded))
    use_alpha = bool(flags & plugin.FLAG_ALPHA)
    quality = images.psnr(decoded[0][2], reference[0][2], use_alpha)
    mip_quality = [round(images.psnr(d[2], r[2], use_alpha), 2) for d, r in zip(decoded[1:], reference[1:])]
    if dump:
        stem = f"{tag_index:04x}_{bitmap_index:02d}_{layer}"
        images.write_png(Path(dump) / f"{stem}_pvr.png", width, height, decoded[0][2])
        images.write_png(Path(dump) / f"{stem}_xbox.png", width, height, reference[0][2])
    return {
        "tag": bitmap.tag_name, "tag_index": tag_index, "bitmap": bitmap_index, "layer": layer,
        "class": plugin.CLASSES[kind][0], "format": pvr.FORMAT_NAMES[pvr.word_format(word)],
        "vq": bool(word & pvr.WORD_VQ), "mipmapped": bool(word & pvr.WORD_MIPMAP), "size": [width, height],
        "xbox": [bitmap.width, bitmap.height, bitmap.format_name], "bytes": size,
        "shared": bool(flags & plugin.FLAG_SHARED), "psnr": round(quality, 2), "mip_psnr": mip_quality,
    }


def check(options) -> int:
    xmap = XboxMap(options.source)
    found = container.read(options.container.read_bytes())
    failures = 0
    if found.tag_checksum != xmap.tag_checksum:
        print(f"the container was made from another map (tag checksum {found.tag_checksum:#x}, "
              f"the map's {xmap.tag_checksum:#x})")
        return 1
    print(f"{options.container}: container {found.version[0]}.{found.version[1]}, sections "
          + ", ".join(f"{ident.decode()} {len(s.payload)} bytes" for ident, s in found.sections.items()))
    section = found.sections.get(plugin.Bitmaps.section_id)
    if section is None:
        print("no bitmaps section")
        return 1
    (count, record_size, records_offset, data_offset, data_size, distinct, xbox_bytes,
     _) = plugin.HEADER.unpack_from(section.payload, 0)
    records = [plugin.RECORD.unpack_from(section.payload, records_offset + i * record_size) for i in range(count)]
    keys = [(r[0], r[2], r[3]) for r in records]
    if keys != sorted(keys) or len(set(keys)) != len(keys):
        print("the records are not sorted by tag, bitmap and layer, or repeat one")
        failures += 1
    by_key = {(b.tag_index, b.bitmap_index): b for b in bitmaps_of(xmap)}
    data_start = section.offset + data_offset
    jobs = []
    for record in records:
        bitmap = by_key.get((record[0], record[2]))
        if bitmap is None or bitmap.tag_datum >> 16 != record[1]:
            print(f"record for tag {record[0]} bitmap {record[2]}: no such bitmap in the map")
            failures += 1
            continue
        if record[8] % container.ALIGNMENT or (data_start + record[8]) % container.ALIGNMENT:
            print(f"{bitmap.tag_name}[{record[2]}]: data not 32-byte aligned")
            failures += 1
        jobs.append((record, bitmap, data_start, str(options.dump) if options.dump else None))
    if options.dump:
        options.dump.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(initializer=_load, initargs=(str(options.source), str(options.container))) as pool:
        rows = list(pool.map(_measure, jobs, chunksize=4))

    converted = {(k[0], k[1]) for k in keys}
    missing = [b for b in by_key.values() if (b.tag_index, b.bitmap_index) not in converted]
    print()
    print(f"{'PSNR':>6}  {'format':9} {'VQ':2} {'mip':3} {'size':>9}  {'Xbox':>18}  {'class':9} bitmap")
    for row in sorted(rows, key=lambda r: r["psnr"])[:options.worst]:
        print(f"{row['psnr']:6.2f}  {row['format']:9} {'vq' if row['vq'] else '':2} {'mip' if row['mipmapped'] else '':3} "
              f"{row['size'][0]:4}x{row['size'][1]:<4}  {row['xbox'][2]:>6} {row['xbox'][0]:5}x{row['xbox'][1]:<5}  "
              f"{row['class']:9} {row['tag']}[{row['bitmap']}]{'/' + str(row['layer']) if row['layer'] else ''}")
    values = sorted(row["psnr"] for row in rows)
    vq_rows = [row for row in rows if row["vq"]]
    print()
    print(f"PSNR: median {values[len(values) // 2]:.2f} dB, worst {values[0]:.2f} dB over {len(rows)} textures"
          + (f"; VQ median {sorted(r['psnr'] for r in vq_rows)[len(vq_rows) // 2]:.2f} dB" if vq_rows else ""))

    # sizes
    pvr_bytes = sum(row["bytes"] for row in rows if not row["shared"])
    formats = Counter((row["format"] + (" VQ" if row["vq"] else "")) for row in rows)
    format_bytes = Counter()
    for row in rows:
        if not row["shared"]:
            format_bytes[row["format"] + (" VQ" if row["vq"] else "")] += row["bytes"]
    classes = Counter(row["class"] for row in rows)
    print()
    print(f"size: Xbox {xbox_bytes:,} bytes of pixels; PVR {pvr_bytes:,} bytes "
          f"({data_size:,} with alignment) in {distinct} distinct textures; "
          f"{xbox_bytes / max(pvr_bytes, 1):.2f}x smaller")
    print("  by format: " + ", ".join(f"{name} {formats[name]} ({format_bytes[name]:,} bytes)" for name in sorted(formats)))
    print("  by class: " + ", ".join(f"{name} {count}" for name, count in sorted(classes.items())))
    print(f"  {sum(1 for r in rows if r['mipmapped'])} mipmapped, {sum(1 for r in rows if r['shared'])} shared, "
          f"{len(missing)} bitmaps not converted")
    if options.json:
        options.json.write_text(json.dumps({"xbox_bytes": xbox_bytes, "pvr_bytes": pvr_bytes, "textures": rows}, indent=1))
    return 1 if failures else 0
