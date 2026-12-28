// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 ponia2026
// Where the BIOS folder of a game is looked for. This is the one copy of the search: the player (bios_sync.h) and the frontend
// (src/backend/BiosFolder.cpp) both use it. It only works on '/' separated path strings and asks the caller whether a path is a
// directory, so it has no platform dependency.
#pragma once
#include <string>

namespace ponia {

inline std::string bios_parent_of(const std::string& p) {
    const size_t s = p.find_last_of('/');
    return s == std::string::npos ? std::string() : p.substr(0, s);
}

// `BIOS`, `bios` or `Bios` inside `dir`, or an empty string
template <class IsDir>
std::string bios_named_in(const std::string& dir, IsDir is_dir) {
    for (const char* name : { "/BIOS", "/bios", "/Bios" })
        if (is_dir(dir + name)) return dir + name;
    return std::string();
}

// Go up at most 6 levels from `start_dir` (the folder of the game) and, at each level, look for Ponia.Roms/BIOS (the level itself named
// Ponia.Roms, or one next to the game folders), and for a folder named bios above the game's own folder: that is where an EmuELEC /
// EmulationStation drive keeps its BIOS, beside the system folders, laid out like Libretro's system directory. The nearest one wins.
// Returns an empty string when not found.
template <class IsDir>
std::string find_bios_upwards(const std::string& start_dir, IsDir is_dir) {
    std::string cur = start_dir;
    for (int i = 0; i < 6 && !cur.empty(); ++i, cur = bios_parent_of(cur)) {
        const size_t s = cur.find_last_of('/');
        if (cur.substr(s == std::string::npos ? 0 : s + 1) == "Ponia.Roms" && is_dir(cur + "/BIOS")) return cur + "/BIOS";
        // Libraries that keep the BIOS next to the game folders instead of above them (Roms.PC + Ponia.Roms side by side)
        if (is_dir(cur + "/Ponia.Roms/BIOS")) return cur + "/Ponia.Roms/BIOS";
        // Not in the game's own folder (a system may have a folder of that name for its own files)
        if (i >= 1) {
            const std::string found = bios_named_in(cur, is_dir);
            if (!found.empty()) return found;
        }
    }
    return std::string();
}

} // namespace ponia
