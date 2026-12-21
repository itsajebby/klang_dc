#!/usr/bin/env python3
"""The one program's link check (build.py --one-program, phase OP1; an internal note, section 3): no object
outside the netcode reaches a symbol of the netcode's directly. The netcode's .bss is the network section (.halo_net),
heap in split screen, so every call into it from outside goes through a mode wrapper (dc_network_distributed.c's
__wrap_NAME, dc_kos_net.c's three), which calls it only while a network mode is on.

Reads ld's cross reference table (-Wl,--cref) in halo.map: for each symbol defined by one of the netcode's units, the
files that reference it. Allowed: the netcode's own units, the wrappers' two units (their __real_ calls), and the
maths copies network_objects.o defines with no state of theirs (an inline function's out-of-line copy, which the
first unit to define it gives every caller). Anything else fails the build, naming the symbol and the file.

    one_program_check.py halo.map STAMP
"""

import re
import shutil
import subprocess
import sys
from pathlib import Path

NETCODE = ("port/linux/game/network_damage.o", "port/linux/game/network_objects.o",
           "port/linux/game/network_distributed.o")
# (and the mode's own unit: what it calls in the netcode it calls only while a network mode is on)
WRAPPERS = ("platform/src/dc_network_distributed.o", "platform/src/dc_kos_net.o", "platform/src/dc_one_program.o")
# (header maths emitted out of line in network_objects.o: no statics, safe in either mode)
PURE = {"distance_squared3d", "magnitude_squared3d", "point_from_line3d", "real_local_random",
        "real_local_random_range", "real_random_range", "signed_angular_difference",
        "uniform_cubic_spline_vector3d", "vector_from_points3d"}


def defines(map_dir: Path, obj: str, symbol: str, cache: dict) -> bool:
    """obj (relative to the map's directory) defines symbol as code or data of its own (nm, sh-elf's names carry a
    leading underscore): a header's out-of-line copy there, not a reach into the netcode's. False when nm cannot say"""
    if obj not in cache:
        names = set()
        nm = shutil.which("sh-elf-nm")
        path = map_dir / obj
        if nm and path.exists():
            out = subprocess.run([nm, "--defined-only", str(path)], capture_output=True, text=True).stdout
            for line in out.splitlines():
                parts = line.split()
                if len(parts) == 3 and parts[1] in "TtDdBbRrWw":
                    names.add(parts[2][1:] if parts[2].startswith("_") else parts[2])
        cache[obj] = names
    return symbol in cache[obj]


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    text = Path(sys.argv[1]).read_text(errors="replace")
    if "Cross Reference Table" not in text:
        print("one_program_check: no cross reference table in the map (link with -Wl,--cref)")
        return 1
    table = text.split("Cross Reference Table", 1)[1]
    symbols, current = {}, None
    for line in table.splitlines():
        if not line.strip() or line.startswith("Symbol"):
            continue
        match = re.match(r"^(\S+)\s+(\S+)$", line)
        if match:
            current = match.group(1)
            symbols[current] = [match.group(2)]
        elif current and line.startswith(" "):
            symbols[current].append(line.strip())
    bad, checked, defined = [], 0, {}
    map_dir = Path(sys.argv[1]).resolve().parent
    for symbol, files in symbols.items():
        definer = files[0]
        if not definer.endswith(NETCODE) or symbol in PURE:
            continue
        checked += 1
        for user in files[1:]:
            if not user.endswith(NETCODE + WRAPPERS):
                # (--lto, the project plan D212: the netcode's three units and the three mode units are not LTO's (build.py
                # LTO_NET_DEFINERS, LTO_NET_PLATFORM), so every call to the netcode from the game's LTO code is an
                # undefined reference ld rewrites to the __wrap_, and the IR objects the linker lists "(symbol from
                # plugin)" for every symbol their sources declare hold no reference of their own; their code is one
                # temporary object, *.ltrans*.o, which must not name a netcode symbol at all)
                if "(symbol from plugin)" in user:
                    continue
                # (an object that defines the symbol itself, a header's out-of-line copy, which the linker
                # may or may not prefer to its own)
                if defines(map_dir, user, symbol, defined):
                    continue
                bad.append(f"{symbol} (in {definer}) is reached directly from {user}")
    if bad:
        print("one_program_check: the netcode is reached without a mode wrapper "
              "(build.py NET_ENTRY_POINTS and dc_network_distributed.c's stand-ins):")
        for line in bad:
            print("  " + line)
        return 1
    Path(sys.argv[2]).write_text(f"{checked} netcode symbols, each reached only through its wrapper\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
