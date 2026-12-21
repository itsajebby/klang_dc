# PyInstaller spec for KLANG! for Windows x64 (phase WINEXE: dreamcast/tools/builder/win/build_windows.ps1 runs it; so does the GitHub Actions
# workflow .github/workflows/windows.yml). One folder, not one file: the converter starts many processes of this program, and a one-file
# build unpacks itself again for each.
#
#   KLANG_PAYLOAD=<the kit's payload folder, after pc_setup.py>  pyinstaller --noconfirm --distpath dist --workpath work win/KLANG.spec
#
# Two programs share the folder: KLANG.exe (the window: no console) and klang-cli.exe (the command line, with its console). Python, Tk,
# the window (gui_tk), build_disc, klang_update, ed25519, the fonts, update.json and release_key.txt are inside; the payload (the converter's
# tree, the helper programs built for this system with the converter's flags, mkdcdisc, the carried results, the Dreamcast program) goes in
# beside them as payload/, which build_disc.default_payload() finds from sys._MEIPASS.
# The converter's scripts run from payload/tree by runpy, so PyInstaller cannot see what they import: every standard library module they
# import is listed (scanned from the payload's .py files). No numpy: the shipping recipe's conversions are made without it.
import ast
import os
import sys
from pathlib import Path

here = Path(SPECPATH)                       # dreamcast/tools/builder/win
builder = here.parent
tools = builder.parent
payload = Path(os.environ.get("KLANG_PAYLOAD") or os.environ.get("HALO_BUILDER_PAYLOAD") or "")
if not (payload / "recipe.json").is_file():
    raise SystemExit("KLANG.spec: set KLANG_PAYLOAD to the payload folder (recipe.json inside) made by pc_setup.py")

hidden = set()
for source in list((payload / "tree").rglob("*.py")) + [tools / "build_disc.py", builder / "xiso.py", builder / "hv_pack.py", builder / "gdtex.py",
                                                        builder / "gui_tk.py", builder / "klang_update.py", builder / "ed25519.py"]:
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
hidden |= {"concurrent.futures.process", "multiprocessing.spawn", "multiprocessing.popen_spawn_win32", "tkinter", "tkinter.filedialog",
           "tkinter.messagebox", "tkinter.font", "ctypes", "zlib", "bz2", "lzma"}
hidden.discard("numpy")

a = Analysis([str(builder / "app_entry.py")], pathex=[str(tools), str(builder)], hiddenimports=sorted(hidden),
             datas=[(str(payload), "payload"), (str(builder / "fonts"), "fonts"), (str(builder / "update.json"), "."),
                    (str(builder / "release_key.txt"), ".")], excludes=["numpy"], noarchive=False)
pyz = PYZ(a.pure)
gui = EXE(pyz, a.scripts, [], exclude_binaries=True, name="KLANG", console=False, upx=False)
cli = EXE(pyz, a.scripts, [], exclude_binaries=True, name="klang-cli", console=True, upx=False)
coll = COLLECT(gui, cli, a.binaries, a.datas, name="KLANG", upx=False)
