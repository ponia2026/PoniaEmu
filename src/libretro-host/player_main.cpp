// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 ponia2026
// Android entry point: SDLActivity (PlayerActivity) loads libponia_player.so and calls SDL_main.
// (SDLActivity creates its "SDLThread" with a 64 MB stack — see SDLActivity.java — so big cores (N64, Dreamcast) do not overflow.)
#include "ponia_play.h"
#include <SDL.h>

#include <cstdio>
#include <cstring>
#include <string>

// The player runs as an activity of its own, so the frontend never sees the exit code of ponia_play() the way it does for the Linux process.
// The code is left in <save dir>/.last_exit instead; the frontend reads it when it is back on the screen and words the problem for the player.
extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv)
{
    const int code = ponia_play(argc, argv);
    std::string save_dir;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--save-dir") == 0)
            save_dir = argv[i + 1];
    }
    if (!save_dir.empty()) {
        if (FILE* f = std::fopen((save_dir + "/.last_exit").c_str(), "w")) {
            std::fprintf(f, "%d\n", code);
            std::fclose(f);
        }
    }
    return code;
}
