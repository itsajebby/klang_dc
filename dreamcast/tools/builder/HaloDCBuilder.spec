# PyInstaller spec for the Windows and Linux builder (phase BLD; PROPOSED, not yet run: see the task's Result).
#
#   (on the target system, in a checkout with the payload made for that system: make_payload.py there, so the host
#    tools, fp_unseen's library and mkdcdisc are that system's)
#   python -m PyInstaller dreamcast/tools/builder/HaloDCBuilder.spec      ->  dist/HaloDCBuilder/
#
# One folder, not one file: the converter starts many processes of this program, and a one-file build unpacks itself
# again for each. The payload goes in beside the program (payload/), found by build_disc.default_payload().
# The converter's scripts run from payload/tree by runpy, so PyInstaller cannot see what they import: every standard
# library module they import is listed here (scanned from the payload's .py files). No numpy: the shipping recipe's
# conversions are made without it (convert_map/vq.py's pure-Python path), and with it the VQ codebooks differ.
import ast
import os
import sys
from pathlib import Path

here = Path(SPECPATH)
tools = here.parent
root = tools.parents[1]
payload = Path(os.environ.get("HALO_BUILDER_PAYLOAD", root / "build/builder-payload"))

hidden = set()
for source in list((payload / "tree").rglob("*.py")) + [tools / "build_disc.py", here / "xiso.py", here / "hv_pack.py", here / "gdtex.py", here / "gui_tk.py", here / "klang_update.py", here / "ed25519.py"]:
    try:
        tree = ast.parse(source.read_text(encoding="utf-8"))
    except SyntaxError:
        continue
    for node in ast.walk(tree):
        names = [a.name for a in node.names] if isinstance(node, ast.Import) else \
            [node.module] if isinstance(node, ast.ImportFrom) and node.module and node.level == 0 else []
        for name in names:
            if name.split(".")[0] in sys.stdlib_module_names:
                hidden.add(name)
hidden |= {"concurrent.futures.process", "multiprocessing.spawn", "multiprocessing.forkserver", "multiprocessing.popen_spawn_win32"}
hidden.discard("numpy")

a = Analysis([str(here / "app_entry.py")], pathex=[str(tools), str(here)], hiddenimports=sorted(hidden),
             datas=[(str(payload), "payload"), (str(here / "fonts"), "fonts"), (str(here / "update.json"), "."),
                    (str(here / "release_key.txt"), ".")], excludes=["numpy"], noarchive=False)
pyz = PYZ(a.pure)
exe = EXE(pyz, a.scripts, [], exclude_binaries=True, name="HaloDCBuilder", console=True, upx=False)
coll = COLLECT(exe, a.binaries, a.datas, name="HaloDCBuilder", upx=False)
