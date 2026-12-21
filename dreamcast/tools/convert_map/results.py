"""Searches' results, carried (phase BLD; the user's rule, 2026-12-02: "only build in real time things that pose a legal
concern"). A step whose work is a search (the first person's never-seen triangles, its dark meshlets, a palette's
k-means, a texture's VQ codebook) asks here first, under a key of everything its result depends on (its inputs' bytes
and its code); a builder carries the results the port's own conversion found and applies them, so its maps are the
port's byte for byte, and only the cheap application runs on the player's machine. What is carried is decisions and
colour values (which triangles, which meshlets, a palette's colours, a codebook's entries in its fit's order): none of
it reconstructs an asset (the user, 2026-12-02: colour values may ship; nothing that rebuilds the art or sound).

    HALO_RESULTS=FILE            the carried results (builder/make_payload.py's results.json.bz2): read
    HALO_RESULTS_RECORD=FOLDER   each process appends what it found (one file a process), for make_payload.py

A key the results lack is searched as before (and recorded where recording is on): never a wrong result, only a slower
one. The counts (hits, searches) go to the trim's and the conversion's logs."""

import bz2
import hashlib
import json
import os
from pathlib import Path

_store = None
_record = None
COUNTS = {}


def _load() -> dict:
    global _store
    if _store is None:
        path = os.environ.get("HALO_RESULTS")
        _store = {}
        if path and Path(path).is_file():
            raw = Path(path).read_bytes()
            _store = json.loads(bz2.decompress(raw) if raw[:3] == b"BZh" else raw)
    return _store


def _bytes(o):
    if isinstance(o, (bytes, bytearray, memoryview)):
        return ["bytes", bytes(o).hex()]
    raise TypeError(f"results.key: {type(o).__name__}")


def key(*parts) -> str:
    """a key of the parts (bytes, str, or anything json writes the same way every time)"""
    digest = hashlib.sha256()
    for part in parts:
        if isinstance(part, (bytes, bytearray, memoryview)):
            data = bytes(part)
        elif isinstance(part, str):
            data = part.encode()
        else:
            data = json.dumps(part, sort_keys=True, separators=(",", ":"), default=_bytes).encode()
        digest.update(len(data).to_bytes(8, "little") + data)
    return digest.hexdigest()[:40]


def code(*files) -> str:
    """a key of source files (a result is the code's as much as its inputs')"""
    return key(*(Path(f).read_bytes() for f in files))


def get(kind: str, k: str):
    found = _load().get(kind, {}).get(k)
    counts = COUNTS.setdefault(kind, [0, 0])
    counts[0 if found is not None else 1] += 1
    return found


def put(kind: str, k: str, value) -> None:
    global _record
    folder = os.environ.get("HALO_RESULTS_RECORD")
    if not folder:
        return
    if _record is None:
        Path(folder).mkdir(parents=True, exist_ok=True)
        _record = open(Path(folder) / f"{os.getpid()}.jsonl", "a")
    _record.write(json.dumps([kind, k, value], separators=(",", ":")) + "\n")
    _record.flush()


def summary() -> str:
    return ", ".join(f"{kind} {hit} carried, {miss} searched" for kind, (hit, miss) in sorted(COUNTS.items()))


def merge(folder: Path) -> dict:
    """every recorded result in folder: {kind: {key: value}}; a key recorded twice must agree"""
    out = {}
    for path in sorted(Path(folder).glob("*.jsonl")):
        for line in path.read_text().splitlines():
            kind, k, value = json.loads(line)
            known = out.setdefault(kind, {})
            if k in known and known[k] != value:
                raise SystemExit(f"results: {kind} {k} recorded twice, differently")
            known[k] = value
    return out
