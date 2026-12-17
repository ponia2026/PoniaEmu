// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Equuleus Works
// poniaplay command-line wrapper (Linux/desktop).
#include "ponia_play.h"
#include "backend/platform/CrashHandler.h"

int main(int argc, char** argv)
{
    platform::install_crash_handler();   // a core or the host dying on a signal should leave a stack behind
    return ponia_play(argc, argv);
}
