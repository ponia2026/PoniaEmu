// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
//
// The frontend's door to PoniaIdent (https://github.com/ponia2026/PoniaIdent, pulled in by CMake, never copied into this tree):
// "which core should run this arcade romset, and which ones next if it refuses".
//
// The answer pack is built into the program as a resource. It takes about 120 MB once it is loaded, so it is loaded in the
// background while the frontend is up and let go as soon as a game starts (the frontend stays alive during a game).
// Without the pack, or in a build without PoniaIdent, every call says "nothing to add" and the launch stays what it was.
#pragma once

#include <QString>

#include <string>
#include <vector>

class IdentService {
public:
    struct Advice {
        std::vector<std::string> cores;  // core ids, best first; the player tries them in this order
        QString set;                     // the set the archive was recognised as
        QString confidence;              // "certain" or "probable"
        bool verified = false;           // the first core's own list accounts for the whole romset
    };

    static IdentService& instance();

    // Starts loading the pack on a worker thread. Safe to call again at any time: it does nothing when the pack is there or on its way.
    void preload();
    // Lets go of the pack (the memory is needed by the game that is about to start).
    void release();
    bool ready() const;

    // `system_key`: the system the frontend decided on (ponia_systems.h); `folder_name`: the first folder level the ROM sits in,
    // which only tells an "arcade" folder (no hint about the core) from one named after MAME. Only MAME-family files are looked up:
    // a game that declares the FBNeo family is taken at its word, as PoniaIdent's guide says.
    // False when there is nothing to add: pack not loaded (yet), another kind of system, unreadable or unknown archive, weak answer.
    bool advise(const QString& archive_path, const std::string& system_key, const QString& folder_name, Advice& out);

private:
    IdentService();
    struct Impl;
    Impl* m;
};
