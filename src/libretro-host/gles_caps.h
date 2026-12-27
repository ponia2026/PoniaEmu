// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 ponia2026
//
// What OpenGL ES the GPU offers, asked from EGL without a window or a context, so both the player (to refuse a core's request for ES 3 it
// cannot get) and the frontend (to hide the systems that need ES 3) can ask it. A header on its own: the frontend does not link the player.
#pragma once

#if (defined(__ANDROID__) || defined(__arm__) || defined(__aarch64__)) && !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace ponia {

// The highest OpenGL ES major version the GPU offers, read from its EGL configs: 3 when some config can render OpenGL ES 3, 2 when only
// ES 2 configs exist (Mali-400 and Mali-450 boards), 0 when it cannot be told (EGL cannot be asked, or not on an ARM device): then
// nothing is refused or hidden because of it. The answer is worked out once.
inline int gles_major_available() {
#if (defined(__ANDROID__) || defined(__arm__) || defined(__aarch64__)) && !defined(_WIN32)
    static const int version = [] {
        void* egl = dlopen("libEGL.so", RTLD_NOW);
        if (!egl) egl = dlopen("libEGL.so.1", RTLD_NOW);
        if (!egl) return 0;
        using GetDisplay = void* (*)(void*);
        using Initialize = unsigned (*)(void*, int*, int*);
        using ChooseConfig = unsigned (*)(void*, const int*, void**, int, int*);
        const auto get_display = reinterpret_cast<GetDisplay>(dlsym(egl, "eglGetDisplay"));
        const auto initialize = reinterpret_cast<Initialize>(dlsym(egl, "eglInitialize"));
        const auto choose = reinterpret_cast<ChooseConfig>(dlsym(egl, "eglChooseConfig"));
        if (!get_display || !initialize || !choose) return 0;
        void* display = get_display(nullptr);   // EGL_DEFAULT_DISPLAY
        int major = 0, minor = 0;
        if (!display || !initialize(display, &major, &minor)) return 0;   // the display is left initialized: SDL initializes it again
        const int kRenderableType = 0x3040, kNone = 0x3038, kEs2Bit = 0x0004, kEs3Bit = 0x0040;
        int n2 = 0, n3 = 0;
        const int es2[] = { kRenderableType, kEs2Bit, kNone };
        const int es3[] = { kRenderableType, kEs3Bit, kNone };
        const bool ok2 = choose(display, es2, nullptr, 0, &n2) != 0 && n2 > 0;
        if (!ok2) return 0;   // not even ES 2 can be told: do not guess
        const bool ok3 = choose(display, es3, nullptr, 0, &n3) != 0 && n3 > 0;
        return ok3 ? 3 : 2;
    }();
    return version;
#else
    return 0;
#endif
}

} // namespace ponia
