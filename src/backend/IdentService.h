// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
//
// The frontend's door to PoniaIdent (https://github.com/ponia2026/PoniaIdent, pulled in by CMake, never copied into this tree):
// "which core should run this arcade romset, and which ones next if it refuses".
//
// Only the platform layer (L1) is used: the answer comes from the archive's file name and a small index (romset -> MAME driver file)
// that is built into the program, so no archive is opened and the answer takes microseconds. The order of cores is a starting order
// from platform rules, not a verification; the player moves on to the next core when one refuses the game.
// In a build without PoniaIdent, or without the index, every call says "nothing to add" and the launch stays what it was.
#pragma once

#include <QString>
#include <QStringList>

#include <string>
#include <vector>

class IdentService {
public:
    struct Advice {
        std::vector<std::string> cores;  // core ids, best first; the player tries them in this order
        QString platform;                // the driver the romset belongs to (for the log), e.g. "capcom/cps2"; empty when unknown
        bool declared = false;           // the first core is the one the collection declared
    };

    static IdentService& instance();

    // Loads the index on a worker thread. Safe to call again at any time: it does nothing when the index is there or on its way.
    void preload();
    bool ready() const;

    // `system_key`: the system the frontend decided on (ponia_systems.h). `declared_core`: the core the game's collection names (L0, the
    // `x-core` field), which is tried first; the platform index (L1) only adds the cores to fall back on. Without a declaration, a system of
    // the FBNeo family starts with FBNeo, and MAME starts with what the index says.
    // False when there is nothing to add: not an arcade system, or neither a declaration nor a romset the index knows.
    bool advise(const QString& archive_path, const std::string& system_key, const QString& declared_core, Advice& out);

    // The other romsets an arcade game needs to start (a parent, a bios, a device set), looked up by name only.
    struct Needs {
        QStringList elsewhere;   // archives found in another folder of the collection: the player must be told about them
        QStringList missing;     // romset names found nowhere: what the person playing is told when the game does not start
    };
    // Looks for each needed `<name>.zip` / `.7z` next to the game, in the Ponia.Roms/BIOS folder (what the player already
    // sees), then in the other folders one level below the folder that holds the game's folder. Only file names are compared,
    // no archive is opened; the listing of those other folders is kept for a few minutes. False when nothing is needed.
    bool needs(const QString& archive_path, Needs& out);

private:
    IdentService();
    struct Impl;
    Impl* m;
};
