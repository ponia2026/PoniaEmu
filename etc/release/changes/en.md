#### New
- The start no longer flickers between white and black: the system splash screen, the loading screen and the interface now share the same dark background, so there is one transition instead of three.
- A game preview's still is the first frame of the video that shows a picture, skipping a fade-in, instead of a frame taken in the middle of one.
- Faster start: the game scan now runs while the window is being built, and the loading screen shows the Ponia mark and the progress instead of a black screen.
- Faster start: the game list is kept between launches and is rebuilt only when a game folder or its metadata changes, so the list is up in a second or two instead of after a full scan.
- Switching games no longer shows the previous game's video first: the panel takes the new game's frame at once, and the video fades in over it.
- No white flash when the app opens any more, but a dark background.
- Automatic updates: PoniaEmu checks for a new version at startup, shows what is new, and downloads and installs it in one step.
- Pegasus game packs just work: when you add a ROM folder, its game list is converted to the PoniaEmu format automatically, so there is no need to run PoniaMDM first.
- Game previews start instantly: the first frame of the video is shown right away, and the video fades in over it and plays. A video that has played once keeps that frame, so the next time it appears at once.

#### Fixes
- The "Data sources" setting now lists only the sources that actually work.
- Fixed: after choosing "Later" for the emulator core download, a game only flashed and closed; now it asks again whether to download the missing core.
- Fixed: the app could fail to install on Android 11 and newer.
- Fixed: on Android 10 and newer the app closed instead of restarting when the theme was changed.
- Fixed: HDMI sometimes had no sound on some Linux TV boxes.
- Fixed: the app could close by itself after browsing the game list for a while (a crash while keeping a video's first frame).
