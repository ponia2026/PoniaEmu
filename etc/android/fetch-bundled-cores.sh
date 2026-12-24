#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 ponia2026
#
# Download the Libretro cores that are bundled with the APK into the Android project's libs/arm64-v8a/. The file names must be lib<core>_libretro.so
# (native libraries inside an APK must be named lib*.so; the frontend and the player both look for the lib-prefixed name and, when found, do not ask to download).
#
# Bundling rule: a platform packs the cores of every system it offers. PoniaEmu is free of charge, without ads, purchases or donations,
# so a core's non-commercial license (snes9x, genesis_plus_gx, fbneo, mame2003_plus, mame2010) is no longer a reason to keep it out of the
# package (the license text still goes with it), and size is not either: 32-bit Android is not a weak platform.
# Two forms: the small commercial-ok cores stay lib*.so in the APK (about 10 MB compressed); all the others (fbneo, snes9x, genesis_plus_gx,
# mame2003_plus, flycast, ppsspp, dolphin, melondsds, mednafen_pce, and mame2010 as an extra) are ONE 7z, assets/packs/Cores.7z, unpacked
# by the app at the first start (see the end of this script).
# Full MAME (mamearcade, 257 MB) is neither bundled nor offered by default: it recognises only a handful of romsets the other cores miss.
#
# Usage: fetch-bundled-cores.sh [output dir]   default: src/app/platform/android/libs/arm64-v8a
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/../../src/app/platform/android/libs/arm64-v8a}
ABI=${ABI:-arm64-v8a}   # use ABI=armeabi-v7a for 32-bit (the output dir must then be given separately)
BASE=https://buildbot.libretro.com/nightly/android/latest/${ABI}
mkdir -p "$OUT"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

# Which cores does this ABI use? Ask the same tables the program uses (src/libretro-host/ponia_cores.h) through list_cores, so a core
# that no system needs on this ABI (for example Dolphin on 32-bit ARM) is not packed. The candidates below are only what MAY be packed.
case "$ABI" in
    arm64-v8a) PONIA_TARGET=android-v8a ;;
    armeabi-v7a) PONIA_TARGET=android-v7a ;;
    *) echo "unknown ABI $ABI" >&2; exit 1 ;;
esac
g++ -std=c++17 -I "$HERE/../../src/libretro-host" -o "$TMP/list_cores" "$HERE/../tools/list_cores.cpp"
USED=" $("$TMP/list_cores" "$PONIA_TARGET" cores | cut -d' ' -f1 | tr '\n' ' ') "
echo "cores used on $PONIA_TARGET:$USED"

# "download name:name inside the APK" - the Android build of mupen64plus_next is called mupen64plus_next_gles3
# retro8 is the PICO-8 fallback core: no system maps to it, so it is always packed.
for pair in fceumm gambatte mgba melonds mednafen_pce_fast pcsx_rearmed stella a5200 prosystem retro8 \
            yabasanshiro applewin dosbox_pure mupen64plus_next_gles3:mupen64plus_next; do
    dl=${pair%%:*}; id=${pair##*:}
    case "$USED" in
        *" $id "*) ;;
        *) if [ "$id" != retro8 ]; then echo "skip $id: not used on $PONIA_TARGET"; continue; fi ;;
    esac
    curl -fsSL -m 300 -o "$TMP/$dl.zip" "$BASE/${dl}_libretro_android.so.zip"
    unzip -oq "$TMP/$dl.zip" -d "$TMP"
    mv "$TMP/${dl}_libretro_android.so" "$OUT/lib${id}_libretro.so"
    echo "lib${id}_libretro.so  $(wc -c < "$OUT/lib${id}_libretro.so") bytes"
done

# Sys folder needed by the GameCube (Dolphin core) (GPL, about 3 MB compressed): put into the APK's assets/packs/; the player unpacks it into the system directory the first time GameCube is run
ASSETS=${2:-$HERE/../../src/app/platform/android/assets/packs}
mkdir -p "$ASSETS"
case "$USED" in
    *" dolphin "*)
        curl -fsSL -m 300 -o "$ASSETS/Dolphin.zip" https://buildbot.libretro.com/assets/system/Dolphin.zip
        echo "assets/packs/Dolphin.zip  $(wc -c < "$ASSETS/Dolphin.zip") bytes" ;;
    *) echo "skip assets/packs/Dolphin.zip: Dolphin is not used on $PONIA_TARGET" ;;
esac
# The PSP core draws its on-screen text from a data pack (about 10 MB); the player unpacks it from here the first time the core runs, and the
# app does not ask for a download when it is in the APK. A failed fetch only means the app downloads it when a PSP game needs it, as before.
case "$USED" in
    *" ppsspp "*)
        if curl -fsSL -m 300 -o "$ASSETS/PPSSPP.zip" https://buildbot.libretro.com/assets/system/PPSSPP.zip; then
            echo "assets/packs/PPSSPP.zip  $(wc -c < "$ASSETS/PPSSPP.zip") bytes"
        else
            rm -f "$ASSETS/PPSSPP.zip"; echo "warning: PPSSPP.zip could not be fetched, it is left out of the APK"
        fi ;;
    *) echo "skip assets/packs/PPSSPP.zip: PPSSPP is not used on $PONIA_TARGET" ;;
esac

# ---- the compressed core pack ----
# Every other core this ABI uses (the ones above are the small ones that stay as lib*.so) travels as ONE 7z (LZMA2) in
# assets/packs/Cores.7z, which is about a third smaller than the same cores as zip files. The app unpacks it into its cores folder the first
# time after an install or an update (src/backend/model/cores/CorePack.cpp). Inside the archive the cores have the names the app looks for
# (<id>_libretro.so), not lib*.so, so Android does not load them from the APK by itself.
# Which of them: what this ABI uses (list_cores above) - the rule is that a platform packs the cores of every system it offers - plus
# two extras, mame2003_plus and mame2010: no system of a 64-bit ABI uses them by default, but PoniaIdent names them as the first or the
# next core to try for the old MAME romsets, so a core it can recommend has to be on the device. Full MAME is not packed. A core that
# cannot be fetched is left out with a warning; the app then downloads it when a game needs it, as it did before.
SEVENZ=$(command -v 7z || command -v 7zz || command -v 7za || true)
PACK_DIR="$TMP/pack"; mkdir -p "$PACK_DIR"
PACK_N=0
for core in fbneo snes9x genesis_plus_gx mame2003_plus flycast ppsspp dolphin melondsds mednafen_pce mame2010; do
    case "$USED" in
        *" $core "*) ;;
        *) if [ "$core" != mame2010 ] && [ "$core" != mame2003_plus ]; then echo "skip $core: not used on $PONIA_TARGET"; continue; fi ;;
    esac
    if curl -fsSL -m 600 -o "$TMP/$core.zip" "$BASE/${core}_libretro_android.so.zip" \
       && unzip -oq "$TMP/$core.zip" -d "$TMP" && [ -f "$TMP/${core}_libretro_android.so" ]; then
        mv "$TMP/${core}_libretro_android.so" "$PACK_DIR/${core}_libretro.so"
        PACK_N=$((PACK_N + 1))
        echo "pack: $core $(wc -c < "$PACK_DIR/${core}_libretro.so") bytes"
    else
        echo "warning: $core is not available for $ABI, left out of the pack"
    fi
done
rm -f "$ASSETS/Cores.7z"
if [ "$PACK_N" -gt 0 ]; then
    [ -n "$SEVENZ" ] || { echo "7z is needed to make assets/packs/Cores.7z (package p7zip-full)" >&2; exit 1; }
    (cd "$PACK_DIR" && "$SEVENZ" a -t7z -m0=lzma2 -mx=9 -ms=on "$ASSETS/Cores.7z" ./*_libretro.so >/dev/null)
    echo "assets/packs/Cores.7z  $(wc -c < "$ASSETS/Cores.7z") bytes ($PACK_N cores)"
fi

# ---- fake08 (the main PICO-8 core; the buildbot has no Android build, so it must be built by yourself) ----
# Source: https://github.com/jtothebell/fake-08 (MIT). NDK r25:
#   cd platform/libretro/jni && ndk-build APP_ABI=arm64-v8a APP_PLATFORM=android-23
# Output libs/arm64-v8a/libfake08.so (about 1.7 MB) -> copy it to src/app/platform/android/libs/arm64-v8a/libfake08_libretro.so
# Why not retro8: retro8 does not support compressed (pxa) cartridges (Islander and others show a black screen).
