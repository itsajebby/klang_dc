"""The AICA's 4-bit Yamaha ADPCM: encoder, decoder, and the decoder states
the runtime's bridges aim at (FORMAT.md, "SNDS").

The decoder, as the AICA (and Flycast's sgc_if.cpp DecodeADPCM) runs it, one
nibble a sample, the low nibble of a byte first:

    step = (quant * (2 * magnitude + 1)) >> 3, at most 0x7FFF
    sample = clamp16(previous -/+ step)            (bit 3 is the sign)
    quant = clamp((quant * QUANT_FACTORS[magnitude]) >> 8, 127, 24576)

A channel keyed on starts from previous 0, quant 127. In the long-stream mode
(AICA_SM_ADPCM_LS) the state carries on across the loop, so a ring of ADPCM
in sound RAM plays as one stream.

A state is (previous, quant). Bridges: the runtime moves the decoder from
the state a ring is in to the state a sound's data begins from by writing a
few nibbles of its own. Their last part raises quant from 127 to the target's
exactly along a path of factor classes, found here (quant_path), since quant
is a product the decoder cannot be told directly.
"""

from collections import deque

QUANT_FACTORS = (0x0E6, 0x0E6, 0x0E6, 0x0E6, 0x133, 0x199, 0x200, 0x266)
QUANT_MINIMUM, QUANT_MAXIMUM = 127, 24576
INITIAL_STATE = (0, QUANT_MINIMUM)

# the factor classes a quant path steps by: 0 is magnitudes 0-3 (x0.9),
# 1-4 magnitudes 4-7
CLASS_FACTORS = (0x0E6, 0x133, 0x199, 0x200, 0x266)
PATH_BYTES = 8                 # 16 nibbles: classes + 1, ended by 0
MAXIMUM_PATH = 2 * PATH_BYTES - 1


def _clamp16(value: int) -> int:
    return -32768 if value < -32768 else 32767 if value > 32767 else value


def _next_quant(quant: int, factor: int) -> int:
    quant = (quant * factor) >> 8
    return QUANT_MINIMUM if quant < QUANT_MINIMUM else QUANT_MAXIMUM if quant > QUANT_MAXIMUM else quant


def decode_python(data: bytes, frames: int, state: tuple = INITIAL_STATE, seek_interval: int = 0) -> tuple:
    """(samples, end state, seek states) of frames nibbles of data from
    state; the seek states are the decoder's before every seek_interval-th
    sample (none for 0)"""
    previous, quant = state
    out = [0] * frames
    seeks = []
    for index in range(frames):
        if seek_interval and index % seek_interval == 0:
            seeks.append((previous, quant))
        nibble = (data[index >> 1] >> ((index & 1) << 2)) & 0xF
        magnitude = nibble & 7
        step = (quant * (2 * magnitude + 1)) >> 3
        if step > 0x7FFF:
            step = 0x7FFF
        previous = _clamp16(previous - step if nibble & 8 else previous + step)
        quant = _next_quant(quant, QUANT_FACTORS[magnitude])
        out[index] = previous
    return out, (previous, quant), seeks


def _candidates(target: int, previous: int, quant: int) -> list:
    """(nibble, sample, quant after) of the magnitudes nearest target, and
    the smallest step the other way"""
    difference = target - previous
    negative = difference < 0
    distance = -difference if negative else difference
    magnitude = (((distance << 3) // quant) - 1) >> 1
    magnitude = 0 if magnitude < 0 else 7 if magnitude > 7 else magnitude
    out = []
    for candidate, sign in ((magnitude - 1, negative), (magnitude, negative), (magnitude + 1, negative),
                            (0, not negative)):
        if 0 <= candidate <= 7:
            step = (quant * (2 * candidate + 1)) >> 3
            if step > 0x7FFF:
                step = 0x7FFF
            out.append((candidate | (8 if sign else 0), _clamp16(previous - step if sign else previous + step),
                        _next_quant(quant, QUANT_FACTORS[candidate])))
    return out


def _pack(nibbles: list) -> bytes:
    data = bytearray((len(nibbles) + 1) >> 1)
    for index, nibble in enumerate(nibbles):
        data[index >> 1] |= nibble << ((index & 1) << 2)
    return bytes(data)


# ---------- the C library (phase BLD: host/aica_adpcm.c, the same integers; the Python below is its reference)

_native = None


def _library():
    global _native
    if _native is None:
        import ctypes
        from . import host_tool
        lib = ctypes.CDLL(str(host_tool.built("aica_adpcm")))
        lib.aica_encode.restype = None
        lib.aica_encode.argtypes = [ctypes.c_void_p, ctypes.c_long, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
        lib.aica_encode_trellis.restype = ctypes.c_int
        lib.aica_encode_trellis.argtypes = [ctypes.c_void_p, ctypes.c_long, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                            ctypes.c_void_p]
        lib.aica_decode.restype = ctypes.c_long
        lib.aica_decode.argtypes = [ctypes.c_void_p, ctypes.c_long, ctypes.c_int, ctypes.c_int, ctypes.c_long,
                                    ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
        _native = lib
    return _native


def _samples(samples: list):
    from array import array
    return array("h", samples)


def encode(samples: list, state: tuple = INITIAL_STATE) -> bytes:
    """samples (16-bit) from state, each sample's nibble the one whose decode is nearest it (host/aica_adpcm.c)"""
    import ctypes
    source = _samples(samples)
    out = ctypes.create_string_buffer((len(samples) + 1) >> 1)
    _library().aica_encode(source.buffer_info()[0], len(samples), state[0], state[1], out)
    return out.raw


def encode_trellis(samples: list, state: tuple = INITIAL_STATE, survivors: int = 8) -> bytes:
    """the trellis (encode_trellis_python's), host/aica_adpcm.c"""
    import ctypes
    source = _samples(samples)
    out = ctypes.create_string_buffer((len(samples) + 1) >> 1)
    if _library().aica_encode_trellis(source.buffer_info()[0], len(samples), state[0], state[1], survivors, out):
        raise MemoryError("aica_encode_trellis")
    return out.raw


def decode(data: bytes, frames: int, state: tuple = INITIAL_STATE, seek_interval: int = 0) -> tuple:
    """(samples, end state, seek states): decode_python's, host/aica_adpcm.c"""
    import ctypes
    from array import array
    out = array("h", bytes(2 * frames))
    end = (ctypes.c_int * 2)()
    seeks = (ctypes.c_int * (2 * (frames // seek_interval + 1) if seek_interval else 2))()
    count = _library().aica_decode(bytes(data), frames, state[0], state[1], seek_interval,
                                   out.buffer_info()[0] if frames else None, end, seeks)
    return out.tolist(), (end[0], end[1]), [(seeks[2 * k], seeks[2 * k + 1]) for k in range(count)]


def encode_python(samples: list, state: tuple = INITIAL_STATE) -> bytes:
    """samples (16-bit) from state, each sample's nibble the one whose
    decode is nearest it"""
    previous, quant = state
    nibbles = [0] * len(samples)
    for index, target in enumerate(samples):
        best = None
        for nibble, value, following in _candidates(target, previous, quant):
            error = abs(value - target)
            if best is None or error < best[0]:
                best = (error, nibble, value, following)
        _, nibbles[index], previous, quant = best
    return _pack(nibbles)


def encode_trellis_python(samples: list, state: tuple = INITIAL_STATE, survivors: int = 8) -> bytes:
    """samples from state, the nibbles chosen by a search that keeps the
    survivors paths of least squared error so far (a step that is worse now
    may leave the decoder's quant better placed): slower, a few dB better on
    sharp sounds"""
    paths = [(0, state[0], state[1], -1, 0)]   # (error, previous, quant, parent, nibble)
    history = []
    for target in samples:
        expanded = {}
        for parent, (error, previous, quant, _, _) in enumerate(paths):
            for nibble, value, following in _candidates(target, previous, quant):
                total = error + (value - target) * (value - target)
                key = (value, following)
                if key not in expanded or total < expanded[key][0]:
                    expanded[key] = (total, value, following, parent, nibble)
        paths = sorted(expanded.values())[:survivors]
        history.append([(path[3], path[4]) for path in paths])
    nibbles = [0] * len(samples)
    survivor = 0
    for index in range(len(samples) - 1, -1, -1):
        parent, nibbles[index] = history[index][survivor]
        survivor = parent
    return _pack(nibbles)


# ---------- quant paths

_parents = None


def _quant_parents() -> dict:
    """quant -> (the quant before it, the class) on a shortest path from 127"""
    global _parents
    if _parents is None:
        parents = {QUANT_MINIMUM: None}
        queue = deque([QUANT_MINIMUM])
        while queue:
            quant = queue.popleft()
            for klass, factor in enumerate(CLASS_FACTORS):
                following = _next_quant(quant, factor)
                if following not in parents:
                    parents[following] = (quant, klass)
                    queue.append(following)
        _parents = parents
    return _parents


def quant_path(quant: int) -> list:
    """the factor classes that take the decoder's quant from 127 to quant"""
    parents = _quant_parents()
    if quant not in parents:
        raise ValueError(f"quant {quant} can't be reached from {QUANT_MINIMUM}")
    path = []
    while parents[quant] is not None:
        quant, klass = parents[quant]
        path.append(klass)
    path.reverse()
    if len(path) > MAXIMUM_PATH:
        raise ValueError(f"quant path of {len(path)} steps")
    return path


def pack_path(path: list) -> bytes:
    """PATH_BYTES: class + 1 a nibble, low nibble first, then 0"""
    out = bytearray(PATH_BYTES)
    for index, klass in enumerate(path):
        out[index >> 1] |= (klass + 1) << ((index & 1) << 2)
    return bytes(out)


def unpack_path(data: bytes) -> list:
    path = []
    for index in range(2 * PATH_BYTES):
        nibble = (data[index >> 1] >> ((index & 1) << 2)) & 0xF
        if not nibble:
            break
        path.append(nibble - 1)
    return path


def path_quant(path: list) -> int:
    quant = QUANT_MINIMUM
    for klass in path:
        quant = _next_quant(quant, CLASS_FACTORS[klass])
    return quant


# ---------- bridges (the runtime's, dc_aica_sound.c bridge_write; here for the checker)

BRIDGE_UNIT = 64


def bridge_frames(state: tuple, path: list) -> int:
    """a bridge's length: the steps quant takes to fall to 127, the path's,
    and some to move previous, in units of 64 frames"""
    quant, falls = state[1], 0
    while quant > QUANT_MINIMUM:
        quant = _next_quant(quant, QUANT_FACTORS[0])
        falls += 1
    return -(-(falls + len(path) + 16) // BRIDGE_UNIT) * BRIDGE_UNIT


def bridge(state: tuple, target: tuple, path: list, frames: int) -> tuple:
    """(nibbles, end state): frames nibbles from state that end with quant
    exactly target's (along path) and previous near target's, as
    dc_aica_sound.c writes them. The path's steps are fixed in size; their
    signs are chosen first, to cover what they can of the distance to the
    target, and the approach before them moves previous to where the path
    then ends on the target, letting quant fall to 127 meanwhile."""
    previous, quant = state
    goal_previous, _ = target
    nibbles = []
    approach = frames - len(path)
    # the path's own movement, its signs chosen to cancel (largest first)
    steps, q = [], QUANT_MINIMUM
    for klass in path:
        magnitude = 0 if klass == 0 else klass + 3
        steps.append((q * (2 * magnitude + 1)) >> 3)
        q = _next_quant(q, CLASS_FACTORS[klass])
    # the path's signs, largest step first, to move previous most of the way
    # from where it is to the target (the approach then has least to do)
    signs, total, wanted = [0] * len(steps), 0, goal_previous - previous
    for index in sorted(range(len(steps)), key=lambda i: -steps[i]):
        signs[index] = 1 if total > wanted else 0
        total += -steps[index] if signs[index] else steps[index]
    aim = goal_previous - total
    for index in range(approach):
        left = approach - index - 1
        best = None
        for magnitude in range(8):
            following = _next_quant(quant, QUANT_FACTORS[magnitude])
            # (quant must still fall to 127 in the steps left)
            reach = following
            for _ in range(left):
                if reach <= QUANT_MINIMUM:
                    break
                reach = _next_quant(reach, QUANT_FACTORS[0])
            # (too high to fall in time: the smallest magnitudes only)
            if reach > QUANT_MINIMUM and magnitude > 3:
                continue
            step = min((quant * (2 * magnitude + 1)) >> 3, 0x7FFF)
            for negative in (0, 1):
                value = _clamp16(previous - step if negative else previous + step)
                error = abs(value - aim)
                if best is None or error < best[0]:
                    best = (error, magnitude | (8 if negative else 0), value, following)
        _, nibble, previous, quant = best
        nibbles.append(nibble)
    for klass, negative in zip(path, signs):
        magnitude = 0 if klass == 0 else klass + 3
        step = min((quant * (2 * magnitude + 1)) >> 3, 0x7FFF)
        previous = _clamp16(previous - step if negative else previous + step)
        quant = _next_quant(quant, QUANT_FACTORS[magnitude])
        nibbles.append(magnitude | (8 if negative else 0))
    return nibbles, (previous, quant)
