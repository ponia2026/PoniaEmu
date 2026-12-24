#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 ponia2026
#
# Build the core pack of one Linux architecture: every core the program uses on that target, in one archive, so that a first
# run does not have to download hundreds of MB from servers that are slow or blocked in some countries.
#
#   sh etc/release/build_core_pack.sh <x86_64|arm64|armhf>
#
# Environment:
#   DIST_DIR         where the pack is written (default dist)
#   BUILD_DIR        work folder (default build-cores-<arch>)
#   PACK_MAX_KB      leave out the cores bigger than this (default 60000: the full MAME core is about 250 MB and stays a download)
#
# Pack: dist/PoniaCores_v<version>_linux-<arch>.tar.xz holding lib/poniaemu/cores/*_libretro.so, relative to the installation
# prefix, so it unpacks the same way as the program package. Cores are separate programs and do not link Qt, so one pack
# serves every package of that architecture (the armhf qt6.4 and qt6.8 packages share it).
#
# Each core keeps its own license (see NOTICE.md and the license file of the core). The pack is free of charge; it carries the
# license text of every core in it (share/poniaemu/licenses/cores/) and is not offered with any payment, donation or advertising.
set -eu

ARCH=${1:?usage: build_core_pack.sh <x86_64|arm64|armhf>}
case "$ARCH" in x86_64|arm64|armhf) ;; *) echo "unknown architecture: $ARCH" >&2; exit 2 ;; esac
TARGET="linux-$ARCH"
SRC=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${BUILD_DIR:-$SRC/build-cores-$ARCH}
DIST=${DIST_DIR:-$SRC/dist}
PACK_MAX_KB=${PACK_MAX_KB:-60000}
CORES_URL=https://github.com/ponia2026/PoniaCore/releases/download/cores-latest
case "$ARCH" in
    arm64)  BB=aarch64 ;;
    armhf)  BB=armv7-neon-hf ;;
    x86_64) BB=x86_64 ;;
esac

say() { printf '\n=== %s\n' "$*"; }

VERSION=$(sed -n 's/^set(PONIA_VERSION "\(.*\)")/\1/p' "$SRC/cmake/PoniaVersion.cmake")
[ -n "$VERSION" ] || { echo "no version in cmake/PoniaVersion.cmake" >&2; exit 1; }

say "Core list ($TARGET)"
rm -rf "$BUILD"; mkdir -p "$BUILD/dl"
g++ -std=c++17 -O1 -I "$SRC/src/libretro-host" -o "$BUILD/list_cores" "$SRC/etc/tools/list_cores.cpp"
"$BUILD/list_cores" "$TARGET" cores | tee "$BUILD/cores.txt"

ROOT="$BUILD/root"
CORE_DIR="$ROOT/lib/poniaemu/cores"
mkdir -p "$CORE_DIR"

say "Download"
: > "$BUILD/included.txt"
while read -r core source license kb; do
    if [ "$kb" -gt "$PACK_MAX_KB" ]; then
        echo "skip     $core ($kb kB is over the limit, stays a download)"
        continue
    fi
    case "$source" in
        poniacore) file=${core}_libretro_${TARGET}.so.zip; url=$CORES_URL/$file ;;
        buildbot)  name=$core
                   [ "$name" = mamearcade ] && name=mame   # the Linux buildbot names the full MAME core "mame"
                   file=${name}_libretro.so.zip
                   url=https://buildbot.libretro.com/nightly/linux/$BB/latest/$file ;;
        *) echo "skip     $core (source $source is not a Linux source)"; continue ;;
    esac
    echo "download $core ($kb kB)"
    curl -fsSL --retry 3 -o "$BUILD/dl/$file" "$url"
    unzip -o -q "$BUILD/dl/$file" -d "$CORE_DIR"
    # the buildbot core "mame" is kept under the name the program asks for
    [ "$core" = mamearcade ] && [ -f "$CORE_DIR/mame_libretro.so" ] && mv -f "$CORE_DIR/mame_libretro.so" "$CORE_DIR/mamearcade_libretro.so"
    [ -f "$CORE_DIR/${core}_libretro.so" ] || { echo "$core: ${core}_libretro.so is not in the archive" >&2; exit 1; }
    echo "$core $license" >> "$BUILD/included.txt"
done < "$BUILD/cores.txt"

say "Optional cores"
# Not every system uses these by default, but PoniaIdent names them as the first or the next core to try for the romsets they know (the
# old MAME cores), so a core it can recommend has to be on the device. Full MAME is not one of them: it is too big and only adds a handful
# of romsets. A core that cannot be had for this target is left out with a warning instead of failing the whole pack.
for core in ${EXTRA_CORES:-mame2003_plus mame2010}; do
    if [ -f "$CORE_DIR/${core}_libretro.so" ]; then   # a system of this target already brought it
        echo "have     $core"
        continue
    fi
    got=0
    for url in "$CORES_URL/${core}_libretro_${TARGET}.so.zip" "https://buildbot.libretro.com/nightly/linux/$BB/latest/${core}_libretro.so.zip"; do
        if curl -fsSL --retry 2 -o "$BUILD/dl/$core.zip" "$url" 2>/dev/null \
           && unzip -o -q "$BUILD/dl/$core.zip" -d "$CORE_DIR" 2>/dev/null \
           && [ -f "$CORE_DIR/${core}_libretro.so" ]; then
            echo "added    $core ($url)"
            echo "$core optional" >> "$BUILD/included.txt"
            got=1
            break
        fi
    done
    [ "$got" = 1 ] || echo "warning: $core is not available for $TARGET, left out of the pack"
done

say "Strip"
for f in "$CORE_DIR"/*.so; do
    [ -f "$f" ] && strip --strip-unneeded "$f" 2>/dev/null || true
done

say "Index of the pack"
# Which core is in the pack and under which license class: the installer and the notes read this, nothing else does
mkdir -p "$ROOT/share/poniaemu"
cp "$BUILD/included.txt" "$ROOT/share/poniaemu/cores-in-pack.txt"
[ -f "$SRC/NOTICE.md" ] && { mkdir -p "$ROOT/share/poniaemu/licenses/cores"; cp "$SRC/NOTICE.md" "$ROOT/share/poniaemu/licenses/cores/NOTICE.md"; }

say "Package"
NAME="PoniaCores_v${VERSION}_linux-${ARCH}.tar.xz"
mkdir -p "$DIST"
XZ_OPT="-9e -T0" tar -C "$ROOT" --owner=0 --group=0 -cJf "$DIST/$NAME" lib share
tar -tJf "$DIST/$NAME" | grep -q '^lib/poniaemu/cores/.*_libretro\.so$' || { echo "no core in the pack" >&2; exit 1; }
( cd "$DIST" && sha256sum "$NAME" > "$NAME.sha256" )
ls -l "$DIST/$NAME"
echo "$DIST/$NAME"
