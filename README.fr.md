[Deutsch](README.de.md) · [English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [日本語](README.ja.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [繁體中文](README.zh-TW.md) · [简体中文](README.zh-CN.md)

# PoniaEmu

**Un émulateur rétro tout-en-un pour Android et Linux. RetroArch n'est pas nécessaire.**

![Vue des systèmes de PoniaEmu](etc/promo/screenshot_systemview_fr.jpg)

PoniaEmu est un émulateur tout-en-un composé de deux parties : **PoniaFE**, le frontend de l'émulateur (une version modifiée de
[Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend), portée vers Qt 6), et **PoniaPlay**, le hub d'émulation, écrit de zéro.
PoniaPlay charge et pilote en coulisses un ensemble de cœurs Libretro (fichiers `.so`), un peu comme un gestionnaire d'API
pour émulateurs. Ensemble, ils forment une seule application autonome capable de faire tourner plus d'une douzaine de
systèmes rétro, sans installer RetroArch ni aucune autre application d'émulation.

- **PoniaFE** : le frontend de l'émulateur. Pegasus Frontend porté vers Qt 6, avec l'habillage Ponia, le thème Macaron et une interface en neuf langues.
- **PoniaPlay** : le hub d'émulation (ordonnanceur de cœurs). Un hôte Libretro (`src/libretro-host`) qui charge les cœurs comme bibliothèques partagées
  et leur confie les jeux, avec rendu OpenGL ES, sortie vidéo sans copie, raccourcis de manette, sauvegardes d'état et prise en charge des ROM ZIP/7z.
- **Cœurs** : de simples fichiers `.so` Libretro. Les cœurs de tous les systèmes qu'une plateforme propose sont fournis avec
  l'application : l'APK Android les contient dans un seul paquet décompressé au premier démarrage, et sous Linux l'installateur
  télécharge le paquet de cœurs avec le programme. Un cœur qui n'est pas inclus (les très volumineux) est téléchargé la première
  fois qu'un jeu en a besoin.

L'interface est disponible en neuf langues : English, 简体中文, 繁體中文, Español, Português, Русский, 日本語, Français et Deutsch.

## Systèmes pris en charge

| Système | Cœur | Android 64 bits | Android 32 bits | Linux ARM 64 bits | Linux ARM 32 bits | Linux x86_64 |
| --- | --- | :---: | :---: | :---: | :---: | :---: |
| Nintendo Entertainment System / Famicom | FCEUmm | ✔ | ✔ | ✔ | ✔ | ✔ |
| Game Boy / Game Boy Color | Gambatte | ✔ | ✔ | ✔ | ✔ | ✔ |
| Game Boy Advance | mGBA | ✔ | ✔ | ✔ | ✔ | ✔ |
| Nintendo DS | melonDS DS | ✔ | melonDS | ✔ | DeSmuME 2015 | ✔ |
| Super Nintendo / Super Famicom | Snes9x | ✔ | ✔ | ✔ | ✔ | ✔ |
| Nintendo 64 | Mupen64Plus-Next | ✔ | ✔ | ✔ | — | ✔ |
| Nintendo GameCube | Dolphin | ✔ | — | ✔ | — | ✔ |
| Sega Genesis / Mega Drive, Master System | Genesis Plus GX | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sega Saturn | YabaSanshiro | ✔ | ✔ | ✔ | — | ✔ |
| Sega Dreamcast | Flycast | ✔ | ✔ | ✔ | — | ✔ |
| NEC PC Engine / TurboGrafx-16 | Mednafen PCE Fast | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sony PlayStation | PCSX ReARMed | ✔ | ✔ | ✔ | ✔ | ✔ |
| Sony PSP | PPSSPP | ✔ | ✔ | ✔ | — | ✔ |
| Neo Geo, CPS-1, CPS-2 et autres jeux d'arcade FBNeo | FBNeo | ✔ | ✔ | ✔ | ✔ | ✔ |
| Arcade (MAME) | MAME | ✔ | ✔ | ✔ | MAME 2003-Plus | ✔ |
| Atari 2600 | Stella | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 5200 | a5200 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Atari 7800 | ProSystem | ✔ | ✔ | ✔ | ✔ | ✔ |
| PICO-8 | fake-08, retro8 | ✔ | ✔ | ✔ | ✔ | ✔ |
| Apple II | AppleWin | ✔ | ✔ | ✔ | ✔ | ✔ |
| DOS | DOSBox Pure | ✔ | ✔ | ✔ | ✔ | ✔ |

✔ = proposé avec le cœur de la deuxième colonne. Un nom de cœur = proposé avec ce cœur à la place. — = masqué sur cette plateforme.

Remarques :

- **Aucun jeu ni fichier BIOS n'est fourni.** Utilisez vos propres ROM, obtenues légalement. Certains systèmes (par exemple la Sega Saturn)
  nécessitent un fichier BIOS, à placer dans le dossier `BIOS` (ou `bios`) du dossier de ROM que vous avez ajouté (sur un disque EmuELEC,
  il se trouve à côté des dossiers de systèmes) ou dans `Ponia.Roms/BIOS`. Pour les jeux d'arcade, un jeu de BIOS comme `neogeo.zip` ou
  `stvbios.zip` qui se trouve dans le dossier du jeu lui-même est utilisé en premier.
- Certains cœurs ont une licence non commerciale (Snes9x, Genesis Plus GX, FBNeo, MAME 2003-Plus, MAME 2010 et le MAME actuel).
  PoniaEmu est gratuit, sans publicité, achat ni don : ils sont donc fournis. Chaque cœur garde sa propre licence, et les textes des
  licences sont inclus.
- Les raccourcis, la disposition des boutons et le menu pause se comportent de la même façon sur tous les systèmes, car ils sont gérés par PoniaPlay.
- **Linux ARM 32 bits** ne propose que les systèmes qui tournent de façon fluide sur une carte de la classe RK3288. Nintendo 64, Dreamcast, PSP, Saturn et GameCube sont masqués, ainsi que le MAME complet (il ne tient pas dans l'espace d'adressage 32 bits).
- **Android 32 bits :** GameCube est masqué, car Dolphin n'a pas de JIT pour ARM 32 bits.
- **Non pris en charge sur aucune plateforme :** Ports (jeux PC/Linux lancés par leur propre commande), PS2, PS3, PS Vita, Wii, Wii U, 3DS, Switch, Xbox et Xbox 360.
- Sous Linux, Nintendo 64, Saturn, PSP, GameCube et PICO-8 (et quelques systèmes sur ARM 32 bits) utilisent des cœurs compilés par le projet [PoniaCore](https://github.com/ponia2026/PoniaCore) : des builds OpenGL ES qui fonctionnent aussi sur les GPU Mali (le cœur PSP pour x86_64 est un build OpenGL de bureau qui parle au GPU via EGL, il fonctionne donc sans bureau). Les tests sur matériel réel couvrent pour l'instant une carte ARM 64 bits et un PC x86_64.
- **Arcade (MAME)** utilise, sur les systèmes 64 bits, une version compacte du MAME actuel (bornes d'arcade uniquement, environ 880
  pilotes), réalisée par le projet [PoniaCore](https://github.com/ponia2026/PoniaCore). Sur les systèmes 32 bits, MAME 2003-Plus est utilisé par défaut.
- Un cœur qui n'est ni dans l'application ni dans le paquet de cœurs est téléchargé la première fois qu'un jeu de ce système est
  lancé.

## Plateformes prises en charge

| Plateforme | Architectures | Remarques |
| --- | --- | --- |
| Android | ARM 64 bits (`arm64-v8a`), ARM 32 bits (`armeabi-v7a`) | Android 6.0 (API 23) ou plus récent. Fonctionne avec un écran tactile ou une manette. |
| Linux | x86_64 (PC 64 bits), ARM 64 bits (`arm64`), ARM 32 bits (`armhf`) | Fonctionne sous X11, Wayland ou directement sur le framebuffer (KMS/DRM). L'exécutable `poniaplay` est installé à côté du frontend. |

## Bibliothèques de jeux

PoniaEmu lit les dossiers que vous ajoutez dans ses réglages. Trois organisations sont reconnues :

- **Métadonnées Ponia** : des fichiers `metadata.ponia.txt`, un par dossier de plateforme (l'organisation de `Ponia.Roms` ; l'outil
  PoniaMDM les écrit).
- **Paquets Pegasus** : un dossier contenant un `metadata.pegasus.txt` dont les commandes de lancement visent RetroArch sous Windows
  ou Android est converti en `metadata.ponia.txt` lors de l'analyse. Le fichier d'origine n'est pas modifié.
- **Disques EmuELEC / EmulationStation** : un disque de ROM avec un dossier par système et un `gamelist.xml` dans chacun est converti
  de la même façon. Les noms des jeux, descriptions, développeurs, éditeurs, genres, nombres de joueurs, dates de sortie et notes
  viennent du gamelist, ainsi que la jaquette, la capture, le logo et la vidéo. Quand le gamelist ne cite pas une image ou une
  vidéo, PoniaEmu cherche `images/<jeu>-image|thumb|marquee.*` et `videos/<jeu>-video.*`. Le cœur par défaut de chaque système suit
  la version d'EmuELEC vers laquelle pointent les noms de dossiers.

Le fichier converti est écrit à côté des jeux ou, si ce dossier n'est pas modifiable (une carte amovible sous Android), dans le
dossier propre à l'application. Un `metadata.ponia.txt` écrit par un autre programme ou par une personne n'est jamais écrasé ; sa
deuxième ligne d'en-tête, `# generator:`, indique qui l'a écrit.

**Les jeux d'arcade** reçoivent leur cœur automatiquement : celui que le paquet ou les métadonnées indiquent pour le jeu, sinon un
cœur choisi d'après le nom du fichier ; si un cœur refuse le jeu, le suivant est essayé. Un jeu de fichiers dont le jeu a besoin et
qui se trouve dans un autre dossier (un BIOS, un parent ou un jeu de périphérique comme `namcoc76`) est cherché à côté du jeu, dans
le dossier `BIOS` et dans les autres dossiers de la même collection ; s'il n'est nulle part, le message indique lequel manque.

## Commandes

PoniaEmu traite toujours une manette comme une [manette de style Xbox](doc/img/pad-xbox-style.png), quoi qu'il soit imprimé sur les boutons :
le bouton du bas est **A**, celui de droite **B**, celui de gauche **X** et celui du haut **Y**.

La **touche de raccourci** est le bouton **SELECT**. Maintenez-la et appuyez sur un autre bouton :

| Combinaison | Action |
| --- | --- |
| Raccourci + START | Quitter le jeu |
| Raccourci + R1 (gâchette supérieure droite) | Sauvegarder un état |
| Raccourci + L1 (gâchette supérieure gauche) | Charger un état |
| Raccourci + X (gauche) | Faire défiler la résolution de 1X à 4X |
| Raccourci + Y (haut) | Afficher ou masquer les FPS |
| Raccourci + R2 | Avance rapide |
| Raccourci + L2 | Retour en arrière |

## Compilation

PoniaEmu utilise CMake. Il faut un compilateur C++17, CMake 3.16 ou plus récent, Ninja, et Qt **6.4 ou plus récent** (Qt Quick, Qt Quick
Controls 2, Qt 5 Compatibility, Qt Multimedia, Qt Shader Tools), ainsi que SDL2. Qt 6.4.2 est la version utilisée pour le développement.

### Linux

```sh
git clone https://github.com/ponia2026/PoniaEmu.git
cd PoniaEmu
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
sudo cmake --install build
```

Options utiles :

| Option | Par défaut | Signification |
| --- | --- | --- |
| `PEGASUS_USE_SDL2_GAMEPAD` | `ON` | Utiliser SDL2 pour la manette. |
| `PEGASUS_USE_SDL2_POWER` | `ON` (`OFF` sous Android) | Utiliser SDL2 pour les informations de batterie. |
| `PEGASUS_ENABLE_LTO` | `ON` | Optimisation à l'édition de liens (compilation plus lente, exécution plus rapide). |
| `PEGASUS_STATIC_CXX` | `OFF` | Lier statiquement le runtime C++. |

Pour ARM (`arm64` ou `armhf`), configurez de la même manière avec un fichier de chaîne d'outils de compilation croisée pour la cible, ou compilez directement sur l'appareil.

### Android

Il faut le kit Android de Qt 6.4.2 pour chaque ABI voulue (installable avec `aqtinstall`), Android NDK r25.1.8937393,
la plateforme 33 du SDK Android avec build-tools 33.0.2, JDK 17 et SDL2 (2.30.x) compilé pour la même ABI.
Le Qt de bureau de la même version doit être installé sur la machine de compilation (il fournit `moc` et `rcc`).

```sh
export JAVA_HOME=/path/to/jdk17 ANDROID_HOME=/path/to/android-sdk
QT=/path/to/Qt/6.4.2/android_arm64_v8a      # utilisez android_armv7 pour le 32 bits

# 1. Récupérer les cœurs Libretro inclus (pour le 32 bits : ABI=armeabi-v7a, et indiquer le dossier de sortie correspondant)
etc/android/fetch-bundled-cores.sh

# 2. Configurer et compiler l'APK
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$QT/lib/cmake/Qt6/qt.toolchain.cmake \
  -DQT_HOST_PATH=/usr \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 \
  -DSDL2_DIR=/path/to/sdl2-arm64/lib/cmake/SDL2 \
  -DCMAKE_FIND_ROOT_PATH=/path/to/sdl2-arm64
cmake --build build-android --target poniaemu_make_apk

# 3. Facultatif : réduire, réaligner et re-signer l'APK
etc/android/repack-apk.sh <in.apk> <out.apk>
```

`etc/android/apk-name.sh` affiche le nom de fichier d'une compilation, sous la forme `PoniaEmu_v<version>-<date>(<commit>).apk`.
Le cœur PICO-8 `fake-08` n'a pas de binaire Android précompilé ; les commentaires de `fetch-bundled-cores.sh` expliquent comment le compiler.

## Licence et droit d'auteur

Copyright (C) 2026 ponia2026.

- **PoniaFE** (le frontend) est une œuvre dérivée de Pegasus Frontend, Copyright (C) 2017-2020 Mátyás Mustoha, et est distribué sous la
  **licence publique générale GNU v3.0 ou ultérieure**, avec les conditions supplémentaires de [`LICENSE.md`](LICENSE.md).
  Les mentions de droit d'auteur des fichiers sources d'origine sont conservées, comme l'exige la licence.
- **PoniaPlay** (`src/libretro-host`) a été écrit de zéro et est distribué sous **GPL-2.0-or-later**, afin de pouvoir charger
  aussi bien les cœurs Libretro GPLv2 uniquement que GPLv3. Il ne communique avec le frontend que par arguments de ligne de commande
  et Intents Android. `libretro.h` est sous licence MIT, Copyright (C) 2010-2020 The RetroArch team.
- Les **cœurs Libretro** sont des œuvres distinctes, sous leurs propres licences. Seuls les cœurs dont la licence autorise
  la distribution commerciale sont inclus.
- Le nom « Ponia » et le logo Ponia sont la propriété de ponia2026. Voir les conditions relatives aux marques dans `LICENSE.md`.
- Toutes les autres marques, noms de produits et logos appartiennent à leurs propriétaires respectifs et ne sont utilisés qu'à des fins d'identification.
  Ce projet est indépendant et n'est ni affilié aux auteurs de Pegasus Frontend ni approuvé par eux.

La liste complète des composants tiers et de leurs licences se trouve dans [`NOTICE.md`](NOTICE.md).

## Remerciements

PoniaEmu repose sur de nombreux projets open source. Merci à :

- [Pegasus Frontend](https://github.com/mmatyas/pegasus-frontend) de Mátyás Mustoha et des contributeurs, la base du frontend.
- [Libretro](https://github.com/libretro) et [RetroArch](https://github.com/libretro/RetroArch) pour l'API Libretro
  et l'écosystème de cœurs.
- Les auteurs et mainteneurs des cœurs :
  [FCEUmm](https://github.com/libretro/libretro-fceumm),
  [Gambatte](https://github.com/libretro/gambatte-libretro),
  [mGBA](https://github.com/mgba-emu/mgba),
  [melonDS](https://github.com/libretro/melonDS),
  [Snes9x](https://github.com/snes9xgit/snes9x),
  [Mupen64Plus-Next](https://github.com/libretro/mupen64plus-libretro-nx),
  [Dolphin](https://github.com/libretro/dolphin),
  [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX),
  [YabaSanshiro](https://github.com/libretro/yabause),
  [Flycast](https://github.com/flyinghead/flycast),
  [Mednafen PCE Fast](https://github.com/libretro/beetle-pce-fast-libretro),
  [PCSX ReARMed](https://github.com/libretro/pcsx_rearmed),
  [PPSSPP](https://github.com/hrydgard/ppsspp),
  [FBNeo](https://github.com/libretro/FBNeo),
  [MAME](https://github.com/libretro/mame) et [MAME 2003-Plus](https://github.com/libretro/mame2003-plus-libretro),
  [Stella](https://github.com/stella-emu/stella),
  [a5200](https://github.com/libretro/a5200),
  [ProSystem](https://github.com/libretro/prosystem-libretro),
  [fake-08](https://github.com/jtothebell/fake-08),
  [retro8](https://github.com/libretro/retro8),
  [AppleWin](https://github.com/libretro/libretro-applewin) et
  [DOSBox Pure](https://github.com/schellingb/dosbox-pure).
- [Qt](https://www.qt.io/) et [SDL2](https://www.libsdl.org/).
- Les polices [Noto Sans](https://github.com/notofonts) et [Varela Round](https://fonts.google.com/specimen/Varela+Round)
  (SIL Open Font License 1.1) et Roboto (Apache License 2.0).
