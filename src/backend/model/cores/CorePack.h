// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
//
// Android: the cores that go with the APK are kept in one compressed file (assets/packs/Cores.7z, LZMA2) instead of as
// separate libraries, which would make the APK about three times bigger. This unpacks them into the cores folder the first
// time after an install or an update, where the player and the first-download logic look for cores anyway.
// On every other platform the cores come with the installation package and this does nothing.
#pragma once

#include <QString>

namespace corepack {

// Blocking: reads the 7z with the player's archive reader (src/libretro-host/archive.cpp), so run it on a worker thread.
// Returns true when cores were unpacked now, false when there was nothing to do (not Android, no pack in the APK, or the pack of
// this build is already unpacked). The pack is unpacked again for every new build: its stamp is the build's.
bool unpack_bundled(const QString& cores_dir);

} // namespace corepack
