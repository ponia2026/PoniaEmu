#### New
- Arcade games get a suitable core automatically: PoniaEmu uses the core a Pegasus pack names for its games, and otherwise picks one from the game's file name. If a core refuses a game, the next one is tried.
- MAME games run on a compact build of the current MAME (arcade machines only) on 64-bit systems.
- Arcade packs that split their games by genre are joined into one FB Neo card and one MAME card.
- Cores come in one go: the installer fetches all game cores together, so the first run no longer downloads them one by one.
- Two packages for 32-bit ARM Linux: one for Qt 6.4 (Debian 12) and one for Qt 6.8 (Debian 13). The installer picks the one that fits your system.
- You are told what went wrong: when a game cannot start or stops, a plain explanation and what to try is shown (the Macaron theme has its own dialog).
- The compact MAME now covers more arcade machines (about 880 drivers instead of 430).
- Arcade games that need another set kept in a different folder (a BIOS or a device set) now find it on their own; when it is nowhere, the message names the missing set.

#### Fixes
- Fixed: PGM and IGS arcade games did not use the FB Neo core.
- Fixed: PSP games asked to download a data file before the first start.
- Fixed: in the Macaron theme, the system cards no longer matched their games after the ROM folder was changed.
- Fixed: the app could crash on 32-bit ARM Linux when the system's Qt differed from the one it was built with.
- Fixed: nothing happened on screen when a game failed to start.
- Fixed: arcade games that FB Neo does not know stopped on an English error page; they now show the plain explanation instead.
