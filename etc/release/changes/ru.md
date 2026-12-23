#### New
- Arcade ROMs are recognised automatically: PoniaEmu looks inside the game file (not at its name) to tell which game it is and picks a suitable core.
- Cores come in one go: the installer fetches all game cores together, so the first run no longer downloads them one by one.
- Two packages for 32-bit ARM Linux: one for Qt 6.4 (Debian 12) and one for Qt 6.8 (Debian 13). The installer picks the one that fits your system.
- You are told what went wrong: when a game cannot start or stops, a plain explanation and what to try is shown (the Macaron theme has its own dialog).

#### Fixes
- Fixed: PGM and IGS arcade games did not use the FB Neo core.
- Fixed: the app could crash on 32-bit ARM Linux when the system's Qt differed from the one it was built with.
- Fixed: nothing happened on screen when a game failed to start.
