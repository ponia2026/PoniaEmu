[Deutsch](README.de.md) · [English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [日本語](README.ja.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [繁體中文](README.zh-TW.md) · [简体中文](README.zh-CN.md)

# PoniaEmu

**Android と Linux 向けのオールインワンのレトロエミュレーター。RetroArch は不要です。**

![PoniaEmu システムビュー](etc/promo/screenshot_systemview_ja.jpg)

PoniaEmu は 2 つの部分からなるオールインワンエミュレーターです。**PoniaFE**（エミュレーターのフロントエンド。[Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend) を
Qt 6 に移植して改造したもの）と、ゼロから書き起こしたエミュレーターハブ **PoniaPlay** です。PoniaPlay は裏側で複数の Libretro コア
(`.so` ファイル) を読み込んで動かします。エミュレーター向けの API マネージャーのような役割です。この 2 つで 1 つの独立した
アプリになり、RetroArch などのエミュレーターアプリを入れなくても、十数種類のレトロ機種を遊べます。

- **PoniaFE**: エミュレーターのフロントエンド。Qt 6 に移植した Pegasus Frontend に、Ponia のブランド、Macaron テーマ、9 言語の画面を加えたものです。
- **PoniaPlay**: エミュレーターハブ（コアのスケジューラー）。Libretro ホスト (`src/libretro-host`) で、コアを共有ライブラリとして読み込み、ゲームを割り当てて実行します。
  OpenGL ES 描画、ゼロコピーの映像出力、ゲームパッドのホットキー、ステートセーブ、ZIP/7z の ROM に対応しています。
- **コア**: 通常の Libretro `.so` ファイルです。各プラットフォームが対応する機種のコアはすべてアプリに同梱されます。Android では
  APK に 1 つのパックとして収められ、初回起動時に展開されます。Linux ではインストーラーがプログラムと一緒にコアパックを取得します。
  同梱されないコア (特に大きいもの) は、必要なゲームを初めて起動したときにダウンロードします。

画面は 9 言語に対応しています: English、简体中文、繁體中文、Español、Português、Русский、日本語、Français、Deutsch。

## 対応機種

| 機種 | コア | Android 64 ビット | Android 32 ビット | Linux ARM 64 ビット | Linux ARM 32 ビット | Linux x86_64 |
| --- | --- | :---: | :---: | :---: | :---: | :---: |
| ファミリーコンピュータ / NES | FCEUmm | ✔ | ✔ | ✔ | ✔ | ✔ |
| ゲームボーイ / ゲームボーイカラー | Gambatte | ✔ | ✔ | ✔ | ✔ | ✔ |
| ゲームボーイアドバンス | mGBA | ✔ | ✔ | ✔ | ✔ | ✔ |
| ニンテンドーDS | melonDS DS | ✔ | melonDS | ✔ | DeSmuME 2015 | ✔ |
| スーパーファミコン / SNES | Snes9x | ✔ | ✔ | ✔ | ✔ | ✔ |
| NINTENDO64 | Mupen64Plus-Next | ✔ | ✔ | ✔ | — | ✔ |
| ニンテンドーゲームキューブ | Dolphin | ✔ | — | ✔ | — | ✔ |
| メガドライブ / Genesis、マスターシステム | Genesis Plus GX | ✔ | ✔ | ✔ | ✔ | ✔ |
| セガサターン | YabaSanshiro | ✔ | ✔ | ✔ | — | ✔ |
| ドリームキャスト | Flycast | ✔ | ✔ | ✔ | — | ✔ |
| PCエンジン / TurboGrafx-16 | Mednafen PCE Fast | ✔ | ✔ | ✔ | ✔ | ✔ |
| プレイステーション | PCSX ReARMed | ✔ | ✔ | ✔ | ✔ | ✔ |
| PSP | PPSSPP | ✔ | ✔ | ✔ | — | ✔ |
| ネオジオ、CPS-1、CPS-2 などの FBNeo アーケード | FBNeo | ✔ | ✔ | ✔ | ✔ | ✔ |
| アーケード (MAME) | MAME | ✔ | ✔ | ✔ | MAME 2003-Plus | ✔ |
| Atari 2600 | Stella | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 5200 | a5200 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 7800 | ProSystem | ✔ | ✔ | ✔ | ✔ | ✔ |
| PICO-8 | fake-08, retro8 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Apple II | AppleWin | ✔ | ✔ | ✔ | ✔ | ✔ |
| DOS | DOSBox Pure | ✔ | ✔ | ✔ | ✔ | ✔ |

✔ = 2 列目のコアで提供。コア名が書いてある場合 = そのコアに置き換えて提供。— = そのプラットフォームでは非表示。

注意:

- **ゲームや BIOS ファイルは含まれていません。** 合法的に入手した ROM をご用意ください。一部の機種 (たとえばセガサターン) は
  BIOS ファイルが必要で、追加した ROM フォルダーの `BIOS` (または `bios`) フォルダー (EmuELEC のドライブでは機種フォルダーと同じ階層にあります)、
  または `Ponia.Roms/BIOS` に置きます。アーケードゲームでは、`neogeo.zip` や `stvbios.zip` のような BIOS セットがゲーム自身のフォルダーに
  あれば、それが最優先で使われます。
- 非商用ライセンスのコアがあります (Snes9x、Genesis Plus GX、FBNeo、MAME 2003-Plus、MAME 2010、現行の MAME)。PoniaEmu は無料で、
  広告・課金・寄付もないため、これらも同梱しています。各コアは個別のライセンスを保ち、ライセンス文も同梱されます。
- ホットキー、ボタン配置、ポーズメニューは PoniaPlay が処理するため、どの機種でも同じ動作になります。
- **Linux 32 ビット ARM** では、RK3288 クラスのボードで快適に動く機種だけを提供します。Nintendo 64、Dreamcast、PSP、Saturn、GameCube は非表示で、フル版の MAME も同様です (32 ビットのアドレス空間に収まらないため)。
- **Android 32 ビット：** Dolphin には 32 ビット ARM 向けの JIT がないため、GameCube は非表示です。
- **どのプラットフォームでも非対応：** Ports (独自のコマンドで起動する PC/Linux ゲーム)、PS2、PS3、PS Vita、Wii、Wii U、3DS、Switch、Xbox、Xbox 360。
- Linux では、Nintendo 64、Saturn、PSP、GameCube、PICO-8 (と 32 ビット ARM の一部の機種) に [PoniaCore](https://github.com/ponia2026/PoniaCore) プロジェクトがビルドしたコアを使います。Mali GPU でも動く OpenGL ES ビルドです (x86_64 の PSP コアはデスクトップ OpenGL ビルドで、EGL 経由で GPU を使うため、デスクトップ環境なしでも動きます)。実機テストは今のところ 64 ビット ARM ボード 1 枚と x86_64 PC 1 台です。
- **アーケード (MAME)** は、64 ビット環境では [PoniaCore](https://github.com/ponia2026/PoniaCore) プロジェクトが作った現行 MAME の軽量版
  (アーケード機のみ、約 880 ドライバー) で動きます。32 ビット環境では、標準で MAME 2003-Plus を使います。
- アプリにもコアパックにも含まれないコアは、その機種のゲームを初めて起動したときにダウンロードされます。

## 対応プラットフォーム

| プラットフォーム | アーキテクチャ | 備考 |
| --- | --- | --- |
| Android | ARM 64 ビット (`arm64-v8a`)、ARM 32 ビット (`armeabi-v7a`) | Android 6.0 (API 23) 以降。タッチ画面またはゲームパッドで操作できます。 |
| Linux | x86_64 (64 ビット PC)、ARM 64 ビット (`arm64`)、ARM 32 ビット (`armhf`) | X11、Wayland、またはフレームバッファ (KMS/DRM) 上で直接動作します。`poniaplay` 実行ファイルはフロントエンドと同じ場所にインストールされます。 |

## ゲームライブラリ

PoniaEmu は、設定で追加したフォルダーを読み込みます。次の 3 つの構成に対応しています。

- **Ponia メタデータ**: プラットフォームのフォルダーごとの `metadata.ponia.txt` (`Ponia.Roms` の構成。PoniaMDM ツールが書き出します)。
- **Pegasus パック**: `metadata.pegasus.txt` があり、その起動コマンドが Windows または Android の RetroArch 向けになっている
  フォルダーは、スキャン時に `metadata.ponia.txt` へ変換されます。元のファイルは変更しません。
- **EmuELEC / EmulationStation のドライブ**: 機種ごとにフォルダーがあり、それぞれに `gamelist.xml` がある ROM ドライブも、
  同じ方法で変換されます。ゲーム名、説明、開発元、販売元、ジャンル、プレイ人数、発売日、評価に加えて、カバー、スクリーンショット、
  ロゴ、動画も gamelist から取り込みます。gamelist に画像や動画の指定がないときは、`images/<ゲーム>-image|thumb|marquee.*` と
  `videos/<ゲーム>-video.*` を探します。各機種の標準コアは、フォルダー名から推定される EmuELEC のバージョンに従います。

変換したファイルは、ゲームと同じフォルダーに書き出します。書き込めない場合 (Android の取り外し可能なカードなど) は、アプリ専用の
フォルダーに保存します。ほかのプログラムや人が書いた `metadata.ponia.txt` は上書きしません。2 行目のヘッダー `# generator:` に、
書き込んだ主体が記されています。

**アーケードゲーム** のコアは自動で選ばれます。パックやメタデータがそのゲームに指定したコア、なければファイル名から選んだコアで、
コアがゲームを受け付けなければ次のコアを試します。ゲームに必要なセットが別のフォルダーにある場合 (BIOS、親セット、`namcoc76` の
ようなデバイスセット) は、ゲームの隣、`BIOS` フォルダー、同じコレクションの他のフォルダーの順に探し、どこにもなければ、
足りないセットの名前をメッセージで知らせます。

## 操作

PoniaEmu は、ボタンに何と印刷されていても、ゲームパッドを常に [Xbox 式のパッド](doc/img/pad-xbox-style.png) として扱います。
下のボタンが **A**、右が **B**、左が **X**、上が **Y** です。

**ホットキー**は **SELECT** ボタンです。押したままほかのボタンを押します。

| 組み合わせ | 動作 |
| --- | --- |
| ホットキー + START | ゲームを終了 |
| ホットキー + R1（右ショルダー） | ステートセーブ |
| ホットキー + L1（左ショルダー） | ステートロード |
| ホットキー + X（左） | 解像度を 1X～4X で切り替え（循環） |
| ホットキー + Y（上） | FPS 表示の切り替え |
| ホットキー + R2 | 早送り |
| ホットキー + L2 | 巻き戻し |

## ビルド

PoniaEmu は CMake を使います。C++17 コンパイラ、CMake 3.16 以降、Ninja、Qt **6.4 以降** (Qt Quick、Qt Quick Controls 2、
Qt 5 Compatibility、Qt Multimedia、Qt Shader Tools)、そして SDL2 が必要です。開発に使っているのは Qt 6.4.2 です。

### Linux

```sh
git clone https://github.com/ponia2026/PoniaEmu.git
cd PoniaEmu
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build
```

主なオプション:

| オプション | 既定値 | 内容 |
| --- | --- | --- |
| `PEGASUS_USE_SDL2_GAMEPAD` | `ON` | ゲームパッド入力に SDL2 を使います。 |
| `PEGASUS_USE_SDL2_POWER` | `ON` (Android では `OFF`) | バッテリー情報に SDL2 を使います。 |
| `PEGASUS_ENABLE_LTO` | `ON` | リンク時最適化 (ビルドは遅くなりますが、実行は速くなります)。 |
| `PEGASUS_STATIC_CXX` | `OFF` | C++ ランタイムを静的にリンクします。 |

ARM (`arm64` または `armhf`) 向けは、同じ手順で、対象向けのクロスコンパイル用ツールチェーンファイルを指定するか、機器上で直接ビルドします。

### Android

ビルドしたい ABI ごとに Qt 6.4.2 の Android キット (`aqtinstall` でインストールできます)、Android NDK r25.1.8937393、
Android SDK プラットフォーム 33 と build-tools 33.0.2、JDK 17、同じ ABI 向けにビルドした SDL2 (2.30.x) が必要です。
ビルドするマシンには、同じバージョンのデスクトップ版 Qt も必要です (`moc` と `rcc` を提供します)。

```sh
export JAVA_HOME=/path/to/jdk17 ANDROID_HOME=/path/to/android-sdk
QT=/path/to/Qt/6.4.2/android_arm64_v8a      # 32 ビットは android_armv7 を使います

# 1. 同梱の Libretro コアを取得します (32 ビットは ABI=armeabi-v7a にして、対応する出力フォルダーを指定します)
etc/android/fetch-bundled-cores.sh

# 2. APK を構成してビルドします
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$QT/lib/cmake/Qt6/qt.toolchain.cmake \
  -DQT_HOST_PATH=/usr \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 \
  -DSDL2_DIR=/path/to/sdl2-arm64/lib/cmake/SDL2 \
  -DCMAKE_FIND_ROOT_PATH=/path/to/sdl2-arm64
cmake --build build-android --target poniaemu_make_apk

# 3. 任意: APK を縮小し、再アライメントして再署名します
etc/android/repack-apk.sh <in.apk> <out.apk>
```

`etc/android/apk-name.sh` は、ビルドごとのファイル名を `PoniaEmu_v<バージョン>-<日付>(<コミット>).apk` の形式で表示します。
PICO-8 のコア `fake-08` には Android 用のビルド済みバイナリがありません。ビルド方法は `fetch-bundled-cores.sh` のコメントに書かれています。

## ライセンスと著作権

Copyright (C) 2026 ponia2026.

- **PoniaFE** (フロントエンド) は、Pegasus Frontend (Copyright (C) 2017-2020 Mátyás Mustoha) の派生物で、
  **GNU General Public License v3.0 以降** のもとで提供されます。補足条件は [`LICENSE.md`](LICENSE.md) にあります。
  元のソースファイルの著作権表示は、ライセンスの要求どおり残しています。
- **PoniaPlay** (`src/libretro-host`) はゼロから書かれ、**GPL-2.0-or-later** で提供されます。これにより、GPLv2 のみのコアも
  GPLv3 のコアも読み込めます。フロントエンドとはコマンドライン引数と Android の Intent だけでやり取りします。
  `libretro.h` は MIT ライセンスで、Copyright (C) 2010-2020 The RetroArch team です。
- **Libretro コア** は、それぞれ独自のライセンスを持つ別の著作物です。商用配布が認められているライセンスのコアだけを同梱しています。
- 「Ponia」という名称と Ponia のロゴは ponia2026 の所有物です。商標に関する条件は `LICENSE.md` をご覧ください。
- そのほかの商標、製品名、ロゴは、それぞれの所有者に帰属し、識別のためだけに使用しています。
  このプロジェクトは独立したもので、Pegasus Frontend の作者とは無関係であり、承認も受けていません。

サードパーティのコンポーネントとライセンスの一覧は [`NOTICE.md`](NOTICE.md) にあります。

## 謝辞

PoniaEmu は多くのオープンソースプロジェクトの上に成り立っています。次の皆さまに感謝します。

- [Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend): Mátyás Mustoha さんと貢献者の皆さん。フロントエンドの土台です。
- [Libretro](https://github.com/libretro) と [RetroArch](https://github.com/libretro/RetroArch): Libretro API とコアのエコシステム。
- コアの作者とメンテナーの皆さん:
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
  [MAME](https://github.com/libretro/mame) と [MAME 2003-Plus](https://github.com/libretro/mame2003-plus-libretro)、
  [Stella](https://github.com/stella-emu/stella)、
  [a5200](https://github.com/libretro/a5200)、
  [ProSystem](https://github.com/libretro/prosystem-libretro)、
  [fake-08](https://github.com/jtothebell/fake-08)、
  [retro8](https://github.com/libretro/retro8)、
  [AppleWin](https://github.com/libretro/libretro-applewin)、
  [DOSBox Pure](https://github.com/schellingb/dosbox-pure)。
- [Qt](https://www.qt.io/) と [SDL2](https://www.libsdl.org/)。
- フォントの [Noto Sans](https://github.com/notofonts) と [Varela Round](https://fonts.google.com/specimen/Varela+Round)
  (SIL Open Font License 1.1)、および Roboto (Apache License 2.0)。
