#!/bin/bash
# The builder's macOS app (phase BLD): "Halo DC Builder.app", one folder to download, with Python, the converter's tree,
# the release program and mkdcdisc inside (the payload: make_payload.py), and a native window (KLANG!: mac/BuildDisc.swift and
# mac/KlangArt.swift, with the OFL fonts in builder/fonts).
#
#   dreamcast/tools/builder/package_macos.sh [--payload build/builder-payload] [--out build/builder-app]
#
# PYTHON_FRAMEWORK names the Python.framework/Versions/X.Y to carry (default Homebrew's python3's). Homebrew's is this Mac's
# architecture and macOS version only; a release app is made with python.org's universal2 framework (Apple silicon and
# Intel, macOS 11 and later): see builder/README.md. Modules that need a library outside macOS (ssl, hashlib's OpenSSL,
# sqlite, lzma, zstd, decimal's C half, tkinter) are left out: the builder uses none of them (hashlib falls back to its
# own SHA-256).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
payload="$root/build/builder-payload"
out="$root/build/builder-app"
while [ $# -gt 0 ]; do
	case "$1" in
	--payload) payload="$(cd "$2" && pwd)"; shift 2 ;;
	--out) out="$2"; shift 2 ;;
	*) echo "package_macos.sh: unknown argument $1" >&2; exit 2 ;;
	esac
done
[ -f "$payload/recipe.json" ] || { echo "package_macos.sh: no payload at $payload (make_payload.py)" >&2; exit 1; }
framework="${PYTHON_FRAMEWORK:-}"
if [ -z "$framework" ]; then
	prefix="$(python3 -c 'import sys; print(sys.base_prefix)')"
	framework="$prefix"
fi
version="$(basename "$framework")"            # 3.15
[ -f "$framework/Python" ] || { echo "package_macos.sh: $framework is not a Python.framework/Versions/X.Y" >&2; exit 1; }

# (made and signed in a temporary folder: a folder under a file provider (Documents) gives the bundle extended attributes
# that codesign refuses; the download is the zip, and a copy of the app is left beside it)
mkdir -p "$out"
out="$(cd "$out" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
app="$work/Halo DC Builder.app"
contents="$app/Contents"
mkdir -p "$contents/MacOS" "$contents/Resources/tools/builder"

# the window (KLANG!), for both architectures, and its fonts (SIL Open Font License: each with its OFL.txt)
for arch in arm64 x86_64; do
	swiftc -O -parse-as-library -target $arch-apple-macos11 "$here/mac/BuildDisc.swift" "$here/mac/KlangArt.swift" "$here/mac/Update.swift" -o "$work/BuildDisc-$arch"
done
lipo -create "$work/BuildDisc-arm64" "$work/BuildDisc-x86_64" -output "$contents/MacOS/BuildDisc"
rm -f "$work/BuildDisc-arm64" "$work/BuildDisc-x86_64"
cp -R "$here/fonts" "$contents/Resources/fonts"

# Python: the framework's version folder, as Python.framework/Versions/X.Y (its getpath finds the library there)
py="$contents/Resources/python/Python.framework/Versions/$version"
mkdir -p "$py/bin" "$py/lib" "$py/Resources"
cp "$framework/Python" "$py/Python"
cp "$framework/bin/python$version" "$py/bin/python$version"
ln -s "python$version" "$py/bin/python3"
ln -s "Python.framework/Versions/$version/bin" "$contents/Resources/python/bin"     # (the window runs python/bin/python3)
[ -d "$framework/Resources/Python.app" ] && cp -R "$framework/Resources/Python.app" "$py/Resources/"
cp "$framework/Resources/Info.plist" "$py/Resources/" 2>/dev/null || true
rsync -a --exclude "__pycache__" --exclude "test/" --exclude "tests/" --exclude "idlelib/" --exclude "tkinter/" \
	--exclude "turtledemo/" --exclude "ensurepip/" --exclude "site-packages" --exclude "lib2to3/" \
	--exclude "config-$version-darwin/" --exclude "*.a" \
	"$framework/lib/python$version" "$py/lib/"
mkdir -p "$py/lib/python$version/site-packages"
# (Homebrew's sitecustomize adds its own site-packages: the builder's Python sees only its own library)
rm -f "$py/lib/python$version/sitecustomize.py"
chmod -R u+w "$contents/Resources/python"          # (Homebrew's files are read-only: install_name_tool rewrites them)
# (the extension modules that load a library from outside macOS)
for module in "$py/lib/python$version/lib-dynload/"*.so; do
	if otool -L "$module" | tail -n +2 | grep -v -E "^\s+(/usr/lib|/System|@)" | grep -q .; then
		rm -f "$module"
	fi
done
original="$(otool -D "$framework/Python" | tail -1)"
install_name_tool -id "@rpath/Python" "$py/Python"
install_name_tool -change "$original" "@executable_path/../Python" "$py/bin/python$version" 2>/dev/null
other="$(otool -L "$py/bin/python$version" | awk 'NR>1 && /Python.framework/ {print $1}')"
[ -n "$other" ] && [ "$other" != "@executable_path/../Python" ] && install_name_tool -change "$other" "@executable_path/../Python" "$py/bin/python$version" 2>/dev/null
if [ -f "$py/Resources/Python.app/Contents/MacOS/Python" ]; then
	inner="$py/Resources/Python.app/Contents/MacOS/Python"
	for name in $(otool -L "$inner" | awk 'NR>1 && /Python.framework/ {print $1}'); do
		install_name_tool -change "$name" "@executable_path/../../../../Python" "$inner" 2>/dev/null
	done
fi

# the builder: the command, the image reader, the payload
cp "$root/dreamcast/tools/build_disc.py" "$contents/Resources/tools/"
cp "$here/xiso.py" "$here/hv_pack.py" "$here/gdtex.py" "$contents/Resources/tools/builder/"
# (the update check: the repository setting and the public key the release is verified against)
cp "$here/update.json" "$here/release_key.txt" "$contents/Resources/tools/builder/"
cp -R "$payload" "$contents/Resources/payload"
find "$contents/Resources/payload" -name "__pycache__" -prune -exec rm -rf {} +

cat > "$contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>KLANG!</string>
<key>CFBundleDisplayName</key><string>KLANG!</string>
<key>CFBundleIdentifier</key><string>port.halo-dc.builder</string>
<key>CFBundleExecutable</key><string>BuildDisc</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$(python3 -c "import json,sys; d=json.load(open(sys.argv[1])); print(d.get('release') or d['commit'][:8])" "$payload/recipe.json")</string>
<key>CFBundleVersion</key><string>$(python3 -c "import json,sys; d=json.load(open(sys.argv[1])); print(d['commit'][:8])" "$payload/recipe.json")</string>
<key>LSMinimumSystemVersion</key><string>11.0</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
EOF

xattr -cr "$app"
# ad hoc signatures, innermost first (a release is signed and notarized with a Developer ID: README)
find "$app" -type f \( -name "*.so" -o -name "*.dylib" \) -exec codesign --force -s - {} \; 2>/dev/null
codesign --force -s - "$py/Python" "$py/bin/python$version" "$contents/Resources/payload/bin/mkdcdisc" \
	"$contents/Resources/payload/tree/build/materials_host" "$contents/Resources/payload/tree/build/hv_region" \
	"$contents/Resources/payload/tree/build/sky_render" "$contents/Resources/payload/tree/build/vq_fit"
[ -d "$py/Resources/Python.app" ] && codesign --force -s - "$py/Resources/Python.app"
codesign --force -s - "$app"
codesign --verify --deep "$app"
zip="$out/Halo DC Builder (macOS).zip"
rm -f "$zip"
ditto -c -k --keepParent "$app" "$zip"
rm -rf "$out/Halo DC Builder.app"
ditto "$app" "$out/Halo DC Builder.app"
du -sh "$out/Halo DC Builder.app" "$zip"
echo "$out/Halo DC Builder.app"
