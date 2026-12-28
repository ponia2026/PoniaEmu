// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 ponia2026
// ponia_play: minimal Libretro host (replaces RetroArch as the launcher of cores). Linux: thin exe (main.cpp); Android: called from PlayerActivity via JNI/SDL_main.
// Software-rendered cores only for now (hardware GL cores: TODO). SDL2 for video/audio/input.
//
// Usage: poniaplay --core X_libretro.so --content ROM [--system-dir D] [--save-dir D]
//                  [--option key=value]... [--frames N] [--shot out.ppm]

#include <deque>
#include "libretro.h"
#include "ponia_systems.h"
#include "ponia_cores.h"
#include "ponia_play.h"
#include "archive.h"
#include "bios_sync.h"

#include <SDL.h>
#include <dlfcn.h>
#ifdef __ANDROID__
#include <link.h>
#include <sys/mman.h>
#else
#include <elf.h>
#endif

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

// stderr is invisible on Android -> logcat (tag "poniaplay")
static void plog(const char* fmt, ...) {
    va_list a; va_start(a, fmt);
#ifdef __ANDROID__
    __android_log_vprint(ANDROID_LOG_INFO, "poniaplay", fmt, a);
#else
    std::vfprintf(stderr, fmt, a);
#endif
    va_end(a);
}

namespace {

// ---------- core function table ----------
struct Core {
    void* h = nullptr;
    void (*set_environment)(retro_environment_t) = nullptr;
    void (*set_video_refresh)(retro_video_refresh_t) = nullptr;
    void (*set_audio_sample)(retro_audio_sample_t) = nullptr;
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t) = nullptr;
    void (*set_input_poll)(retro_input_poll_t) = nullptr;
    void (*set_input_state)(retro_input_state_t) = nullptr;
    void (*init)() = nullptr;
    void (*deinit)() = nullptr;
    unsigned (*api_version)() = nullptr;
    void (*get_system_info)(retro_system_info*) = nullptr;
    void (*get_system_av_info)(retro_system_av_info*) = nullptr;
    void (*set_controller_port_device)(unsigned, unsigned) = nullptr;
    void (*reset)() = nullptr;
    void (*run)() = nullptr;
    size_t (*serialize_size)() = nullptr;
    bool (*serialize)(void*, size_t) = nullptr;
    bool (*unserialize)(const void*, size_t) = nullptr;
    bool (*load_game)(const retro_game_info*) = nullptr;
    void (*unload_game)() = nullptr;
    void* (*get_memory_data)(unsigned) = nullptr;
    size_t (*get_memory_size)(unsigned) = nullptr;
} core;

template<typename T> bool sym(T& fn, const char* name) {
    fn = reinterpret_cast<T>(dlsym(core.h, name));
    if (!fn) plog("poniaplay: missing symbol %s\n", name);
    return fn != nullptr;
}

#ifdef __ANDROID__
// On Android 9, bionic's tmpfile() ignores TMPDIR and always writes to /data/local/tmp (the app has no permission) -> returns NULL, and a core that then fwrite(NULL)s aborts
// (retro_serialize_size of yabasanshiro and AppleWin both hit this). After the core is loaded, its tmpfile entry in the GOT is replaced with our version:
// create a temporary file in the save directory and unlink it at once (it disappears when closed, same semantics as tmpfile).
std::string g_tmp_dir = ".";
#endif
bool g_tmp_patched = false;
#ifdef __ANDROID__
FILE* ponia_tmpfile() {
    std::string p = g_tmp_dir + "/.ponia-tmp-XXXXXX";
    std::vector<char> b(p.begin(), p.end()); b.push_back(0);
    int fd = mkstemp(b.data());
    if (fd < 0) return nullptr;
    unlink(b.data());
    FILE* f = fdopen(fd, "w+b");
    if (!f) close(fd);
    return f;
}
struct TmpPatchCtx { const char* name; int patched; };
int tmp_patch_cb(struct dl_phdr_info* info, size_t, void* data) {
    auto* c = static_cast<TmpPatchCtx*>(data);
    if (!info->dlpi_name || !std::strstr(info->dlpi_name, c->name)) return 0;
    const ElfW(Dyn)* dyn = nullptr;
    for (int i = 0; i < info->dlpi_phnum; ++i)
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn)*)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
    if (!dyn) return 1;
    auto fix = [&](uintptr_t v) { return v >= info->dlpi_addr ? v : v + info->dlpi_addr; };   // some linkers have already relocated, some have not
    const ElfW(Sym)* symtab = nullptr; const char* strtab = nullptr;
    const ElfW(Rela)* jmprel = nullptr; size_t jmpsz = 0; const ElfW(Rela)* rela = nullptr; size_t relasz = 0;
    for (; dyn->d_tag != DT_NULL; ++dyn) switch (dyn->d_tag) {
        case DT_SYMTAB: symtab = (const ElfW(Sym)*)fix(dyn->d_un.d_ptr); break;
        case DT_STRTAB: strtab = (const char*)fix(dyn->d_un.d_ptr); break;
        case DT_JMPREL: jmprel = (const ElfW(Rela)*)fix(dyn->d_un.d_ptr); break;
        case DT_PLTRELSZ: jmpsz = dyn->d_un.d_val; break;
        case DT_RELA: rela = (const ElfW(Rela)*)fix(dyn->d_un.d_ptr); break;
        case DT_RELASZ: relasz = dyn->d_un.d_val; break;
        default: break;
    }
    if (!symtab || !strtab) return 1;
    auto scan = [&](const ElfW(Rela)* r, size_t sz) {
        for (size_t i = 0; r && i < sz / sizeof(ElfW(Rela)); ++i) {
            const unsigned type = ELF64_R_TYPE(r[i].r_info);
            if (type != 1025 /*GLOB_DAT*/ && type != 1026 /*JUMP_SLOT*/) continue;
            const char* nm = strtab + symtab[ELF64_R_SYM(r[i].r_info)].st_name;
            if (std::strcmp(nm, "tmpfile") != 0) continue;
            void** slot = (void**)(info->dlpi_addr + r[i].r_offset);
            const long pg = sysconf(_SC_PAGESIZE);
            void* page = (void*)((uintptr_t)slot & ~(uintptr_t)(pg - 1));
            if (mprotect(page, pg, PROT_READ | PROT_WRITE) == 0) { *slot = (void*)&ponia_tmpfile; ++c->patched; }
        }
    };
    scan(jmprel, jmpsz); scan(rela, relasz);
    return 1;
}
void patch_core_tmpfile(const char* path) {
    const char* base = std::strrchr(path, '/'); base = base ? base + 1 : path;
    TmpPatchCtx c{base, 0};
    dl_iterate_phdr(tmp_patch_cb, &c);
    g_tmp_patched = c.patched > 0;
    if (c.patched) plog("poniaplay: tmpfile() of %s redirected to %s (%d slot)\n", base, g_tmp_dir.c_str(), c.patched);
}
#endif

#if defined(__linux__) && !defined(__ANDROID__)
// Newer glibc (2.41) refuses to load a library whose stack header asks for an executable stack, which a core built from sources with
// assembly files that lack the no-exec-stack note gets. The request is not needed by these cores: clear it in the file's program header.
template <class Ehdr, class Phdr>
bool clear_exec_stack_in(FILE* f) {
    Ehdr eh;
    std::rewind(f);
    if (std::fread(&eh, sizeof eh, 1, f) != 1) return false;
    bool changed = false;
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        const long at = long(eh.e_phoff) + long(i) * long(eh.e_phentsize);
        Phdr ph;
        if (std::fseek(f, at, SEEK_SET) != 0 || std::fread(&ph, sizeof ph, 1, f) != 1) return changed;
        if (ph.p_type == PT_GNU_STACK && (ph.p_flags & PF_X)) {
            ph.p_flags &= ~Elf32_Word(PF_X);
            if (std::fseek(f, at, SEEK_SET) != 0 || std::fwrite(&ph, sizeof ph, 1, f) != 1) return changed;
            changed = true;
        }
    }
    return changed;
}

bool clear_exec_stack(const char* path) {
    FILE* f = std::fopen(path, "r+b");
    if (!f) return false;
    unsigned char id[EI_NIDENT];
    bool changed = false;
    if (std::fread(id, 1, sizeof id, f) == sizeof id && std::memcmp(id, ELFMAG, SELFMAG) == 0) {
        if (id[EI_CLASS] == ELFCLASS32) changed = clear_exec_stack_in<Elf32_Ehdr, Elf32_Phdr>(f);
        else if (id[EI_CLASS] == ELFCLASS64) changed = clear_exec_stack_in<Elf64_Ehdr, Elf64_Phdr>(f);
    }
    std::fclose(f);
    return changed;
}
#endif

bool load_core(const char* path) {
    core.h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
#if defined(__linux__) && !defined(__ANDROID__)
    if (!core.h) {
        const char* why = dlerror();
        if (why && std::strstr(why, "executable stack") && clear_exec_stack(path)) {
            plog("poniaplay: %s asked for an executable stack; cleared it in the file\n", path);
            core.h = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
        }
        else if (why) {
            plog("poniaplay: dlopen: %s\n", why);
            return false;
        }
    }
#endif
    if (!core.h) { plog("poniaplay: dlopen: %s\n", dlerror()); return false; }
#ifdef __ANDROID__
    patch_core_tmpfile(path);
#endif
    bool ok = true;
    ok &= sym(core.set_environment, "retro_set_environment");
    ok &= sym(core.set_video_refresh, "retro_set_video_refresh");
    ok &= sym(core.set_audio_sample, "retro_set_audio_sample");
    ok &= sym(core.set_audio_sample_batch, "retro_set_audio_sample_batch");
    ok &= sym(core.set_input_poll, "retro_set_input_poll");
    ok &= sym(core.set_input_state, "retro_set_input_state");
    ok &= sym(core.init, "retro_init");
    ok &= sym(core.deinit, "retro_deinit");
    ok &= sym(core.api_version, "retro_api_version");
    ok &= sym(core.get_system_info, "retro_get_system_info");
    ok &= sym(core.get_system_av_info, "retro_get_system_av_info");
    ok &= sym(core.set_controller_port_device, "retro_set_controller_port_device");
    ok &= sym(core.reset, "retro_reset");
    ok &= sym(core.run, "retro_run");
    ok &= sym(core.serialize_size, "retro_serialize_size");
    ok &= sym(core.serialize, "retro_serialize");
    ok &= sym(core.unserialize, "retro_unserialize");
    ok &= sym(core.load_game, "retro_load_game");
    ok &= sym(core.unload_game, "retro_unload_game");
    ok &= sym(core.get_memory_data, "retro_get_memory_data");
    ok &= sym(core.get_memory_size, "retro_get_memory_size");
    return ok;
}

// ---------- global state ----------
struct Frontend {
    std::string system_dir = ".", save_dir = ".", content_path, base_name, shot_path, screen_shot_path;
    std::map<std::string, std::string> opt_default, opt_user;
    retro_pixel_format fmt = RETRO_PIXEL_FORMAT_0RGB1555;
    unsigned width = 0, height = 0;
    float aspect = 0;
    double fps = 60, sample_rate = 44100;
    unsigned rotation = 0;

    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;
    unsigned tex_w = 0, tex_h = 0;
    SDL_AudioDeviceID audio = 0;
    bool audio_dead = false;   // the audio device stopped consuming samples: the game is paced by a timer instead of the audio queue
    SDL_GameController* pad = nullptr;
    std::vector<uint8_t> last_frame; unsigned last_pitch = 0, last_w = 0, last_h = 0;

    bool quit = false, show_fps = false;
    bool menu = false; int menu_sel = 0;   // in-game menu (hotkey + X)
    uint16_t pad_mask = 0;      // current RetroPad bitmask (as sent to the core)
    bool hotkey_held = false, hotkey_used = false;
    int res_level = 1;          // in-game internal resolution 1X..4X (hotkey + X: 1X -> 2X -> 3X -> 4X -> 1X)
    std::string core_name;      // core file base name, used to pick the resolution option
    bool var_update = false;    // tell the core that an option changed
    bool ff = false, rew = false;   // hotkey + R2 fast-forward, hotkey + L2 rewind (both held)
    bool draw_frame = true;     // false while fast-forwarding: skip presenting in-between frames
    std::deque<std::vector<uint8_t>> rbuf; size_t rbytes = 0; unsigned rcount = 0;   // rewind ring of core snapshots
    std::string osd; Uint32 osd_until = 0;   // short on-screen message
    int select_pulse = 0;       // frames left for a SELECT tap
    unsigned frames_done = 0, max_frames = 0;
    double fps_now = 0, speed_now = -1; Uint32 fps_t0 = 0; unsigned fps_n = 0;   // speed_now: emulation speed (1 = real time), measured from the audio the core produces; -1 = unknown
    // ---- hardware (OpenGL / GLES) rendering cores: they draw into our offscreen FBO, we read it back every frame ----
    bool hw_req = false;                 // the core asked for SET_HW_RENDER
    bool pixel_art_hw = false;           // a core that draws a 2D picture through OpenGL (DOSBox Pure): scale it like a software frame
    bool hw_refused_gles3 = false;       // a request for OpenGL ES 3 was refused because the GPU offers ES 2 only (see gles_major_available)
    retro_hw_render_callback hw{};       // our copy (callbacks filled in)
    SDL_GLContext hw_ctx = nullptr;      // the core own GL context (SDL renderer keeps a separate one)
    unsigned hw_fbo = 0, hw_tex = 0, hw_rb = 0, hw_w = 0, hw_h = 0;
    std::vector<uint8_t> hw_pix, hw_flip;
    // ---- zero-copy present (hardware cores): the core's FBO texture is drawn straight to the window by a shader quad ----
    bool zc = false, zc_off = false;     // zc = active; zc_off = --no-zerocopy (force the old read-back path for A/B tests)
    unsigned zc_prog = 0, zc_vbo = 0, zc_vao = 0, zc_w = 0, zc_h = 0;   // zc_w/h = size of the last frame inside hw_tex
    int zc_loc_tex = -1, zc_loc_sharp = -1, zc_loc_texel = -1, zc_loc_win = -1, zc_loc_sb = -1;
    float sharpen = 0.f;   // --sharpen: 0 = off; ~0.3..0.8 = edge sharpening applied by the present shader (zero-copy path only)
    unsigned hud_tex = 0, menu_tex = 0; int hud_tw = 0, hud_th = 0, menu_tw = 0, menu_th = 0;   // overlay textures (size as allocated on the GPU)
    unsigned cur_tex = 0;   // 1x1 white texel for the virtual cursor (zero-copy path)
    SDL_Surface* hud_surf = nullptr; SDL_Renderer* hud_ren = nullptr;      // overlays are painted on the CPU with SDL's software renderer
    SDL_Surface* menu_surf = nullptr; SDL_Renderer* menu_ren = nullptr;    // and uploaded only when their content changes
    std::string hud_key; int hud_x = 0, hud_wpx = 0, hud_hpx = 0; long long menu_key = -1;
    // ---- software cores drawn through the same GLES quad as the hardware cores (no SDL renderer, see use_sw_gl) ----
    bool sw_gl = false;
    std::vector<uint8_t> sw_rgba;   // the frame converted to RGBA bytes for glTexSubImage2D (or repacked 565 rows when the pitch has padding)
    unsigned sw_tex[3] = {0, 0, 0}; // software frames rotate through these, so an upload never touches the texture the GPU is still drawing from
    unsigned sw_tex_cur = 0;
    bool sw_tex_565 = false;        // layout of the textures above: RGB565 as delivered, or RGBA after conversion
    Uint32 tex_pf = 0;                   // pixel format of F.tex
    bool last_hw = false;
    int16_t axis[4] = {0, 0, 0, 0};   // left X/Y, right X/Y (libretro analog, -32768..32767)
    bool analog_used = false;          // the core reads RETRO_DEVICE_ANALOG: then the left stick is not also a D-pad
    int16_t ptr_x = 0, ptr_y = 0;      // RETRO_DEVICE_POINTER position over the displayed picture (-32767..32767); a mouse or a touch screen drives it
    bool ptr_down = false;             // left mouse button / finger down
    bool ptr_inside = false;           // the pointer is over the picture
    bool layout_h = false;             // NDS screen layout currently side by side (R3 toggles it for the cores that have no hotkey of their own)
    bool vcursor = false;              // NDS cores that only read RETRO_DEVICE_POINTER (melonds, desmume2015): the player makes the pointer from the left stick and draws a cursor
    float vcx = 0.f, vcy = 0.5f;       // virtual cursor over the picture, -1..1 (starts in the middle of the lower screen)
    bool vc_active = false;            // the virtual cursor (not the mouse) owns the pointer
    int last_mx = -1, last_my = -1;    // last mouse position, to notice the mouse moving
    bool cursor_on_left = false;      // melondsds: the left stick drives the touch cursor (the core reads the right one) and the south face button clicks (= its R2)
    unsigned latch = 0;          // RetroPad bits pressed since the last poll (a tap shorter than one poll interval must still reach the core)
    bool debug_input = false;    // --debug-input: log what SDL delivers and what the core asks for
    bool no_ffrew = false;       // Dolphin: fast-forward / rewind disabled (freezes on some devices)
    bool no_serialize = false;   // core crashes in retro_serialize (tmpfile): no rewind / save states
} F;

// Set when a core says that content it needs is missing. Cores report this in different words and some of them carry on
// with an empty screen (FBNeo shows its own red error page), so the player has to notice it here, not by looking at the
// picture. The text goes to the user in plain words; nothing is guessed from the video output.
bool g_core_reported_missing_files = false;
bool g_core_named_romset = false;   // set when FBNeo names the romset it is loading (see the load loop)

// A core can print tens of thousands of DEBUG lines in a few seconds (the trace of an emulated CPU's interrupts), and Android's log
// then folds the lines that matter, such as which core was used. DEBUG lines of a core are left out unless asked for with
// --core-debug or PONIAPLAY_CORE_DEBUG=1; INFO, WARN and ERROR always go through.
bool g_core_debug_log = false;

// The folder the player stages a game and the sets it needs in, for the cores that read them from the game's own folder. MAME takes the
// name of that folder for the name of a system.
const char kStageDir[] = ".biosroms";

bool looks_like_missing_files(const char* msg) {
    // Only the arcade cores word this in a way that cannot mean anything else: other cores print "... is required"
    // for optional files (a BIOS) and carry on, and must not be stopped for it.
    if (F.core_name.find("fbneo") == std::string::npos && F.core_name.find("mame") == std::string::npos)
        return false;
    static const char* const patterns[] = {
        "is required",                // FBNeo: "256-p1cq.p1 is required"
        "NOT FOUND (tried in",        // MAME: "sm1.sm1 NOT FOUND (tried in mslug4 neogeo)"
        "Required files are missing", // MAME: "Fatal error: Required files are missing"
    };
    for (const char* p : patterns) if (std::strstr(msg, p)) return true;
    return false;
}

void log_cb(enum retro_log_level lvl, const char* fmt, ...) {
    static const char* n[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    if (lvl == RETRO_LOG_DEBUG && !g_core_debug_log)
        return;
    char msg[1024];
    va_list a; va_start(a, fmt); std::vsnprintf(msg, sizeof msg, fmt, a); va_end(a);
    // A game that has no driver in MAME also gets "System not found: <staging folder>", because MAME tries the folder's name as a system.
    // That says nothing about the game, and next to "Driver not found: <game>" it reads like the cause, so it is left out.
    static const std::string stage_not_found = std::string("System not found: ") + kStageDir;
    if (std::strncmp(msg, stage_not_found.c_str(), stage_not_found.size()) == 0)
        return;
    if (looks_like_missing_files(msg))
        g_core_reported_missing_files = true;
    if (std::strstr(msg, "Romset name:"))   // FBNeo: "[FBNeo] Romset name: primglex", printed only for a romset it knows
        g_core_named_romset = true;
    plog("[core %s] %s", n[lvl & 3], msg);   // go through plog: only then does it reach logcat on Android
}

std::string state_path() { return F.save_dir + "/" + F.base_name + ".state"; }
std::string sram_path() { return F.save_dir + "/" + F.base_name + ".srm"; }

bool read_file(const std::string& p, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(p.c_str(), "rb"); if (!f) return false;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? n : 0);
    size_t r = n > 0 ? std::fread(out.data(), 1, n, f) : 0; std::fclose(f);
    return r == out.size();
}
bool write_file(const std::string& p, const void* d, size_t n) {
    FILE* f = std::fopen(p.c_str(), "wb"); if (!f) return false;
    size_t w = std::fwrite(d, 1, n, f); std::fclose(f); return w == n;
}

void osd_show(const char* t);   // defined with the HUD below
void save_state() {
    if (F.no_serialize) { osd_show("NO SAVE"); return; }
    size_t n = core.serialize_size();
    if (!n) { osd_show("SAVE NOT SUPPORTED"); return; }
    std::vector<uint8_t> b(n);
    if (core.serialize(b.data(), n) && write_file(state_path(), b.data(), n)) {
        plog("poniaplay: state saved\n");
        osd_show("STATE SAVED");
    } else osd_show("SAVE FAILED");
}
void load_state() {
    if (F.no_serialize) { osd_show("NO SAVE"); return; }
    std::vector<uint8_t> b;
    if (!read_file(state_path(), b)) { osd_show("NO SAVED STATE"); return; }
    if (core.unserialize(b.data(), b.size())) {
        plog("poniaplay: state loaded\n");
        osd_show("STATE LOADED");
    } else osd_show("LOAD FAILED");
}
// ---- rewind ring: a snapshot every 3 frames, <= 64 MB / 600 entries; cores with big states (>4 MB) get no rewind ----
void rewind_capture() {
    if (F.no_serialize || F.no_ffrew) return;   // no_ffrew: do not even ask the core for its state size
    static size_t n = (size_t)-1;
    if (n == (size_t)-1) { n = core.serialize_size(); if (n > (4u << 20)) n = 0; }
    if (!n || (++F.rcount % 3)) return;
    std::vector<uint8_t> b(n);
    if (!core.serialize(b.data(), n)) return;
    F.rbytes += b.size(); F.rbuf.emplace_back(std::move(b));
    while (F.rbuf.size() > 600 || F.rbytes > (64u << 20)) { F.rbytes -= F.rbuf.front().size(); F.rbuf.pop_front(); }
}
bool rewind_step() {
    if (F.rbuf.empty()) return false;
    std::vector<uint8_t> b = std::move(F.rbuf.back()); F.rbuf.pop_back(); F.rbytes -= b.size();
    return core.unserialize(b.data(), b.size());
}

void load_sram() {
    void* m = core.get_memory_data(RETRO_MEMORY_SAVE_RAM); size_t n = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    std::vector<uint8_t> b;
    if (m && n && read_file(sram_path(), b)) std::memcpy(m, b.data(), b.size() < n ? b.size() : n);
}
void save_sram() {
    void* m = core.get_memory_data(RETRO_MEMORY_SAVE_RAM); size_t n = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (m && n) write_file(sram_path(), m, n);
}

// ---------- hardware rendering: minimal GL function table (loaded with SDL_GL_GetProcAddress, no GL headers needed) ----------
namespace gl {
typedef unsigned GLenum_t; typedef unsigned GLuint_t; typedef int GLint_t; typedef int GLsizei_t;
const GLenum_t FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, COLOR_ATTACHMENT0 = 0x8CE0, DEPTH_ATTACHMENT = 0x8D00,
               DEPTH_STENCIL_ATTACHMENT = 0x821A, DEPTH24_STENCIL8 = 0x88F0, DEPTH_COMPONENT16 = 0x81A5,
               TEXTURE_2D = 0x0DE1, RGBA = 0x1908, UNSIGNED_BYTE = 0x1401, TEXTURE_MIN_FILTER = 0x2801,
               TEXTURE_MAG_FILTER = 0x2800, NEAREST = 0x2600, PACK_ALIGNMENT = 0x0D05, FRAMEBUFFER_COMPLETE = 0x8CD5;
struct Fns {
    void (*GenFramebuffers)(GLsizei_t, GLuint_t*) = nullptr;
    void (*BindFramebuffer)(GLenum_t, GLuint_t) = nullptr;
    void (*GenTextures)(GLsizei_t, GLuint_t*) = nullptr;
    void (*BindTexture)(GLenum_t, GLuint_t) = nullptr;
    void (*TexImage2D)(GLenum_t, GLint_t, GLint_t, GLsizei_t, GLsizei_t, GLint_t, GLenum_t, GLenum_t, const void*) = nullptr;
    void (*TexParameteri)(GLenum_t, GLenum_t, GLint_t) = nullptr;
    void (*FramebufferTexture2D)(GLenum_t, GLenum_t, GLenum_t, GLuint_t, GLint_t) = nullptr;
    void (*GenRenderbuffers)(GLsizei_t, GLuint_t*) = nullptr;
    void (*BindRenderbuffer)(GLenum_t, GLuint_t) = nullptr;
    void (*RenderbufferStorage)(GLenum_t, GLenum_t, GLsizei_t, GLsizei_t) = nullptr;
    void (*FramebufferRenderbuffer)(GLenum_t, GLenum_t, GLenum_t, GLuint_t) = nullptr;
    GLenum_t (*CheckFramebufferStatus)(GLenum_t) = nullptr;
    void (*ReadPixels)(GLint_t, GLint_t, GLsizei_t, GLsizei_t, GLenum_t, GLenum_t, void*) = nullptr;
    void (*PixelStorei)(GLenum_t, GLint_t) = nullptr;
    void (*Viewport)(GLint_t, GLint_t, GLsizei_t, GLsizei_t) = nullptr;
    void (*DeleteFramebuffers)(GLsizei_t, const GLuint_t*) = nullptr;
    void (*DeleteTextures)(GLsizei_t, const GLuint_t*) = nullptr;
    void (*DeleteRenderbuffers)(GLsizei_t, const GLuint_t*) = nullptr;
} fn;

// Extra entry points for the zero-copy present path (shader quad drawn straight from the core's FBO texture).
// Loaded separately: if any is missing we just keep the old read-back path.
typedef char GLchar_t; typedef float GLfloat_t; typedef ptrdiff_t GLsizeiptr_t; typedef unsigned char GLboolean_t;
const GLenum_t VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30, COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82,
               ARRAY_BUFFER = 0x8892, STREAM_DRAW = 0x88E0, FLOAT = 0x1406, TRIANGLE_STRIP = 5, COLOR_BUFFER_BIT = 0x4000,
               BLEND = 0x0BE2, DEPTH_TEST = 0x0B71, SCISSOR_TEST = 0x0C11, CULL_FACE = 0x0B44, STENCIL_TEST = 0x0B90,
               ZERO = 0, ONE = 1, ONE_MINUS_SRC_ALPHA = 0x0303, ONE_MINUS_DST_COLOR = 0x0307, TEXTURE0 = 0x84C0, LINEAR = 0x2601, TEXTURE_WRAP_S = 0x2802,
               TEXTURE_WRAP_T = 0x2803, CLAMP_TO_EDGE = 0x812F;
struct Zc {
    GLuint_t (*CreateShader)(GLenum_t) = nullptr;
    void (*ShaderSource)(GLuint_t, GLsizei_t, const GLchar_t* const*, const GLint_t*) = nullptr;
    void (*CompileShader)(GLuint_t) = nullptr;
    void (*GetShaderiv)(GLuint_t, GLenum_t, GLint_t*) = nullptr;
    void (*GetShaderInfoLog)(GLuint_t, GLsizei_t, GLsizei_t*, GLchar_t*) = nullptr;
    void (*DeleteShader)(GLuint_t) = nullptr;
    GLuint_t (*CreateProgram)() = nullptr;
    void (*AttachShader)(GLuint_t, GLuint_t) = nullptr;
    void (*BindAttribLocation)(GLuint_t, GLuint_t, const GLchar_t*) = nullptr;
    void (*LinkProgram)(GLuint_t) = nullptr;
    void (*GetProgramiv)(GLuint_t, GLenum_t, GLint_t*) = nullptr;
    void (*UseProgram)(GLuint_t) = nullptr;
    GLint_t (*GetUniformLocation)(GLuint_t, const GLchar_t*) = nullptr;
    void (*Uniform1i)(GLint_t, GLint_t) = nullptr;
    void (*Uniform1f)(GLint_t, float) = nullptr;
    void (*Uniform2f)(GLint_t, float, float) = nullptr;
    void (*Uniform4f)(GLint_t, float, float, float, float) = nullptr;
    void (*GenBuffers)(GLsizei_t, GLuint_t*) = nullptr;
    void (*BindBuffer)(GLenum_t, GLuint_t) = nullptr;
    void (*BufferData)(GLenum_t, GLsizeiptr_t, const void*, GLenum_t) = nullptr;
    void (*BufferSubData)(GLenum_t, GLsizeiptr_t, GLsizeiptr_t, const void*) = nullptr;
    void (*EnableVertexAttribArray)(GLuint_t) = nullptr;
    void (*DisableVertexAttribArray)(GLuint_t) = nullptr;
    void (*VertexAttribPointer)(GLuint_t, GLint_t, GLenum_t, GLboolean_t, GLsizei_t, const void*) = nullptr;
    void (*DrawArrays)(GLenum_t, GLint_t, GLsizei_t) = nullptr;
    void (*ClearColor)(GLfloat_t, GLfloat_t, GLfloat_t, GLfloat_t) = nullptr;
    void (*Clear)(unsigned) = nullptr;
    void (*Enable)(GLenum_t) = nullptr;
    void (*Disable)(GLenum_t) = nullptr;
    void (*BlendFunc)(GLenum_t, GLenum_t) = nullptr;
    void (*ActiveTexture)(GLenum_t) = nullptr;
    void (*TexSubImage2D)(GLenum_t, GLint_t, GLint_t, GLint_t, GLsizei_t, GLsizei_t, GLenum_t, GLenum_t, const void*) = nullptr;
    // VAO is optional (absent on plain GLES2 / old GL): then we just rebind the buffer every frame
    void (*GenVertexArrays)(GLsizei_t, GLuint_t*) = nullptr;
    void (*BindSampler)(GLuint_t, GLuint_t) = nullptr;   // GLES3 only; optional
    void (*BindVertexArray)(GLuint_t) = nullptr;
    void (*ColorMask)(GLboolean_t, GLboolean_t, GLboolean_t, GLboolean_t) = nullptr;
} zc;
template <class T> inline bool load(T& f, const char* name) { f = (T)SDL_GL_GetProcAddress(name); return f != nullptr; }
inline bool load_zc() {
    bool ok = true;
    ok &= load(zc.CreateShader, "glCreateShader"); ok &= load(zc.ShaderSource, "glShaderSource"); ok &= load(zc.CompileShader, "glCompileShader");
    ok &= load(zc.GetShaderiv, "glGetShaderiv"); ok &= load(zc.GetShaderInfoLog, "glGetShaderInfoLog"); ok &= load(zc.DeleteShader, "glDeleteShader");
    ok &= load(zc.CreateProgram, "glCreateProgram"); ok &= load(zc.AttachShader, "glAttachShader"); ok &= load(zc.BindAttribLocation, "glBindAttribLocation");
    ok &= load(zc.LinkProgram, "glLinkProgram"); ok &= load(zc.GetProgramiv, "glGetProgramiv"); ok &= load(zc.UseProgram, "glUseProgram");
    ok &= load(zc.GetUniformLocation, "glGetUniformLocation"); ok &= load(zc.Uniform1i, "glUniform1i");
    ok &= load(zc.Uniform1f, "glUniform1f"); ok &= load(zc.Uniform2f, "glUniform2f"); ok &= load(zc.Uniform4f, "glUniform4f");
    ok &= load(zc.GenBuffers, "glGenBuffers"); ok &= load(zc.BindBuffer, "glBindBuffer"); ok &= load(zc.BufferData, "glBufferData");
    ok &= load(zc.BufferSubData, "glBufferSubData"); ok &= load(zc.EnableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= load(zc.DisableVertexAttribArray, "glDisableVertexAttribArray"); ok &= load(zc.VertexAttribPointer, "glVertexAttribPointer");
    ok &= load(zc.DrawArrays, "glDrawArrays"); ok &= load(zc.ClearColor, "glClearColor"); ok &= load(zc.Clear, "glClear");
    ok &= load(zc.Enable, "glEnable"); ok &= load(zc.Disable, "glDisable"); ok &= load(zc.BlendFunc, "glBlendFunc");
    ok &= load(zc.ActiveTexture, "glActiveTexture"); ok &= load(zc.TexSubImage2D, "glTexSubImage2D"); ok &= load(zc.ColorMask, "glColorMask");
    load(zc.GenVertexArrays, "glGenVertexArrays"); load(zc.BindVertexArray, "glBindVertexArray");
    load(zc.BindSampler, "glBindSampler");
    if (!zc.GenVertexArrays || !zc.BindVertexArray) zc.GenVertexArrays = nullptr, zc.BindVertexArray = nullptr;
    return ok;
}
inline bool load_all() {
    bool ok = true;
    ok &= load(fn.GenFramebuffers, "glGenFramebuffers"); ok &= load(fn.BindFramebuffer, "glBindFramebuffer");
    ok &= load(fn.GenTextures, "glGenTextures"); ok &= load(fn.BindTexture, "glBindTexture");
    ok &= load(fn.TexImage2D, "glTexImage2D"); ok &= load(fn.TexParameteri, "glTexParameteri");
    ok &= load(fn.FramebufferTexture2D, "glFramebufferTexture2D"); ok &= load(fn.GenRenderbuffers, "glGenRenderbuffers");
    ok &= load(fn.BindRenderbuffer, "glBindRenderbuffer"); ok &= load(fn.RenderbufferStorage, "glRenderbufferStorage");
    ok &= load(fn.FramebufferRenderbuffer, "glFramebufferRenderbuffer"); ok &= load(fn.CheckFramebufferStatus, "glCheckFramebufferStatus");
    ok &= load(fn.ReadPixels, "glReadPixels"); ok &= load(fn.PixelStorei, "glPixelStorei"); ok &= load(fn.Viewport, "glViewport");
    ok &= load(fn.DeleteFramebuffers, "glDeleteFramebuffers"); ok &= load(fn.DeleteTextures, "glDeleteTextures");
    ok &= load(fn.DeleteRenderbuffers, "glDeleteRenderbuffers");
    return ok;
}
} // namespace gl

// ---------- per-second timing (printed with --debug-input): where does a frame's time go? ----------
struct Perf {
    double run = 0, vcb = 0, read = 0, upload = 0, draw = 0, swap = 0;   // accumulated milliseconds
    unsigned n = 0;
    unsigned long audio = 0;   // audio frames the core produced: emulation speed = audio / sample rate
    unsigned shown = 0;        // new pictures (not duplicates) the core delivered
} P;
inline double now_ms() { return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency(); }

uintptr_t hw_get_fbo() { return (uintptr_t)F.hw_fbo; }
retro_proc_address_t hw_get_proc(const char* sym) { return (retro_proc_address_t)SDL_GL_GetProcAddress(sym); }

// The core's GL context must be current whenever we call into the core (SDL's renderer switches to its own one while presenting).
void hw_enter() {
    if (!F.hw_ctx) return;
    SDL_GL_MakeCurrent(F.win, F.hw_ctx);
    if (F.hw_fbo) { gl::fn.BindFramebuffer(gl::FRAMEBUFFER, F.hw_fbo); gl::fn.Viewport(0, 0, (int)F.hw_w, (int)F.hw_h); }
}

bool hw_alloc_fbo(unsigned w, unsigned h) {
    if (F.hw_fbo) { gl::fn.DeleteFramebuffers(1, &F.hw_fbo); gl::fn.DeleteTextures(1, &F.hw_tex); if (F.hw_rb) gl::fn.DeleteRenderbuffers(1, &F.hw_rb); F.hw_fbo = F.hw_tex = F.hw_rb = 0; }
    gl::fn.GenFramebuffers(1, &F.hw_fbo); gl::fn.BindFramebuffer(gl::FRAMEBUFFER, F.hw_fbo);
    gl::fn.GenTextures(1, &F.hw_tex); gl::fn.BindTexture(gl::TEXTURE_2D, F.hw_tex);
    gl::fn.TexImage2D(gl::TEXTURE_2D, 0, (int)gl::RGBA, (int)w, (int)h, 0, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
    const int filt = F.zc ? (int)gl::LINEAR : (int)gl::NEAREST;   // zero-copy: the quad shader samples this texture, bilinear looks right when scaled to the screen
    gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, filt); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, filt);
    if (F.zc) { gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, (int)gl::CLAMP_TO_EDGE); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, (int)gl::CLAMP_TO_EDGE); }
    gl::fn.FramebufferTexture2D(gl::FRAMEBUFFER, gl::COLOR_ATTACHMENT0, gl::TEXTURE_2D, F.hw_tex, 0);
    if (F.hw.depth) {
        gl::fn.GenRenderbuffers(1, &F.hw_rb); gl::fn.BindRenderbuffer(gl::RENDERBUFFER, F.hw_rb);
        gl::fn.RenderbufferStorage(gl::RENDERBUFFER, F.hw.stencil ? gl::DEPTH24_STENCIL8 : gl::DEPTH_COMPONENT16, (int)w, (int)h);
        gl::fn.FramebufferRenderbuffer(gl::FRAMEBUFFER, F.hw.stencil ? gl::DEPTH_STENCIL_ATTACHMENT : gl::DEPTH_ATTACHMENT, gl::RENDERBUFFER, F.hw_rb);
    }
    F.hw_w = w; F.hw_h = h;
    const bool ok = gl::fn.CheckFramebufferStatus(gl::FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
    if (!ok) plog("poniaplay: HW framebuffer %ux%u incomplete\n", w, h);
    return ok;
}

// Build the shader program + quad buffer for the zero-copy present. Returns false (and logs why) if anything is unavailable;
// the caller then keeps the old read-back path. Needs the core's GL context current.
bool zc_compile(unsigned type, const char* src, unsigned& out) {
    out = gl::zc.CreateShader(type);
    gl::zc.ShaderSource(out, 1, &src, nullptr);
    gl::zc.CompileShader(out);
    int ok = 0; gl::zc.GetShaderiv(out, gl::COMPILE_STATUS, &ok);
    if (!ok) { char log[512] = {0}; gl::zc.GetShaderInfoLog(out, sizeof log - 1, nullptr, log); plog("poniaplay: zero-copy shader error: %s\n", log); }
    return ok != 0;
}
bool zc_init() {
    if (F.zc_off) { plog("poniaplay: zero-copy present disabled (--no-zerocopy)\n"); return false; }
    if (!gl::load_zc()) { plog("poniaplay: zero-copy present: GL entry points missing, using read-back\n"); return false; }
    // GLSL that is valid on both GLES2/3 and desktop compatibility profiles (no #version line)
    static const char* vs =
        "attribute vec2 aPos; attribute vec2 aUV; varying vec2 vUV; varying vec4 vNS; varying vec4 vEW;\n"
        "uniform vec2 uTexel;\n"
        // neighbour coordinates come from the vertex stage (not computed per pixel): Mali can then prefetch them (no dependent texture reads)
        "void main() { gl_Position = vec4(aPos, 0.0, 1.0); vUV = aUV;\n"
        "  vNS = vec4(aUV.x, aUV.y - uTexel.y, aUV.x, aUV.y + uTexel.y); vEW = vec4(aUV.x + uTexel.x, aUV.y, aUV.x - uTexel.x, aUV.y); }\n";
    static const char* fs =
        "#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#endif\n"
        "varying vec2 vUV; varying vec4 vNS; varying vec4 vEW; uniform sampler2D uTex;\n"
        "uniform vec4 uSB;\n"   // software frames: x,y = texture size, z = screen pixels per frame pixel, w = 1 when sharp-bilinear scaling is on
        "uniform float uSharp;\n"   // uTexel lives in the vertex stage only (a uniform shared by both stages must have equal precision). Edge pixels may read 1 texel outside the picture; the min/max clamp below limits the damage
        "void main() {\n"
        "  vec2 uv = vUV;\n"
        // sharp bilinear: each frame pixel stays crisp, only the seams between pixels are smoothed
        // nearest: sample exactly at the texel centre (hardware bilinear then returns that texel unmixed).
        // sharp: same, except within about one output pixel of the seam between two texels, where the sample slides to the seam (50/50 blend).
        "  if (uSB.w > 0.5) {\n"
        "    vec2 px = vUV * uSB.xy; vec2 fl = floor(px); vec2 off = vec2(0.0);\n"
        "    if (uSB.w < 1.5) { vec2 d = px - fl - 0.5; vec2 hw = vec2(0.5 / uSB.z); off = sign(d) * clamp((abs(d) - 0.5 + hw) / (2.0 * hw), 0.0, 0.5); }\n"
        "    uv = (fl + 0.5 + off) / uSB.xy;\n"
        "  }\n"
        "  vec4 c = texture2D(uTex, uv);\n"
        "  if (uSharp > 0.0) {\n"
        "    vec3 n = texture2D(uTex, vNS.xy).rgb;\n"
        "    vec3 s = texture2D(uTex, vNS.zw).rgb;\n"
        "    vec3 e = texture2D(uTex, vEW.xy).rgb;\n"
        "    vec3 w = texture2D(uTex, vEW.zw).rgb;\n"
        "    vec3 mn = min(min(min(n, s), min(e, w)), c.rgb), mx = max(max(max(n, s), max(e, w)), c.rgb);\n"
        "    vec3 r = c.rgb + (c.rgb - (n + s + e + w) * 0.25) * (uSharp * 2.0);\n"
        "    c.rgb = clamp(r, mn, mx);\n"   // clamped to the local min/max like CAS: sharpens edges without halos/ringing
        "  }\n"
        "  gl_FragColor = c;\n"
        "}\n";
    unsigned v = 0, f = 0;
    if (!zc_compile(gl::VERTEX_SHADER, vs, v) || !zc_compile(gl::FRAGMENT_SHADER, fs, f)) return false;
    F.zc_prog = gl::zc.CreateProgram();
    gl::zc.AttachShader(F.zc_prog, v); gl::zc.AttachShader(F.zc_prog, f);
    gl::zc.BindAttribLocation(F.zc_prog, 0, "aPos"); gl::zc.BindAttribLocation(F.zc_prog, 1, "aUV");
    gl::zc.LinkProgram(F.zc_prog);
    int ok = 0; gl::zc.GetProgramiv(F.zc_prog, gl::LINK_STATUS, &ok);
    gl::zc.DeleteShader(v); gl::zc.DeleteShader(f);
    if (!ok) { plog("poniaplay: zero-copy shader link failed, using read-back\n"); return false; }
    F.zc_loc_tex = gl::zc.GetUniformLocation(F.zc_prog, "uTex");
    F.zc_loc_sharp = gl::zc.GetUniformLocation(F.zc_prog, "uSharp");
    F.zc_loc_sb = gl::zc.GetUniformLocation(F.zc_prog, "uSB");
    F.zc_loc_texel = gl::zc.GetUniformLocation(F.zc_prog, "uTexel");
    F.zc_loc_win = gl::zc.GetUniformLocation(F.zc_prog, "uWin");
    if (gl::zc.GenVertexArrays) { gl::zc.GenVertexArrays(1, &F.zc_vao); gl::zc.BindVertexArray(F.zc_vao); }
    gl::zc.GenBuffers(1, &F.zc_vbo);
    gl::zc.BindBuffer(gl::ARRAY_BUFFER, F.zc_vbo);
    gl::zc.BufferData(gl::ARRAY_BUFFER, 16 * sizeof(float), nullptr, gl::STREAM_DRAW);   // 4 vertices x (x, y, u, v)
    if (gl::zc.BindVertexArray) gl::zc.BindVertexArray(0);
    gl::zc.BindBuffer(gl::ARRAY_BUFFER, 0);
    return true;
}

// ---------- GPU clock: the default devfreq governor (simple_ondemand) may sit at the lowest clock while a game runs ----------
// On the Amlogic boards the Mali stayed at 125 MHz (of 800) during a PSP game, which halved the frame rate. While a game is running the GPU
// governor is switched to "performance" (needs root; silently skipped otherwise) and the previous one is put back on exit.
// PONIA_GPU_GOVERNOR=keep leaves the system setting alone.
#if defined(__linux__) && !defined(__ANDROID__)
std::vector<std::pair<std::string, std::string>> g_gpu_saved;   // governor file, previous governor

std::string sysfs_line(const std::string& path) {
    std::string s;
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char b[256]; if (std::fgets(b, sizeof b, f)) s = b;
        std::fclose(f);
    }
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}
bool sysfs_write(const std::string& path, const std::string& v) {
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    const bool ok = std::fputs(v.c_str(), f) >= 0;
    return std::fclose(f) == 0 && ok;
}
void gpu_boost_off() {
    for (const auto& s : g_gpu_saved) sysfs_write(s.first, s.second);
    g_gpu_saved.clear();
}
void gpu_boost_on() {
    const char* e = std::getenv("PONIA_GPU_GOVERNOR");
    if (e && std::strcmp(e, "keep") == 0) return;
    const std::string dir = "/sys/class/devfreq";
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* ent = readdir(d)) {
            const std::string n = ent->d_name;
            if (n.find("gpu") == std::string::npos && n.find("mali") == std::string::npos) continue;
            const std::string gov = dir + "/" + n + "/governor";
            const std::string cur = sysfs_line(gov);
            if (cur.empty() || cur == "performance") continue;
            if (sysfs_line(dir + "/" + n + "/available_governors").find("performance") == std::string::npos) continue;
            if (sysfs_write(gov, "performance")) { g_gpu_saved.emplace_back(gov, cur); plog("poniaplay: GPU governor %s -> performance\n", cur.c_str()); }
        }
        closedir(d);
    }
    if (!g_gpu_saved.empty()) std::atexit(gpu_boost_off);
}
#else
void gpu_boost_on() {}
void gpu_boost_off() {}
#endif

// Does this platform have OpenGL ES only (no desktop OpenGL)? Android and the ARM boards (Mali and similar) do; a PC has both.
// PONIA_GL=gles or PONIA_GL=desktop overrides the guess.
bool gles_only() {
    static const int forced = [] {
        const char* e = std::getenv("PONIA_GL");
        return !e ? -1 : (std::strcmp(e, "gles") == 0 ? 1 : (std::strcmp(e, "desktop") == 0 ? 0 : -1));
    }();
    if (forced >= 0) return forced == 1;
#if defined(__ANDROID__) || defined(__aarch64__) || defined(__arm__)
    return true;
#else
    return false;
#endif
}

// After the SDL window/renderer exist: create the core's GL context + offscreen FBO, then tell the core (context_reset).
bool hw_setup(const retro_system_av_info& av) {
    const auto t = F.hw.context_type;
    const bool es = (t == RETRO_HW_CONTEXT_OPENGLES2 || t == RETRO_HW_CONTEXT_OPENGLES3 || t == RETRO_HW_CONTEXT_OPENGLES_VERSION);
    int maj = (int)F.hw.version_major, min = (int)F.hw.version_minor;
    if (t == RETRO_HW_CONTEXT_OPENGLES2) { maj = 2; min = 0; }
    else if (t == RETRO_HW_CONTEXT_OPENGLES3) { maj = 3; min = 0; }
    else if (t == RETRO_HW_CONTEXT_OPENGL) { maj = 2; min = 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : (t == RETRO_HW_CONTEXT_OPENGL_CORE ? SDL_GL_CONTEXT_PROFILE_CORE : SDL_GL_CONTEXT_PROFILE_COMPATIBILITY));
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, maj); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, min);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    F.hw_ctx = SDL_GL_CreateContext(F.win);
    // A core may ask for a GLES version the driver does not offer (for example 3.2 on a GLES 3.1 GPU): try the lower ones; the core
    // checks the version it really got.
    if (!F.hw_ctx && es) {
        static const int lower[][2] = {{3, 1}, {3, 0}};
        for (const auto& v : lower) {
            if (v[0] * 10 + v[1] >= maj * 10 + min) continue;
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v[0]); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v[1]);
            F.hw_ctx = SDL_GL_CreateContext(F.win);
            if (F.hw_ctx) { plog("poniaplay: GLES %d.%d is not available, using %d.%d\n", maj, min, v[0], v[1]); maj = v[0]; min = v[1]; break; }
        }
    }
    if (!F.hw_ctx) { plog("poniaplay: cannot create GL context (%d.%d %s): %s\n", maj, min, es ? "ES" : "GL", SDL_GetError()); return false; }
    SDL_GL_MakeCurrent(F.win, F.hw_ctx);
    if (!gl::load_all()) { plog("poniaplay: GL functions missing\n"); return false; }
    F.zc = zc_init();
    if (F.zc) { SDL_GL_SetSwapInterval(1); plog("poniaplay: zero-copy present ON (core texture drawn straight to the window)\n"); }
    unsigned w =av.geometry.max_width ? av.geometry.max_width : av.geometry.base_width;
    unsigned h = av.geometry.max_height ? av.geometry.max_height : av.geometry.base_height;
    if (!hw_alloc_fbo(w, h)) return false;
    plog("poniaplay: HW render ready (%s %d.%d, FBO %ux%u)\n", es ? "GLES" : "GL", maj, min, w, h);
    if (F.hw.context_reset) F.hw.context_reset();
    hw_enter();
    return true;
}

void hw_teardown() {
    if (!F.hw_ctx) return;
    hw_enter();
    // No hw.context_destroy() call here: it would run after retro_unload_game(), and PPSSPP deletes its
    // graphics context inside retro_unload_game() while its context_destroy() dereferences that pointer
    // without a null check (libretro/LibretroGraphicsContext.cpp:23), so calling it would crash on exit.
    // A core that cares frees its GL objects in
    // retro_unload_game()/retro_deinit() while the context is still current, so there is nothing to announce.
    if (F.hud_ren) { SDL_DestroyRenderer(F.hud_ren); F.hud_ren = nullptr; }
    if (F.hud_surf) { SDL_FreeSurface(F.hud_surf); F.hud_surf = nullptr; }
    if (F.menu_ren) { SDL_DestroyRenderer(F.menu_ren); F.menu_ren = nullptr; }
    if (F.menu_surf) { SDL_FreeSurface(F.menu_surf); F.menu_surf = nullptr; }
    SDL_GL_MakeCurrent(F.win, nullptr);
    SDL_GL_DeleteContext(F.hw_ctx); F.hw_ctx = nullptr;
}

// Software cores normally go through an SDL renderer. On the GLES boards started from the frontend on a console (KMS/DRM) that renderer
// falls back to SDL's software renderer: a few percent of real speed, no picture and no sound to speak of.
// There the frames are drawn like those of the hardware cores instead: uploaded to a texture and drawn by the zero-copy quad, with
// nearest-neighbour sampling done in the shader (PONIA_FILTER). PONIA_SWGL=0 turns this off, PONIA_SWGL=1 forces it on other platforms.
bool use_sw_gl() {
    if (F.zc_off) return false;
    const char* e = std::getenv("PONIA_SWGL");
    if (e && *e) return std::strcmp(e, "0") != 0;
#if defined(__ANDROID__)
    return false;
#else
    return gles_only();
#endif
}

// Needs the window to have been created with SDL_WINDOW_OPENGL. On failure everything is undone and the caller uses the SDL renderer.
bool sw_gl_setup() {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, gles_only() ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gles_only() ? 0 : 1);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    F.hw_ctx = SDL_GL_CreateContext(F.win);
    if (!F.hw_ctx) { plog("poniaplay: no GL context for software frames (%s), using the SDL renderer\n", SDL_GetError()); return false; }
    SDL_GL_MakeCurrent(F.win, F.hw_ctx);
    if (gl::load_all() && (F.zc = zc_init())) {
        SDL_GL_SetSwapInterval(1);
        plog("poniaplay: software frames drawn through GL (texture upload + quad)\n");
        return true;
    }
    plog("poniaplay: GL drawing of software frames unavailable, using the SDL renderer\n");
    F.zc = false;
    SDL_GL_MakeCurrent(F.win, nullptr);
    SDL_GL_DeleteContext(F.hw_ctx); F.hw_ctx = nullptr;
    return false;
}

// Convert one software frame to RGBA bytes and put it into the texture that present_zc() draws (grown when the frame gets bigger).
void sw_gl_upload(const void* data, unsigned w, unsigned h, size_t pitch) {
    hw_enter();
    const double t_up = now_ms();
    const bool direct565 = (F.fmt == RETRO_PIXEL_FORMAT_RGB565);   // uploaded as it is: a quarter of the bytes of RGBA and no conversion on the CPU
    if (!F.sw_tex[0] || w > F.hw_w || h > F.hw_h || direct565 != F.sw_tex_565) {
        for (unsigned& t : F.sw_tex) if (t) { gl::fn.DeleteTextures(1, &t); t = 0; }
        const unsigned tw = std::max(w, F.hw_w), th = std::max(h, F.hw_h);
        for (unsigned& t : F.sw_tex) {
            gl::fn.GenTextures(1, &t); gl::fn.BindTexture(gl::TEXTURE_2D, t);
            if (direct565) gl::fn.TexImage2D(gl::TEXTURE_2D, 0, 0x1907 /*RGB*/, (int)tw, (int)th, 0, 0x1907, 0x8363 /*UNSIGNED_SHORT_5_6_5*/, nullptr);
            else gl::fn.TexImage2D(gl::TEXTURE_2D, 0, (int)gl::RGBA, (int)tw, (int)th, 0, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
            gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, (int)gl::LINEAR); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, (int)gl::LINEAR);
            gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, (int)gl::CLAMP_TO_EDGE); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, (int)gl::CLAMP_TO_EDGE);
        }
        F.hw_w = tw; F.hw_h = th; F.sw_tex_565 = direct565;
    }
    F.sw_tex_cur = (F.sw_tex_cur + 1) % 3;
    F.hw_tex = F.sw_tex[F.sw_tex_cur];
    if (direct565) {
        const void* px = data;
        if (pitch != (size_t)w * 2) {   // rows with padding: ES 2.0 has no row length setting, pack them
            F.sw_rgba.resize((size_t)w * h * 2);
            for (unsigned y = 0; y < h; ++y) std::memcpy(&F.sw_rgba[(size_t)y * w * 2], (const uint8_t*)data + (size_t)y * pitch, (size_t)w * 2);
            px = F.sw_rgba.data();
        }
        gl::fn.PixelStorei(0x0CF5 /*UNPACK_ALIGNMENT*/, 1);
        gl::fn.BindTexture(gl::TEXTURE_2D, F.hw_tex);
        gl::zc.TexSubImage2D(gl::TEXTURE_2D, 0, 0, 0, (int)w, (int)h, 0x1907, 0x8363, px);
        gl::fn.PixelStorei(0x0CF5, 4);
        F.zc_w = w; F.zc_h = h;
        P.upload += now_ms() - t_up;
        return;
    }
    F.sw_rgba.resize((size_t)w * h * 4);
    uint8_t* o = F.sw_rgba.data();
    for (unsigned y = 0; y < h; ++y) {
        const uint8_t* row = (const uint8_t*)data + (size_t)y * pitch;
        if (F.fmt == RETRO_PIXEL_FORMAT_XRGB8888) {
            const uint32_t* p = (const uint32_t*)row;
            for (unsigned x = 0; x < w; ++x) { const uint32_t v = p[x]; *o++ = (uint8_t)(v >> 16); *o++ = (uint8_t)(v >> 8); *o++ = (uint8_t)v; *o++ = 255; }
        } else if (F.fmt == RETRO_PIXEL_FORMAT_RGB565) {
            const uint16_t* p = (const uint16_t*)row;
            for (unsigned x = 0; x < w; ++x) {
                const unsigned v = p[x], r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
                *o++ = (uint8_t)((r << 3) | (r >> 2)); *o++ = (uint8_t)((g << 2) | (g >> 4)); *o++ = (uint8_t)((b << 3) | (b >> 2)); *o++ = 255;
            }
        } else {   // 0RGB1555
            const uint16_t* p = (const uint16_t*)row;
            for (unsigned x = 0; x < w; ++x) {
                const unsigned v = p[x], r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
                *o++ = (uint8_t)((r << 3) | (r >> 2)); *o++ = (uint8_t)((g << 3) | (g >> 2)); *o++ = (uint8_t)((b << 3) | (b >> 2)); *o++ = 255;
            }
        }
    }
    gl::fn.BindTexture(gl::TEXTURE_2D, F.hw_tex);
    gl::zc.TexSubImage2D(gl::TEXTURE_2D, 0, 0, 0, (int)w, (int)h, gl::RGBA, gl::UNSIGNED_BYTE, F.sw_rgba.data());
    F.zc_w = w; F.zc_h = h;
    P.upload += now_ms() - t_up;
}

// ---------- environment ----------
bool env_cb(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        auto f = *(const retro_pixel_format*)data;
        if (f != RETRO_PIXEL_FORMAT_0RGB1555 && f != RETRO_PIXEL_FORMAT_XRGB8888 && f != RETRO_PIXEL_FORMAT_RGB565) return false;
        F.fmt = f; return true; }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY: *(const char**)data = F.system_dir.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = F.save_dir.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((retro_log_callback*)data)->log = log_cb; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned*)data = 0; return true;   // ask for legacy SET_VARIABLES
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        for (auto* v = (const retro_variable*)data; v && v->key; ++v) {
            std::string val = v->value ? v->value : "";   // "Description; first|second|..."
            if (F.debug_input) plog("opt: %s = %s\n", v->key, val.c_str());   // --debug-input: list every core option with its values (first = default)
            size_t p = val.find("; ");
            if (p != std::string::npos) { val = val.substr(p + 2); size_t q = val.find('|'); if (q != std::string::npos) val = val.substr(0, q); }
            F.opt_default[v->key] = val;
        }
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* v = (retro_variable*)data;
        auto u = F.opt_user.find(v->key);
        if (u != F.opt_user.end()) { v->value = u->second.c_str(); return true; }
        auto d = F.opt_default.find(v->key);
        if (d != F.opt_default.end()) { v->value = d->second.c_str(); return true; }
        return false; }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data = F.var_update; F.var_update = false; return true;
    case RETRO_ENVIRONMENT_SET_ROTATION: F.rotation = *(const unsigned*)data; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
        auto* g = (const retro_game_geometry*)data;
        F.width = g->base_width; F.height = g->base_height; F.aspect = g->aspect_ratio; return true; }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        auto* a = (const retro_system_av_info*)data;
        F.width = a->geometry.base_width; F.height = a->geometry.base_height; F.aspect = a->geometry.aspect_ratio;
        F.fps = a->timing.fps; return true; }
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
        *(unsigned*)data = gles_only() ? RETRO_HW_CONTEXT_OPENGLES3 : RETRO_HW_CONTEXT_OPENGL_CORE;
        return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        auto* cb = (retro_hw_render_callback*)data;
        bool ok = (cb->context_type == RETRO_HW_CONTEXT_OPENGLES2 || cb->context_type == RETRO_HW_CONTEXT_OPENGLES3 || cb->context_type == RETRO_HW_CONTEXT_OPENGLES_VERSION);
        // Desktop OpenGL is refused on GLES-only platforms, so a core that tries several context types (Dolphin does) moves on to GLES.
        if (!gles_only())
            ok = ok || cb->context_type == RETRO_HW_CONTEXT_OPENGL || cb->context_type == RETRO_HW_CONTEXT_OPENGL_CORE;
        if (!ok) { plog("poniaplay: unsupported HW context type %d\n", (int)cb->context_type); return false; }
        // A GPU that offers OpenGL ES 2 only (Mali-450) cannot make an ES 3 context: say no now, so the core can go on to ES 2 or to its
        // software renderer, instead of finding out after the window is made, when there is no way back
        const bool wants_es3 = cb->context_type == RETRO_HW_CONTEXT_OPENGLES3
            || (cb->context_type == RETRO_HW_CONTEXT_OPENGLES_VERSION && cb->version_major >= 3);
        if (wants_es3 && gles_only() && ponia::gles_major_available() == 2) {
            plog("poniaplay: this GPU offers OpenGL ES 2 only, the core's request for ES 3 is refused\n");
            F.hw_refused_gles3 = true;
            return false;
        }
        cb->get_current_framebuffer = hw_get_fbo;
        cb->get_proc_address = hw_get_proc;
        F.hw = *cb; F.hw_req = true;
        return true; }
    case RETRO_ENVIRONMENT_GET_LANGUAGE: *(unsigned*)data = RETRO_LANGUAGE_ENGLISH; return true;
    // The core gave up (PPSSPP asks for this when the boot fails, e.g. the content file vanished after the
    // frontend listed it). Stop calling retro_run(): PPSSPP keeps its emu thread spinning and would run the
    // MIPS core with no game loaded, which dereferences a null CPU state and dies.
    case RETRO_ENVIRONMENT_SHUTDOWN: F.quit = true; return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY: return true;
    default: return false;   // incl. SET_HW_RENDER (hardware cores unsupported for now)
    }
}

// ---------- video ----------

// 5x7 bitmap font (uppercase letters used by the menu, digits, ':' and space). Each glyph = 7 rows of 5 bits (MSB = left).
const uint8_t* glyph(char c) {
    static const uint8_t SP[7] = {0, 0, 0, 0, 0, 0, 0};
    static const uint8_t COLON[7] = {0, 4, 0, 0, 4, 0, 0};
    static const uint8_t L[26][7] = {
        {14, 17, 17, 31, 17, 17, 17},   // A
        {30, 17, 17, 30, 17, 17, 30},   // B
        {14, 17, 16, 16, 16, 17, 14},   // C
        {30, 17, 17, 17, 17, 17, 30},   // D
        {31, 16, 16, 30, 16, 16, 31},   // E
        {31, 16, 16, 30, 16, 16, 16},   // F
        {14, 17, 16, 23, 17, 17, 15},   // G
        {17, 17, 17, 31, 17, 17, 17},   // H
        {14, 4, 4, 4, 4, 4, 14},        // I
        {7, 2, 2, 2, 2, 18, 12},        // J
        {17, 18, 20, 24, 20, 18, 17},   // K
        {16, 16, 16, 16, 16, 16, 31},   // L
        {17, 27, 21, 21, 17, 17, 17},   // M
        {17, 25, 21, 19, 17, 17, 17},   // N
        {14, 17, 17, 17, 17, 17, 14},   // O
        {30, 17, 17, 30, 16, 16, 16},   // P
        {14, 17, 17, 17, 21, 18, 13},   // Q
        {30, 17, 17, 30, 20, 18, 17},   // R
        {15, 16, 16, 14, 1, 1, 30},     // S
        {31, 4, 4, 4, 4, 4, 4},         // T
        {17, 17, 17, 17, 17, 17, 14},   // U
        {17, 17, 17, 17, 17, 10, 4},    // V
        {17, 17, 17, 21, 21, 27, 17},   // W
        {17, 17, 10, 4, 10, 17, 17},    // X
        {17, 17, 10, 4, 4, 4, 4},       // Y
        {31, 1, 2, 4, 8, 16, 31},       // Z
    };
    static const uint8_t D[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {31, 2, 4, 2, 1, 17, 14}, {2, 6, 10, 18, 31, 2, 2},
        {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8}, {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12}};
    if (c >= '0' && c <= '9') return D[c - '0'];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= 'A' && c <= 'Z') return L[c - 'A'];
    if (c == ':') return COLON;
    return SP;
}

void draw_text(int x, int y, int s, const char* t) {
    for (; *t; ++t, x += 6 * s) {
        const uint8_t* g = glyph(*t);
        for (int r = 0; r < 7; ++r) for (int c = 0; c < 5; ++c)
            if (g[r] & (1 << (4 - c))) { SDL_Rect q{x + c * s, y + r * s, s, s}; SDL_RenderFillRect(F.ren, &q); }
    }
}

const int MENU_ITEMS = 6;
const char* menu_label(int i, char* buf, size_t n) {
    switch (i) {
    case 0: return "RESUME";
    case 1: return "SAVE STATE";
    case 2: return "LOAD STATE";
    case 3: return "RESET";
    case 4: std::snprintf(buf, n, "SHOW FPS: %s", F.show_fps ? "ON" : "OFF"); return buf;
    default: return "QUIT";
    }
}

void osd_show(const char* t) { F.osd = t; F.osd_until = SDL_GetTicks() + 1500; }

// HUD: every on-screen hint (FPS, resolution, save/load, fast-forward, rewind) uses ONE style - white 5x7 text on a
// translucent plate, right-aligned in the top-right corner, one line per message, always "NAME VALUE" in capitals.
void hud_collect(std::vector<std::string>& lines) {
    if (F.show_fps) {   // the game's frame rate at its real speed: a core that skips or does not repeat frames (PSP) calls back less often than it plays
        const double f = F.speed_now >= 0 ? F.fps * std::min(F.speed_now, 1.0) : F.fps_now;
        char b[24]; std::snprintf(b, sizeof b, "FPS %d", (int)(f + 0.5)); lines.push_back(b);
    }
    if (F.ff) lines.push_back("@FF");        // two right triangles
    else if (F.rew) lines.push_back("@REW");  // two left triangles
    if (F.osd_until && SDL_GetTicks() < F.osd_until && !F.osd.empty()) lines.push_back(F.osd);
}
inline int hud_scale(int oh) { return oh / 240 < 2 ? 2 : oh / 240; }
// pixel size of the HUD block for these lines (matches the layout in hud_paint)
void hud_extent(const std::vector<std::string>& lines, int s, int& w, int& h) {
    const int pad = 2 * s, margin = 3 * s;
    int maxw = 0;
    for (const std::string& t : lines) {
        const bool tri = (t == "@FF" || t == "@REW");
        const int tw = tri ? 9 * s : (int)t.size() * 6 * s - s;
        if (tw > maxw) maxw = tw;
    }
    w = maxw + 2 * pad + margin + s;
    h = margin + (int)lines.size() * (7 * s + 2 * pad + s) + s;
}
// Paint the HUD lines right-aligned into a target `ow` pixels wide (the whole window, or just the HUD strip).
void hud_paint(const std::vector<std::string>& lines, int ow, int s) {
    const int pad = 2 * s, margin = 3 * s;
    SDL_SetRenderDrawBlendMode(F.ren, SDL_BLENDMODE_BLEND);
    int y = margin;
    for (const std::string& t : lines) {
        const bool tri = (t == "@FF" || t == "@REW");
        const int w = tri ? 9 * s : (int)t.size() * 6 * s - s;     // two triangles = 4 + 1 gap + 4 cells
        SDL_Rect plate{ow - margin - w - 2 * pad, y, w + 2 * pad, 7 * s + 2 * pad};
        SDL_SetRenderDrawColor(F.ren, 0, 0, 0, 150);
        SDL_RenderFillRect(F.ren, &plate);
        SDL_SetRenderDrawColor(F.ren, 255, 255, 255, 255);
        if (tri) {
            const bool right = (t == "@FF");
            for (int k = 0; k < 2; ++k) {
                const int x0 = plate.x + pad + k * 5 * s;
                for (int r = 0; r < 7; ++r) {
                    const int len = 4 - (r > 3 ? r - 3 : 3 - r);                 // 1..4 cells, widest at the middle row
                    SDL_Rect q{right ? x0 : x0 + (4 - len) * s, y + pad + r * s, len * s, s};
                    SDL_RenderFillRect(F.ren, &q);
                }
            }
        } else draw_text(plate.x + pad, y + pad, s, t.c_str());
        y += plate.h + s;
    }
    SDL_SetRenderDrawBlendMode(F.ren, SDL_BLENDMODE_NONE);
}
void draw_hud(int ow, int oh) {
    std::vector<std::string> lines;
    hud_collect(lines);
    if (lines.empty()) return;
    hud_paint(lines, ow, hud_scale(oh));
}

void draw_menu(int ow, int oh) {
    SDL_SetRenderDrawBlendMode(F.ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(F.ren, 0, 0, 0, 150);
    SDL_Rect all{0, 0, ow, oh}; SDL_RenderFillRect(F.ren, &all);

    const int s = oh / 150 < 2 ? 2 : oh / 150;       // pixel scale
    const int rowh = 11 * s, w = 20 * 6 * s, h = (MENU_ITEMS + 2) * rowh;
    SDL_Rect panel{(ow - w) / 2, (oh - h) / 2, w, h};
    SDL_SetRenderDrawColor(F.ren, 28, 30, 38, 235); SDL_RenderFillRect(F.ren, &panel);
    SDL_SetRenderDrawColor(F.ren, 255, 255, 255, 60); SDL_RenderDrawRect(F.ren, &panel);

    SDL_SetRenderDrawColor(F.ren, 255, 255, 255, 255);
    draw_text(panel.x + 3 * s, panel.y + rowh / 2, s, "MENU");
    for (int i = 0; i < MENU_ITEMS; ++i) {
        char buf[32]; const char* lab = menu_label(i, buf, sizeof buf);
        SDL_Rect row{panel.x + 2 * s, panel.y + (i + 2) * rowh - s, w - 4 * s, rowh - s};
        const bool sel = (i == F.menu_sel);
        if (sel) { SDL_SetRenderDrawColor(F.ren, 255, 200, 80, 255); SDL_RenderFillRect(F.ren, &row); }
        SDL_SetRenderDrawColor(F.ren, sel ? 30 : 235, sel ? 30 : 235, sel ? 36 : 240, 255);
        draw_text(row.x + 2 * s, row.y + (row.h - 7 * s) / 2, s, lab);
    }
    SDL_SetRenderDrawBlendMode(F.ren, SDL_BLENDMODE_NONE);
}

// ---------- zero-copy present: draw the core's FBO texture straight to the window ----------
void zc_ndc(float px, float py, int ow, int oh, float* out) { out[0] = 2.f * px / (float)ow - 1.f; out[1] = 1.f - 2.f * py / (float)oh; }

// one textured quad (TRIANGLE_STRIP order TL, TR, BL, BR); v = 4 x (x, y, u, v)
void zc_draw(const float* v) {
    gl::zc.BindBuffer(gl::ARRAY_BUFFER, F.zc_vbo);
    gl::zc.BufferSubData(gl::ARRAY_BUFFER, 0, 16 * sizeof(float), v);
    gl::zc.VertexAttribPointer(0, 2, gl::FLOAT, 0, 4 * sizeof(float), (const void*)0);
    gl::zc.VertexAttribPointer(1, 2, gl::FLOAT, 0, 4 * sizeof(float), (const void*)(2 * sizeof(float)));
    gl::zc.EnableVertexAttribArray(0); gl::zc.EnableVertexAttribArray(1);
    gl::zc.DrawArrays(gl::TRIANGLE_STRIP, 0, 4);
}

// axis-aligned pixel rectangle covering the texture 0..1 (top row of the image = first uploaded row)
void zc_draw_rect(int ow, int oh, int x, int y, int w, int h) {
    float v[16];
    const float px[4] = {(float)x, (float)(x + w), (float)x, (float)(x + w)}, py[4] = {(float)y, (float)y, (float)(y + h), (float)(y + h)};
    const float tu[4] = {0.f, 1.f, 0.f, 1.f}, tv[4] = {0.f, 0.f, 1.f, 1.f};
    for (int i = 0; i < 4; ++i) { zc_ndc(px[i], py[i], ow, oh, &v[i * 4]); v[i * 4 + 2] = tu[i]; v[i * 4 + 3] = tv[i]; }
    zc_draw(v);
}

// (re)create a CPU overlay surface + software renderer of the given size
void zc_overlay_surface(SDL_Surface*& surf, SDL_Renderer*& ren, int w, int h) {
    if (surf && surf->w == w && surf->h == h) return;
    if (ren) SDL_DestroyRenderer(ren);
    if (surf) SDL_FreeSurface(surf);
    surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);   // bytes R,G,B,A = GL_RGBA / GL_UNSIGNED_BYTE
    ren = surf ? SDL_CreateSoftwareRenderer(surf) : nullptr;
}
void zc_overlay_clear(SDL_Renderer* ren) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
    SDL_RenderClear(ren);
}
// upload the surface into its texture (allocate on first use / size change, otherwise update in place)
void zc_overlay_upload(unsigned& tex, int& tw, int& th, SDL_Surface* s) {
    if (!tex) {
        gl::fn.GenTextures(1, &tex); gl::fn.BindTexture(gl::TEXTURE_2D, tex);
        gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, (int)gl::NEAREST); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, (int)gl::NEAREST);
        gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, (int)gl::CLAMP_TO_EDGE); gl::fn.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, (int)gl::CLAMP_TO_EDGE);
        tw = th = 0;
    }
    gl::fn.BindTexture(gl::TEXTURE_2D, tex);
    gl::fn.PixelStorei(0x0CF5 /*UNPACK_ALIGNMENT*/, 4);
    if (tw != s->w || th != s->h) { gl::fn.TexImage2D(gl::TEXTURE_2D, 0, (int)gl::RGBA, s->w, s->h, 0, gl::RGBA, gl::UNSIGNED_BYTE, s->pixels); tw = s->w; th = s->h; }
    else gl::zc.TexSubImage2D(gl::TEXTURE_2D, 0, 0, 0, s->w, s->h, gl::RGBA, gl::UNSIGNED_BYTE, s->pixels);
}

// side in output pixels of the virtual cursor: 4 pixels of the core's frame, so it scales with the picture like melonDS DS's own cursor
int cursor_side(int shown_h, unsigned frame_h) {
    const int s = frame_h ? (int)(4.f * (float)shown_h / (float)frame_h + 0.5f) : 6;
    return s < 4 ? 4 : s;
}

void present_zc() {
    int ow = 0, oh = 0; SDL_GL_GetDrawableSize(F.win, &ow, &oh);
    if (ow <= 0 || oh <= 0 || !F.zc_w || !F.zc_h || !F.hw_tex) return;
    const double t0 = now_ms();
    auto& g = gl::fn; auto& z = gl::zc;

    // ---- where the picture goes: same letterbox + rotation rules as the SDL path ----
    float asp = F.aspect > 0 ? F.aspect : (float)F.zc_w / (float)F.zc_h;
    const unsigned rot = F.rotation & 3;   // libretro: each unit = 90 degrees counter-clockwise
    if ((rot & 1) && asp > 1.f) asp = 1.f / asp;
    int dh = oh, dw = (int)(oh * asp);
    if (dw > ow) { dw = ow; dh = (int)(ow / asp); }
    const int rw = (rot & 1) ? dh : dw, rh = (rot & 1) ? dw : dh;     // the rectangle before rotating
    static const int COS[4] = {1, 0, -1, 0}, SIN[4] = {0, 1, 0, -1};
    const float c = (float)COS[rot], sn = (float)SIN[rot];
    const float hx = rw * 0.5f, hy = rh * 0.5f, cx = ow * 0.5f, cy = oh * 0.5f;
    const float kx[4] = {-hx, hx, -hx, hx}, ky[4] = {-hy, -hy, hy, hy};   // TL TR BL BR, y pointing down
    // texture window: the frame sits in the lower-left w x h corner of the (larger) FBO texture; half-texel inset keeps bilinear from bleeding
    const float u0 = 0.5f / (float)F.hw_w, u1 = ((float)F.zc_w - 0.5f) / (float)F.hw_w;
    const float vlo = 0.5f / (float)F.hw_h, vhi = ((float)F.zc_h - 0.5f) / (float)F.hw_h;
    const float vt = F.hw.bottom_left_origin ? vhi : vlo, vb = F.hw.bottom_left_origin ? vlo : vhi;   // v of the image's top / bottom row
    const float tu[4] = {u0, u1, u0, u1}, tv[4] = {vt, vt, vb, vb};
    float quad[16];
    for (int i = 0; i < 4; ++i) {
        const float px = cx + kx[i] * c + ky[i] * sn, py = cy - kx[i] * sn + ky[i] * c;   // rotate counter-clockwise on screen
        zc_ndc(px, py, ow, oh, &quad[i * 4]); quad[i * 4 + 2] = tu[i]; quad[i * 4 + 3] = tv[i];
    }

    // ---- GL state: the core may have left anything enabled; set exactly what the quad needs ----
    g.BindFramebuffer(gl::FRAMEBUFFER, 0);
    g.Viewport(0, 0, ow, oh);
    z.Disable(gl::DEPTH_TEST); z.Disable(gl::SCISSOR_TEST); z.Disable(gl::CULL_FACE); z.Disable(gl::STENCIL_TEST); z.Disable(gl::BLEND);
    z.ColorMask(1, 1, 1, 1);
    z.ClearColor(0.f, 0.f, 0.f, 1.f); z.Clear(gl::COLOR_BUFFER_BIT);
    z.UseProgram(F.zc_prog); z.Uniform1i(F.zc_loc_tex, 0);
    z.Uniform1f(F.zc_loc_sharp, F.sharpen);
    // software cores (FC, SFC, arcade ...) are pixel art: scale them sharp-bilinear instead of plain bilinear, which blurs text and sprites
    // PONIA_FILTER=nearest (default, same look as the Android build) | sharp (crisp pixels, seams anti-aliased over about half an output pixel) | bilinear
    static const int filt_mode = [] {
        const char* e = std::getenv("PONIA_FILTER");
        return !e ? 2 : (std::strcmp(e, "sharp") == 0 ? 1 : (std::strcmp(e, "bilinear") == 0 ? 0 : 2));
    }();
    const bool pixel_art = ((F.sw_gl && !F.hw_req) || (F.hw_req && F.pixel_art_hw)) && rw > (int)F.zc_w && filt_mode != 0;
    // nearest is what the texture unit does by itself with a NEAREST filter: no per-pixel snapping in the shader (a texture read at a computed
    // coordinate cannot be prefetched on Mali-4xx, which made 1080p output several times slower)
    const bool nearest_hw = pixel_art && filt_mode == 2;
    z.Uniform4f(F.zc_loc_sb, (float)F.hw_w, (float)F.hw_h, 2.f * (float)rw / (float)F.zc_w, (pixel_art && !nearest_hw) ? 1.f : 0.f);
    z.Uniform2f(F.zc_loc_texel, 1.f / (float)F.hw_w, 1.f / (float)F.hw_h);
    z.Uniform4f(F.zc_loc_win, std::min(u0, u1), std::min(vlo, vhi), std::max(u0, u1), std::max(vlo, vhi));
    z.ActiveTexture(gl::TEXTURE0);
    if (z.BindSampler) z.BindSampler(0, 0);   // Dolphin leaves a sampler object (mipmap filter) bound on unit 0 → our non-mipmapped texture becomes "incomplete" = black
    if (z.BindVertexArray) z.BindVertexArray(F.zc_vao);
    g.BindTexture(gl::TEXTURE_2D, F.hw_tex);
    const int tex_filter = nearest_hw ? (int)gl::NEAREST : (int)gl::LINEAR;
    g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, tex_filter); g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, tex_filter);   // a core may have changed them
    z.ColorMask(1, 1, 1, 0);   // the picture must not touch the alpha channel: the window was just cleared to alpha 1, and a core texture can carry alpha 0 (PSP), which a display plane that honours alpha shows as black
    zc_draw(quad);
    z.ColorMask(1, 1, 1, 1);
    z.Uniform4f(F.zc_loc_sb, 0.f, 0.f, 0.f, 0.f);
    z.Uniform1f(F.zc_loc_sharp, 0.f);   // HUD / menu overlays go through the same program: never sharpen them

    // ---- overlays (HUD, menu): painted on the CPU only when their content changes ----
    z.Enable(gl::BLEND); z.BlendFunc(gl::ONE, gl::ONE_MINUS_SRC_ALPHA);   // the software renderer leaves premultiplied colours
    std::vector<std::string> lines; hud_collect(lines);
    if (!lines.empty()) {
        const int s = hud_scale(oh);
        int hw_ = 0, hh_ = 0; hud_extent(lines, s, hw_, hh_);
        if (hw_ > ow) hw_ = ow;
        std::string key = std::to_string(ow) + "x" + std::to_string(oh) + "\n";
        for (const std::string& t : lines) { key += t; key += '\n'; }
        if (key != F.hud_key) {
            zc_overlay_surface(F.hud_surf, F.hud_ren, hw_, hh_);
            if (F.hud_surf && F.hud_ren) {
                SDL_Renderer* saved = F.ren; F.ren = F.hud_ren;
                zc_overlay_clear(F.ren);
                hud_paint(lines, hw_, s);
                F.ren = saved;
                zc_overlay_upload(F.hud_tex, F.hud_tw, F.hud_th, F.hud_surf);
                F.hud_key = key; F.hud_wpx = hw_; F.hud_hpx = hh_;
            }
        }
        if (F.hud_tex && F.hud_key == key) { g.BindTexture(gl::TEXTURE_2D, F.hud_tex); zc_draw_rect(ow, oh, ow - F.hud_wpx, 0, F.hud_wpx, F.hud_hpx); }
    } else F.hud_key.clear();
    if (F.vcursor && F.vc_active && rot == 0 && !F.menu) {   // same cross as the SDL path, painted once into a small texture
        const int side = cursor_side(dh, F.zc_h);   // solid square that inverts what is under it, like melonDS DS's own cursor
        if (!F.cur_tex) {   // a 1x1 white texel; the blend function turns it into "1 - destination"
            const uint8_t white[4] = {255, 255, 255, 255};
            g.GenTextures(1, &F.cur_tex); g.BindTexture(gl::TEXTURE_2D, F.cur_tex);
            g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, (int)gl::NEAREST); g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, (int)gl::NEAREST);
            g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, (int)gl::CLAMP_TO_EDGE); g.TexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, (int)gl::CLAMP_TO_EDGE);
            g.PixelStorei(0x0CF5 /*UNPACK_ALIGNMENT*/, 1);
            g.TexImage2D(gl::TEXTURE_2D, 0, (int)gl::RGBA, 1, 1, 0, gl::RGBA, gl::UNSIGNED_BYTE, white);
        }
        const int cxp = (ow - dw) / 2 + (int)((F.vcx * 0.5f + 0.5f) * dw), cyp = (oh - dh) / 2 + (int)((F.vcy * 0.5f + 0.5f) * dh);
        g.BindTexture(gl::TEXTURE_2D, F.cur_tex);
        z.BlendFunc(gl::ONE_MINUS_DST_COLOR, gl::ZERO);
        z.ColorMask(1, 1, 1, 0);
        zc_draw_rect(ow, oh, cxp - side / 2, cyp - side / 2, side, side);
        z.ColorMask(1, 1, 1, 1);
        z.BlendFunc(gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    }
    if (F.menu) {
        const long long key = (long long)F.menu_sel | (F.show_fps ? 0x10LL : 0LL) | ((long long)ow << 8) | ((long long)oh << 28);
        if (key != F.menu_key) {
            zc_overlay_surface(F.menu_surf, F.menu_ren, ow, oh);
            if (F.menu_surf && F.menu_ren) {
                SDL_Renderer* saved = F.ren; F.ren = F.menu_ren;
                zc_overlay_clear(F.ren);
                draw_menu(ow, oh);
                F.ren = saved;
                zc_overlay_upload(F.menu_tex, F.menu_tw, F.menu_th, F.menu_surf);
                F.menu_key = key;
            }
        }
        if (F.menu_tex && F.menu_key == key) { g.BindTexture(gl::TEXTURE_2D, F.menu_tex); zc_draw_rect(ow, oh, 0, 0, ow, oh); }
    } else F.menu_key = -1;
    z.Disable(gl::BLEND);

    // leave things tidy for the core (it sets what it needs; RetroArch does the same)
    z.DisableVertexAttribArray(0); z.DisableVertexAttribArray(1);
    if (z.BindVertexArray) z.BindVertexArray(0);
    z.BindBuffer(gl::ARRAY_BUFFER, 0);
    z.UseProgram(0);
    g.BindTexture(gl::TEXTURE_2D, 0);

    const double t1 = now_ms(); P.draw += t1 - t0;
    if (!F.screen_shot_path.empty()) {   // --shot-screen on the GL path: read back the window's own output just before it is shown (frame PONIA_SHOT_FRAME, default 120)
        static int shown = 0;
        static const int at = [] { const char* e = std::getenv("PONIA_SHOT_FRAME"); return e && std::atoi(e) > 0 ? std::atoi(e) : 120; }();
        // PONIA_SHOT_TRIGGER=<file>: take the shot (again) whenever that file exists, then delete it, so a tester can pick the moment
        static const char* const trig = std::getenv("PONIA_SHOT_TRIGGER");
        bool want = (++shown == at);
        if (trig && shown % 10 == 0) { if (FILE* t = std::fopen(trig, "r")) { std::fclose(t); std::remove(trig); want = true; } }
        if (want) {
            std::vector<uint8_t> px((size_t)ow * oh * 4);
            gl::fn.BindFramebuffer(gl::FRAMEBUFFER, 0);
            gl::fn.PixelStorei(gl::PACK_ALIGNMENT, 1);
            gl::fn.ReadPixels(0, 0, ow, oh, gl::RGBA, gl::UNSIGNED_BYTE, px.data());
            { unsigned long long a = 0; unsigned amin = 255; for (size_t i = 3; i < px.size(); i += 4) { a += px[i]; if (px[i] < amin) amin = px[i]; } plog("poniaplay: screen shot alpha avg %llu min %u\n", a /((size_t)ow * oh), amin); }
            if (FILE* f = std::fopen(F.screen_shot_path.c_str(), "wb")) {
                std::fprintf(f, "P6\n%d %d\n255\n", ow, oh);
                for (int y = oh - 1; y >= 0; --y)   // GL rows run bottom-up
                    for (int x = 0; x < ow; ++x) std::fwrite(&px[((size_t)y * ow + x) * 4], 1, 3, f);
                std::fclose(f);
            }
        }
    }
    SDL_GL_SwapWindow(F.win);   // vsync: this is where waiting for the display shows up
    P.swap += now_ms() - t1;
}

void present() {
    if (F.zc) { present_zc(); return; }
    if (!F.tex) return;
    int ow, oh; SDL_GetRendererOutputSize(F.ren, &ow, &oh);
    float asp = F.aspect > 0 ? F.aspect : (float)F.tex_w / (float)F.tex_h;
    const unsigned rot = F.rotation & 3;   // libretro: each unit = 90 degrees counter-clockwise
    if ((rot & 1) && asp > 1.f) asp = 1.f / asp;   // sideways content: the displayed picture is portrait
    int dh = oh, dw = (int)(oh * asp);
    if (dw > ow) { dw = ow; dh = (int)(ow / asp); }
    SDL_SetRenderDrawColor(F.ren, 0, 0, 0, 255);
    SDL_RenderClear(F.ren);
    if (rot == 0) {
        SDL_Rect dst{(ow - dw) / 2, (oh - dh) / 2, dw, dh};
        SDL_RenderCopy(F.ren, F.tex, nullptr, &dst);
    } else {
        // destination rect is the unrotated one (w/h swapped for 90/270); SDL rotates it about its centre, clockwise degrees
        const int rw = (rot & 1) ? dh : dw, rh = (rot & 1) ? dw : dh;
        SDL_Rect dst{(ow - rw) / 2, (oh - rh) / 2, rw, rh};
        SDL_RenderCopyEx(F.ren, F.tex, nullptr, &dst, -90.0 * rot, nullptr, SDL_FLIP_NONE);
    }
    if (F.vcursor && F.vc_active && rot == 0 && !F.menu) {   // the core draws no cursor of its own: a small cross, white with a black outline
        const int cxp = (ow - dw) / 2 + (int)((F.vcx * 0.5f + 0.5f) * dw), cyp = (oh - dh) / 2 + (int)((F.vcy * 0.5f + 0.5f) * dh);
        // a small solid square that inverts the picture under it (dark on light, light on dark): 4 core pixels wide, scaled with the picture
        const int side = cursor_side(dh, F.tex_h);
        static const SDL_BlendMode invert = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE_MINUS_DST_COLOR, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD,
                                                                       SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
        SDL_SetRenderDrawBlendMode(F.ren, invert);
        SDL_SetRenderDrawColor(F.ren, 255, 255, 255, 255);
        const SDL_Rect sq{cxp - side / 2, cyp - side / 2, side, side};
        SDL_RenderFillRect(F.ren, &sq);
        SDL_SetRenderDrawBlendMode(F.ren, SDL_BLENDMODE_NONE);
    }
    draw_hud(ow, oh);
    if (F.menu) draw_menu(ow, oh);
    if (!F.screen_shot_path.empty()) {
        static int shown = 0;
        if (++shown == 120) {   // read back the renderer's own output, i.e. what is about to go to the screen
            std::vector<uint8_t> px((size_t)ow * oh * 4);
            if (SDL_RenderReadPixels(F.ren, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), ow * 4) == 0) {
                if (FILE* f = std::fopen(F.screen_shot_path.c_str(), "wb")) {
                    std::fprintf(f, "P6\n%d %d\n255\n", ow, oh);
                    for (size_t i = 0; i < (size_t)ow * oh; ++i) std::fwrite(&px[i * 4], 1, 3, f);
                    std::fclose(f);
                }
            }
        }
    }
    SDL_RenderPresent(F.ren);
}

// Read the core's FBO back into CPU memory as top-down RGBA rows. Only the old (non zero-copy) path and --shot use this.
const void* hw_read_frame(unsigned w, unsigned h, size_t& pitch) {
    const size_t row = (size_t)w * 4;
    F.hw_pix.resize(row * h);
    gl::fn.BindFramebuffer(gl::FRAMEBUFFER, F.hw_fbo);
    gl::fn.PixelStorei(gl::PACK_ALIGNMENT, 1);
    gl::fn.ReadPixels(0, 0, (int)w, (int)h, gl::RGBA, gl::UNSIGNED_BYTE, F.hw_pix.data());
    pitch = row;
    if (!F.hw.bottom_left_origin) return F.hw_pix.data();
    F.hw_flip.resize(row * h);   // GL rows run bottom-up: flip
    for (unsigned y = 0; y < h; ++y) std::memcpy(&F.hw_flip[(size_t)y * row], &F.hw_pix[(size_t)(h - 1 - y) * row], row);
    return F.hw_flip.data();
}

void video_cb(const void* data, unsigned w, unsigned h, size_t pitch) {
    struct Timed { double t0 = now_ms(); ~Timed() { P.vcb += now_ms() - t0; } } timed;   // whole callback (includes the vsync wait inside the swap)
    if (!data) { if (F.draw_frame) { present(); hw_enter(); } return; }   // duplicated frame: re-present previous
    ++P.shown;
    if (!F.draw_frame) return;                                         // fast-forward: skip in-between frames
    const bool hwf = (data == RETRO_HW_FRAME_BUFFER_VALID);             // hardware core: the frame is in our FBO
    if (hwf && F.zc) {   // zero-copy: the frame never leaves the GPU
        if (w > F.hw_w || h > F.hw_h) hw_alloc_fbo(w > F.hw_w ? w : F.hw_w, h > F.hw_h ? h : F.hw_h);
        F.zc_w = w; F.zc_h = h;
        if (!F.shot_path.empty()) {   // --shot wants the pixels: read them back (only then)
            size_t sp = 0; const void* s = hw_read_frame(w, h, sp);
            F.last_w = w; F.last_h = h; F.last_pitch = (unsigned)sp; F.last_hw = true;
            F.last_frame.assign((const uint8_t*)s, (const uint8_t*)s + sp * h);
        }
        present();
        hw_enter();   // the core gets its FBO / viewport back
        return;
    }
    if (F.sw_gl && !hwf) {   // software core on a GLES board: upload the frame and draw it with the same quad as the hardware cores
        sw_gl_upload(data, w, h, pitch);
        if (!F.shot_path.empty()) {
            F.last_w = w; F.last_h = h; F.last_pitch = (unsigned)pitch; F.last_hw = false;
            F.last_frame.assign((const uint8_t*)data, (const uint8_t*)data + pitch * h);
        }
        present();
        return;
    }
    const Uint32 pf = hwf ? SDL_PIXELFORMAT_ABGR8888                    // RGBA bytes as read back from GL
                    : F.fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? SDL_PIXELFORMAT_ARGB8888
                    : F.fmt == RETRO_PIXEL_FORMAT_RGB565 ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_ARGB1555;
    const void* src = data; size_t spitch = pitch;
    if (hwf) {
        if (w > F.hw_w || h > F.hw_h) hw_alloc_fbo(w > F.hw_w ? w : F.hw_w, h > F.hw_h ? h : F.hw_h);
        const double tr = now_ms();
        src = hw_read_frame(w, h, spitch);
        P.read += now_ms() - tr;
    }
    if (!F.tex || F.tex_w != w || F.tex_h != h || F.tex_pf != pf) {
        if (F.tex) SDL_DestroyTexture(F.tex);
        F.tex = SDL_CreateTexture(F.ren, pf, SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
        F.tex_w = w; F.tex_h = h; F.tex_pf = pf;
    }
    const double tu = now_ms();
    SDL_UpdateTexture(F.tex, nullptr, src, (int)spitch);
    P.upload += now_ms() - tu;
    if (!F.shot_path.empty()) {
        F.last_w = w; F.last_h = h; F.last_pitch = (unsigned)spitch; F.last_hw = hwf;
        F.last_frame.assign((const uint8_t*)src, (const uint8_t*)src + spitch * h);
    }
    const double td = now_ms();
    present();
    P.draw += now_ms() - td;
    if (hwf) hw_enter();   // SDL's renderer used its own context while presenting: give the core its context back
}

// run one core frame with the core's GL context current (timed)
void run_core() {
    const double t0 = now_ms();
    hw_enter();
    core.run();
    P.run += now_ms() - t0; ++P.n;
}

// ---------- audio ----------
void audio_batch_cb_impl(const int16_t* d, size_t frames) {
    P.audio += frames;
    if (F.audio && !F.ff && !F.rew) SDL_QueueAudio(F.audio, d, (Uint32)(frames * 4));
}
size_t audio_batch_cb(const int16_t* d, size_t frames) { audio_batch_cb_impl(d, frames); return frames; }
void audio_cb(int16_t l, int16_t r) { int16_t s[2] = {l, r}; audio_batch_cb_impl(s, 1); }

// ---------- input ----------
// Fixed Xbox-style positional layout: bottom/right/left/top = SDL A/B/X/Y.
// RetroPad B/A/Y/X are positioned bottom/right/left/top, so this is a straight positional pass-through.
const struct { SDL_GameControllerButton sdl; unsigned rb; } MAP[] = {
    {SDL_CONTROLLER_BUTTON_A, RETRO_DEVICE_ID_JOYPAD_B}, {SDL_CONTROLLER_BUTTON_B, RETRO_DEVICE_ID_JOYPAD_A},
    {SDL_CONTROLLER_BUTTON_X, RETRO_DEVICE_ID_JOYPAD_Y}, {SDL_CONTROLLER_BUTTON_Y, RETRO_DEVICE_ID_JOYPAD_X},
    {SDL_CONTROLLER_BUTTON_START, RETRO_DEVICE_ID_JOYPAD_START},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, RETRO_DEVICE_ID_JOYPAD_L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, RETRO_DEVICE_ID_JOYPAD_R},
    {SDL_CONTROLLER_BUTTON_LEFTSTICK, RETRO_DEVICE_ID_JOYPAD_L3}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, RETRO_DEVICE_ID_JOYPAD_R3},
    {SDL_CONTROLLER_BUTTON_DPAD_UP, RETRO_DEVICE_ID_JOYPAD_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT},
};

// Android lists the TV remote (aml_keypad, cec_input ...) as a "game controller" too, and it comes first. Opening
// just the first one meant a real gamepad was never opened, so none of its buttons (hotkeys, D-pad) ever arrived.
static bool pad_is_remote(const char* name) {
    std::string n = name ? name : "";
    for (auto& c : n) c = (char)std::tolower((unsigned char)c);
    for (const char* w : { "keypad", "keyboard", "remote", "cec_input", "accelerometer" })
        if (n.find(w) != std::string::npos) return true;
    return false;
}

// A name that says "this is a game pad". Wireless air-mouse remotes also register as game controllers, so among the devices that are
// not obviously remotes, one with such a name wins over an unnamed one.
static bool pad_looks_like_gamepad(const char* name) {
    std::string n = name ? name : "";
    for (auto& c : n) c = (char)std::tolower((unsigned char)c);
    for (const char* w : { "x-box", "xbox", "gamepad", "controller", "joystick", "dualshock", "dualsense", "wireless controller", "8bitdo", "pro controller" })
        if (n.find(w) != std::string::npos) return true;
    return false;
}

void open_pad() {
    int best = -1, named = -1, fallback = -1;   // named = a device called a game pad, best = any other non-remote, fallback = a remote (only when nothing better exists)
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) continue;
        const char* nm = SDL_GameControllerNameForIndex(i);
        if (pad_is_remote(nm)) { if (fallback < 0) fallback = i; }
        else if (pad_looks_like_gamepad(nm)) { named = i; break; }
        else if (best < 0) best = i;
    }
    if (named >= 0) best = named;
    if (F.pad) {   // already open: only swap a remote (or an unnamed device) for a real gamepad that showed up later
        const char* cur = SDL_GameControllerName(F.pad);
        const bool cur_weak = pad_is_remote(cur) || (named >= 0 && !pad_looks_like_gamepad(cur));
        if (best < 0 || !cur_weak) return;
        SDL_GameControllerClose(F.pad); F.pad = nullptr;
    }
    const int pick = best >= 0 ? best : fallback;
    if (pick < 0) return;
    F.pad = SDL_GameControllerOpen(pick);
    if (F.pad) plog("[pad] using '%s'\n", SDL_GameControllerName(F.pad));
}

void open_menu() {
    F.menu = true; F.menu_sel = 0;
    if (F.audio) { SDL_ClearQueuedAudio(F.audio); SDL_PauseAudioDevice(F.audio, 1); }
}
void close_menu() {
    F.menu = false;
    if (F.audio) SDL_PauseAudioDevice(F.audio, 0);
}
void menu_activate() {
    switch (F.menu_sel) {
    case 0: close_menu(); break;
    case 1: save_state(); close_menu(); break;
    case 2: load_state(); close_menu(); break;
    case 3: core.reset(); close_menu(); break;
    case 4: F.show_fps = !F.show_fps; break;
    default: F.quit = true; break;
    }
}
void menu_move(int d) { F.menu_sel = (F.menu_sel + d + MENU_ITEMS) % MENU_ITEMS; }

// Internal-resolution option per core (value for 1X..4X). Only cores listed here (hardware-rendered ones, once the
// player supports them) can change resolution; software cores have a fixed output and just report "1X ONLY".
struct ResOpt { const char* core; const char* key; const char* v[4]; };
const ResOpt RES_OPTS[] = {
    {"ppsspp",            "ppsspp_internal_resolution",           {"480x272", "960x544", "1440x816", "1920x1088"}},
    {"flycast",           "flycast_internal_resolution",          {"640x480", "1280x960", "1920x1440", "2560x1920"}},
    {"mupen64plus_next",  "mupen64plus-43screensize",             {"320x240", "640x480", "960x720", "1280x960"}},
    {"parallel_n64",      "parallel-n64-screensize",              {"320x240", "640x480", "960x720", "1280x960"}},
};
void cycle_resolution() {
    const ResOpt* ro = nullptr;
    for (auto& r : RES_OPTS) if (F.core_name.find(r.core) != std::string::npos) { ro = &r; break; }
    char b[24];
    if (!ro) { std::snprintf(b, sizeof b, "RES 1X ONLY"); osd_show(b); return; }
    int next = F.res_level % 4 + 1;
    if (!ro->v[next - 1]) next = 1;   // this core has fewer steps: wrap to 1X
    F.res_level = next;
    F.opt_user[ro->key] = ro->v[next - 1];
    F.var_update = true;
    std::snprintf(b, sizeof b, "RES %dX", next); osd_show(b);
}

// NDS: R3 switches the two screens between stacked and side by side (melondsds does it by itself; melonds and desmume2015 only through their option)
void cycle_nds_layout() {
    const bool desm = F.core_name.find("desmume") != std::string::npos;
    F.layout_h = !F.layout_h;
    F.opt_user[desm ? "desmume_screens_layout" : "melonds_screen_layout"] = desm ? (F.layout_h ? "left/right" : "top/bottom") : (F.layout_h ? "Left/Right" : "Top/Bottom");
    F.var_update = true;
    osd_show(F.layout_h ? "SIDE BY SIDE" : "STACKED");
}

void hotkey_combo(SDL_GameControllerButton b) {
    F.hotkey_used = true;
    switch (b) {
    case SDL_CONTROLLER_BUTTON_START: F.quit = true; break;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: save_state(); break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: load_state(); break;
    case SDL_CONTROLLER_BUTTON_Y: F.show_fps = !F.show_fps; break;   // the FPS number itself is the indicator, no text message
    case SDL_CONTROLLER_BUTTON_X: cycle_resolution(); break;
    default: F.hotkey_used = false; break;
    }
}

void poll_input() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (F.debug_input) {
            switch (e.type) {
            case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
                plog("input: controller button %d %s\n", (int)e.cbutton.button, e.type == SDL_CONTROLLERBUTTONDOWN ? "down" : "up"); break;
            case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
                plog("input: joystick button %d %s\n", (int)e.jbutton.button, e.type == SDL_JOYBUTTONDOWN ? "down" : "up"); break;
            case SDL_KEYDOWN: plog("input: key %d\n", (int)e.key.keysym.sym); break;
            default: break;
            }
        }
        switch (e.type) {
        case SDL_QUIT: F.quit = true; break;
        case SDL_CONTROLLERDEVICEADDED: open_pad(); break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (F.pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(F.pad))) { SDL_GameControllerClose(F.pad); F.pad = nullptr; open_pad(); }
            break;
        case SDL_CONTROLLERBUTTONDOWN:
            for (auto& b : MAP) if (b.sdl == e.cbutton.button) F.latch |= 1u << b.rb;
            if (F.vcursor && !F.menu && !F.hotkey_held && e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) cycle_nds_layout();
            if (F.menu) {   // menu navigation: D-pad = move, bottom button (A) = confirm, right button (B) / Start = close
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: menu_move(-1); break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menu_move(1); break;
                case SDL_CONTROLLER_BUTTON_A: menu_activate(); break;
                case SDL_CONTROLLER_BUTTON_B:
                case SDL_CONTROLLER_BUTTON_START: close_menu(); break;
                default: break;
                }
                break;
            }
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) { F.hotkey_held = true; F.hotkey_used = false; }
            else if (F.hotkey_held) hotkey_combo((SDL_GameControllerButton)e.cbutton.button);
            break;
        case SDL_CONTROLLERBUTTONUP:
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) {
                if (F.hotkey_held && !F.hotkey_used) F.select_pulse = 6;   // plain tap = SELECT
                F.hotkey_held = false;
            }
            break;
        case SDL_KEYDOWN:   // keyboard fallback: Esc quit (closes the menu first), F1/M menu, F5 save, F7 load, F3 FPS
            if (F.menu) {
                switch (e.key.keysym.sym) {
                case SDLK_UP: menu_move(-1); break;
                case SDLK_DOWN: menu_move(1); break;
                case SDLK_RETURN: case SDLK_KP_ENTER: menu_activate(); break;
                case SDLK_ESCAPE: case SDLK_AC_BACK: case SDLK_F1: case SDLK_m: close_menu(); break;
                default: break;
                }
                break;
            }
            if (e.key.keysym.sym == SDLK_F1 || e.key.keysym.sym == SDLK_m) open_menu();
            else if (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_AC_BACK) F.quit = true;
            else if (e.key.keysym.sym == SDLK_F5) save_state();
            else if (e.key.keysym.sym == SDLK_F7) load_state();
            else if (e.key.keysym.sym == SDLK_F3) F.show_fps = !F.show_fps;
            break;
        }
    }
    F.axis[0] = F.axis[1] = F.axis[2] = F.axis[3] = 0;
    F.ff = F.rew = false;
    if (F.pad && F.hotkey_held && !F.menu && !F.no_ffrew) {   // hotkey + R2 = fast-forward, hotkey + L2 = rewind
        const int TT = 12000;
        if (SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TT) { F.ff = true; F.hotkey_used = true; }
        else if (SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TT) { F.rew = true; F.hotkey_used = true; }
    }
    uint16_t m = 0;
    if (F.pad && !F.hotkey_held) {
        for (auto& b : MAP) if (SDL_GameControllerGetButton(F.pad, b.sdl)) m |= 1u << b.rb;
        const int T = 16000;   // left stick as D-pad (only for cores that do not read the analog stick themselves)
        int ax = SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_LEFTY);
        if (!F.analog_used && !F.vcursor) {
            if (ax < -T) m |= 1u << RETRO_DEVICE_ID_JOYPAD_LEFT; if (ax > T) m |= 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT;
            if (ay < -T) m |= 1u << RETRO_DEVICE_ID_JOYPAD_UP;   if (ay > T) m |= 1u << RETRO_DEVICE_ID_JOYPAD_DOWN;
        }
        // triggers are axes in SDL: L2 / R2 (Dreamcast triggers, PS1 L2/R2 ...)
        if (SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000) m |= 1u << RETRO_DEVICE_ID_JOYPAD_L2;
        if (SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000) m |= 1u << RETRO_DEVICE_ID_JOYPAD_R2;
        F.axis[0] = (int16_t)ax; F.axis[1] = (int16_t)ay;
        F.axis[2] = (int16_t)SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_RIGHTX);
        F.axis[3] = (int16_t)SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_RIGHTY);
        if (F.debug_input) {
            static int la = 0, lb = 0, lc = 0, ld = 0;
            if (std::abs(ax - la) > 3000 || std::abs(ay - lb) > 3000 || std::abs(F.axis[2] - lc) > 3000 || std::abs(F.axis[3] - ld) > 3000) {
                la = ax; lb = ay; lc = F.axis[2]; ld = F.axis[3];
                plog("input: axes L %d,%d  R %d,%d  cursor_on_left=%d vcursor=%d\n", ax, ay, (int)F.axis[2], (int)F.axis[3], (int)F.cursor_on_left, (int)F.vcursor);
            }
        }
        if (F.cursor_on_left) {   // NDS touch cursor: left stick moves it, the east button (by position, not label) clicks; R2 still clicks too
            F.axis[2] = F.axis[0]; F.axis[3] = F.axis[1]; F.axis[0] = F.axis[1] = 0;
            if (SDL_GameControllerGetButton(F.pad, SDL_CONTROLLER_BUTTON_B)) m |= 1u << RETRO_DEVICE_ID_JOYPAD_R2;   // east button; the south one stays a plain game button
        }
    }
    if (!F.hotkey_held) {
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        static const struct { SDL_Scancode sc; unsigned rb; } KM[] = {
            {SDL_SCANCODE_UP, RETRO_DEVICE_ID_JOYPAD_UP}, {SDL_SCANCODE_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN},
            {SDL_SCANCODE_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT}, {SDL_SCANCODE_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT},
            {SDL_SCANCODE_Z, RETRO_DEVICE_ID_JOYPAD_B}, {SDL_SCANCODE_X, RETRO_DEVICE_ID_JOYPAD_A},
            {SDL_SCANCODE_A, RETRO_DEVICE_ID_JOYPAD_Y}, {SDL_SCANCODE_S, RETRO_DEVICE_ID_JOYPAD_X},
            {SDL_SCANCODE_RETURN, RETRO_DEVICE_ID_JOYPAD_START}, {SDL_SCANCODE_RSHIFT, RETRO_DEVICE_ID_JOYPAD_SELECT},
            {SDL_SCANCODE_BACKSPACE, RETRO_DEVICE_ID_JOYPAD_SELECT},
            {SDL_SCANCODE_Q, RETRO_DEVICE_ID_JOYPAD_L}, {SDL_SCANCODE_W, RETRO_DEVICE_ID_JOYPAD_R},
        };
        if (ks) for (auto& k : KM) if (ks[k.sc]) m |= 1u << k.rb;
    }
    if (F.select_pulse > 0) { m |= 1u << RETRO_DEVICE_ID_JOYPAD_SELECT; }
    {   // mouse / touch screen -> libretro pointer, mapped onto the letterboxed picture (same rectangle as present())
        int wx = 0, wy = 0; const Uint32 mb = SDL_GetMouseState(&wx, &wy);
        int ww = 0, wh = 0, ow = 0, oh = 0;
        SDL_GetWindowSize(F.win, &ww, &wh); SDL_GL_GetDrawableSize(F.win, &ow, &oh);
        const unsigned rot = F.rotation & 3;
        float asp = F.aspect > 0 ? F.aspect : (F.zc ? (F.zc_h ? (float)F.zc_w / (float)F.zc_h : 0.f) : (F.tex_h ? (float)F.tex_w / (float)F.tex_h : 0.f));
        if (ww > 0 && wh > 0 && ow > 0 && oh > 0 && asp > 0.f && rot == 0) {
            const float px = wx * (float)ow / (float)ww, py = wy * (float)oh / (float)wh;
            int dh = oh, dw = (int)(oh * asp);
            if (dw > ow) { dw = ow; dh = (int)(ow / asp); }
            const float x0 = (ow - dw) * 0.5f, y0 = (oh - dh) * 0.5f;
            float nx = (px - x0) / (float)dw, ny = (py - y0) / (float)dh;   // 0..1 across the picture
            F.ptr_inside = nx >= 0.f && nx <= 1.f && ny >= 0.f && ny <= 1.f;
            nx = nx < 0.f ? 0.f : (nx > 1.f ? 1.f : nx); ny = ny < 0.f ? 0.f : (ny > 1.f ? 1.f : ny);
            F.ptr_x = (int16_t)((nx * 2.f - 1.f) * 32767.f); F.ptr_y = (int16_t)((ny * 2.f - 1.f) * 32767.f);
        } else F.ptr_inside = false;
        F.ptr_down = !F.menu && !F.hotkey_held && F.ptr_inside && (mb & SDL_BUTTON(SDL_BUTTON_LEFT));
        if (F.vcursor) {   // left stick moves the cursor, east button / R2 click; a moving mouse takes the pointer back
            const bool mouse_moved = wx != F.last_mx || wy != F.last_my || (mb & SDL_BUTTON(SDL_BUTTON_LEFT));
            const bool had_mouse = F.last_mx >= 0;
            F.last_mx = wx; F.last_my = wy;
            bool click = false; float sx = 0.f, sy = 0.f;
            if (F.pad && !F.hotkey_held && !F.menu) {
                const int DZ = 6000;
                int ax = SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_LEFTY);
                if (ax > DZ || ax < -DZ) sx = (float)ax / 32768.f;
                if (ay > DZ || ay < -DZ) sy = (float)ay / 32768.f;
                click = SDL_GameControllerGetButton(F.pad, SDL_CONTROLLER_BUTTON_B) || SDL_GameControllerGetAxis(F.pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
            }
            if (sx != 0.f || sy != 0.f || click) F.vc_active = true;
            else if (mouse_moved && had_mouse) F.vc_active = false;
            if (F.vc_active) {
                const float speed = 0.035f;   // of the picture half-size per frame at full deflection
                F.vcx += sx * speed; F.vcy += sy * speed;
                F.vcx = F.vcx < -1.f ? -1.f : (F.vcx > 1.f ? 1.f : F.vcx); F.vcy = F.vcy < -1.f ? -1.f : (F.vcy > 1.f ? 1.f : F.vcy);
                F.ptr_x = (int16_t)(F.vcx * 32767.f); F.ptr_y = (int16_t)(F.vcy * 32767.f);
                F.ptr_inside = true; F.ptr_down = click;
            }
            F.axis[0] = F.axis[1] = 0;   // the core must not also move its own emulated pointer with the left stick
        }
    }
    if (F.menu) m = 0;
    if (!F.hotkey_held && !F.menu) m |= (uint16_t)F.latch;
    F.latch = 0;
    if (F.debug_input) { static uint16_t last = 0; if (m != last) { plog("input: pad mask %04x\n", (unsigned)m); last = m; } }
    F.pad_mask = m;
}

// libretro input_poll callback: intentionally empty. Cores such as mupen64plus (libco coroutines) call it while running on their own
// stack; SDL's joystick update calls into Java (JNI) there, and ART then aborts with a bogus StackOverflowError.
// We poll SDL once per frame in the main loop (poll_input) before entering the core instead.
void input_poll_cb() {}

int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (F.debug_input) {   // each distinct (port, device, index, id) the core asks for, once
        static std::vector<unsigned> seen;
        const unsigned key = (port << 24) ^ (device << 16) ^ (index << 8) ^ id;
        bool known = false;
        for (unsigned k : seen) if (k == key) { known = true; break; }
        if (!known && seen.size() < 64) { seen.push_back(key); plog("input: core asks port=%u device=%u index=%u id=%u\n", port, device, index, id); }
    }
    if (port == 0 && (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG) {
        F.analog_used = true;
        if (index > RETRO_DEVICE_INDEX_ANALOG_RIGHT || id > RETRO_DEVICE_ID_ANALOG_Y) return 0;
        return F.axis[index * 2 + id];
    }
    if (port == 0 && (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_POINTER) {
        if (index != 0) return 0;
        switch (id) {
            case RETRO_DEVICE_ID_POINTER_X: return F.ptr_x;
            case RETRO_DEVICE_ID_POINTER_Y: return F.ptr_y;
            case RETRO_DEVICE_ID_POINTER_PRESSED: return F.ptr_down ? 1 : 0;
            default: return 0;
        }
    }
    if (port != 0 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)F.pad_mask;
    return id < 16 ? (F.pad_mask >> id) & 1 : 0;
}

void write_shot() {
    if (F.shot_path.empty() || F.last_frame.empty()) return;
    FILE* f = std::fopen(F.shot_path.c_str(), "wb"); if (!f) return;
    std::fprintf(f, "P6\n%u %u\n255\n", F.last_w, F.last_h);
    for (unsigned y = 0; y < F.last_h; ++y) for (unsigned x = 0; x < F.last_w; ++x) {
        uint8_t r, g, b; const uint8_t* p = &F.last_frame[y * F.last_pitch];
        if (F.last_hw) { r = p[x * 4]; g = p[x * 4 + 1]; b = p[x * 4 + 2]; }
        else if (F.fmt == RETRO_PIXEL_FORMAT_XRGB8888) { uint32_t v = ((const uint32_t*)p)[x]; r = v >> 16; g = v >> 8; b = v; }
        else if (F.fmt == RETRO_PIXEL_FORMAT_RGB565) { uint16_t v = ((const uint16_t*)p)[x]; r = ((v >> 11) & 31) << 3; g = ((v >> 5) & 63) << 2; b = (v & 31) << 3; }
        else { uint16_t v = ((const uint16_t*)p)[x]; r = ((v >> 10) & 31) << 3; g = ((v >> 5) & 31) << 3; b = (v & 31) << 3; }
        std::fputc(r, f); std::fputc(g, f); std::fputc(b, f);
    }
    std::fclose(f);
}


// ---------- system -> core table ----------
// System short name (matches the icon key of systems.js in the theme) -> core file name. Can be overridden by ~/.config/poniaemu/cores.ini (one "system=core.so" per line).
// Ports are handled separately.

bool file_exists(const std::string& p) { struct stat st; return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

std::string exe_dir() {
    char b[4096]; ssize_t n = ::readlink("/proc/self/exe", b, sizeof b - 1);
    if (n <= 0) return ".";
    b[n] = 0; std::string s = b; size_t k = s.find_last_of('/');
    return k == std::string::npos ? "." : s.substr(0, k);
}

std::string find_core_file(const std::string& file, const std::vector<std::string>& cores_dirs, const std::string& system = "");

std::string resolve_core(const std::string& system, const std::vector<std::string>& cores_dirs) {
    const std::string sys_key = ponia::resolve_system(system);   // alias (collection short name) -> system key; an unknown one is used as the key as it is
    const std::string key = sys_key.empty() ? system : sys_key;
    std::string file;
    const std::string cid = ponia::core_id_for_system(key);
    if (!cid.empty()) file = ponia::core_file(cid);
    const char* home = std::getenv("HOME");
    if (home) {   // user override table
        FILE* f = std::fopen((std::string(home) + "/.config/poniaemu/cores.ini").c_str(), "r");
        if (f) {
            char line[512];
            while (std::fgets(line, sizeof line, f)) {
                std::string l = line; size_t e = l.find('=');
                if (e == std::string::npos) continue;
                auto trim = [](std::string x) { size_t a = x.find_first_not_of(" \t\r\n"), b = x.find_last_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : x.substr(a, b - a + 1); };
                if (trim(l.substr(0, e)) == key || trim(l.substr(0, e)) == system) file = trim(l.substr(e + 1));
            }
            std::fclose(f);
        }
    }
    if (file.empty()) return "";
    return find_core_file(file, cores_dirs, system);
}

std::string find_core_file(const std::string& file, const std::vector<std::string>& cores_dirs, const std::string& system) {
    const char* home = std::getenv("HOME");
    if (file.find('/') != std::string::npos) return file;
    std::vector<std::string> dirs;
    for (auto& cd : cores_dirs) dirs.push_back(cd);
    if (const char* e = std::getenv("PONIA_CORES_DIR")) dirs.push_back(e);
    dirs.push_back(exe_dir() + "/cores");
    dirs.push_back(exe_dir() + "/../lib/poniaemu/cores");
    if (home) dirs.push_back(std::string(home) + "/.config/poniaemu/cores");
    dirs.push_back("/usr/lib/poniaemu/cores");
    dirs.push_back("/usr/lib/libretro");
    for (auto& d : dirs) {
        if (file_exists(d + "/" + file)) return d + "/" + file;
        if (file_exists(d + "/lib" + file)) return d + "/lib" + file;   // Android: a .so inside the APK must be named lib*.so
    }
    plog("poniaplay: core %s for system '%s' not found (searched %zu dirs)\n", file.c_str(), system.c_str(), dirs.size());
    return "";
}

} // namespace

int ponia_play(int argc, char** argv) {
    if (const char* env = std::getenv("PONIAPLAY_CORE_DEBUG"))
        g_core_debug_log = env[0] == '1';
    std::string core_path, system_name;
    std::vector<std::string> cores_dirs;
    std::string bios_arg;
    std::vector<std::string> dep_paths;   // --dep P (repeatable)
    std::vector<std::string> try_cores;   // --try-cores a,b,c: core ids in the order to try them (the frontend's answer from PoniaIdent)
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--core") core_path = next();
        else if (a == "--try-cores") {
            const std::string list = next();
            size_t from = 0;
            while (from <= list.size()) {
                size_t comma = list.find(',', from);
                if (comma == std::string::npos) comma = list.size();
                if (comma > from) try_cores.push_back(list.substr(from, comma - from));
                from = comma + 1;
            }
        }
        else if (a == "--system") { system_name = next(); F.pixel_art_hw = system_name == "dos"; }
        else if (a == "--cores-dir") cores_dirs.push_back(next());
        else if (a == "--content") F.content_path = next();
        else if (a == "--system-dir") F.system_dir = next();
        else if (a == "--save-dir") F.save_dir = next();
        else if (a == "--bios-dir") bios_arg = next();
        else if (a == "--dep") dep_paths.push_back(next());   // repeatable: an archive of another romset the game needs (found by the frontend)
        else if (a == "--debug-input") F.debug_input = true;
        else if (a == "--core-debug") g_core_debug_log = true;   // keep the DEBUG lines of the core in the log (see log_cb)
        else if (a == "--no-zerocopy") F.zc_off = true;   // A/B test: force the old read-back present path
        else if (a == "--sharpen") F.sharpen = (float)std::atof(next().c_str());   // 0=off, try 0.3~0.8
        else if (a == "--frames") F.max_frames = (unsigned)std::atoi(next().c_str());
        else if (a == "--shot") F.shot_path = next();
        else if (a == "--shot-screen") F.screen_shot_path = next();   // debug: what the renderer really drew (software-core path), taken at frame 120
        else if (a == "--option") { std::string kv = next(); size_t p = kv.find('='); if (p != std::string::npos) F.opt_user[kv.substr(0, p)] = kv.substr(p + 1); }
    }
    ::setenv("TMPDIR", F.save_dir.c_str(), 1);   // Android has no /tmp; some cores (AppleWin) use tmpfile()
#ifdef __ANDROID__
    g_tmp_dir = F.save_dir;
#endif
    // A SuperGrafx ROM is stored as a plain PC Engine game (same folder, same extension), so route it by its content:
    // `poniaplay --system pce` then behaves exactly like the frontend, which does the same check.
    if (!system_name.empty() && ponia::resolve_system(system_name) == "pce"
        && file_exists(F.content_path) && ponia::is_supergrafx_rom(F.content_path))
        system_name = "sgx";
    // An ordered list from the frontend wins over the system's default core: the first one that is installed starts, the rest stay
    // for the fallback below. Ids nobody installed are skipped; when none is installed the system's own core is used as before.
    size_t try_next = 0;
    if (core_path.empty() && !try_cores.empty()) {
        while (try_next < try_cores.size() && core_path.empty()) {
            const std::string id = try_cores[try_next++];
            core_path = find_core_file(ponia::core_file(id), cores_dirs, system_name);
            if (core_path.empty()) plog("poniaplay: core %s from the list is not installed\n", id.c_str());
        }
        if (core_path.empty()) try_next = 0;
    }
    if (core_path.empty() && !system_name.empty()) core_path = resolve_core(system_name, cores_dirs);
    if (core_path.empty() || F.content_path.empty()) {
        plog("usage: poniaplay (--core X_libretro.so | --system fc) --content ROM [--cores-dir D] [--system-dir D] [--save-dir D] [--option k=v]\n");
        return 2;
    }
    size_t sl = F.content_path.find_last_of("/\\");
    F.base_name = F.content_path.substr(sl == std::string::npos ? 0 : sl + 1);
    size_t dot = F.base_name.find_last_of('.'); if (dot != std::string::npos) F.base_name.resize(dot);

    // Ponia.Roms/BIOS -> the system directory of the core; mame2003_plus also needs the BIOS next to the game, which is solved with links in a staging directory
    {
        const std::string bios = ponia::find_bios_dir(F.content_path, bios_arg);
        if (!bios.empty()) {
            const int n = ponia::sync_bios(bios, F.system_dir);
            plog("poniaplay: BIOS folder %s -> %s (%d files)\n", bios.c_str(), F.system_dir.c_str(), n);
        }
        // Romsets the game needs that sit in another folder of the collection: FBNeo looks for them in system/fbneo, the MAME cores
        // next to the game (the staging below)
        for (const std::string& dep : dep_paths) {
            const size_t sl = dep.find_last_of('/');
            const std::string name = dep.substr(sl == std::string::npos ? 0 : sl + 1);
            if (ponia::bios_detail::link_one(dep, F.system_dir + "/fbneo/" + name))
                plog("poniaplay: needed romset %s linked\n", dep.c_str());
        }
        if (core_path.find("mame") != std::string::npos) {   // mame2003_plus / mamearcade: the BIOS must be in the same directory as the game
            const std::string staged = ponia::stage_mame_content(F.content_path, bios, F.save_dir + "/" + kStageDir, dep_paths);
            if (!staged.empty()) { plog("poniaplay: MAME content staged at %s\n", staged.c_str()); F.content_path = staged; }
        }
    }
    // A few cores register "old-style options" whose first value is not the real default (by the old convention the first one = the default); fix it here by core name; --option has priority
    {
        static const struct { const char* core; const char* key; const char* val; } CORE_DEFAULTS[] = {
            {"applewin", "applewin_machine", "Apple //e (enhanced)"},   // the first value "Apple II (original)" does not boot by itself and stops at the ??@@ screen
            // PSP: 3-frame buffering (same as the standalone version). With the 2 frames that the core defaults to, a low-end GPU only reaches 41-55 fps in 2X matches, while 3 frames hold about 60; the price is slightly more input latency
            {"ppsspp", "ppsspp_inflight_frames", "Up to 2"},
            // PSP games mostly run at 30 fps: the default "render duplicate frames to 60 Hz" draws every frame twice, which doubles the GPU work on a small Mali; 16x anisotropic filtering is the core's default as well
            {"ppsspp", "ppsspp_frame_duplication", "disabled"},
            {"ppsspp", "ppsspp_texture_anisotropic_filtering", "disabled"},
            // skip at most 1 frame, and only when the game falls behind (auto): keeps the speed and the sound steady on a small GPU
            {"ppsspp", "ppsspp_frameskip", "1"},
            {"ppsspp", "ppsspp_auto_frameskip", "enabled"},
            // NDS: the ARM64 / x86-64 JIT is off by default; interpreting is about 2x slower and a small ARM board cannot keep up with it
            {"melondsds", "melonds_jit_enable", "enabled"},
            // the cursor is hidden by default in some builds of the core (first value of "Cursor Mode" = disabled): show it, and hide it again after a few idle seconds
            {"melondsds", "melonds_show_cursor", "timeout"},
            // the older NDS cores read the stylus from the mouse by default; the player hands them a pointer, so ask for touch mode
            {"melonds_libretro", "melonds_touch_mode", "Touch"},
            {"desmume", "desmume_pointer_type", "touch"},
        };
        size_t q0 = core_path.find_last_of("/\\");
        const std::string cn = core_path.substr(q0 == std::string::npos ? 0 : q0 + 1);
        F.cursor_on_left = cn.find("melondsds") != std::string::npos;
        F.vcursor = !F.cursor_on_left && (cn.find("melonds") != std::string::npos || cn.find("desmume") != std::string::npos);
        for (const auto& d : CORE_DEFAULTS)
            if (cn.find(d.core) != std::string::npos && !F.opt_user.count(d.key)) F.opt_user[d.key] = d.val;
#if defined(__linux__) && !defined(__ANDROID__)
        // The AppleWin core resolves "<directory of the executable>/../applewin" with canonical(), which throws when the folder is missing
        // (its ROMs are embedded, the folder itself stays empty). Create it so the core can start.
        if (cn.find("applewin") != std::string::npos) {
            char self[4096];
            const ssize_t len = ::readlink("/proc/self/exe", self, sizeof(self) - 1);
            if (len > 0) {
                std::string dir(self, (size_t)len);
                const size_t k = dir.find_last_of('/');
                if (k != std::string::npos) {
                    dir.resize(k);
                    const size_t k2 = dir.find_last_of('/');
                    if (k2 != std::string::npos) {
                        dir.resize(k2);
                        ::mkdir((dir + "/applewin").c_str(), 0755);   // best effort
                    }
                }
            }
        }
#endif
#if !defined(__ANDROID__) && (defined(__aarch64__) || defined(__arm__))
        // Linux on ARM boards runs the open-source Mesa driver (Panfrost on Mali): every time PPSSPP reads a picture back from the GPU
        // the whole GPU pipeline has to drain, which costs far more than on the vendor driver Android uses (games can fall to
        // ~15 fps waiting on the GPU). Skip those read-backs and render the effect buffers at a lower resolution.
        static const struct { const char* key; const char* val; } PSP_MESA[] = {
            {"ppsspp_skip_gpu_readbacks", "enabled"},
            {"ppsspp_lower_resolution_for_effects", "Balanced"},
        };
        if (cn.find("ppsspp") != std::string::npos)
            for (const auto& d : PSP_MESA)
                if (!F.opt_user.count(d.key)) F.opt_user[d.key] = d.val;
#endif
    }
    // Data files some cores need and the BIOS folder often does not have: the frontend downloads them with the core (or the
    // package or the APK's assets carry them) as packs/<name>.zip, and the first run of that core unpacks them into the
    // system directory.
    {
        auto unpack_pack = [&](const char* pack_name) -> bool {
            std::string err;
            // The pack the frontend downloaded together with the core: <cores folder>/../packs/<name>
            {
                std::vector<std::string> run_dirs;
                for (const auto& cd : cores_dirs) run_dirs.push_back(cd + "/../packs");
                if (const char* e = std::getenv("PONIA_CORES_DIR")) run_dirs.push_back(std::string(e) + "/../packs");
                if (const char* home = std::getenv("HOME")) run_dirs.push_back(std::string(home) + "/.config/poniaemu/packs");
                for (const auto& d : run_dirs) {
                    const std::string f = d + "/" + pack_name;
                    if (file_exists(f) && ponia::archive_extract_all(f, F.system_dir, err, 256ull << 20)) {
                        plog("poniaplay: %s unpacked into %s\n", pack_name, F.system_dir.c_str());
                        return true;
                    }
                }
            }
#ifdef __ANDROID__
            const std::string rel = std::string("packs/") + pack_name;
            SDL_RWops* rw = SDL_RWFromFile(rel.c_str(), "rb");
            if (!rw) { err = "not in the APK"; }
            std::vector<uint8_t> z; uint8_t buf[1 << 15]; size_t n;
            while (rw && (n = SDL_RWread(rw, buf, 1, sizeof buf)) > 0) z.insert(z.end(), buf, buf + n);
            if (rw) SDL_RWclose(rw);
            const std::string tmp = F.save_dir + "/." + pack_name;
            const bool ok = rw && write_file(tmp, z.data(), z.size())
                         && ponia::archive_extract_all(tmp, F.system_dir, err, 256ull << 20);
            ::unlink(tmp.c_str());
#else
            // Linux: the installation package carries the same packs in share/poniaemu/packs, next to bin/
            const std::string tmp = exe_dir() + "/../share/poniaemu/packs/" + pack_name;
            const bool have = file_exists(tmp);
            if (!have) err = "missing";
            const bool ok = have && ponia::archive_extract_all(tmp, F.system_dir, err, 256ull << 20);
#endif
            if (ok) plog("poniaplay: %s unpacked into %s\n", pack_name, F.system_dir.c_str());
            else plog("poniaplay: %s could not be unpacked%s%s\n", pack_name, err.empty() ? "" : ": ", err.c_str());
            return ok;
        };
        struct { const char* core; const char* pack; const char* marker; } const packs[] = {
            { "dolphin", "Dolphin.zip", "/dolphin-emu/Sys/codehandler.bin" },
            { "ppsspp",  "PPSSPP.zip",  "/PPSSPP/ppge_atlas.zim" },       // the OSD atlas: without it PPGe draws nothing and the game runs blind
        };
        for (const auto& p : packs) {
            if (core_path.find(p.core) == std::string::npos) continue;
            if (file_exists(F.system_dir + p.marker)) continue;
            unpack_pack(p.pack);
        }
    }
    { size_t q = core_path.find_last_of("/\\"); F.core_name = core_path.substr(q == std::string::npos ? 0 : q + 1); F.no_serialize = F.core_name.find("yabasanshiro") != std::string::npos && !g_tmp_patched;   // when the tmpfile patch succeeded, saving does not have to be paused
      // GameCube (Dolphin): fast-forward/rewind are always off (it freezes on some devices, and the state is large, so rewinding makes no sense anyway). Saving/loading is not affected
      F.no_ffrew = F.core_name.find("dolphin") != std::string::npos; }
    plog("poniaplay: using core %s\n", F.core_name.c_str());   // the first core; a fallback logs "fallback to <path>" (the core test reads both lines)
    bool core_loaded = load_core(core_path.c_str());
    // A core that cannot be loaded at all (no handle) gives way to the next one of the frontend's list
    while (!core_loaded && !core.h && try_next < try_cores.size()) {
        const std::string next_path = find_core_file(ponia::core_file(try_cores[try_next++]), cores_dirs, system_name);
        if (next_path.empty()) continue;
        core_path = next_path;
        size_t q = core_path.find_last_of("/\\"); F.core_name = core_path.substr(q == std::string::npos ? 0 : q + 1);
        plog("poniaplay: using core %s\n", F.core_name.c_str());
        core_loaded = load_core(core_path.c_str());
    }
    if (!core_loaded) return 3;
    if (core.api_version() != RETRO_API_VERSION) { plog("poniaplay: API version mismatch\n"); return 3; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) { plog("SDL: %s\n", SDL_GetError()); return 4; }
    core.set_environment(env_cb);
    core.init();
    core.set_video_refresh(video_cb);
    core.set_audio_sample(audio_cb);
    core.set_audio_sample_batch(audio_batch_cb);
    core.set_input_poll(input_poll_cb);
    core.set_input_state(input_state_cb);

    retro_system_info si{}; core.get_system_info(&si);
    retro_game_info gi{}; std::vector<uint8_t> rom;

    // Archives (.zip / .7z): like RetroArch, unpack here unless the core says it reads archives itself (block_extract,
    // e.g. fbneo / mame). Cores that take the file in memory get just the one matching entry; cores that need a real
    // path (e.g. cue/bin discs) get the whole archive unpacked into a scratch directory that is removed on exit.
    const uint64_t kMaxRomBytes = 256ull << 20, kMaxExtractBytes = 4ull << 30;
    std::string load_path = F.content_path;
    struct ExtractGuard { std::string dir; ~ExtractGuard() { if (!dir.empty()) ponia::remove_tree(dir); } } extract_guard;
    bool from_archive = false;
    if (!si.block_extract && ponia::archive_kind(F.content_path) != ponia::ArchiveKind::None) {
        std::vector<ponia::ArchiveEntry> ents; std::string err;
        if (!ponia::archive_list(F.content_path, ents, err)) { plog("poniaplay: cannot open archive: %s\n", err.c_str()); return 5; }
        const int pick = ponia::archive_pick(ents, si.valid_extensions);
        if (pick < 0) { plog("poniaplay: no file in the archive matches the core's extensions (%s)\n", si.valid_extensions ? si.valid_extensions : "-"); return 5; }
        std::string inner = ents[(size_t)pick].name;
        plog("poniaplay: archive entry '%s' (%llu bytes)\n", inner.c_str(), (unsigned long long)ents[(size_t)pick].size);
        from_archive = true;
        if (si.need_fullpath) {
            extract_guard.dir = F.save_dir + "/.extract";
            ponia::remove_tree(extract_guard.dir);   // leftovers from a crashed run
            std::string rel = inner;
            if (!ponia::archive_safe_path(rel)) { plog("poniaplay: unsafe path in archive\n"); return 5; }
            if (!ponia::archive_extract_all(F.content_path, extract_guard.dir, err, kMaxExtractBytes)) { plog("poniaplay: cannot unpack archive: %s\n", err.c_str()); return 5; }
            load_path = extract_guard.dir + "/" + rel;
        } else {
            if (!ponia::archive_read(F.content_path, inner, rom, err, kMaxRomBytes)) { plog("poniaplay: cannot unpack '%s': %s\n", inner.c_str(), err.c_str()); return 5; }
            load_path = inner;   // cores look at the extension of gi.path to tell the format
        }
    }
    gi.path = load_path.c_str();
    if (!si.need_fullpath) {
        if (!from_archive && !read_file(F.content_path, rom)) { plog("poniaplay: cannot read content\n"); return 5; }
        gi.data = rom.data(); gi.size = rom.size();
    }
    // Fallback: when a core refuses the content (most often because the arcade romset version does not match), try the next core of the same kind in turn (it must be installed and must read the content the same way)
    {
        std::vector<std::string> alt;
        const std::string sk0 = ponia::resolve_system(system_name);
        const std::string sk = sk0.empty() ? system_name : sk0;
        // Only cores that are installed are tried; the one that is running is skipped. The current MAME (mamearcade) reads the same
        // romset generation as FBNeo, so it comes before the old MAME cores.
        if (sk == "mame") alt = {"mamearcade", "fbneo", "mame2003_plus", "mame2010"};
        else if (sk == "pico8") alt = {"retro8"};
        else if (sk == "fbneo" || sk == "neogeo" || sk == "cps1" || sk == "cps2") alt = {"mamearcade", "mame2003_plus", "mame2010"};
        if (!try_cores.empty() && try_next > 0) {
            // The frontend's own order comes first; the built-in guesses it does not name stay behind it, so a short list (only the
            // declared core) still has somewhere to fall back to
            std::vector<std::string> builtin;
            builtin.swap(alt);
            alt.assign(try_cores.begin() + std::min(try_next, try_cores.size()), try_cores.end());
            for (const std::string& id : builtin) {
                if (std::find(try_cores.begin(), try_cores.end(), id) == try_cores.end())
                    alt.push_back(id);
            }
        }
        size_t ai = 0;
        bool missing_files = false;   // the core took the content but complained about files it needs
        bool any_missing = false;     // ... at least once, so the final verdict is "the romset does not fit", not "no core"
        std::string staged_content;   // kept alive: gi.path may point into it
        for (;;) {
            g_core_reported_missing_files = false;
            g_core_named_romset = false;
            const bool loaded = core.load_game(&gi);
            // FBNeo takes a romset it does not know without a word and paints "Romset is unknown" instead of a game; it names
            // every romset it does know while loading, so a silent load is a refusal as well.
            const bool unknown_romset = loaded && F.core_name.find("fbneo") != std::string::npos && !g_core_named_romset;
            if (unknown_romset)
                plog("poniaplay: core %s does not know this romset\n", F.core_name.c_str());
            missing_files = loaded && (g_core_reported_missing_files || unknown_romset);
            if (loaded && !missing_files)
                break;
            if (missing_files) {
                any_missing = true;
                // FBNeo accepts such a romset and paints its own error page; that is not a game, so treat it as a refusal.
                plog("poniaplay: core %s has no files for this romset\n", F.core_name.c_str());
                core.unload_game();
            }
            else {
                plog("poniaplay: core %s rejected content\n", F.core_name.c_str());
            }
            std::string np;
            while (ai < alt.size() && np.empty()) {
                const std::string file = ponia::core_file(alt[ai++]);
                np = find_core_file(file, cores_dirs);
                if (np.find(F.core_name) != std::string::npos) np.clear();
            }
            if (np.empty()) {
                if (missing_files || any_missing) {
                    // 42: the romset does not match this core's version. The frontend words that for the user; here it is
                    // only the fact, since the same text would have to be translated again inside the player.
                    plog("poniaplay: giving up, the romset does not match the installed cores\n");
                    return 42;
                }
                // 6: the core needs OpenGL ES 3, which this GPU does not have, and it had no other way to draw
                return F.hw_refused_gles3 ? 6 : 5;
            }
            plog("poniaplay: fallback to %s\n", np.c_str());
            core.deinit();                      // leave the old library mapped (some cores crash on dlclose)
            if (!load_core(np.c_str()) || core.api_version() != RETRO_API_VERSION) return 3;
            { size_t q = np.find_last_of("/\\"); F.core_name = np.substr(q == std::string::npos ? 0 : q + 1); }
            // MAME takes the BIOS from the directory of the game and splits the content path at spaces (the C source of
            // the core looks for the driver by a substring of the path), so a folder such as "FBNEO STG hack" makes it
            // look for a driver that does not exist. Staging links the game and the BIOS into a scratch folder without
            // spaces: the same thing the earlier block does, which only ran for the first core.
            if (np.find("mame") != std::string::npos && F.content_path.find(std::string("/") + kStageDir + "/") == std::string::npos) {
                const std::string bios = ponia::find_bios_dir(F.content_path, bios_arg);
                staged_content = ponia::stage_mame_content(F.content_path, bios, F.save_dir + "/" + kStageDir, dep_paths);
                if (!staged_content.empty()) {
                    plog("poniaplay: MAME content staged at %s\n", staged_content.c_str());
                    F.content_path = staged_content;
                    gi.path = F.content_path.c_str();
                }
            }
            core.set_environment(env_cb); core.init();
            core.set_video_refresh(video_cb); core.set_audio_sample(audio_cb); core.set_audio_sample_batch(audio_batch_cb);
            core.set_input_poll(input_poll_cb); core.set_input_state(input_state_cb);
            retro_system_info si2{}; core.get_system_info(&si2);
            if (si2.block_extract != si.block_extract || si2.need_fullpath != si.need_fullpath) { plog("poniaplay: fallback core reads content differently, giving up\n"); return 5; }
        }
    }

    if (core.set_controller_port_device) core.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_system_av_info av{}; core.get_system_av_info(&av);
    F.width = av.geometry.base_width; F.height = av.geometry.base_height; F.aspect = av.geometry.aspect_ratio;
    F.fps = av.timing.fps > 1 ? av.timing.fps : 60; F.sample_rate = av.timing.sample_rate;

    const bool want_sw_gl = !F.hw_req && use_sw_gl();
    int win_w = F.width * 3, win_h = F.height * 3; Uint32 win_fs = SDL_WINDOW_FULLSCREEN_DESKTOP;
    // PONIA_PLAY_MODE=WxH switches the display to that mode while playing, PONIA_PLAY_MODE=native keeps the desktop mode.
    // 32-bit ARM boards (the GPUs there are Mali-4xx class) cannot draw a 1080p picture at 60 frames: the swap alone takes two to three
    // frame times. Without the variable they play in 1280x720 when the screen is bigger and has that mode; the frontend sets its own mode again afterwards.
    const char* mode_env = std::getenv("PONIA_PLAY_MODE");
#if defined(__arm__) && !defined(__ANDROID__)
    if (!mode_env || !*mode_env) mode_env = "auto720";
#endif
    if (mode_env && *mode_env && std::strcmp(mode_env, "native") != 0) {
        int mw = 0, mh = 0;
        if (std::strcmp(mode_env, "auto720") == 0) {
            SDL_DisplayMode cur{};
            if (SDL_GetDesktopDisplayMode(0, &cur) == 0 && cur.h > 720) {
                for (int i = 0, n = SDL_GetNumDisplayModes(0); i < n; ++i) {
                    SDL_DisplayMode m{};
                    if (SDL_GetDisplayMode(0, i, &m) == 0 && m.w == 1280 && m.h == 720) { mw = 1280; mh = 720; break; }
                }
            }
        } else if (std::sscanf(mode_env, "%dx%d", &mw, &mh) != 2 || mw < 320 || mh < 240) { mw = mh = 0; }
        if (mw && mh) { win_w = mw; win_h = mh; win_fs = SDL_WINDOW_FULLSCREEN; }
    }
    F.win = SDL_CreateWindow("Ponia", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                             win_fs | SDL_WINDOW_ALLOW_HIGHDPI | ((F.hw_req || want_sw_gl) ? SDL_WINDOW_OPENGL : 0));
    if (!F.win) { plog("SDL window: %s\n", SDL_GetError()); return 4; }
    SDL_ShowCursor(SDL_DISABLE);
    if (F.hw_req) gpu_boost_on();   // only the 3D (hardware-rendered) cores need the GPU clock; 2D cores leave it alone
    F.sw_gl = want_sw_gl && sw_gl_setup();
    if (!F.sw_gl) {   // the SDL renderer: desktops, hardware cores (which still use it for nothing but a fallback), or when GL drawing failed
        F.ren = SDL_CreateRenderer(F.win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!F.ren) {
            plog("poniaplay: accelerated SDL renderer failed (%s), trying the software one\n", SDL_GetError());
            F.ren = SDL_CreateRenderer(F.win, -1, SDL_RENDERER_SOFTWARE);
        }
        if (!F.ren) { plog("SDL renderer: %s\n", SDL_GetError()); return 4; }
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    if (F.hw_req && !hw_setup(av)) { plog("poniaplay: hardware render setup failed\n"); return 4; }

    SDL_AudioSpec want{}, have{};
    want.freq = (int)(F.sample_rate + 0.5); want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    if (const char* e = std::getenv("PONIA_AUDIO_SAMPLES")) { const int v = std::atoi(e); if (v >= 128 && v <= 16384) want.samples = (Uint16)v; }   // buffer size of the audio device, in frames (diagnostics)
    F.audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (F.audio) SDL_PauseAudioDevice(F.audio, 0);
    else plog("poniaplay: no audio (%s); using timer pacing\n", SDL_GetError());

    open_pad();
    load_sram();
    F.fps_t0 = SDL_GetTicks();

    // Keep ~60 ms queued. With a sound server (PulseAudio) taking big chunks from the queue, a small target makes the game wait on the audio
    // and run at a fraction of its speed on slow 32-bit ARM boards, so there the queue is kept longer. PONIA_AUDIO_TARGET_MS overrides.
#if defined(__arm__) && !defined(__ANDROID__)
    double target_ms = 120;
#else
    double target_ms = 60;
#endif
    if (const char* e = std::getenv("PONIA_AUDIO_TARGET_MS")) { const double v = std::atof(e); if (v >= 10 && v <= 1000) target_ms = v; }
    const Uint32 target_bytes = F.audio ? (Uint32)(have.freq * 4 * target_ms / 1000.0) : 0;
    if (F.debug_input && F.audio) plog("poniaplay: audio device %d Hz, %u frames per buffer, queue target %.0f ms\n", have.freq, (unsigned)have.samples, target_ms);
    Uint32 next_tick = SDL_GetTicks();
    while (!F.quit) {
        if (F.menu) { poll_input(); present(); next_tick = SDL_GetTicks(); SDL_Delay(16); continue; }
        if (F.ff) {   // fast-forward: 4 frames per loop, only the last one is drawn, no audio, no pacing
            for (int i = 0; i < 4 && !F.quit; ++i) { F.draw_frame = (i == 3); poll_input(); run_core(); ++F.frames_done; ++F.fps_n; }
            F.draw_frame = true; next_tick = SDL_GetTicks();
            if (F.audio) SDL_ClearQueuedAudio(F.audio);
            continue;
        }
        if (F.rew) {   // rewind: step back one snapshot (~3 frames) per loop at normal pace, no audio
            if (F.audio) SDL_ClearQueuedAudio(F.audio);
            Uint32 now = SDL_GetTicks(); if (now < next_tick) SDL_Delay(next_tick - now); next_tick = SDL_GetTicks() + (Uint32)(1000.0 / F.fps);
            if (rewind_step()) { poll_input(); run_core(); } else osd_show("REWIND END");
            continue;
        }
        if (F.audio && !F.audio_dead) {
            // Pace the game by the audio queue. A sound server that is stuck or suspended never drains it: after 1.5 s without any progress give up on the
            // audio device and run on a timer, so the game keeps going (silently) instead of freezing.
            Uint32 last_size = SDL_GetQueuedAudioSize(F.audio), last_move = SDL_GetTicks();
            while (last_size > target_bytes && !F.quit) {
                SDL_Delay(1);
                const Uint32 sz = SDL_GetQueuedAudioSize(F.audio), now = SDL_GetTicks();
                if (sz < last_size) { last_size = sz; last_move = now; }
                else if (now - last_move > 1500) {
                    plog("poniaplay: the audio device is not consuming samples, continuing without sound\n");
                    F.audio_dead = true; SDL_ClearQueuedAudio(F.audio); next_tick = now;
                    break;
                }
            }
        }
        else { Uint32 now = SDL_GetTicks(); if (now < next_tick) SDL_Delay(next_tick - now); next_tick += (Uint32)(1000.0 / F.fps); }
        poll_input(); run_core();
        rewind_capture();
        if (F.select_pulse > 0) --F.select_pulse;
        ++F.frames_done; ++F.fps_n;
        Uint32 t = SDL_GetTicks();
        if (t - F.fps_t0 >= 1000) { F.fps_now = F.fps_n * 1000.0 / (t - F.fps_t0); if (F.audio) F.speed_now = P.audio * 1000.0 / (t - F.fps_t0) / (F.sample_rate > 0 ? F.sample_rate : 44100); if (F.debug_input) {
                plog("fps: %.1f%s\n", F.fps_now, F.audio ? (std::string(", queued audio ") + std::to_string(SDL_GetQueuedAudioSize(F.audio) / 4 * 1000 / (F.sample_rate > 0 ? (int)F.sample_rate : 44100)) + " ms").c_str() : "");
                if (P.n) {   // average milliseconds per frame this second; core = run - vcb (vcb = our video callback, which contains read/upload/draw/swap)
                    const double k = 1.0 / P.n;
                    plog("perf: run %.1f ms = core %.1f + video_cb %.1f [read %.1f, upload %.1f, draw %.1f, swap/vsync %.1f] (%s)\n",
                         P.run * k, (P.run - P.vcb) * k, P.vcb * k, P.read * k, P.upload * k, P.draw * k, P.swap * k, F.zc ? "zero-copy" : "old path");
                }
                const double secs = (t - F.fps_t0) / 1000.0;
                plog("speed: %.0f%% of real time (audio %.0f frames/s), new pictures %.1f/s\n",
                     100.0 * P.audio / secs / (F.sample_rate > 0 ? F.sample_rate : 44100), P.audio / secs, P.shown / secs);
            }
            P = Perf(); F.fps_n = 0; F.fps_t0 = t; }
        if (F.max_frames && F.frames_done >= F.max_frames) break;
    }
    write_shot();
    save_sram();
    gpu_boost_off();
    core.unload_game();
    core.deinit();    // before hw_teardown(): a core that frees its GL objects in retro_deinit (PPSSPP does) dies once the context is gone
    hw_teardown();
    if (F.audio) SDL_CloseAudioDevice(F.audio);
    SDL_Quit();
    plog("poniaplay: exit after %u frames\n", F.frames_done);
    return 0;
}
