#!/bin/bash
# librghook-entry.so for Entry Evo / EntryNav2 head units (Linux 3.12, EGLIBC 2.15, ARMv7 hard-float): src/rgentry.c, which compiles in
# rghook.c (the iAP2 route-guidance decoder), plus src/rgchs.c + src/rgchsdraw.cpp (the 1.5.x pictures through clusterhud) and the
# clusterhud client library from a clusterhud checkout (CLUSTERHUD_SRC: its entrynav2 branch). Emulation only so far.
# Linked with -z defs against the unit's own libraries (ENTRY_ROOTFS, a copy of its root file system; never in git), so a name the unit
# does not export fails the build. Output in plugin/entrynav2/: librghook-cinemo.so (the preload for CARPLAY), librghook-entry.so (the same
# fed over TCP, for emulation), and the clusterhud service copied from the checkout.
set -e
cd "$(dirname "$0")"
die() { echo "build_entrynav2.sh: $*" >&2; exit 1; }
CHS=${CLUSTERHUD_SRC:-../clusterhud}
ROOT=${ENTRY_ROOTFS:-$HOME/.hmiemu-old/c05-work/entryevo/rootfs-3bb8}
[ -f "$CHS/include/clusterhud.h" ] || die "no clusterhud checkout at $CHS (set CLUSTERHUD_SRC=)"
[ -f "$ROOT/lib/libc-2.15.so" ] || die "no copy of the unit's root file system at $ROOT (set ENTRY_ROOTFS=)"
LLD=${LLD:-$(command -v ld.lld || ls $HOME/.rustup/toolchains/*/lib/rustlib/*/bin/gcc-ld/ld.lld 2>/dev/null | head -1)}
[ -x "$LLD" ] || die "ld.lld not found (set LLD=)"
OUT=plugin/entrynav2
B=out/entrynav2
rm -rf "$B"; mkdir -p "$OUT" "$B"
CF=(-target armv7-unknown-linux-gnueabihf -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard -ffreestanding -fPIC -Os
    -mno-unaligned-access -fno-exceptions -fno-rtti -nostdlib)
CHSF=("${CF[@]}" -std=gnu99 -w -DCHS_LINUX -DRGHOOK_CHS -I"$CHS/include" -I"$CHS/src/proto" -I"$CHS/src/port" -Isrc)
objs=()
for f in "$CHS"/src/client/*.c "$CHS"/src/maneuver/maneuver.c "$CHS"/src/port/*.c; do
  o=$B/chs-$(basename "$f" .c).o; clang "${CHSF[@]}" -c "$f" -o "$o"; objs+=("$o")
done
clang "${CHSF[@]}" -c src/rgchs.c -o $B/rgchs.o
clang "${CF[@]}" -w -fvisibility=hidden -DRGHOOK_CHS -I"$CHS/include" -Isrc -c src/rgchsdraw.cpp -o $B/rgchsdraw.o
clang "${CF[@]}" -std=gnu99 -w -DRGHOOK_CHS -Isrc -c src/rgentry.c -o $B/rgentry.o
"$LLD" -shared --hash-style=both -z noexecstack -soname librghook-entry.so -o $OUT/librghook-entry.so \
  $B/rgentry.o $B/rgchs.o $B/rgchsdraw.o "${objs[@]}" \
  -z defs -L"$ROOT/lib" -l:libc.so.6 -l:libdl.so.2 -l:libpthread.so.0 -l:librt.so.1 -l:libgcc_s.so.1
echo "$OUT/librghook-entry.so: $(wc -c < $OUT/librghook-entry.so) bytes"
# the same inside Cinemo's CARPLAY (src/rgcinemo.c: CinemoCreateIAP interposed, route guidance turned on; the TCP feed only with RGHOOK_FEED)
clang "${CF[@]}" -std=gnu99 -w -DRGHOOK_CHS -Isrc -c src/rgcinemo.c -o $B/rgcinemo.o
"$LLD" -shared --hash-style=both -z noexecstack -soname librghook-cinemo.so -o $OUT/librghook-cinemo.so \
  $B/rgcinemo.o $B/rgchs.o $B/rgchsdraw.o "${objs[@]}" \
  -z defs -L"$ROOT/lib" -l:libc.so.6 -l:libdl.so.2 -l:libpthread.so.0 -l:librt.so.1 -l:libgcc_s.so.1
echo "$OUT/librghook-cinemo.so: $(wc -c < $OUT/librghook-cinemo.so) bytes"
# the clusterhud service for Entry Evo, as plugin/ carries the QNX one: from the checkout's own Entry Evo build (TARGET=entrynav2 ./build.sh
# there), with its version and its optional systemd unit
for f in libclusterhud-svc.so clusterhud.version clusterhud.service; do
  [ -s "$CHS/plugin/entrynav2/$f" ] || die "$CHS/plugin/entrynav2/$f missing: run TARGET=entrynav2 ./build.sh in $CHS first"
  cp "$CHS/plugin/entrynav2/$f" $OUT/
done
echo "clusterhud service $(cat $OUT/clusterhud.version) (Entry Evo) copied from $CHS/plugin/entrynav2"
