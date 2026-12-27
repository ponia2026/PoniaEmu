// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
//
// Which folder holds the BIOS files of a game. The folders the person added as game folders (game_dirs.txt) are the roots of the
// trees the games live in, and a tree keeps its BIOS in its own root: Ponia.Roms/BIOS in a Ponia library, `bios` beside the system
// folders on an EmuELEC / EmulationStation drive. The folder that holds the game is the root; Ponia.Roms/BIOS is where the search falls
// back to when the root has none (the same search the player makes without being told, see src/libretro-host/bios_sync.h).
#pragma once

#include <QString>
#include <QStringList>


namespace bios_folder {

// The BIOS folder of the game file `game_file`, or an empty string. `roots` are the game folders the person added.
//   1. in the root that holds the game (the longest one that is a parent of the file): `BIOS`, `bios` or `Bios` inside it, and
//      then beside it, for the person who added a single system folder (a `bios` next to `fbneo` on an EmuELEC drive);
//   2. otherwise what the player finds by itself: Ponia.Roms/BIOS, or a folder named bios above the game's own folder.
QString find(const QStringList& roots, const QString& game_file);

// The same with the folders from game_dirs.txt
QString find(const QString& game_file);

} // namespace bios_folder
