#!/bin/bash
# Build a bootable test disc (CDI) of the game with some of the player's
# maps, unpacked, trimmed and relinked to its tag cache as the Dreamcast
# reads them: build/dreamcast/disc/maps/ is the disc's maps/ folder.
#
# Each map is unpacked to build/dreamcast/maps/ and trimmed from there by
# the converter's trim plug-in (convert_map --only trim: the scenario's
# script nodes down to TRIM_SCRIPT_NODES free ones, linked to a tag cache of
# HALO_PORT_TAG_CACHE_SIZE), whose report, build/dreamcast/trim/<name>.json,
# build.py checks against the tag cache: the program is made after the maps.
#
#   dreamcast/tools/make_disc.sh [--convert] [--no-cache] [--stage-only] [--hardware NAME] [map...]     # default: maps/ui.map
#   dreamcast/tools/boot.sh 120 build/dreamcast/halo-test.cdi
#
# --convert also writes each map's Dreamcast map container beside it
# (maps/<name>.dcm, dreamcast/tools/convert_map: PVR-native textures);
# CONVERT_ARGS adds the converter's options (e.g. "--no-vq-alpha"), TRIM_ARGS
# the trim plug-in's (e.g. "--trim-lod 1 --trim-animations --trim-fp-triangles
# 0.45" for a multiplayer map: bench.py's bloodgulch scene's); CONVERT_ARGS_<MAP> one map's own, after CONVERT_ARGS
# (phase MF: CONVERT_ARGS_ui, the main menu's; convert_cache.py); EXTRA_FILES, one path a line, are copied to the disc's root (e.g. an
# init.txt).
#
# --stage-only stops once the maps (and EXTRA_FILES) are staged in $build/disc: no program, no image
# (dcload_base.py: the dcload base disc holds maps and no program of ours; HALO_DC_BUILD_DIR keeps its
# staging apart from a program build's). Each container carries the map stamp (convert_map/stamp.py).
#
# --hardware NAME also files the disc for a console (the GDEMU's card) at
# build/hardware/<short sha>/NAME/: halo.cdi, the halo.elf it was made from
# (for symbolising a crash), and options.txt (build.py's options, the trim
# and converter arguments, the maps and the disc's loose files). NAME is the
# bench scene (bench.py SCENE --hardware). The tree must be committed: the
# folder names the commit, and the program's QR code names it too.
#
# --gdi makes a GD-ROM image instead of the CDI (mkdcdisc -F gdi: about
# 1.1 GB for the data, where a CD-sized CDI holds about 700 MB; every
# multiplayer map, each unpacked with its container, is about 900 MB). Its
# high-density track ends after its files (--gdi-truncate): the user's
# GDEMU and openMenu froze on a 13-map GDI padded to the GD-ROM's end (LBA
# 549150) and boot the same disc trimmed (2026-10-24; a near-empty padded
# GDI boots either way). build/dreamcast/gdi/disc.gdi
# and its tracks, filed as the folder's disc.gdi and tracks in place of
# halo.cdi (a GDEMU card's folder takes them as they are). The program must
# be linked against a KOS whose /cd is the high-density area on a GD-ROM:
# dreamcast/tools/kos/fs_iso9660-gdrom.patch.
#
# mkdcdisc: https://gitlab.com/simulant/mkdcdisc, built under
# ~/toolchains/src/mkdcdisc (the log, the project log, "Milestone 2: booting from a disc").

set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
mkdcdisc="${MKDCDISC:-$HOME/toolchains/src/mkdcdisc/builddir/mkdcdisc}"
build="${HALO_DC_BUILD_DIR:-$root/build/dreamcast}"
stage="$build/disc"
# (the build's kind, for the converter's capacity values: a --network build, or build.py --disc's campaign,
# multiplayer or network_mp. The tag cache's address is the same for all since phase DISC2: the top of RAM less
# its size, so the split-screen and network programs share one set of maps: halo_port_capacity.h)
if [ -f "$build/network" ]; then export HALO_DC_NETWORK=1; else unset HALO_DC_NETWORK; fi
if [ -f "$build/disc_mode" ]; then export HALO_DC_DISC="$(cat "$build/disc_mode")"; else unset HALO_DC_DISC; fi
# (DEVELOPMENT: a build.py --ram32-layout or --profile-generate build's fixed regions are at the top of Flycast's
# 32 MB, and a --watch-vblank build's 16 KB lower: the converter links its maps to that tag cache)
# (convert_raised.py, outside convert_map/ so the maps' stamp is not changed by it)
converter="$root/dreamcast/tools/convert_map"
if [ -f "$build/fixed_raise" ]; then
	export HALO_DC_FIXED_RAISE="$(cat "$build/fixed_raise")"
	converter="$root/dreamcast/tools/convert_raised.py"
else
	unset HALO_DC_FIXED_RAISE
fi
convert=0
cache_flag=()
convert_flag=()
gdi=0
stage_only=0
hardware=""
while [ $# -gt 0 ]; do
	case "$1" in
	--convert) convert=1; convert_flag=(--convert); shift ;;
	--no-cache) cache_flag=(--no-cache); shift ;;
	--gdi) gdi=1; shift ;;
	--stage-only) stage_only=1; shift ;;
	--hardware) hardware="${2:?--hardware needs a name}"; shift 2 ;;
	*) break ;;
	esac
done
if [ -n "$hardware" ] && [ -n "$(git -C "$root" status --porcelain --untracked-files=no)" ]; then
	echo "make_disc.sh --hardware: the tree has uncommitted changes; commit first (the disc is filed by commit)" >&2
	exit 1
fi
[ $# -gt 0 ] || set -- "$root/maps/ui.map"

capacity="$root/dreamcast/include/halo_port_capacity.h"
tag_cache_size="$(sed -n 's/^#define HALO_PORT_TAG_CACHE_SIZE \(0x[0-9A-Fa-f]*\).*/\1/p' "$capacity")"
# (the build's own, when build.py --tag-cache-size set one)
[ -f "$build/tag_cache_size" ] && tag_cache_size="$(cat "$build/tag_cache_size")"
[ -n "$tag_cache_size" ] || { echo "halo_port_capacity.h defines no HALO_PORT_TAG_CACHE_SIZE" >&2; exit 1; }
mkdir -p "$stage/maps"
# (the maps' unpack, trim, container and strip: dreamcast/tools/convert_cache.py. Each step's output is kept by a hash of its
# inputs, in one cache for every build directory and worktree (build/convert-cache in the main checkout), so a map that
# was converted before, in this tree or any other, is copied, not converted again; it prints "cache hit" or "converted"
# for each map. --no-cache converts everything afresh and neither reads nor writes the cache)
python3 -I "$root/dreamcast/tools/convert_cache.py" stage --build "$build" --converter "$converter" \
	--tag-cache-size "$tag_cache_size" ${convert_flag[@]+"${convert_flag[@]}"} ${cache_flag[@]+"${cache_flag[@]}"} "$@"
# only the maps and files asked for: a map staged before, or an init.txt,
# would stay on the disc (and in build.py's tag-cache check)
staged=" "
for map in "$@"; do staged+="$(basename "$map" .map) "; done
for target in "$stage"/maps/*.map; do
	[ -e "$target" ] || continue
	name="$(basename "$target" .map)"
	case "$staged" in *" $name "*) ;; *) rm -f "$target" "${target%.map}.dcm" ;; esac
done
# (every loose file at the disc's root: init.txt, input.txt, and any copies left beside them)
find "$stage" -maxdepth 1 -type f -delete
while IFS= read -r file; do
	[ -z "$file" ] || cp "$file" "$stage/"
done <<< "${EXTRA_FILES:-}"
# (the network disc's maps as one number, which its host advertises and a
# client checks against its own: machines whose maps differ do not play
# together, as the netcode names objects by their index; build.py
# --network-mp, dc_kos_sockets.c)
# Its serial is fixed, HALO-NET (mkdcdisc makes one of the program's hash
# otherwise): the port's Flycast forwards the disc's ports by it
# (HALO_NET_LOCAL, dreamcast/tools/flycast/README.md)
serial=()
if [ "${HALO_DC_DISC:-}" = network_mp ]; then
	(cd "$stage/maps" && cksum ./*.map ./*.dcm 2>/dev/null) | cksum | awk '{ printf "%08x\n", $1 }' > "$stage/maps_hash.txt"
	serial=(-s HALO-NET)
fi
# (--stage-only: the disc's files, the network disc's maps hash among them, and no more)
[ "$stage_only" = 1 ] && { echo "$stage"; exit 0; }
# (after the maps: build.py's check reads their trim reports; NINJA_JOBS
# limits ninja's jobs when several builds build at once)
ninja ${NINJA_JOBS:+-j "$NINJA_JOBS"} -C "$build"
# a --sample-profile build's functions, for its pages (dc_sample_profile.c)
if grep -q -- '--sample-profile' "$build/build_options.txt" 2>/dev/null; then
	python3 -I "$root/dreamcast/tools/profile_symbols.py" write "$build/halo.elf" "$stage/PROFFN.BIN"
fi
# (the title GDMenu shows: a hardware disc's scene and commit, so discs on the
# GDEMU's card can be told apart; the boot header holds up to 128 characters).
# DISC_TITLE sets it instead (a swap folder's "NN SHORT NAME"): set here, as
# the image is made, never patched into the image afterwards (a GDI's tracks
# are raw sectors whose error correction a patch leaves wrong: the disc
# doesn't boot, 2026-10-23)
title="HALO DC TEST"
if [ -n "$hardware" ]; then
	title="HALO $(git -C "$root" rev-parse --short HEAD) $(printf '%s' "$hardware" | tr '[:lower:]' '[:upper:]')"
fi
[ -n "${DISC_TITLE:-}" ] && title="$DISC_TITLE"
if [ "$gdi" = 1 ]; then
	rm -rf "$build/gdi"
	mkdir -p "$build/gdi"
	"$mkdcdisc" --no-banner -q --allow-overwrite -F gdi --gdi-truncate -e "$build/halo-stripped.elf" ${serial[@]+"${serial[@]}"} \
		-D "$stage" -n "$title" -a "HALO PORT" -o "$build/gdi/disc.gdi"
	echo "$build/gdi/disc.gdi"
else
	"$mkdcdisc" --no-banner -q --allow-overwrite -e "$build/halo-stripped.elf" ${serial[@]+"${serial[@]}"} \
		-D "$stage" -n "$title" -a "HALO PORT" -o "$build/halo-test.cdi"
	echo "$build/halo-test.cdi"
fi
if [ -n "$hardware" ]; then
	sha="$(git -C "$root" rev-parse --short HEAD)"
	filed="$root/build/hardware/$sha/$hardware"
	mkdir -p "$filed"
	# (a disc filed again is written as new files: the old ones may be hard
	# links in a swap folder, which a copy over them would change too)
	find "$filed" -maxdepth 1 -type f -delete
	if [ "$gdi" = 1 ]; then
		cp "$build/gdi/"* "$filed/"
	else
		cp "$build/halo-test.cdi" "$filed/halo.cdi"
	fi
	cp "$build/halo.elf" "$filed/halo.elf"
	{
		echo "commit: $(git -C "$root" rev-parse HEAD)"
		echo "scene: $hardware"
		echo "made: $(date '+%Y-%m-%d %H:%M')"
		echo "build.py: $(cat "$build/build_options.txt" 2>/dev/null)"
		echo "TRIM_ARGS: ${TRIM_ARGS:-}"
		echo "CONVERT_ARGS: ${CONVERT_ARGS:-}"
		[ -n "${CONVERT_ARGS_ui:-}" ] && echo "CONVERT_ARGS_ui: $CONVERT_ARGS_ui"
		echo "maps: $*"
		for file in "$stage"/*; do
			[ -f "$file" ] || continue
			case "$file" in *.BIN) continue ;; esac
			echo "--- $(basename "$file")"
			cat "$file"
		done
	} > "$filed/options.txt"
	if [ "$gdi" = 1 ]; then echo "$filed/disc.gdi"; else echo "$filed/halo.cdi"; fi
fi
