#### New
- Arcade games get a suitable core automatically: the one the Pegasus pack or the EmuELEC system names, otherwise one picked from the game's file name. If a core refuses a game, the next one is tried.
- EmuELEC / EmulationStation ROM drives are supported: PoniaEmu reads each system folder's gamelist.xml for game names, descriptions and release details, plus covers, logos and videos (found by file name when the gamelist does not name them).
- MAME games run on a compact build of the current MAME (arcade machines only, about 880 drivers) on 64-bit systems.
- Arcade packs that split their games by genre are joined into one FB Neo card and one MAME card. A BIOS set next to the game is used first, then the BIOS folder of the ROM folder you added (`BIOS` or `bios`, as on an EmuELEC drive), then `Ponia.Roms/BIOS`; a BIOS or device set kept in another folder is found on its own, and when it is nowhere, the message names the missing set.
- Cores come in one go: the installer fetches all game cores together, so the first run no longer downloads them one by one. 32-bit ARM Linux has two packages, one for Qt 6.4 (Debian 12) and one for Qt 6.8 (Debian 13); the installer picks the one that fits your system.

#### Fixes
- Fixed: PGM and IGS arcade games did not use the FB Neo core.
- Fixed: PSP games asked to download a data file before the first start.
- Fixed: in the Macaron theme, the system cards no longer matched their games after the ROM folder was changed.
- Fixed: the app could crash on 32-bit ARM Linux when the system's Qt differed from the one it was built with.
- Fixed: when a game fails to start or stops at a core error, a plain explanation is now shown (the Macaron theme has its own dialog).
- Fixed: on a device whose graphics chip only supports OpenGL ES 2, Nintendo 64 and Saturn are no longer offered (like GameCube on 32-bit ARM), and DOS games now run there instead of stopping at a screen error.
- The messages shown when a game cannot start are now available in all nine languages, and the one for a game the emulator refuses explains the likely causes.
