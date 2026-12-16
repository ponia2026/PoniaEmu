#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Equuleus Works
#
# Fallback, normally not needed (the workflow builds armhf too): add an armhf Linux package built on a build machine to a
# release the workflow has already published, for example when the cloud armhf build is broken.
# Safe to run again: the file is replaced and its line in SHA256SUMS.txt is written once.
#
#   sh etc/release/add_armhf.sh <tag> <path to PoniaEmu_v..._linux-armhf.tar.gz>
#
# Build the package first, from the tagged commit, in a Debian 12 armhf chroot (see etc/release/build_linux.sh), e.g.:
#   sudo mkdir -p /chroot/bookworm-armhf/src && sudo mount --bind "$PWD" /chroot/bookworm-armhf/src
#   sudo chroot /chroot/bookworm-armhf sh -c 'cd /src && sh etc/release/build_linux.sh armhf'
#   sudo umount /chroot/bookworm-armhf/src
set -eu

R=ponia2026/PoniaEmu
TAG=${1:?usage: add_armhf.sh <tag> <package>}
PKG=${2:?usage: add_armhf.sh <tag> <package>}
NAME=$(basename "$PKG")
# File names carry the program version, not the tag (a pre-release tag such as v1.1.0-rc1 has v1.1.0 files)
case "$NAME" in PoniaEmu_v*_linux-armhf.tar.gz) ;; *) echo "$NAME is not an armhf package" >&2; exit 1 ;; esac
tar -tzf "$PKG" | grep -qx 'bin/poniaemu' || { echo "$NAME has no bin/poniaemu" >&2; exit 1; }

gh release view "$TAG" --repo $R >/dev/null || { echo "release $TAG does not exist (yet)" >&2; exit 1; }
# Same commit as the published files? (the stamp is the date.commit part of the names)
STAMP=$(printf '%s\n' "$NAME" | sed -e 's/^PoniaEmu_[^-]*-//' -e 's/_linux-armhf\.tar\.gz$//')
gh release view "$TAG" --repo $R --json assets -q '.assets[].name' | grep -q "$STAMP" \
    || echo "warning: no other file of $TAG has the stamp $STAMP (built from another commit?)"

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
gh release download "$TAG" --repo $R -p SHA256SUMS.txt -D "$T"
grep -v '_linux-armhf\.tar\.gz$' "$T/SHA256SUMS.txt" > "$T/sums.new" || true
(cd "$(dirname "$PKG")" && sha256sum "$NAME") >> "$T/sums.new"
mv "$T/sums.new" "$T/SHA256SUMS.txt"
echo "--- SHA256SUMS.txt:"; cat "$T/SHA256SUMS.txt"
gh release upload "$TAG" --repo $R "$PKG" "$T/SHA256SUMS.txt" --clobber

echo "--- check: download again and verify"
mkdir "$T/v"
gh release download "$TAG" --repo $R -p "$NAME" -p SHA256SUMS.txt -D "$T/v"
(cd "$T/v" && grep " $NAME\$" SHA256SUMS.txt | sha256sum -c -)
echo "--- what install.sh finds for armhf:"
curl -fsSL "https://api.github.com/repos/$R/releases/tags/$TAG" | grep -o "https://[^\"]*_linux-armhf\.tar\.gz" | head -1
