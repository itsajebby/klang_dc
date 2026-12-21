#!/usr/bin/env python3
"""The NV2A's register combiners, exactly as OpenCE's nv2a_psh.c translates
them to GLSL (port/linux/src/nv2a_psh.c), for checking the material compiler
(dreamcast/src/dc_materials.c) on the host.

A configuration is a dict of the pixel shader render states, named as the
game's struct pixel_shader_definition names them (rasterizer_xbox_pixel_shader.h):
alpha_inputs[8], alpha_outputs[8], rgb_inputs[8], rgb_outputs[8],
constant_0[8], constant_1[8], final_combiner_inputs_abcd/efg,
final_combiner_constant_0/1, combiner_count, texture_modes.

    evaluate(config, v0, v1, textures, fog) -> [r, g, b, a]
    describe(config) -> the combiners as expressions, one line per write

Also usable from the command line: nv2a_combiners.py describe WORD... prints a
configuration given as 'name=value' pairs (e.g. rgb_inputs0=0x08010902).
"""

import sys

REGISTER_NAMES = {
    0x0: "zero", 0x1: "c0", 0x2: "c1", 0x3: "fog", 0x4: "v0", 0x5: "v1",
    0x8: "t0", 0x9: "t1", 0xA: "t2", 0xB: "t3", 0xC: "r0", 0xD: "r1",
    0xE: "v1r0", 0xF: "ef",
}
WRITABLE = {0x4, 0x5, 0x8, 0x9, 0xA, 0xB, 0xC, 0xD}


def unpack(word):
    """a D3DCOLOR (ARGB) as [r, g, b, a] in 0..1"""
    return [((word >> 16) & 0xFF) / 255.0, ((word >> 8) & 0xFF) / 255.0, (word & 0xFF) / 255.0,
            ((word >> 24) & 0xFF) / 255.0]


def clamp(x, lo, hi):
    return lo if x < lo else hi if x > hi else x


def input_map(value, mapping):
    if mapping == 0x00:
        return max(value, 0.0)
    if mapping == 0x20:
        return 1.0 - clamp(value, 0.0, 1.0)
    if mapping == 0x40:
        return 2.0 * max(value, 0.0) - 1.0
    if mapping == 0x60:
        return 1.0 - 2.0 * max(value, 0.0)
    if mapping == 0x80:
        return max(value, 0.0) - 0.5
    if mapping == 0xA0:
        return 0.5 - max(value, 0.0)
    if mapping == 0xC0:
        return value
    return -value


def output_map(value, flags):
    m = flags & 0x38
    if m == 0x08:
        value -= 0.5
    elif m == 0x10:
        value *= 2.0
    elif m == 0x18:
        value = (value - 0.5) * 2.0
    elif m == 0x20:
        value *= 4.0
    elif m == 0x30:
        value *= 0.5
    return clamp(value, -1.0, 1.0)


def _get(config, name, index=None, default=0):
    value = config.get(name, default)
    if index is None:
        return value
    return value[index] if isinstance(value, (list, tuple)) else default


def _combiner_input(registers, byte, alpha_portion):
    source = registers[byte & 0x0F]
    alpha_channel = (byte & 0x10) != 0
    if alpha_portion:
        values = [source[3] if alpha_channel else source[2]]
    elif alpha_channel:
        values = [source[3]] * 3
    else:
        values = source[0:3]
    return [input_map(v, byte & 0xE0) for v in values]


def evaluate(config, v0, v1, textures, fog=(0.0, 0.0, 0.0, 1.0)):
    """the pixel shader's result for one pixel: v0, v1 the interpolated vertex
    colors, textures the four stages' texels (stages that fetch nothing are 0),
    fog the fog register (its color and factor)"""
    count_word = _get(config, "combiner_count")
    count = min(count_word & 0xFF, 8)
    unique_c0 = (count_word & 0x1000) != 0
    unique_c1 = (count_word & 0x10000) != 0
    mux_msb = (count_word & 0x100) != 0
    registers = [[0.0] * 4 for _ in range(16)]
    registers[0x3] = list(fog)
    registers[0x4] = list(v0)
    registers[0x5] = list(v1)
    for stage in range(4):
        registers[0x8 + stage] = list(textures[stage])
    registers[0xC] = [0.0, 0.0, 0.0, textures[0][3]]
    for stage in range(count):
        registers[0x1] = unpack(_get(config, "constant_0", stage if unique_c0 else 0))
        registers[0x2] = unpack(_get(config, "constant_1", stage if unique_c1 else 0))
        results = []
        for portion in range(2):
            alpha = portion == 1
            inputs = _get(config, "alpha_inputs" if alpha else "rgb_inputs", stage)
            outputs = _get(config, "alpha_outputs" if alpha else "rgb_outputs", stage)
            flags = outputs >> 12
            a = _combiner_input(registers, (inputs >> 24) & 0xFF, alpha)
            b = _combiner_input(registers, (inputs >> 16) & 0xFF, alpha)
            c = _combiner_input(registers, (inputs >> 8) & 0xFF, alpha)
            d = _combiner_input(registers, inputs & 0xFF, alpha)
            n = len(a)
            ab = [a[i] * b[i] for i in range(n)]
            cd = [c[i] * d[i] for i in range(n)]
            if not alpha and flags & 0x02:
                ab = [sum(a[i] * b[i] for i in range(3))] * 3
            if not alpha and flags & 0x01:
                cd = [sum(c[i] * d[i] for i in range(3))] * 3
            if flags & 0x04:
                if mux_msb:
                    select_cd = registers[0xC][3] >= 0.5
                else:
                    select_cd = (int(registers[0xC][3] * 255.0 + 0.5) & 1) != 0
                s = cd if select_cd else ab
            else:
                s = [ab[i] + cd[i] for i in range(n)]
            results.append(([output_map(x, flags) for x in ab], [output_map(x, flags) for x in cd],
                            [output_map(x, flags) for x in s], outputs, flags))
        for portion in range(2):
            alpha = portion == 1
            ab, cd, s, outputs, flags = results[portion]
            for which, destination in ((0, (outputs >> 4) & 0xF), (1, outputs & 0xF), (2, (outputs >> 8) & 0xF)):
                if destination not in WRITABLE:
                    continue
                value = (ab, cd, s)[which]
                if alpha:
                    registers[destination][3] = value[0]
                else:
                    registers[destination][0:3] = value
                    if (which == 0 and flags & 0x80) or (which == 1 and flags & 0x40):
                        registers[destination][3] = value[2]
    abcd = _get(config, "final_combiner_inputs_abcd")
    efg = _get(config, "final_combiner_inputs_efg")
    if abcd == 0 and efg == 0:
        return [clamp(x, 0.0, 1.0) for x in registers[0xC]]
    registers[0x1] = unpack(_get(config, "final_combiner_constant_0"))
    registers[0x2] = unpack(_get(config, "final_combiner_constant_1"))

    def final_input(byte, component):
        source = registers[byte & 0x0F]
        value = clamp(source[3] if byte & 0x10 else source[component], 0.0, 1.0)
        return 1.0 - value if byte & 0x20 else value

    settings = efg & 0xFF
    ef = [final_input((efg >> 24) & 0xFF, i) * final_input((efg >> 16) & 0xFF, i) for i in range(3)] + [0.0]
    v1r0 = []
    for i in range(3):
        v1_term = clamp(registers[0x5][i], 0.0, 1.0)
        r0_term = clamp(registers[0xC][i], 0.0, 1.0)
        total = (1.0 - v1_term if settings & 0x40 else v1_term) + (1.0 - r0_term if settings & 0x20 else r0_term)
        v1r0.append(clamp(total, 0.0, 1.0) if settings & 0x80 else total)
    v1r0.append(0.0)
    # (computed from the registers as the combiner stages left them)
    registers[0xF] = ef
    registers[0xE] = v1r0
    result = []
    for i in range(3):
        a = final_input((abcd >> 24) & 0xFF, i)
        b = final_input((abcd >> 16) & 0xFF, i)
        c = final_input((abcd >> 8) & 0xFF, i)
        d = final_input(abcd & 0xFF, i)
        result.append(a * b + (1.0 - a) * c + d)
    # G: the alpha portion's (blue, or alpha)
    g = (efg >> 8) & 0xFF
    result.append(final_input(g, 2))
    return [clamp(x, 0.0, 1.0) for x in result]


# ---------- description

MAPPING_FORMAT = {
    0x00: "{}", 0x20: "(1-{})", 0x40: "(2{}-1)", 0x60: "(1-2{})", 0x80: "({}-.5)", 0xA0: "(.5-{})",
    0xC0: "{}s", 0xE0: "-{}s",
}
OUTPUT_FORMAT = {0x00: "{}", 0x08: "({} - .5)", 0x10: "2({})", 0x18: "2({} - .5)", 0x20: "4({})", 0x30: "({})/2"}


def _input_text(byte, alpha_portion, stage, unique_c0, unique_c1, final=False):
    reg = byte & 0xF
    name = REGISTER_NAMES.get(reg, f"?{reg:x}")
    if reg == 1 and not final:
        name = f"c0[{stage if unique_c0 else 0}]"
    elif reg == 2 and not final:
        name = f"c1[{stage if unique_c1 else 0}]"
    elif reg == 1:
        name = "fc0"
    elif reg == 2:
        name = "fc1"
    if reg == 0:
        value = "0"
    elif alpha_portion:
        value = f"{name}.{'a' if byte & 0x10 else 'b'}"
    else:
        value = f"{name}.{'a' if byte & 0x10 else 'rgb'}"
    if final:
        return f"(1-{value})" if byte & 0x20 else value
    if reg == 0:
        return {0x00: "0", 0x20: "1", 0x40: "-1", 0x60: "1", 0x80: "-.5", 0xA0: ".5", 0xC0: "0", 0xE0: "0"}[byte & 0xE0]
    return MAPPING_FORMAT[byte & 0xE0].format(value)


def _product(x, y):
    if x == "0" or y == "0":
        return "0"
    if x == "1":
        return y
    if y == "1":
        return x
    return f"{x}*{y}"


def describe(config):
    lines = []
    count_word = _get(config, "combiner_count")
    count = min(count_word & 0xFF, 8)
    unique_c0 = (count_word & 0x1000) != 0
    unique_c1 = (count_word & 0x10000) != 0
    lines.append(f"texture modes {_get(config, 'texture_modes'):05x}: " + ", ".join(
        f"t{s}={(_get(config, 'texture_modes') >> (5 * s)) & 0x1f}" for s in range(4)))
    lines.append(f"combiners {count} (c0 {'per stage' if unique_c0 else 'shared'}, c1 {'per stage' if unique_c1 else 'shared'},"
                 f" mux on r0.a {'msb' if count_word & 0x100 else 'lsb'})")
    for stage in range(count):
        for portion in range(2):
            alpha = portion == 1
            inputs = _get(config, "alpha_inputs" if alpha else "rgb_inputs", stage)
            outputs = _get(config, "alpha_outputs" if alpha else "rgb_outputs", stage)
            flags = outputs >> 12
            a, b, c, d = (_input_text((inputs >> s) & 0xFF, alpha, stage, unique_c0, unique_c1) for s in (24, 16, 8, 0))
            ab = f"dot({a},{b})" if not alpha and flags & 2 else _product(a, b)
            cd = f"dot({c},{d})" if not alpha and flags & 1 else _product(c, d)
            if flags & 4:
                s = f"(r0.a{'>=.5' if count_word & 0x100 else ' odd'} ? {cd} : {ab})"
            else:
                s = " + ".join(x for x in (ab, cd) if x != "0") or "0"
            fmt = OUTPUT_FORMAT.get(flags & 0x38, "{}")
            channel = "a" if alpha else "rgb"
            for which, destination in (("AB", (outputs >> 4) & 0xF), ("CD", outputs & 0xF), ("SUM", (outputs >> 8) & 0xF)):
                if destination not in WRITABLE:
                    continue
                value = {"AB": ab, "CD": cd, "SUM": s}[which]
                extra = ""
                if not alpha and ((which == "AB" and flags & 0x80) or (which == "CD" and flags & 0x40)):
                    extra = " (and .a = its blue)"
                lines.append(f"  [{stage}] {REGISTER_NAMES[destination]}.{channel} = {fmt.format(value)}{extra}")
    abcd = _get(config, "final_combiner_inputs_abcd")
    efg = _get(config, "final_combiner_inputs_efg")
    if abcd == 0 and efg == 0:
        lines.append("  final: r0")
    else:
        a, b, c, d = (_input_text((abcd >> s) & 0xFF, False, 0, 0, 0, True) for s in (24, 16, 8, 0))
        e, f = (_input_text((efg >> s) & 0xFF, False, 0, 0, 0, True) for s in (24, 16))
        g = _input_text((efg >> 8) & 0xFF, True, 0, 0, 0, True)
        lines.append(f"  final: rgb = {a}*{b} + (1-{a})*{c} + {d};  a = {g};  (E*F = {e}*{f}, settings {efg & 0xff:02x})"
                     f"  fc0 {_get(config, 'final_combiner_constant_0'):08x} fc1 {_get(config, 'final_combiner_constant_1'):08x}")
    return "\n".join(lines)


def parse_pairs(pairs):
    config = {}
    for pair in pairs:
        name, value = pair.split("=", 1)
        value = int(value, 0)
        base = name.rstrip("0123456789")
        if base != name and base in ("alpha_inputs", "alpha_outputs", "rgb_inputs", "rgb_outputs", "constant_0", "constant_1"):
            config.setdefault(base, [0] * 8)[int(name[len(base):])] = value
        else:
            config[name] = value
    return config


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "describe":
        print(describe(parse_pairs(sys.argv[2:])))
    else:
        print(__doc__)
