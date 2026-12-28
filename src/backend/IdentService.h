// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
//
// The frontend's door to PoniaIdent (https://github.com/ponia2026/PoniaIdent, pulled in by CMake, never copied into this tree):
// "which core should run this arcade romset, and which ones next if it refuses".
//
// The answer is PoniaIdent's resolve_core: L0 is what the game's metadata says (its core fields, read by metadata_cores() as
// PoniaIdent's METADATA.md defines them), L1 the archive's file name against a small index (romset -> MAME driver file) built into
// the program, and L3: the game's own runs (x-core-tested) and the table of real runs per build that PoniaIdent keeps (built in, read
// for the build this program runs on; runs on other builds only count as a hint). No archive is opened. The order is
// a starting order, not a verification; the player moves on to the next core when one refuses the game.
// In a build without PoniaIdent, or without the index, the declared core alone is used and the launch stays what it was.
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
        bool declared = false;           // the metadata names a core for this game or its collection
        QString confidence;              // how sure the first core is: high | medium | low | none
        QString decided_by;              // the layer that decided the first core: L0 | L1 | L3
        QString reason;                  // PoniaIdent's sentence on why (for the log)
    };

    // The core fields of one game's metadata (PoniaIdent METADATA.md), as the metadata reader kept them
    struct GameCores {
        QString core;             // x-core: a core chosen for this game
        QString core_default;     // x-core-default of the game, or of its collection block
        QString core_tested;      // x-core-tested: one run per line, "<core> <target> ok|fails [<date>]"
        bool has_generator = false;   // the file names the program that wrote it ("# generator:" line)
    };

    static IdentService& instance();

    // Loads the index on a worker thread. Safe to call again at any time: it does nothing when the index is there or on its way.
    void preload();
    bool ready() const;

    // `system_key`: the system the frontend decided on (ponia_systems.h); only arcade systems get an answer. Without any core field, a
    // system of the FBNeo family has FBNeo as its default (a default only: a driver rule of the index can replace it).
    // False when there is nothing to add: not an arcade system, or neither a core field nor a romset the index knows.
    bool advise(const QString& archive_path, const std::string& system_key, const GameCores& fields, Advice& out);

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
