#!/usr/bin/env bash
# Builds WUMS (WiiUModuleSystem, the library that builds Aroma modules) from external/WiiUModuleSystem and installs it into
# $DEVKITPRO/wums. Run tools/fetch-externals.sh first.
#
#   tools/install-wums.sh                    # install into $DEVKITPRO/wums
#   DESTDIR=/some/dir tools/install-wums.sh  # install under /some/dir (does not touch $DEVKITPRO)
#
# It also fixes one trap in WUMS's build rules. The rule that turns an .rpl into a .wms writes the two signature bytes with
#   printf '\xAF\xFE'
# but on Debian/Ubuntu /bin/sh is dash, whose printf does not understand \x: it writes the literal characters, the module is
# built without any error, and Aroma's loader silently ignores it. The octal form '\257\376' works in every shell. The script
# patches the installed copy and then checks that the rule is right.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/tools/wiiu-env.sh"
SRC="${EXTERNAL_DIR:-$ROOT/external}/WiiUModuleSystem"
[ -f "$SRC/Makefile" ] || { echo "WiiUModuleSystem not found in $SRC: run tools/fetch-externals.sh first"; exit 1; }
: "${DEVKITPRO:?DEVKITPRO is not set}"
DEST="${DESTDIR:-}$DEVKITPRO/wums"

# Build in a scratch copy so the checkout stays clean.
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
cp -a "$SRC/." "$WORK/"
rm -rf "$WORK/.git"
"$ROOT/tools/wiiu-make.sh" -C "$WORK" install DESTDIR="${DESTDIR:-}"

RULES="$DEST/share/wums_rules"
[ -f "$RULES" ] || { echo "ERROR: $RULES was not installed"; exit 1; }
sed -i "s/printf '\\\\xAF\\\\xFE'/printf '\\\\257\\\\376'/" "$RULES"
grep -q "printf '\\\\257\\\\376'" "$RULES" || { echo "ERROR: could not patch the signature rule in $RULES"; exit 1; }
echo "installed WUMS in $DEST (signature rule patched for dash)"
