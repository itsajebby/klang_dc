"""VQ codebooks for PVR textures: 2x2 blocks of texels clustered into at
most 256 entries.

Median cut makes the first codebook: the set of distinct blocks (each
weighted by how often it occurs) is split, box by box, at the weighted
median of the dimension that varies most in the box with the largest
squared error, until there are 256 boxes; each box's mean is an entry.
Lloyd's k-means then refines it. With numpy, every block is compared with
every entry on each pass; without it, each block only with the entries
nearest its current one (the 16 nearest each entry), which keeps pure Python
fast enough. The entries are then rounded to the texture's 16-bit format,
each block is given the nearest rounded entry, and entries no block uses
are dropped.

A block is a vector of its four texels' red, green and blue, and alpha:
for ARGB1555 as 0 or 510 (a texel's transparency never blends with an
opaque one's), for ARGB4444 as it is.
"""

import os

from . import pvr, results

try:
    import numpy
except ImportError:  # pure Python
    numpy = None
# (a measure's aid, phase VQF: HALO_VQ_PURE_PYTHON=1 makes quantize the build machine's, which has no numpy, while
# quantize_fit, which needs it, keeps it: today's encoding and the fit side by side in one venv)
fit_numpy = numpy
if os.environ.get("HALO_VQ_PURE_PYTHON"):
    numpy = None

ITERATIONS_NUMPY = 10
ITERATIONS_PYTHON = 4
NEIGHBOURS = 16
ALPHA_WEIGHT = 510
# phase TQ (the bitmaps plug-in's --vq-refine): more of Lloyd's passes, and
# refits after the rounding (quantize's passes and refits)
REFINE_PASSES = 24
REFINE_REFITS = 2
REFINE = {"passes": REFINE_PASSES, "refits": REFINE_REFITS}
# phase VQF (quantize_fit): a k-means++ start, full assignment, 24 passes, 2 refits (host/vq_fit.c since phase BLD)
FIT_PASSES = 24
FIT_REFITS = 2
FIT_SEED = 1
# (phase BLD: the code a carried codebook is this code's: results.py)
CODE = results.code(__file__)


def _vector(block: tuple, fmt: int) -> tuple:
    out = []
    for t in block:
        if fmt == pvr.ARGB1555:
            out.append(ALPHA_WEIGHT if t >> 24 >= 128 else 0)
        elif fmt == pvr.ARGB4444:
            out.append(t >> 24 & 255)
        out += (t >> 16 & 255, t >> 8 & 255, t & 255)
    return tuple(out)


def _distance_function(dimensions: int):
    lines = ["def distance(a, b):"]
    lines += [f"    d{i} = a[{i}] - b[{i}]" for i in range(dimensions)]
    lines.append("    return " + " + ".join(f"d{i} * d{i}" for i in range(dimensions)))
    scope = {}
    exec("\n".join(lines), scope)
    return scope["distance"]


def _median_cut(vectors: list, weights: list, entries: int) -> list:
    dimensions = len(vectors[0])

    def statistics(members: list) -> tuple:
        total = sum(weights[i] for i in members)
        sums = [0.0] * dimensions
        squares = [0.0] * dimensions
        for i in members:
            v, w = vectors[i], weights[i]
            for d in range(dimensions):
                sums[d] += v[d] * w
                squares[d] += v[d] * v[d] * w
        variances = [squares[d] - sums[d] * sums[d] / total for d in range(dimensions)]
        return sum(variances), variances

    boxes = [(list(range(len(vectors))),) + statistics(list(range(len(vectors))))]
    while len(boxes) < entries:
        index = max(range(len(boxes)), key=lambda b: boxes[b][1] if len(boxes[b][0]) > 1 else -1.0)
        members, error, variances = boxes[index]
        if len(members) < 2 or error <= 0:
            break
        axis = max(range(dimensions), key=lambda d: variances[d])
        members.sort(key=lambda i: vectors[i][axis])
        half, running, split = sum(weights[i] for i in members) / 2, 0, 1
        for position, i in enumerate(members[:-1]):
            running += weights[i]
            if running >= half:
                split = position + 1
                break
        low, high = members[:split], members[split:]
        boxes[index] = (low,) + statistics(low)
        boxes.append((high,) + statistics(high))
    centroids, assignment = [], [0] * len(vectors)
    for number, (members, _, _) in enumerate(boxes):
        total = sum(weights[i] for i in members)
        centroids.append(tuple(sum(vectors[i][d] * weights[i] for i in members) / total for d in range(dimensions)))
        for i in members:
            assignment[i] = number
    return centroids, assignment


def _neighbours(centroids: list, distance, neighbours: int = None) -> list:
    count = min(neighbours or NEIGHBOURS, len(centroids))
    return [sorted(range(len(centroids)), key=lambda j: distance(c, centroids[j]))[:count] for c in centroids]


def _lloyd_python(vectors, weights, centroids, assignment, distance, passes: int = None,
                  neighbours: int = None) -> tuple:
    dimensions = len(vectors[0])
    for _ in range(passes or ITERATIONS_PYTHON):
        near = _neighbours(centroids, distance, neighbours)
        changed = 0
        for i, v in enumerate(vectors):
            best = assignment[i]
            best_distance = distance(v, centroids[best])
            for j in near[best]:
                d = distance(v, centroids[j])
                if d < best_distance:
                    best, best_distance = j, d
            if best != assignment[i]:
                assignment[i] = best
                changed += 1
        sums = [[0.0] * dimensions for _ in centroids]
        totals = [0] * len(centroids)
        for i, v in enumerate(vectors):
            c, w = assignment[i], weights[i]
            totals[c] += w
            s = sums[c]
            for d in range(dimensions):
                s[d] += v[d] * w
        centroids = [tuple(s[d] / totals[c] for d in range(dimensions)) if totals[c] else centroids[c]
                     for c, s in enumerate(sums)]
        if not changed:
            break
    return centroids, assignment


def _lloyd_numpy(vectors, weights, centroids, passes: int = None) -> list:
    x = numpy.asarray(vectors, dtype=numpy.float64)
    w = numpy.asarray(weights, dtype=numpy.float64)
    c = numpy.asarray(centroids, dtype=numpy.float64)
    for _ in range(passes or ITERATIONS_NUMPY):
        assignment = _nearest_numpy(x, c)
        totals = numpy.bincount(assignment, weights=w, minlength=len(c))
        sums = numpy.zeros_like(c)
        numpy.add.at(sums, assignment, x * w[:, None])
        used = totals > 0
        c[used] = sums[used] / totals[used, None]
    return [tuple(row) for row in c]


def _nearest_numpy(x, c):
    out = fit_numpy.empty(len(x), dtype=fit_numpy.int64)
    c_squares = (c * c).sum(axis=1)
    for start in range(0, len(x), 4096):
        chunk = x[start:start + 4096]
        distances = c_squares[None, :] - 2.0 * chunk @ c.T
        out[start:start + 4096] = distances.argmin(axis=1)
    return out


def _search(vectors, weights, entries, passes, refits, fmt, distance) -> list:
    """the median cut, Lloyd's passes and the refits: the rounded entries"""
    centroids, assignment = _median_cut(vectors, weights, entries)
    if numpy is not None:
        centroids = _lloyd_numpy(vectors, weights, centroids, passes)
    else:
        centroids, assignment = _lloyd_python(vectors, weights, centroids, assignment, distance, passes)
    rounded = [_round_entry(c, fmt) for c in centroids]
    for _ in range(refits):
        centroids, assignment = _refit(vectors, weights, centroids, assignment, rounded, fmt, distance)
        rounded = [_round_entry(c, fmt) for c in centroids]
    return rounded


def nearest_entries(vectors: list, decoded: list) -> list:
    """each vector's nearest decoded entry (integers: exact), ties to the lower; host/vq_fit.c's nearest for many"""
    if len(vectors) * len(decoded) < 20000:
        out = []
        for v in vectors:
            best, found = None, 0
            for j, c in enumerate(decoded):
                d = sum((a - b) * (a - b) for a, b in zip(v, c))
                if best is None or d < best:
                    best, found = d, j
            out.append(found)
        return out
    import struct
    import subprocess
    from . import host_tool
    dimensions = len(vectors[0])
    payload = struct.pack("<3I", len(vectors), dimensions, len(decoded))
    payload += struct.pack(f"<{len(vectors) * dimensions}H", *(int(x) for v in vectors for x in v))
    payload += struct.pack(f"<{len(decoded) * dimensions}H", *(int(x) for c in decoded for x in c))
    done = subprocess.run([str(host_tool.built("vq_fit")), "nearest"], input=payload, capture_output=True)
    if done.returncode:
        raise RuntimeError(f"vq_fit nearest failed: {done.stderr.decode(errors='replace')}")
    return list(struct.unpack(f"<{len(vectors)}H", done.stdout))


def quantize(blocks: list, fmt: int, entries: int = pvr.CODEBOOK_ENTRIES, passes: int = None,
             refits: int = 0, repeats: dict = None) -> tuple:
    """(codebook, indices): codebook entries of four packed 16-bit texels,
    and each block's entry. passes: Lloyd's passes (default
    ITERATIONS_NUMPY or ITERATIONS_PYTHON); refits: passes after the
    rounding (phase TQ, --vq-refine): each block to its nearest rounded
    entry, each entry the mean of its blocks, rounded again, so that the
    16-bit rounding is part of the fit. repeats: {block: n}, n more counts of a block for the fit, as if the
    block list had it n more times, without the copies (phase CPF3: lightmap_atlas's weighted regions); the
    indices are of `blocks` alone"""
    counts = {}
    for block in blocks:
        counts[block] = counts.get(block, 0) + 1
    for block, more in (repeats or {}).items():
        counts[block] = counts.get(block, 0) + more
    distinct = list(counts)
    vectors = [_vector(block, fmt) for block in distinct]
    weights = [counts[block] for block in distinct]
    distance = _distance_function(len(vectors[0]))

    if len(distinct) <= entries:
        rounded = [tuple(pvr.pack(t, fmt) for t in block) for block in distinct]
    else:
        # (phase BLD: the search's codebook carried, keyed to the blocks and the search's settings: results.py; the
        # entries are colour values, in the search's order, and no block's place)
        import struct
        k = results.key("vq", CODE, fmt, entries, passes, refits, numpy is not None, len(vectors[0]),
                        struct.pack(f"<{len(vectors) * len(vectors[0])}H", *(x for v in vectors for x in v)),
                        struct.pack(f"<{len(weights)}I", *weights))
        found = results.get("vq", k)
        if found is not None:
            rounded = [tuple(entry) for entry in found]
        else:
            rounded = _search(vectors, weights, entries, passes, refits, fmt, distance)
            results.put("vq", k, [list(entry) for entry in rounded])

    # each distinct block to its nearest rounded entry, compared as decoded: every entry, the squared distance in
    # integers, ties to the lower (phase BLD: was among the 16 entries nearest its search's own, which only the search
    # knows; a builder applying a carried codebook has no search)
    decoded = [_vector(tuple(pvr.unpack(v, fmt) for v in entry), fmt) for entry in rounded]
    if len(distinct) <= entries:
        choice = {block: number for number, block in enumerate(distinct)}
        nearest = [choice[block] for block in distinct]
    else:
        nearest = nearest_entries(vectors, decoded)

    # only the entries used, in order of first use
    renumber, codebook = {}, []
    for entry in nearest:
        if entry not in renumber:
            renumber[entry] = len(codebook)
            codebook.append(rounded[entry])
    of_block = {block: renumber[nearest[i]] for i, block in enumerate(distinct)}
    return codebook, [of_block[block] for block in blocks]


def quantize_fit(blocks: list, fmt: int, entries: int = pvr.CODEBOOK_ENTRIES, passes: int = FIT_PASSES,
                 refits: int = FIT_REFITS, seed: int = FIT_SEED) -> tuple:
    """(codebook, indices) as quantize returns them, by a fuller fit (phase VQF, an internal note; since
    phase BLD, 2026-12-02, the C host tool host/vq_fit.c, so that every builder makes the port's bytes without numpy).
    quantize starts from a median cut and (without numpy) moves each block only among its entry's nearest entries, which
    leaves a gradient's blocks stuck in a poor fit (the skies: 117 to 243 of the 256 entries used, 4 to 5 dB short).
    This starts from k-means++ over the distinct blocks weighted by their counts (seeded), compares every block with
    every entry on each of `passes` passes (an entry no block takes is given the block the worst fit), then rounds the
    entries to the texture's 16-bit format and refits: each block to its nearest rounded entry, each entry the mean of
    its blocks, `refits` times more; the last rounding is the codebook, each block takes its nearest entry, and entries
    no block takes are dropped (order of first use)"""
    import struct
    import subprocess
    from . import host_tool
    counts = {}
    for block in blocks:
        counts[block] = counts.get(block, 0) + 1
    if len(counts) <= entries:
        return quantize(blocks, fmt, entries)
    distinct = list(counts)
    vectors = [_vector(block, fmt) for block in distinct]
    dimensions = len(vectors[0])
    payload = bytearray(struct.pack("<8I", fmt, len(distinct), dimensions, entries, passes, refits, seed & 0xFFFFFFFF,
                                    seed >> 32))
    payload += struct.pack(f"<{len(distinct) * dimensions}H", *(v for vector in vectors for v in vector))
    payload += struct.pack(f"<{len(distinct)}I", *(counts[block] for block in distinct))
    done = subprocess.run([str(host_tool.built("vq_fit"))], input=bytes(payload), capture_output=True)
    if done.returncode:
        raise RuntimeError(f"vq_fit failed: {done.stderr.decode(errors='replace')}")
    out = done.stdout
    used = struct.unpack_from("<I", out, 0)[0]
    words = struct.unpack_from(f"<{used * 4}H", out, 4)
    codebook = [tuple(words[i * 4:i * 4 + 4]) for i in range(used)]
    index = struct.unpack_from(f"<{len(distinct)}H", out, 4 + used * 8)
    of_block = {block: index[i] for i, block in enumerate(distinct)}
    return codebook, [of_block[block] for block in blocks]


def _refit(vectors, weights, centroids, assignment, rounded, fmt, distance) -> tuple:
    """one pass of Lloyd's against the rounded entries: (centroids, assignment)"""
    decoded = [_vector(tuple(pvr.unpack(v, fmt) for v in entry), fmt) for entry in rounded]
    dimensions = len(vectors[0])
    if numpy is not None:
        x = numpy.asarray(vectors, dtype=numpy.float64)
        w = numpy.asarray(weights, dtype=numpy.float64)
        c = numpy.asarray(centroids, dtype=numpy.float64)
        found = _nearest_numpy(x, numpy.asarray(decoded, dtype=numpy.float64))
        totals = numpy.bincount(found, weights=w, minlength=len(c))
        sums = numpy.zeros_like(c)
        numpy.add.at(sums, found, x * w[:, None])
        used = totals > 0
        c[used] = sums[used] / totals[used, None]
        return [tuple(row) for row in c], list(found)
    near = _neighbours(decoded, distance)
    assignment = list(assignment)
    for i, v in enumerate(vectors):
        best = assignment[i]
        best_distance = distance(v, decoded[best])
        for j in near[best]:
            d = distance(v, decoded[j])
            if d < best_distance:
                best, best_distance = j, d
        assignment[i] = best
    sums = [[0.0] * dimensions for _ in centroids]
    totals = [0] * len(centroids)
    for i, v in enumerate(vectors):
        c, w = assignment[i], weights[i]
        totals[c] += w
        s = sums[c]
        for d in range(dimensions):
            s[d] += v[d] * w
    return [tuple(s[d] / totals[c] for d in range(dimensions)) if totals[c] else centroids[c]
            for c, s in enumerate(sums)], assignment


def _round_entry(centroid: tuple, fmt: int) -> tuple:
    stride = 3 if fmt == pvr.RGB565 else 4
    texels = []
    for t in range(4):
        values = [min(255, max(0, int(round(v)))) for v in centroid[t * stride:(t + 1) * stride]]
        if fmt == pvr.ARGB1555:
            alpha = 255 if centroid[t * stride] >= ALPHA_WEIGHT / 2 else 0
            r, g, b = values[1:]
        elif fmt == pvr.ARGB4444:
            alpha, r, g, b = values
        else:
            alpha = 255
            r, g, b = values
        texels.append(pvr.pack(alpha << 24 | r << 16 | g << 8 | b, fmt))
    return tuple(texels)
