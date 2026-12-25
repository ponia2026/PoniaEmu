// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include <QString>
#include <QStringList>
#include <utility>
#include <vector>


// Pegasus -> Ponia metadata conversion, the same rules as PoniaMDM (backend/ponia_mdm/ponia_rules.py and metafile.py),
// so that a file written here and a file written by PoniaMDM are interchangeable: both start with the same header line,
// which is how either tool recognises a generated file.
namespace pegasus_import {

using Pairs = std::vector<std::pair<QString, QString>>;
using Sections = std::vector<std::pair<QString, Pairs>>;   // kind ("collection" or "game") -> key/value pairs

extern const QString HEADER;

// Parse Pegasus-style metadata text. Continuation lines are joined to the previous value with '\n'.
Sections parse(const QString& text);

// Serialize with CRLF line endings (as PoniaMDM does); `header` is written first when not empty.
QString dump(const Sections& sections, const QString& header);

// A converted file written by an earlier version of this import, before the declared core was kept as `x-core`: converting its
// source again adds what it lacks. A file someone else wrote (another header) or one that already has `x-core` is not touched.
bool is_outdated_conversion(const QString& converted_text);

// The Libretro core a launch command names, as a core id of this program ("mame" means full MAME, "mamearcade"); empty when none.
QString declared_core(const QString& launch);

// Apply the field rules: drop `launch` (the core it names is kept as `x-core`), drop placeholder values, normalise dates and ratings.
// `warnings` receives one entry per value that could not be interpreted (kept or dropped as PoniaMDM does).
Sections convert(const Sections& sections, QStringList* warnings = nullptr);

// True when the metadata was written for a front-end setup that launches games through its own emulator
// (RetroArch on Windows or Android, or any Android `am start` / Windows `{env.appdir}` command):
// such launch commands cannot work here, so the file is worth converting.
bool has_foreign_launch(const Sections& sections);

// An arcade pack that splits its games by genre ("<genre> arcade"), or whose folder is named after an engine ("FBNEO STG V"), is renamed to
// the engine's collection of the Ponia folder scheme: "Arcade - FBNeo" / "Arcade - MAME", with " hack" for a modified-games folder, plus the
// matching shortname and sort-by. Collections of the same name merge into one card, so the packs of several folders end up together.
// The engine is read from the collection's `launch`, so call this before convert() drops it. `folder_name` is the folder holding the file.
void merge_arcade_collections(Sections& sections, const QString& folder_name);

// Returns the converted file content, or an empty string when the text is not a foreign pack.
QString convert_if_foreign(const QString& text, QStringList* warnings = nullptr, const QString& folder_name = QString());

} // namespace pegasus_import
