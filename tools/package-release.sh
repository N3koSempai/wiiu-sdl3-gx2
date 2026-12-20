#!/usr/bin/env bash
# Assembles the files of a release from the products of tools/ci-build.sh and checks them. It only PACKAGES: it does not build.
#
#   tools/ci-build.sh                                   # build everything from the commit you are releasing
#   tools/package-release.sh --tested-on-hardware=<sha256 of the sdl3.wms that passed the console round>
#   tools/package-release.sh --allow-untagged ...       # dry run: skip the "HEAD must be the release tag" check
#
# Output: workspace/release/<version>/
#   sdl3-module-<version>.zip         for users: unzip at the root of the SD card (sdl3.wms in its Aroma folder, licenses, install notes)
#   wiiu-sdl3-gx2-<version>-1.tar.gz  the static package for developers
#   libSDL3_module-<version>.tar.gz   the import library for developers (zlib)
#   RELEASE_NOTES.md, SHA256SUMS
#
# It refuses to continue unless: you passed --tested-on-hardware=<sha256> and the sdl3.wms to be released has exactly that hash (so the file that
# ships is byte for byte the one that ran on a console), the tree is clean and HEAD is the tag v<version>, the products come from HEAD, the release notes have no DRAFT marker, and the
# module does not contain a local path, diagnostic code or a wrong license.
set -euo pipefail
cd "$(dirname "$0")/.."
HW=""; TAGGED=1
for a in "$@"; do case "$a" in --tested-on-hardware=*) HW="${a#*=}";; --allow-untagged) TAGGED=0;; -h|--help) sed -n 2,19p "$0"; exit 0;; *) echo "unknown option: $a"; exit 1;; esac; done
die() { echo "REFUSED: $*" >&2; exit 1; }

VER="$(sed -n 's/^pkgver=\([0-9][0-9.]*\).*/\1/p' packaging/wiiu-sdl3-gx2/PKGBUILD | head -1)"
[ -n "$VER" ] || die "could not read the version from the PKGBUILD"
ART=workspace/ci-artifacts
NOTES="docs/releases/$VER.md"

[ -n "$HW" ] || die "pass --tested-on-hardware=<sha256 of the sdl3.wms that passed the console round> (a green CI build is not enough)"
for f in "$ART/sdl3.wms" "$ART/libSDL3_module.a" "$ART/BUILT_FROM"; do [ -f "$f" ] || die "$f is missing: run tools/ci-build.sh first"; done
ls "$ART"/wiiu-sdl3-gx2-"$VER"-*.tar.gz >/dev/null 2>&1 || die "the static package for $VER is missing in $ART: run tools/ci-build.sh first"
WMS_SHA="$(sha256sum "$ART/sdl3.wms" | cut -d" " -f1)"
[ "$WMS_SHA" = "$HW" ] || die "the sdl3.wms to release has sha256 $WMS_SHA, but the one tested on the console had $HW: test the file that will be published"
[ -f "$NOTES" ] || die "write the release notes in $NOTES"
! grep -q "DRAFT" "$NOTES" || die "$NOTES still has a DRAFT marker: review it and remove the marker"

HEAD_SHA="$(git rev-parse HEAD)"
[ "$(sed -n 1p "$ART/BUILT_FROM")" = "$HEAD_SHA" ] || die "the products in $ART were not built from HEAD ($HEAD_SHA): run tools/ci-build.sh again"
[ "$(sed -n 2p "$ART/BUILT_FROM")" = "clean" ] || die "the products were built from a tree with uncommitted changes"
[ -z "$(git status --porcelain)" ] || die "the working tree has uncommitted changes"
if [ $TAGGED = 1 ]; then
  [ "$(git rev-parse "v$VER^{commit}" 2>/dev/null || true)" = "$HEAD_SHA" ] || die "HEAD is not the tag v$VER (create it, or use --allow-untagged for a dry run)"
fi

# --- checks on the module: decompress the sections of the .wms and look inside (the RPL keeps them zlib-compressed) ---
python3 -I - "$ART/sdl3.wms" "$HOME" "$PWD" <<'PY' || die "the module failed its content checks (see above)"
import struct, sys, zlib
path, home, cwd = sys.argv[1], sys.argv[2].encode(), sys.argv[3].encode()
d = open(path, 'rb').read()
assert d[:4] == b'\x7fELF' and d[5] == 2, "not a big-endian ELF/RPL"
assert d[9:11] == b'\xaf\xfe', "missing the WUMS signature (AF FE at offset 9): Aroma would ignore this module silently"
shoff, shentsize, shnum = struct.unpack('>I', d[0x20:0x24])[0], struct.unpack('>H', d[0x2e:0x30])[0], struct.unpack('>H', d[0x30:0x32])[0]
blob = b''
for i in range(shnum):
    o = shoff + i * shentsize
    _, _, flags, _, off, size = struct.unpack('>IIIIII', d[o:o + 24])
    if size == 0: continue
    raw = d[off:off + size]
    if flags & 0x08000000:                       # SHF_DEFLATED: 4-byte size, then a zlib stream
        try: raw = zlib.decompress(raw[4:])
        except Exception: pass
    blob += raw
# Only THIS machine's paths: a generic "/home/" would also flag devkitPro's own newlib, whose assert strings carry the path of the machine that built it.
bad = [m for m in (home + b'/', cwd) if len(m) > 1 and m in blob]
assert not bad, "the module contains paths of the build machine: %r" % bad
assert b'GPL-3.0-or-later' in blob, "the module's license metadata is not GPL-3.0-or-later"
assert b'__wrap_' not in blob, "the module has diagnostic --wrap code (built with DIAG=1?)"
print("module checks: signature ok, %d bytes of sections scanned, no local paths, license metadata ok, no diagnostic code" % len(blob))
PY

# --- assemble ---
OUTD="workspace/release/$VER"; rm -rf "$OUTD"; mkdir -p "$OUTD" "$OUTD/stage"
S="$OUTD/stage"
mkdir -p "$S/user/wiiu/environments/aroma/modules"
cp "$ART/sdl3.wms" "$S/user/wiiu/environments/aroma/modules/sdl3.wms"
cp -r licenses "$S/user/licenses"
cp docs/INSTALL.md "$S/user/INSTALL.md"
cat > "$S/user/README.txt" <<EOT
SDL3 module for the Wii U, version $VER

Unzip this archive at the ROOT of your SD card (sd:/): it puts sdl3.wms in wiiu/environments/aroma/modules/. Then restart the console
into Aroma. Apps that need the module tell you so if it is missing. Full instructions: INSTALL.md.

sdl3.wms is conveyed under the GPL-3.0-or-later (it incorporates WiiUModuleSystem code); the texts and the notice are in licenses/.
Source code, and how to rebuild it: https://github.com/N3koSempai/wiiu-sdl3-gx2 (tag v$VER).
EOT
python3 -I - "$S/user" "$OUTD/sdl3-module-$VER.zip" <<'PY'
import os, sys, zipfile
src, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for r, _, fs in sorted(os.walk(src)):
        for f in sorted(fs):
            p = os.path.join(r, f); z.write(p, os.path.relpath(p, src))
PY
cp "$ART"/wiiu-sdl3-gx2-"$VER"-*.tar.gz "$OUTD/"
mkdir -p "$S/lib/libSDL3_module-$VER"
cp "$ART/libSDL3_module.a" "$S/lib/libSDL3_module-$VER/"
cp LICENSE "$S/lib/libSDL3_module-$VER/LICENSE"
cat > "$S/lib/libSDL3_module-$VER/README.txt" <<EOT
Import library of the SDL3 module (version $VER): link your app with it instead of SDL; the SDL headers come from the wiiu-sdl3-gx2 package.
zlib license (see LICENSE). The module itself (sdl3.wms) is a separate download under the GPL-3.0-or-later. Guide: docs/GETTING_STARTED.md in the repository.
EOT
tar -C "$S/lib" -czf "$OUTD/libSDL3_module-$VER.tar.gz" "libSDL3_module-$VER"
sed "s/{{WMS_SHA256}}/$WMS_SHA/g" "$NOTES" > "$OUTD/RELEASE_NOTES.md"   # the notes name the exact module file that was tested
! grep -q "{{" "$OUTD/RELEASE_NOTES.md" || die "the release notes still have an unfilled {{placeholder}}"
rm -rf "$S"
( cd "$OUTD" && sha256sum *.zip *.tar.gz RELEASE_NOTES.md > SHA256SUMS )
echo "$WMS_SHA  wiiu/environments/aroma/modules/sdl3.wms  (inside sdl3-module-$VER.zip; the file that passed the console round)" >> "$OUTD/SHA256SUMS"
echo; echo "release $VER ready in $OUTD:"; ls -la "$OUTD" | awk 'NR>1{print "  "$5"  "$9}'
