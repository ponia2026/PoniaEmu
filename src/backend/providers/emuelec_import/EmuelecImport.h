// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>


// EmuELEC / EmulationStation -> Ponia metadata conversion, the same rules as PoniaMDM (backend/ponia_mdm/converters/emuelec.py and
// writer.py): one metadata.ponia.txt per system folder, written with the same header line as PoniaMDM, so a file written here and one
// written by PoniaMDM are interchangeable.
namespace emuelec_import {

// The platform of the Ponia folder scheme a system folder belongs to ("MAME", "FBNeo", "FC", ...), empty when the name means nothing.
// Spellings of several front ends are understood (famicom/nes/fc, megadrive/genesis, cps2 -> FBNeo, arcade -> MAME).
QString platform_from_folder(const QString& folder_name);

// True when a folder or file name marks modified games ("hack", or the Chinese words for a modified version).
bool is_hack(const QString& name);

// A readable title from a file name: no extension, no "(region)" or "[tag]" groups, no hack marker.
QString title_from(const QString& file_name);

// A core name as EmuELEC writes it ("mame2003_plus", "mame") as a core id of this program ("mame" is the current MAME, "mamearcade").
QString core_id(const QString& emuelec_core);

// Converts one system folder: the games its gamelist.xml lists (`gamelist` may be empty), then the files of the folder the
// gamelist does not name, when the platform is known and the extension is one it uses. `system_default` is "<core> <source>", the
// core the system's definition makes the default (PoniaIdent L0) and where that comes from ("emuelec@v4.8"), written as the collection's
// `x-core-default`. `game_cores` holds the games' own <core> of the gamelist as PoniaIdent's declare_emuelec reads it, by the path
// relative to the system folder; each is written as that game's `x-core` (PoniaIdent METADATA.md).
// Returns the file content, or an empty string when the folder holds no game. `warnings` receives one line per entry left out,
// `notes` what is only worth knowing (how many games the gamelist lists that are not in the folder).
QString convert_system(const QString& system_dir, const QString& gamelist, const QString& system_default,
                       const QHash<QString, QString>& game_cores, QStringList* warnings = nullptr, QStringList* notes = nullptr);

} // namespace emuelec_import
