#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Equuleus Works
#
# Build, test and package PoniaEmu for Linux. Runs inside Debian 12 (bookworm) for the target architecture, which sets
# the oldest supported system (Qt 6.4.2, glibc 2.36): natively in CI (a container on an x86_64 or arm64 machine), or in a
# bookworm chroot on a build machine (armhf: under qemu-user, slow but the same result).
#
#   sh etc/release/build_linux.sh <x86_64|arm64|armhf>
#
# Environment:
#   INSTALL_DEPS=1   install the build dependencies with apt first (CI containers start empty)
#   SKIP_TESTS=1     do not build and run the unit tests
#   BUILD_DIR        build folder (default build-linux-<arch>)
#   DIST_DIR         where the package is written (default dist)
#   CMAKE_EXTRA      extra arguments for the CMake configure step
#
# Package: dist/PoniaEmu_v<version>-<date>.<commit>_linux-<arch>.tar.gz holding bin/ lib/ share/ relative to the
# installation prefix (/usr/local), which is what etc/linux/install.sh and the in-app updater unpack.
# Bundled cores: those list_cores reports for this target as built by PoniaCore, allowed for commercial use and at most
# BUNDLE_MAX_KB; the others are downloaded by the program on first use.
set -eu

ARCH=${1:?usage: build_linux.sh <x86_64|arm64|armhf>}
case "$ARCH" in x86_64|arm64|armhf) ;; *) echo "unknown architecture: $ARCH" >&2; exit 2 ;; esac
TARGET="linux-$ARCH"
SRC=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${BUILD_DIR:-$SRC/build-$TARGET}
DIST=${DIST_DIR:-$SRC/dist}
PREFIX=/usr/local
BUNDLE_MAX_KB=1000
CORES_URL=https://github.com/ponia2026/PoniaCore/releases/download/cores-latest
DOLPHIN_SYS_URL=https://buildbot.libretro.com/assets/system/Dolphin.zip
PPSSPP_SYS_URL=https://buildbot.libretro.com/assets/system/PPSSPP.zip

say() { printf '\n=== %s\n' "$*"; }

if [ "${INSTALL_DEPS:-0}" = 1 ]; then
    say "Installing the build dependencies"
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends \
        build-essential cmake ninja-build git curl ca-certificates unzip zip file binutils \
        qt6-base-dev qt6-base-dev-tools qt6-base-private-dev qt6-declarative-dev qt6-declarative-dev-tools \
        qt6-5compat-dev qt6-multimedia-dev qt6-svg-dev qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools \
        qt6-shadertools-dev qt6-qpa-plugins libqt6opengl6-dev libqt6sql6-sqlite \
        libsdl2-dev zlib1g-dev libgl-dev libegl-dev libgles-dev libdrm-dev libgbm-dev libxkbcommon-dev
    # QML modules the tests load at run time; a missing one only shows up as a failing test
    for p in qml6-module-qtquick qml6-module-qtqml-workerscript qml6-module-qtquick-window qml6-module-qttest \
             qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtquick-layouts \
             qml6-module-qt5compat-graphicaleffects qml6-module-qtmultimedia; do
        apt-get install -y -qq --no-install-recommends "$p" >/dev/null 2>&1 || echo "note: $p is not available"
    done
fi

# The version header counts the commits; a checkout owned by another user is refused by git without this
git config --global --add safe.directory "$SRC" 2>/dev/null || true

say "Configure ($TARGET)"
# shellcheck disable=SC2086
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" ${CMAKE_EXTRA:-}

say "Build"
cmake --build "$BUILD"

if [ "${SKIP_TESTS:-0}" != 1 ]; then
    say "Unit tests"
    QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD" --output-on-failure
fi

say "Stage"
STAGE="$BUILD/stage"
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$BUILD"
ROOT="$STAGE$PREFIX"
[ -x "$ROOT/bin/poniaemu" ] && [ -x "$ROOT/bin/poniaplay" ] || { echo "poniaemu or poniaplay missing from the install" >&2; exit 1; }

say "Bundled cores"
LIST="$BUILD/list_cores"
g++ -std=c++17 -O1 -I "$SRC/src/libretro-host" -o "$LIST" "$SRC/etc/tools/list_cores.cpp"
"$LIST" "$TARGET" cores | tee "$BUILD/cores.txt"
CORE_DIR="$ROOT/lib/poniaemu/cores"
TMP="$BUILD/dl"
rm -rf "$TMP"; mkdir -p "$TMP"
while read -r core source license kb; do
    [ "$source" = poniacore ] && [ "$license" = commercial-ok ] && [ "$kb" -le "$BUNDLE_MAX_KB" ] || continue
    echo "bundling $core ($kb kB)"
    curl -fsSL --retry 3 -o "$TMP/$core.zip" "$CORES_URL/${core}_libretro_$TARGET.so.zip"
    mkdir -p "$CORE_DIR"
    unzip -o -q "$TMP/$core.zip" -d "$CORE_DIR"
    [ -f "$CORE_DIR/${core}_libretro.so" ] || { echo "$core: ${core}_libretro.so not in the archive" >&2; exit 1; }
done < "$BUILD/cores.txt"
# The GameCube core needs its Sys folder; the program unpacks this on first use
if grep -q '^dolphin ' "$BUILD/cores.txt"; then
    mkdir -p "$ROOT/share/poniaemu/packs"
    curl -fsSL --retry 3 -o "$ROOT/share/poniaemu/packs/Dolphin.zip" "$DOLPHIN_SYS_URL"
fi
# The PSP core needs its data files (PPSSPP/ppge_atlas.zim and the fonts), same deal
if grep -q '^ppsspp ' "$BUILD/cores.txt"; then
    mkdir -p "$ROOT/share/poniaemu/packs"
    curl -fsSL --retry 3 -o "$ROOT/share/poniaemu/packs/PPSSPP.zip" "$PPSSPP_SYS_URL"
fi

say "Strip"
for f in "$ROOT"/bin/* "$CORE_DIR"/*.so; do
    [ -f "$f" ] && strip --strip-unneeded "$f" 2>/dev/null || true
done
file "$ROOT/bin/poniaemu"

say "Package"
NAME=$(sh "$SRC/etc/android/apk-name.sh" "$BUILD" "_$TARGET" tar.gz)
mkdir -p "$DIST"
PARTS="bin share"
[ -d "$ROOT/lib" ] && PARTS="bin lib share"
# shellcheck disable=SC2086
tar -C "$ROOT" --owner=0 --group=0 -czf "$DIST/$NAME" $PARTS
tar -tzf "$DIST/$NAME" | grep -qx 'bin/poniaemu' || { echo "bin/poniaemu missing from the package" >&2; exit 1; }
ls -l "$DIST/$NAME"
echo "$DIST/$NAME"
