#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 ponia2026
#
# Fill in the release notes template (etc/release/notes.md.in) and check them against the files that are going to be attached.
#
#   sh etc/release/make_notes.sh <tag> <file-id> [dist-folder] > notes.md
#
#   tag      release tag, for example v1.1.0 or v1.1.0-rc1 (the title shows it without the "v"; download links use it)
#   file-id  what follows "PoniaEmu_" in the file names, for example v1.1.0-YYYYMMDD.<commit>. It comes from the files, not
#            from the tag: a pre-release tag (v1.1.0-rc1) still carries files named after the program version (v1.1.0).
#   dist     optional: folder holding the files to attach; every file name the notes mention must exist there
set -eu

TAG=${1:?usage: make_notes.sh <tag> <file-id> [dist-folder]}
FILEID=${2:?usage: make_notes.sh <tag> <file-id> [dist-folder]}
DIST=${3:-}
HERE=$(cd "$(dirname "$0")" && pwd)
# The "What's new" list of this version. The notes carry the English one; the release also gets whats-new.json with every
# language in changes/ (made by the workflow), from which the app's update dialog picks the language of the app.
CHANGES="$HERE/changes/en.md"
[ -s "$CHANGES" ] || { echo "make_notes.sh: $CHANGES is missing or empty" >&2; exit 1; }
# The core packs carry the program version only (PoniaCores_vX.Y.Z_linux-arm64.tar.xz), not the build stamp and commit of the other
# files: vX.Y.Z-<stamp>.<commit> -> vX.Y.Z
PACKID=${FILEID%%-*}
OUT=$(sed -e "s/@TAG@/$TAG/g" -e "s/@FILEID@/$FILEID/g" -e "s/@PACKID@/$PACKID/g" -e "s/@VERSION@/${TAG#v}/g" "$HERE/notes.md.in" \
    | awk -v f="$CHANGES" '$0 == "@CHANGES@" { while ((getline l < f) > 0) print l; next } { print }')

if printf '%s\n' "$OUT" | grep -q '@[A-Z]*@'; then
    echo "make_notes.sh: unfilled placeholder left in the template" >&2
    exit 1
fi

if [ -n "$DIST" ]; then
    missing=0
    for name in $(printf '%s\n' "$OUT" | grep -o '\(PoniaEmu\|PoniaCores\)_[A-Za-z0-9._-]*\.\(apk\|tar\.gz\|tar\.xz\)' | sort -u); do
        [ -f "$DIST/$name" ] || { echo "make_notes.sh: the notes mention $name, which is not in $DIST" >&2; missing=1; }
    done
    [ "$missing" = 0 ] || exit 1
fi

printf '%s\n' "$OUT"
