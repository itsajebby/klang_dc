"""OpenCE's tag schemas (port/linux/game/tag_schema*.c), read for the converter.

OpenCE checks a map's tags before the game uses them with a schema of every
tag group: each structure's size and the fields that hold a block, data, a
tag reference or an index (tag_schema.h). The schemas are written with the
game's own structures, so every offset and size is the compiler's. The
Dreamcast build leaves the validator out (dreamcast/build.py), but the
converter needs exactly what it knows: where every pointer in the tags is,
and how large every block element is. With it, a plug-in can account for
each byte of the tag data, and move or drop a block and fix every pointer to
it, as a relink that tells pointers by their values cannot.

The schemas are compiled with the game's flags (taken from the build's
build.ninja, as dreamcast/build.py writes it) by sh-elf-gcc, so the layout
is the Dreamcast's ILP32 one, the Xbox's. The objects are linked at a fixed
address, and the tables are read back out of the ELF image: nothing is run.
The result is cached as JSON in build/dreamcast/tag_schema.json, rebuilt
when a schema source is newer.

    python3 -m convert_map.tag_schema [--rebuild]     # prints the groups
"""

import json
import shlex
import struct
import subprocess
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
ROOT = TOOLS_DIR.parent.parent
BUILD_DIR = ROOT / "build/dreamcast"
CACHE = BUILD_DIR / "tag_schema.json"
SCHEMA_UNITS = ["tag_schema_groups.c", "tag_schema_objects.c", "tag_schema_models.c", "tag_schema_collision.c",
                "tag_schema_render.c", "tag_schema_effects.c", "tag_schema_scenario.c"]
# the unit whose compile command the schemas borrow (a game unit in the same
# directory, which the Dreamcast build compiles)
TEMPLATE_UNIT = "port/linux/game/cache_file_formats.c"

FIELD_TYPES = ["block", "data", "file_data", "reference", "tag_index", "block_index", "enum", "string", "reset",
               "struct", "check", "terminator"]
FIELD = struct.Struct("<hhhhiiiiIII")       # struct tag_schema_field, 36 bytes
DEFINITION = struct.Struct("<IiI")          # struct tag_schema_definition
GROUP = struct.Struct("<IIII")              # struct tag_schema_group
LINK_ADDRESS = 0x10000


def opence_dir() -> Path:
    return ROOT / "game"


def _compile_command(source: Path, output: Path) -> list:
    """the game's compile command for source (that of TEMPLATE_UNIT in the
    build's build.ninja, which dreamcast/build.py writes)"""
    ninja = BUILD_DIR / "build.ninja"
    if not ninja.exists():
        subprocess.run([sys.executable, str(ROOT / "dreamcast/build.py")], check=True, stdout=subprocess.DEVNULL)
    target = f"obj/game/{TEMPLATE_UNIT.replace('.c', '.o')}"
    subprocess.run(["ninja", "-C", str(BUILD_DIR), "halo_msvc_semantics.h", "dc_config_defaults.inc"],
                   check=True, stdout=subprocess.DEVNULL)
    command = subprocess.run(["ninja", "-C", str(BUILD_DIR), "-t", "commands", target], check=True,
                             capture_output=True, text=True).stdout.strip().splitlines()[-1]
    words = shlex.split(command)
    out = []
    skip = False
    for word in words:
        if skip:
            skip = False
            continue
        if word in ("-MF", "-o"):
            skip = True
            continue
        if word in ("-MMD", "-c") or word.endswith(TEMPLATE_UNIT.split("/")[-1]):
            continue
        out.append(word)
    return out + ["-c", str(source), "-o", str(output)]


class Elf:
    """a linked ELF32 little-endian image: its loaded bytes by address, and
    its symbols"""

    def __init__(self, data: bytes):
        self.data = data
        (shoff,) = struct.unpack_from("<I", data, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
        sections = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
        self.sections = sections
        self.symbols = {}
        self.names = {}
        for section in sections:
            if section[1] == 2:  # SHT_SYMTAB
                strtab = sections[section[6]]
                for offset in range(section[4], section[4] + section[5], 16):
                    name, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", data, offset)
                    text = data[strtab[4] + name:data.index(b"\0", strtab[4] + name)].decode()
                    text = text[1:] if text.startswith("_") else text  # (SH ELF symbols have a leading underscore)
                    if text and shndx:
                        self.symbols[text] = value
                        self.names.setdefault(value, text)

    def read(self, address: int, size: int) -> bytes:
        for name, kind, flags, addr, offset, sec_size, *_ in self.sections:
            if kind == 1 and addr <= address and address + size <= addr + sec_size:  # SHT_PROGBITS
                return self.data[offset + address - addr:offset + address - addr + size]
        raise ValueError(f"{address:#x}: not in the image")

    def word(self, address: int) -> int:
        return struct.unpack("<I", self.read(address, 4))[0]

    def string(self, address: int) -> str:
        out = bytearray()
        while True:
            chunk = self.read(address, 1)
            if chunk == b"\0":
                return out.decode("latin-1")
            out += chunk
            address += 1


def build() -> dict:
    """compiles and reads the schemas: {"groups": {tag: {...}}, "definitions": {name: {...}}}"""
    work = BUILD_DIR / "tag_schema"
    work.mkdir(parents=True, exist_ok=True)
    game_dir = opence_dir() / "port/linux/game"
    objects = []
    for unit in SCHEMA_UNITS:
        output = work / unit.replace(".c", ".o")
        subprocess.run(_compile_command(game_dir / unit, output), check=True, cwd=BUILD_DIR)
        objects.append(str(output))
    elf_path = work / "tag_schema.elf"
    # only the data is read: the checks' calls into the validator are left
    # unresolved
    # (each unit has its own copies of the headers' GNU89 inlines)
    linker = Path(_compile_command(game_dir / SCHEMA_UNITS[0], work / "x.o")[0]).with_name("sh-elf-ld")
    subprocess.run([str(linker), "-EL", "-o", str(elf_path), f"-Ttext={LINK_ADDRESS:#x}", "-e", "0",
                    "--unresolved-symbols=ignore-all", "--allow-multiple-definition", "--no-gc-sections", *objects],
                   check=True)
    elf = Elf(elf_path.read_bytes())
    definitions = {}
    by_address = {}

    def definition(address: int) -> str:
        if address in by_address:
            return by_address[address]
        name_address, size, fields_address = DEFINITION.unpack(elf.read(address, DEFINITION.size))
        name = elf.string(name_address)
        unique = name
        while unique in definitions:
            unique += "'"
        by_address[address] = unique
        entry = {"name": name, "size": size, "fields": []}
        definitions[unique] = entry
        at = fields_address
        while True:
            kind, size_, count, flags, offset, maximum, level, target, pointer, check, field_name = FIELD.unpack(
                elf.read(at, FIELD.size))
            at += FIELD.size
            kind_name = FIELD_TYPES[kind]
            if kind_name == "terminator":
                break
            field = {"type": kind_name, "size": size_, "count": count, "flags": flags, "offset": offset,
                     "maximum": maximum, "name": elf.string(field_name) if field_name else ""}
            if kind_name in ("block", "struct"):
                field["definition"] = definition(pointer)
            elif kind_name in ("reference", "tag_index"):
                groups = []
                while pointer:
                    group = elf.word(pointer)
                    if not group:
                        break
                    groups.append(struct.pack(">I", group).decode("latin-1"))
                    pointer += 4
                field["groups"] = groups
            elif kind_name == "block_index":
                field["target_level"], field["target_offset"] = level, target
            elif kind_name == "reset":
                field["value"] = target
            elif kind_name == "check":
                field["check"] = elf.names.get(check, "")
            entry["fields"].append(field)
        return unique

    groups = {}
    lists = elf.symbols["tag_schema_group_lists"]
    while True:
        group_list = elf.word(lists)
        lists += 4
        if not group_list:
            break
        at = group_list
        while True:
            tag, parent0, parent1, definition_address = GROUP.unpack(elf.read(at, GROUP.size))
            at += GROUP.size
            if not tag:
                break
            name = struct.pack(">I", tag).decode("latin-1")
            groups[name] = {"parents": [parent0, parent1],
                            "definition": definition(definition_address) if definition_address else None}
    return {"groups": groups, "definitions": definitions}


def load(rebuild: bool = False) -> dict:
    sources = [opence_dir() / "port/linux/game" / unit for unit in SCHEMA_UNITS]
    sources.append(opence_dir() / "port/linux/game/tag_schema.h")
    if not rebuild and CACHE.exists() and all(CACHE.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return json.loads(CACHE.read_text())
    schema = build()
    CACHE.write_text(json.dumps(schema, indent=0))
    return schema


if __name__ == "__main__":
    loaded = load("--rebuild" in sys.argv)
    for group, entry in sorted(loaded["groups"].items()):
        definition = loaded["definitions"].get(entry["definition"]) if entry["definition"] else None
        print(f"{group}: {entry['definition']} ({definition['size'] if definition else '-'} bytes)")
    print(f"{len(loaded['groups'])} groups, {len(loaded['definitions'])} definitions")
