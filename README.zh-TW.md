[Deutsch](README.de.md) · [English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [日本語](README.ja.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [繁體中文](README.zh-TW.md) · [简体中文](README.zh-CN.md)

# PoniaEmu

**全能模擬器：Android 與 Linux 上的復古遊戲模擬器，不需要 RetroArch。**

![PoniaEmu 機種畫面](etc/promo/screenshot_systemview_zh-TW.jpg)

PoniaEmu 是一個全能模擬器，由兩部分組成：**PoniaFE**（模擬器前端，修改自 [Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend)（天馬前端），已移植到 Qt 6）與
**PoniaPlay**（核心調度器，從零寫起）。PoniaPlay 在背後載入並調度一整批 Libretro 核心（`.so` 檔），就像模擬器的 API 管理器。
兩者合在一起就是一個獨立的應用程式，不必安裝 RetroArch 或其他模擬器 App，就能玩十幾種復古主機。

- **PoniaFE**：模擬器前端。移植到 Qt 6 的 Pegasus Frontend，換上 Ponia 品牌、Macaron 主題，介面支援九種語言。
- **PoniaPlay**：核心調度器（emulator hub）。這是一個 Libretro 宿主（`src/libretro-host`），以共用函式庫的方式載入核心，並把遊戲交給它們執行，
  支援 OpenGL ES 繪圖、零拷貝影像輸出、手把熱鍵、即時存檔，以及 ZIP/7z 壓縮的 ROM。
- **核心**：一般的 Libretro `.so` 檔。各平台提供的所有機種的核心都會一起附上：Android 的 APK 把它們收在一個壓縮包裡，
  第一次啟動時自動解開；Linux 的安裝程式會把核心包和程式一起下載。沒有附上的核心（特別大的那幾個），
  會在你第一次啟動需要它的遊戲時才下載。

介面支援九種語言：English、简体中文、繁體中文、Español、Português、Русский、日本語、Français、Deutsch。

## 支援的機種

| 機種 | 核心 | Android 64 位元 | Android 32 位元 | Linux ARM 64 位元 | Linux ARM 32 位元 | Linux x86_64 |
| --- | --- | :---: | :---: | :---: | :---: | :---: |
| 任天堂 FC / Famicom | FCEUmm | ✔ | ✔ | ✔ | ✔ | ✔ |
| Game Boy / Game Boy Color | Gambatte | ✔ | ✔ | ✔ | ✔ | ✔ |
| Game Boy Advance | mGBA | ✔ | ✔ | ✔ | ✔ | ✔ |
| 任天堂 DS | melonDS DS | ✔ | melonDS | ✔ | DeSmuME 2015 | ✔ |
| 超級任天堂 / Super Famicom | Snes9x | ✔ | ✔ | ✔ | ✔ | ✔ |
| 任天堂 64 | Mupen64Plus-Next | ✔ | ✔ | ✔ | — | ✔ |
| 任天堂 GameCube | Dolphin | ✔ | — | ✔ | — | ✔ |
| Sega Genesis / Mega Drive、Master System | Genesis Plus GX | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sega Saturn | YabaSanshiro | ✔ | ✔ | ✔ | — | ✔ |
| Sega Dreamcast | Flycast | ✔ | ✔ | ✔ | — | ✔ |
| NEC PC Engine / TurboGrafx-16 | Mednafen PCE Fast | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sony PlayStation | PCSX ReARMed | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sony PSP | PPSSPP | ✔ | ✔ | ✔ | — | ✔ |
| Neo Geo、CPS-1、CPS-2 等 FBNeo 街機 | FBNeo | ✔ | ✔ | ✔ | ✔ | ✔ |
| 街機（MAME） | MAME | ✔ | ✔ | ✔ | MAME 2003-Plus | ✔ |
| Atari 2600 | Stella | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 5200 | a5200 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 7800 | ProSystem | ✔ | ✔ | ✔ | ✔ | ✔ |
| PICO-8 | fake-08, retro8 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Apple II | AppleWin | ✔ | ✔ | ✔ | ✔ | ✔ |
| DOS | DOSBox Pure | ✔ | ✔ | ✔ | ✔ | ✔ |

✔ = 提供，使用第二欄的核心。寫出核心名稱 = 改用該核心。— = 該平台隱藏。

注意事項：

- **不附帶任何遊戲或 BIOS 檔。** 請使用你自己合法取得的 ROM。部分機種（例如 Sega Saturn）需要 BIOS 檔，
  放在你加入的 ROM 資料夾裡的 `BIOS`（或 `bios`）資料夾（EmuELEC 的 ROM 卡上，它和各機種資料夾放在同一層），或放在 `Ponia.Roms/BIOS`。
  街機遊戲如果在遊戲自己的資料夾裡就有 `neogeo.zip`、`stvbios.zip` 這類 BIOS，會優先使用。
- 有些核心的授權是非商用（Snes9x、Genesis Plus GX、FBNeo、MAME 2003-Plus、MAME 2010 和新版 MAME）。PoniaEmu 免費，
  沒有廣告、購買或捐款，所以這些核心也一併附上。每個核心保留各自的授權，授權文字也一併附上。
- 熱鍵、按鍵配置和暫停選單由 PoniaPlay 統一處理，所以每個機種的操作方式都一樣。
- **Linux 32 位元 ARM** 只提供在 RK3288 等級開發板上能流暢執行的機種。Nintendo 64、Dreamcast、PSP、Saturn 和 GameCube 都會隱藏，完整版 MAME 也一樣（它放不進 32 位元位址空間）。
- **Android 32 位元：** 隱藏 GameCube，因為 Dolphin 沒有 32 位元 ARM 的 JIT。
- **所有平台都不支援：** Ports（用各自指令啟動的 PC/Linux 遊戲）、PS2、PS3、PS Vita、Wii、Wii U、3DS、Switch、Xbox 和 Xbox 360。
- 在 Linux 上，Nintendo 64、Saturn、PSP、GameCube 和 PICO-8（以及 32 位元 ARM 上的少數機種）使用 [PoniaCore](https://github.com/ponia2026/PoniaCore) 專案編譯的核心：OpenGL ES 版本，在 Mali GPU 上也能用（x86_64 的 PSP 核心是桌面 OpenGL 版本，透過 EGL 存取 GPU，所以沒有桌面環境也能執行）。目前的實機測試涵蓋一塊 64 位元 ARM 開發板和一台 x86_64 電腦。
- **街機（MAME）**在 64 位元系統上使用 [PoniaCore](https://github.com/ponia2026/PoniaCore) 專案編的新版 MAME 精簡版（只含街機，約 880 個驅動）；
  32 位元系統預設使用 MAME 2003-Plus。
- 沒有放進 App 和核心包裡的核心，會在第一次啟動該機種的遊戲時下載。

## 支援的平台

| 平台 | 架構 | 備註 |
| --- | --- | --- |
| Android | ARM 64 位元（`arm64-v8a`）、ARM 32 位元（`armeabi-v7a`） | Android 6.0（API 23）以上。可用觸控螢幕或手把操作。 |
| Linux | x86_64（64 位元電腦）、ARM 64 位元（`arm64`）、ARM 32 位元（`armhf`） | 可在 X11、Wayland 下執行，也能直接跑在 framebuffer（KMS/DRM）上。`poniaplay` 執行檔會安裝在前端旁邊。 |

## 遊戲庫

PoniaEmu 會讀取你在設定裡加入的資料夾，看得懂三種結構：

- **Ponia metadata**：每個平台資料夾一個 `metadata.ponia.txt`（`Ponia.Roms` 的結構；由 PoniaMDM 工具寫出）。
- **Pegasus 遊戲包**：資料夾裡有 `metadata.pegasus.txt`，而且啟動指令是給 Windows 或 Android 的 RetroArch 用的，
  掃描時會自動轉成 `metadata.ponia.txt`。原本的檔案不會被修改。
- **EmuELEC / EmulationStation 的 ROM 卡**：每個機種一個資料夾、每個資料夾裡有 `gamelist.xml` 的 ROM 卡，也會用同樣方式轉換。
  遊戲名稱、簡介、開發商、發行商、類型、人數、發行日期和評分，以及封面、截圖、標誌和影片，都從 gamelist 帶入；
  gamelist 沒寫圖片或影片時，PoniaEmu 會依檔名去找 `images/<遊戲>-image|thumb|marquee.*` 和 `videos/<遊戲>-video.*`。
  每個機種預設的核心，依資料夾名稱所對應的 EmuELEC 版本決定。

轉換出來的檔案會寫在遊戲旁邊；如果那個資料夾不能寫入（例如 Android 的外接記憶卡），就存到 App 自己的資料夾。
別的程式或人寫的 `metadata.ponia.txt` 絕不會被覆蓋，它的第二行 `# generator:` 會標明是誰寫的。

**街機遊戲**會自動選核心：先看遊戲包或 metadata 為這款遊戲指定的核心，沒有的話依檔名挑選；某個核心不收這款遊戲，就換下一個。
遊戲需要的另一個遊戲檔放在別的資料夾（BIOS、母版，或 `namcoc76` 這類裝置檔）時，會依序在遊戲旁邊、`BIOS` 資料夾和
同一個收藏的其他資料夾裡找；真的都找不到，提示會說缺哪一個。

## 手把操作

PoniaEmu 一律把手把當成 [Xbox 式手把](doc/img/pad-xbox-style.png)，不管按鍵上印的是什麼字：
下方的鍵是 **A**，右邊是 **B**，左邊是 **X**，上方是 **Y**。

**熱鍵**是 **SELECT** 鍵，按住它再按其他鍵：

| 組合 | 功能 |
| --- | --- |
| 熱鍵 + START | 退出遊戲 |
| 熱鍵 + R1（右肩鍵） | 儲存即時存檔 |
| 熱鍵 + L1（左肩鍵） | 讀取即時存檔 |
| 熱鍵 + X（左） | 切換解析度 1X～4X，循環 |
| 熱鍵 + Y（上） | 切換 FPS 幀率顯示 |
| 熱鍵 + R2 | 快進 |
| 熱鍵 + L2 | 快退 |

## 編譯

PoniaEmu 使用 CMake。你需要 C++17 編譯器、CMake 3.16 以上、Ninja，以及 Qt **6.4 以上**（Qt Quick、Qt Quick
Controls 2、Qt 5 Compatibility、Qt Multimedia、Qt Shader Tools），還有 SDL2。開發時使用的是 Qt 6.4.2。

### Linux

```sh
git clone https://github.com/ponia2026/PoniaEmu.git
cd PoniaEmu
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build
```

常用選項：

| 選項 | 預設值 | 說明 |
| --- | --- | --- |
| `PEGASUS_USE_SDL2_GAMEPAD` | `ON` | 用 SDL2 處理手把輸入。 |
| `PEGASUS_USE_SDL2_POWER` | `ON`（Android 為 `OFF`） | 用 SDL2 取得電池資訊。 |
| `PEGASUS_ENABLE_LTO` | `ON` | 連結時最佳化（編譯較慢，執行較快）。 |
| `PEGASUS_STATIC_CXX` | `OFF` | 以靜態方式連結 C++ 執行環境。 |

要編 ARM 版（`arm64` 或 `armhf`），設定方式相同，改用對應目標的交叉編譯工具鏈檔，或直接在裝置上編譯。

### Android

你需要每個目標 ABI 對應的 Qt 6.4.2 Android 套件（可用 `aqtinstall` 安裝）、Android NDK r25.1.8937393、
Android SDK platform 33 加 build-tools 33.0.2、JDK 17，以及為同一個 ABI 編好的 SDL2（2.30.x）。
編譯用的電腦上還要裝同版本的 Qt 桌面版（它提供 `moc` 和 `rcc`）。

```sh
export JAVA_HOME=/path/to/jdk17 ANDROID_HOME=/path/to/android-sdk
QT=/path/to/Qt/6.4.2/android_arm64_v8a      # 32 位元請改用 android_armv7

# 1. 取得隨包附帶的 Libretro 核心（32 位元請設 ABI=armeabi-v7a，並指定對應的輸出資料夾）
etc/android/fetch-bundled-cores.sh

# 2. 設定並編出 APK
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$QT/lib/cmake/Qt6/qt.toolchain.cmake \
  -DQT_HOST_PATH=/usr \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 \
  -DSDL2_DIR=/path/to/sdl2-arm64/lib/cmake/SDL2 \
  -DCMAKE_FIND_ROOT_PATH=/path/to/sdl2-arm64
cmake --build build-android --target poniaemu_make_apk

# 3. 選用：縮小 APK、重新對齊並重新簽章
etc/android/repack-apk.sh <in.apk> <out.apk>
```

`etc/android/apk-name.sh` 會印出這次編譯的檔名，格式是 `PoniaEmu_v<版本>-<日期>(<提交號>).apk`。
PICO-8 核心 `fake-08` 沒有現成的 Android 執行檔，編譯方式寫在 `fetch-bundled-cores.sh` 的註解裡。

## 授權與版權

Copyright (C) 2026 ponia2026.

- **PoniaFE**（前端）是 Pegasus Frontend 的衍生作品，原作 Copyright (C) 2017-2020 Mátyás Mustoha，
  依 **GNU General Public License v3.0 或更新版本**散布，補充條款見 [`LICENSE.md`](LICENSE.md)。
  依授權要求，原始碼檔案中的原作者版權聲明一律保留。
- **PoniaPlay**（`src/libretro-host`）從零寫成，採用 **GPL-2.0-or-later**，因此能同時載入僅限 GPLv2 與 GPLv3 的
  Libretro 核心。它與前端之間只透過命令列參數和 Android Intent 溝通。`libretro.h` 為 MIT 授權，
  Copyright (C) 2010-2020 The RetroArch team。
- **Libretro 核心**是各自獨立的作品，有自己的授權。安裝包只內建授權允許商業散布的核心。
- 「Ponia」名稱與 Ponia 標誌為 ponia2026 所有，商標條款見 `LICENSE.md`。
- 其他商標、產品名稱和標誌屬於各自的所有人，僅用於識別。本專案為獨立專案，
  與 Pegasus Frontend 作者無關，也未獲其背書。

第三方元件與授權的完整清單見 [`NOTICE.md`](NOTICE.md)。

## 致謝

PoniaEmu 站在許多開源專案的肩膀上，特別感謝：

- [Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend)，Mátyás Mustoha 與所有貢獻者，是前端的基礎。
- [Libretro](https://github.com/libretro) 與 [RetroArch](https://github.com/libretro/RetroArch)，提供 Libretro API
  與核心生態。
- 各核心的作者與維護者：
  [FCEUmm](https://github.com/libretro/libretro-fceumm)、
  [Gambatte](https://github.com/libretro/gambatte-libretro)、
  [mGBA](https://github.com/mgba-emu/mgba)、
  [melonDS](https://github.com/libretro/melonDS)、
  [Snes9x](https://github.com/snes9xgit/snes9x)、
  [Mupen64Plus-Next](https://github.com/libretro/mupen64plus-libretro-nx)、
  [Dolphin](https://github.com/libretro/dolphin)、
  [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX)、
  [YabaSanshiro](https://github.com/libretro/yabause)、
  [Flycast](https://github.com/flyinghead/flycast)、
  [Mednafen PCE Fast](https://github.com/libretro/beetle-pce-fast-libretro)、
  [PCSX ReARMed](https://github.com/libretro/pcsx_rearmed)、
  [PPSSPP](https://github.com/hrydgard/ppsspp)、
  [FBNeo](https://github.com/libretro/FBNeo)、
  [MAME](https://github.com/libretro/mame) 與 [MAME 2003-Plus](https://github.com/libretro/mame2003-plus-libretro)、
  [Stella](https://github.com/stella-emu/stella)、
  [a5200](https://github.com/libretro/a5200)、
  [ProSystem](https://github.com/libretro/prosystem-libretro)、
  [fake-08](https://github.com/jtothebell/fake-08)、
  [retro8](https://github.com/libretro/retro8)、
  [AppleWin](https://github.com/libretro/libretro-applewin)、
  [DOSBox Pure](https://github.com/schellingb/dosbox-pure)。
- [Qt](https://www.qt.io/) 與 [SDL2](https://www.libsdl.org/)。
- [Noto Sans](https://github.com/notofonts) 與 [Varela Round](https://fonts.google.com/specimen/Varela+Round) 字型
  （SIL Open Font License 1.1），以及 Roboto 字型（Apache License 2.0）。
