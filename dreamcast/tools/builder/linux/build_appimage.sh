#!/usr/bin/env bash
# KLANG! for Linux x86_64 as an AppImage (phase APPIMG): KLANG-<version>-x86_64.AppImage with Python, Tk, the window, the builder, the helper programs
# built with the converter's exact flags, and mkdcdisc inside. The same steps as .github/workflows/linux.yml, for your own Linux (or WSL2) PC.
#
#   dreamcast/tools/builder/linux/build_appimage.sh --kit /path/KLANG-0.1-linux.zip [--mkdcdisc /path/mkdcdisc] [--work DIR] [--python python3.13]
#
# Build it on the OLDEST Linux you want it to run on (it runs on that glibc and newer: the workflow uses Ubuntu 22.04, glibc 2.35).
# Needs: Python 3.13+ with tkinter and venv, gcc/cc, patchelf, unzip, curl, and for mkdcdisc (unless --mkdcdisc is given) git, meson, ninja,
# pkg-config, libisofs-dev, libpng-dev:
#   sudo apt install build-essential git meson ninja-build pkg-config libisofs-dev libpng-dev patchelf unzip curl libfuse2
# Steps, each stopping the script on a failure: the kit and the helper programs built here (pc_setup.py), the determinism check (test vectors through
# each helper, against the Mac's recorded outputs), PyInstaller, the AppDir, appimagetool, a smoke run. Nothing of Halo is read or needed.
set -euo pipefail

KIT=""; MKDCDISC=""; WORK=""; PYTHON="python3"
MKDCDISC_COMMIT="2b98b0d"
while [ $# -gt 0 ]; do
	case "$1" in
	--kit) KIT="$2"; shift 2 ;;
	--mkdcdisc) MKDCDISC="$2"; shift 2 ;;
	--work) WORK="$2"; shift 2 ;;
	--python) PYTHON="$2"; shift 2 ;;
	*) echo "build_appimage.sh: unknown argument $1" >&2; exit 2 ;;
	esac
done
[ -n "$KIT" ] && [ -f "$KIT" ] || { echo "build_appimage.sh: --kit KLANG-<version>-linux.zip is needed (the kit from the release)" >&2; exit 2; }
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
WORK="${WORK:-$ROOT/build/appimage}"
DIST="$ROOT/dist"
say() { printf '\n== %s\n' "$*"; }
mkdir -p "$WORK"

say "1. the tools"
"$PYTHON" -c 'import sys, tkinter; assert sys.version_info >= (3, 13), sys.version' \
	|| { echo "Python 3.13 or later with tkinter is needed (--python python3.13; sudo apt install python3.13 python3.13-tk python3.13-venv from the deadsnakes archive)" >&2; exit 1; }
for tool in cc patchelf unzip curl; do command -v "$tool" >/dev/null || { echo "$tool is missing (see the header)" >&2; exit 1; }; done
if [ ! -d "$WORK/venv" ]; then "$PYTHON" -m venv "$WORK/venv"; fi
PY="$WORK/venv/bin/python"
"$PY" -m pip install --quiet --upgrade pip pyinstaller pillow

say "2. mkdcdisc"
if [ -z "$MKDCDISC" ]; then
	for tool in git meson ninja pkg-config; do command -v "$tool" >/dev/null || { echo "$tool is missing: it builds mkdcdisc (or pass --mkdcdisc)" >&2; exit 1; }; done
	[ -d "$WORK/mkdcdisc" ] || git clone https://gitlab.com/simulant/mkdcdisc "$WORK/mkdcdisc"
	(cd "$WORK/mkdcdisc" && git checkout "$MKDCDISC_COMMIT" && { git apply --ignore-whitespace --check -R "$HERE/../mkdcdisc-px.patch" 2>/dev/null || git apply --ignore-whitespace "$HERE/../mkdcdisc-px.patch"; } && { [ -d builddir ] || meson setup builddir; } && meson compile -C builddir)
	MKDCDISC="$WORK/mkdcdisc/builddir/mkdcdisc"
fi
[ -x "$MKDCDISC" ] || { echo "mkdcdisc is not at $MKDCDISC" >&2; exit 1; }

say "3. the kit, and the helper programs built here (the converter's flags: -ffp-contract=off and the rest)"
rm -rf "$WORK/kit"; mkdir -p "$WORK/kit"; unzip -q "$KIT" -d "$WORK/kit"
KITROOT="$(find "$WORK/kit" -maxdepth 2 -name pc_setup.py -printf '%h\n' | head -1)"
[ -n "$KITROOT" ] || { echo "$KIT does not look like a KLANG kit (no pc_setup.py)" >&2; exit 1; }
"$PY" "$KITROOT/pc_setup.py" --mkdcdisc "$MKDCDISC"
PAYLOAD="$KITROOT/payload"
# (mkdcdisc's libraries that are not the system's, beside it, found by $ORIGIN/../lib: libisofs, libpng, ...)
mkdir -p "$PAYLOAD/lib"
ldd "$PAYLOAD/bin/mkdcdisc" | awk '/=> \// {print $3}' | while read -r lib; do
	case "$(basename "$lib")" in
	libc.so*|libm.so*|libpthread.so*|libdl.so*|librt.so*|ld-linux*|libgcc_s.so*|libstdc++.so*) ;;
	*) cp -L "$lib" "$PAYLOAD/lib/" ;;
	esac
done
if [ -n "$(ls -A "$PAYLOAD/lib")" ]; then
	patchelf --set-rpath '$ORIGIN/../lib' "$PAYLOAD/bin/mkdcdisc"
	for lib in "$PAYLOAD"/lib/*.so*; do patchelf --set-rpath '$ORIGIN' "$lib" 2>/dev/null || true; done
fi
"$PAYLOAD/bin/mkdcdisc" --help >/dev/null

say "4. the determinism check (test vectors through each helper, against the Mac's outputs)"
"$PY" "$HERE/../win/determinism_vectors.py" --tree "$PAYLOAD/tree" --check "$HERE/../win/vectors-mac.json"

say "5. KLANG (PyInstaller)"
export KLANG_PAYLOAD="$PAYLOAD"
rm -rf "$DIST/KLANG"
"$PY" -m PyInstaller --noconfirm --distpath "$DIST" --workpath "$WORK/pyi" "$HERE/KLANG.spec"
[ -x "$DIST/KLANG/KLANG" ] || { echo "PyInstaller did not make $DIST/KLANG/KLANG" >&2; exit 1; }

say "6. the AppDir"
VERSION="$("$PY" -c "import json,sys; print(json.load(open(sys.argv[1])).get('release') or '0.1')" "$PAYLOAD/recipe.json")"
APPDIR="$WORK/AppDir"
rm -rf "$APPDIR"; mkdir -p "$APPDIR/usr/lib"
cp -R "$DIST/KLANG" "$APPDIR/usr/lib/KLANG"
cat > "$APPDIR/AppRun" <<'RUN'
#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
exec "$HERE/usr/lib/KLANG/KLANG" "$@"
RUN
chmod +x "$APPDIR/AppRun"
cat > "$APPDIR/klang.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=KLANG!
Comment=Build a disc of Halo's multiplayer from your own disc image
Exec=KLANG
Icon=klang
Categories=Utility;
Terminal=false
DESK
"$PY" "$HERE/make_icon.py" "$APPDIR/klang.png"
cp "$APPDIR/klang.png" "$APPDIR/.DirIcon"

say "7. appimagetool"
TOOL="$WORK/appimagetool-x86_64.AppImage"
[ -x "$TOOL" ] || { curl -fL -o "$TOOL" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage; chmod +x "$TOOL"; }
OUT="$DIST/KLANG-$VERSION-x86_64.AppImage"
rm -f "$OUT"
ARCH=x86_64 "$TOOL" --appimage-extract-and-run "$APPDIR" "$OUT"
chmod +x "$OUT"
( cd "$DIST" && sha256sum "$(basename "$OUT")" > "$(basename "$OUT").sha256" )

say "8. a smoke run (the command line starts and refuses a path that is nothing)"
ANSWER="$("$OUT" --appimage-extract-and-run /no/such/image.iso --check 2>&1 || true)"
case "$ANSWER" in *"Nothing is at"*) echo "the AppImage answered: $ANSWER" ;; *) echo "unexpected answer: $ANSWER" >&2; exit 1 ;; esac
printf '\nthe AppImage: %s (%s)\n' "$OUT" "$(du -h "$OUT" | cut -f1)"
