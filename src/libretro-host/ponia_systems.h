// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 ponia2026
// System alias -> system key (matches the icon key of systems.js in the theme). Shared by the frontend (which adds a default launch command automatically) and poniaplay.
// The systems that go through the built-in Libretro player are listed (including PSP/Saturn: via libretro cores; currently no system uses a standalone emulator app),
// followed by the systems that are recognised only to be hidden.
#pragma once
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ponia {

struct SystemAlias { const char* key; const char* aliases; };   // aliases: comma separated, with non-alphanumerics removed and lower-cased

inline const SystemAlias* system_aliases(int& count) {
    static const SystemAlias T[] = {
        {"fc", "fc,nes,famicom,fds,famicomdisksystem"},
        {"pce", "pce,pcengine,tg16,turbografx16,turbografx,pcenginecd,tgcd"},
        {"sgx", "sgx,supergrafx,supergfx"},
        {"atari2600", "atari2600,a2600,atari,vcs"},
        {"atari5200", "atari5200,a5200,5200"},
        {"atari7800", "atari7800,a7800,7800,prosystem"},
        {"sms", "sms,mastersystem,segamastersystem,markiii"},
        {"genesis", "genesis,megadrive,md,segagenesis,segacd,megacd,sega32x,32x"},
        {"neogeo", "neogeo,neogeocd,ngcd,aes,mvs"},
        {"sfc", "sfc,snes,superfamicom,supernintendo,satellaview"},
        {"ps1", "ps1,psx,ps,psone,playstation"},
        {"n64", "n64,nintendo64"},
        {"dc", "dc,dreamcast,segadreamcast"},
        {"gc", "gc,gamecube,ngc,nintendogamecube"},
        // PGM (IGS PolyGame Master, e.g. Knights of Valour) is played by FB Neo, so its collections reuse this key
        // rather than adding a system key that no icon key or core entry knows about. The prefix rule only considers
        // aliases of 4+ characters, so "PGM ACT" / "IGS ACT" have to be spelled out as pgmact / igsact.
        {"fbneo", "fbneo,fba,fbalpha,finalburnneo,finalburnalpha,pgm,pgmact,igs,igsact,polygamemaster"},
        {"cps1", "cps1,cps"},
        {"cps2", "cps2,cps3"},
        {"mame", "mame,arcade,mame2003,mame2010,mame2003plus"},
        {"gb", "gb,gameboy"},
        {"gbc", "gbc,gameboycolor"},
        {"gba", "gba,gameboyadvance"},
        {"nds", "nds,ds,nintendods"},
        {"apple2", "apple2,appleii,apple2gs"},
        {"pico8", "pico8,pico,fantasyconsole"},
        {"dos", "dos,msdos,pcdos,dosbox"},
        {"psp", "psp,playstationportable"},
        {"saturn", "saturn,segasaturn,ss"},
        // Systems that are recognised but not supported on any target (see unsupported_systems in ponia_cores.h). They are listed so
        // their collections are identified and hidden, and so that a name such as "PlayStation 2" is not taken for the PlayStation 1 by the prefix rule below.
        {"ports", "ports,port"},
        {"ps2", "ps2,playstation2,sonyplaystation2"},
        {"ps3", "ps3,playstation3,sonyplaystation3"},
        {"vita", "vita,psvita,playstationvita"},
        {"wii", "wii,nintendowii"},
        {"wiiu", "wiiu,nintendowiiu"},
        {"3ds", "3ds,n3ds,nintendo3ds"},
        {"switch", "switch,nswitch,nintendoswitch"},
        {"xbox", "xbox,microsoftxbox"},
        {"xbox360", "xbox360,x360,microsoftxbox360"},
    };
    count = (int)(sizeof T / sizeof T[0]);
    return T;
}

inline std::string normalize(const std::string& s) {
    std::string r;
    for (unsigned char c : s) if (std::isalnum(c)) r += (char)std::tolower(c);
    return r;
}

inline bool alias_has(const char* list, const std::string& k) {
    std::string cur;
    for (const char* p = list;; ++p) {
        if (*p == ',' || *p == 0) { if (cur == k) return true; cur.clear(); if (*p == 0) break; }
        else cur += *p;
    }
    return false;
}

// Find the system key by collection short name or name; returns an empty string when not found. Supports a trailing "xxx hack" and longer prefixes (such as "FBNEO ACT").
inline std::string resolve_system(const std::string& short_name, const std::string& name = std::string()) {
    int n; const SystemAlias* T = system_aliases(n);
    for (const std::string* src : {&short_name, &name}) {
        std::string k = normalize(*src);
        if (k.empty()) continue;
        for (int i = 0; i < n; ++i) if (alias_has(T[i].aliases, k)) return T[i].key;
        if (k.size() > 4 && k.compare(k.size() - 4, 4, "hack") == 0) {
            std::string k2 = k.substr(0, k.size() - 4);
            for (int i = 0; i < n; ++i) if (alias_has(T[i].aliases, k2)) return T[i].key;
        }
        std::string best_key; size_t best_len = 0;     // prefix: only aliases of length >= 4 count, the longest wins
        for (int i = 0; i < n; ++i) {
            std::string cur;
            for (const char* p = T[i].aliases;; ++p) {
                if (*p == ',' || *p == 0) {
                    if (cur.size() >= 4 && cur.size() > best_len && k.compare(0, cur.size(), cur) == 0) { best_len = cur.size(); best_key = T[i].key; }
                    cur.clear(); if (*p == 0) break;
                } else cur += *p;
            }
        }
        if (!best_key.empty()) return best_key;
    }
    return std::string();
}

// SuperGrafx titles run on PC Engine hardware with a second background chip. The fast PC Engine core has no SuperGrafx
// code at all (the screen stays white), so these ROMs go to the accurate core instead. They sit in ordinary PC Engine
// folders under the same extension, so they are recognised by their content: CRC32 against the few known SGX dumps.
inline uint32_t crc32_of(const unsigned char* data, size_t len, size_t offset = 0) {
    static const std::array<uint32_t, 256> table = []{
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = offset; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

inline bool is_supergrafx_rom(const std::string& path) {
    // Plain ROM files only: a zip or 7z has the CRC of the archive, not of the ROM inside (those are not recognised)
    const size_t dot = path.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    if (ext != "pce" && ext != "sgx") return false;
    static const uint32_t known[] = {
        0x8C4588E2u,   // 1941 Counter Attack
        0x4C2126B0u,   // Aldynes
        0x3B13AF61u,   // Battle Ace
        0xB486A8EDu,   // Daimakaimura
        0x1F041166u,   // Madou King Granzort
    };
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size < 64 * 1024 || size > 4 * 1024 * 1024) { std::fclose(f); return false; }
    std::string data((size_t)size, '\0');
    const size_t got = std::fread(&data[0], 1, data.size(), f);
    std::fclose(f);
    if (got != data.size()) return false;

    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    // some rips carry a 512 byte copier header
    const size_t offsets[2] = { size_t(0), (data.size() % 1024 == 512) ? size_t(512) : size_t(0) };
    for (const size_t offset : offsets) {
        const uint32_t crc = crc32_of(bytes, data.size(), offset);
        for (const uint32_t known_crc : known) if (crc == known_crc) return true;
    }
    return false;
}

} // namespace ponia
