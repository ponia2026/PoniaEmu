#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 ponia2026
#
# Builds PoniaEmu-qt64-armhf.tar.gz: the Qt 6.4 runtime that the armhf package is built against, for systems whose own Qt
# is a different version (for example Debian 13 with Qt 6.8). etc/linux/install.sh downloads it on such a system.
#
#   sh etc/release/build_qt64_armhf.sh <armhf Debian 12 root> <output dir>
#
# The tree is installed next to the program (<prefix>/lib/poniaemu/qt64) and holds lib/, plugins/ and qml/.
set -eu

ROOT="${1:?usage: build_qt64_armhf.sh <armhf Debian 12 root> <output dir>}"
OUT="${2:?usage: build_qt64_armhf.sh <armhf Debian 12 root> <output dir>}"
SUDO=""
[ "$(id -u)" -eq 0 ] || SUDO="sudo"
LIBDIR="$ROOT/usr/lib/arm-linux-gnueabihf"

# The same runtime packages install.sh puts on a Debian 12 system.
$SUDO chroot "$ROOT" env DEBIAN_FRONTEND=noninteractive apt-get install -y -q \
    libqt6core6 libqt6gui6 libqt6network6 libqt6qml6 libqt6quick6 libqt6core5compat6 libqt6sql6 libqt6sql6-sqlite \
    libqt6svg6 qt6-image-formats-plugins qt6-qpa-plugins libqt6multimedia6 libqt6multimediaquick6 \
    qml6-module-qtqml qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-window qml6-module-qtquick-templates qml6-module-qtquick-timeline \
    qml6-module-qtqml-workerscript qml6-module-qtqml-models qml6-module-qt-labs-qmlmodels \
    qml6-module-qtmultimedia qml6-module-qt5compat-graphicaleffects

STAGE="$(mktemp -d)"
trap '$SUDO rm -rf "$STAGE"' EXIT
Q="$STAGE/qt64"
mkdir -p "$Q/lib" "$Q/plugins" "$Q/qml"

# Qt and ICU only: everything else (glib, harfbuzz, pcre2 ...) keeps its soname across Debian 12 and 13 and comes from the system.
cp -a "$LIBDIR"/libQt6*.so.6* "$LIBDIR"/libicu*.so.72* "$Q/lib/"
cp -a "$LIBDIR/qt6/plugins/." "$Q/plugins/"
cp -a "$LIBDIR/qt6/qml/." "$Q/qml/"

# Not needed at run time
rm -rf "$Q/plugins/designer" "$Q/plugins/qmltooling" "$Q/plugins/printsupport"
find "$Q/qml" -name '*.qmltypes' -delete
rm -f "$Q/lib/libicutest.so"* "$Q/lib/libicutu.so"* "$Q/lib/libicuio.so"*

mkdir -p "$OUT"
tar -C "$STAGE" -czf "$OUT/PoniaEmu-qt64-armhf.tar.gz" qt64
( cd "$OUT" && sha256sum PoniaEmu-qt64-armhf.tar.gz > PoniaEmu-qt64-armhf.tar.gz.sha256 )
ls -l "$OUT"/PoniaEmu-qt64-armhf.tar.gz
