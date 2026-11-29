#!/bin/bash
# Packages a JXMPOSE build made natively in MSYS2 (UCRT64) into a folder and a zip:
#   <dest>/bin                   JXMPOSE.exe, the scanners, every DLL it needs
#   <dest>/lib/<program>N/...    backends, surfaces, panners, LV2, vamp, suil
#   <dest>/share/<program>N/...  data and configuration (Windows looks for both under share)
# The layout follows tools/x-win/package.sh; Ardour finds it relative to bin/ at run time.
# Usage: tools/x-win/package-msys2.sh <dest folder>
set -e
cd "$(dirname "$0")/../.."
DEST=${1:?destination folder}
PREFIX=${MINGW_PREFIX:-/ucrt64}

val() { grep -E "^$1 = " build/c4che/_cache.py | sed -E "s/^$1 = '(.*)'/\1/"; }
NAME=$(val PROGRAM_NAME)
DIR=$(echo "$NAME" | tr '[:upper:]' '[:lower:]')$(val MAJOR)
EXE=$(ls -t build/gtk2_ardour/ardour-*.exe | head -n1)
echo "packaging $NAME ($DIR) from $EXE into $DEST"

rm -rf "$DEST"
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
# waf runs in Windows' Python: it needs the destination as a Windows path (/tmp would be D:\tmp)
./waf install --destdir="$(cygpath -m "$STAGE")" >/dev/null
# where the data landed (the prefix may add folders under the destination)
SHARE=$(find "$STAGE" -type d -path "*/share/$DIR" | head -n1)
[ -n "$SHARE" ] || { echo "no share/$DIR in the install:"; find "$STAGE" -maxdepth 4 -type d; exit 1; }
ROOT=$(dirname "$(dirname "$SHARE")")
echo "installed into $ROOT"

mkdir -p "$DEST/bin" "$DEST/share" "$DEST/lib"
cp "$EXE" "$DEST/bin/$NAME.exe"
# the program's own libraries live next to the exe on Windows
find build/libs build/gtk2_ardour -maxdepth 3 -name '*.dll' \
	! -path '*/backends/*' ! -path '*/surfaces/*' ! -path '*/panners/*' ! -path '*/LV2/*' \
	! -path '*/vamp*' ! -name 'clearlooks.dll' ! -name 'suil_win_in_gtk2.dll' -exec cp {} "$DEST/bin/" \;
cp build/libs/fst/ardour-vst-scanner.exe build/libs/fst/ardour-vst3-scanner.exe "$DEST/bin/" 2>/dev/null || true
cp build/session_utils/*-*.exe "$DEST/bin/" 2>/dev/null || true
cp build/luasession/ardour*-lua.exe "$DEST/bin/" 2>/dev/null || true

# plug-in folders: backends, surfaces, panners, LV2 (JX and ACE plugins), vamp, suil
A="$DEST/lib/$DIR"
mkdir -p "$A/backends" "$A/surfaces" "$A/panners" "$A/vamp" "$A/suil"
find build/libs/backends -name '*.dll' -exec cp {} "$A/backends/" \;
find build/libs/surfaces -name '*.dll' -exec cp {} "$A/surfaces/" \;
find build/libs/panners -name '*.dll' -exec cp {} "$A/panners/" \;
cp -r build/libs/LV2 "$A/"
cp build/libs/vamp-plugins/*ardourvampplugins*.dll "$A/vamp/libardourvampplugins.dll" 2>/dev/null || true
cp build/libs/vamp-pyin/*ardourvamppyin*.dll "$A/vamp/libardourvamppyin.dll" 2>/dev/null || true
cp build/libs/tk/suil/suil_win_in_gtk2.dll "$A/suil/" 2>/dev/null || true
mkdir -p "$DEST/lib/gtk-2.0/engines"
cp build/libs/clearlooks-newer/clearlooks.dll "$DEST/lib/gtk-2.0/engines/libclearlooks.la" 2>/dev/null || true
# LV2 core vocabulary (lilv needs it to understand any plugin)
for b in "$PREFIX"/lib/lv2/*.lv2; do
	mkdir -p "$A/LV2/$(basename "$b")"
	cp "$b"/*.ttl "$A/LV2/$(basename "$b")/"
done

# data: share/<dir> plus etc/<dir> merged into it
cp -r "$SHARE" "$DEST/share/"
[ -d "$ROOT/etc/$DIR" ] && cp -r "$ROOT/etc/$DIR"/* "$DEST/share/$DIR/"
[ -d "$ROOT/share/locale" ] && cp -r "$ROOT/share/locale" "$DEST/share/"
cp gtk2_ardour/icons/cursor_square/* "$DEST/share/$DIR/icons/" 2>/dev/null || true
cp COPYING "$DEST/share/"
find "$DEST" -name '*.dll.a' -delete

# every DLL from MSYS2 that any of our binaries load (recursively); Windows' own DLLs are left out
deps() { ntldd -R "$@" 2>/dev/null | grep -iF "$(cygpath -w "$PREFIX")" | sed -E 's/.*=> (.*) \(0x.*/\1/' | sort -u; }
mapfile -t BINS < <(find "$DEST" \( -name '*.exe' -o -name '*.dll' \) -type f)
for i in 1 2; do
	deps "${BINS[@]}" | while IFS= read -r d; do cp -n "$(cygpath -u "$d")" "$DEST/bin/"; done
	mapfile -t BINS < <(find "$DEST" \( -name '*.exe' -o -name '*.dll' \) -type f)
done
# libjack is loaded at run time if JACK is installed, never bundled
rm -f "$DEST"/bin/libjack*.dll
strip --strip-unneeded "$DEST"/bin/*.exe "$DEST"/bin/*.dll "$A"/*/*.dll 2>/dev/null || true
echo "packaged: $(du -sh "$DEST" | cut -f1), $(ls "$DEST/bin" | wc -l) files in bin"
