// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Equuleus Works
// poniaplay command-line wrapper (Linux/desktop).
#include <cstdio>
#include <cstdlib>

#include "ponia_play.h"
#include "backend/platform/CrashHandler.h"

int main(int argc, char** argv)
{
    platform::install_crash_handler();   // a core or the host dying on a signal should leave a stack behind
    const int rc = ponia_play(argc, argv);
    // A core can leave C++ static destructors behind that crash while the process exits (flycast jumps through a
    // stale pointer there, so every Dreamcast session ended with SIGSEGV and the frontend reported "the external
    // program has crashed"). Everything the player owns is already torn down at this point, so leave without
    // running the remaining atexit work.
    std::fflush(nullptr);
    std::_Exit(rc);
}
