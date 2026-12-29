// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
// Top right of the game page: play the video if there is one, otherwise show the screenshot, and when there is neither,
// a placeholder card with the system's icon. The cover is not part of this frame: it has its own box beside it.
// A still of the video's first frame (kept by the app, see VideoPosterCache, and taken ahead of time for the whole game
// list in the background) is put on the screen the moment a game is selected, and the video is faded in over it once it
// really runs; that way the pane is never empty while the player starts. Videos and screenshots are always stretched to
// fill the frame (the layout ratio is decided by the system; any other ratio is stretched by force); the game logo is
// overlaid at the bottom right.
import QtQuick 2.15
import QtMultimedia 5.15

Item {
    id: pane
    property var game: null
    property string fallbackIcon: ""
    property bool showLogo: true       // game logo overlaid at the bottom right (the new game page puts it at the top right of the text area, so it is off here)
    property bool letterbox: false     // widescreen systems (PSP/GC/DC): keep the original ratio, black bars above and below inside the frame
    property bool suspended: false      // a game is about to start: stop the video first, so it does not compete with the game for the hardware decoder / screen

    readonly property var assets: game ? game.assets : null
    readonly property string videoUrl: (assets && assets.videos && assets.videos.length > 0) ? assets.videos[0].toString() : ""
    readonly property string shotUrl: {
        if (!assets) return "";
        if (assets.screenshots && assets.screenshots.length > 0) return assets.screenshots[0].toString();
        if (assets.titlescreen) return assets.titlescreen.toString();
        if (assets.background) return assets.background.toString();
        return "";
    }
    readonly property string logoUrl: assets && assets.logo ? assets.logo.toString() : ""

    // Not every theme host has the still cache (the same theme also runs on the original Pegasus)
    readonly property var cache: { try { return api.videoPosters || null } catch (e) { return null } }

    // Settings > Gaming > Autoplay game preview videos. The theme only has the public API, so the setting is
    // read there (the original Pegasus has no such setting: it keeps playing, as before).
    readonly property bool autoplayAllowed: { try { return api.autoplayVideoPreviews !== false } catch (e) { return true } }
    // What should be playing right now: nothing while a game starts, nothing when autoplay is turned off
    // A video the device would draw with broken lines is left out; the still or screenshot stays on the screen
    readonly property bool videoOk: { try { return !cache || !cache.videoPlayable || videoUrl === "" || cache.videoPlayable(videoUrl) } catch (e) { return true } }
    function desiredUrl() { return (suspended || !autoplayAllowed || !videoOk) ? "" : videoUrl }

    // ---- what is on the screen before the video runs ----
    property string storedStill: ""     // image:// URL of this video's stored still ("" = this video has none yet)
    property int polls: 0                // how often the still was looked for while this game was selected
    readonly property string stillUrl: storedStill !== "" ? storedStill : shotUrl
    // What is on the screen while the video is not running yet: the still, or the game's screenshot. The cover is
    // never put here — it has its own box next to this frame — so a game that only ships box art gets the
    // placeholder card (`bare`) instead.
    readonly property string artUrl: videoOk ? stillUrl : ""   // a game whose video cannot be drawn correctly shows only the system icon
    readonly property bool bare: artUrl === ""

    clip: true

    // playUrl is what the player has; wantUrl is what should play. The player is only ever given a new source while it is idle:
    // switching it while it is still loading the previous video puts the Android media player in an error state, after which
    // it refuses every new source (Qt 6.4) and no video plays any more. A player cannot be recreated instead (destroying one
    // that has played hangs on Android), so the same player is driven step by step and brought back when it fails.
    property string playUrl: ""
    property string wantUrl: ""
    property int retries: 0            // recoveries for the current wantUrl
    property real vol: 0.6
    readonly property bool busy: video.status === 2   // Loading
    readonly property bool failed: video.error !== 0 || video.status === 8   // InvalidMedia

    // Whether the player is showing this game's video right now. Not the same as playing: after pause() the player
    // keeps reporting the playing state for a moment (and the old frame stays on screen), so a new game would open
    // on the previous game's picture. This drops to false the moment another game is selected, which lets the still
    // take the pane at once, and only becomes true again when this game's own video really runs.
    property bool live: false

    // Re-apply the volume: set 0.59 first and then 0.6 again, which forces the volume value to be sent to the player once more
    Timer { id: kick; interval: 400; onTriggered: { if (pane.playUrl !== "" && !pane.suspended) { pane.vol = 0.59; pane.vol = 0.6; } } }
    // While a preview video plays, the stills of the other games wait: two decoders at once stutter the preview
    readonly property bool previewRunning: video.playbackState === 1
    onPreviewRunningChanged: { if (cache && cache.setPreviewPlaying) cache.setPreviewPlaying(previewRunning) }
    Component.onDestruction: { if (cache && cache.setPreviewPlaying) cache.setPreviewPlaying(false) }

    Connections {
        target: video
        function onPlaybackStateChanged() {
            if (video.playbackState !== 1) { pane.live = false; return; }
            pane.live = pane.playUrl !== "" && pane.playUrl === pane.videoUrl;
            kick.restart();
            watchdog.stop();
            if (pane.playUrl !== "" && pane.storedStill === "")
                grab.restart();
        }
    }

    // A new game selected: stop what is playing, then wait until scrolling stops (a short moment) and ask for the new video.
    // Both the video URL and the game change when the selection moves: the work is done once per event loop turn.
    property bool reselectPending: false
    function reselect() {
        if (reselectPending)
            return;
        reselectPending = true;
        Qt.callLater(reselectNow);
    }
    function reselectNow() {
        reselectPending = false;
        video.pause();
        live = false;
        want("");
        polls = 0;
        storedStill = (cache && videoUrl !== "") ? cache.posterSource(videoUrl) : "";
        // Take this game's still right away instead of waiting for the queue to come around to it: it is what the pane
        // shows before the video runs, and what it opens on from the next visit on.
        if (storedStill === "" && cache && cache.prefetchOne && videoUrl !== "")
            cache.prefetchOne(videoUrl);
        delay.restart();
    }
    onVideoUrlChanged: reselect()
    onGameChanged: reselect()
    Component.onCompleted: reselect()
    Timer { id: delay; interval: 180; onTriggered: pane.want(pane.desiredUrl()) }
    // The still may be taken in the background while this game is already selected: pick it up as soon as it is there
    Timer {
        id: poll
        interval: 800; repeat: true
        running: pane.cache !== null && pane.videoUrl !== "" && pane.storedStill === ""
        onTriggered: {
            var found = pane.cache.posterSource(pane.videoUrl);
            if (found !== "") { pane.storedStill = found; poll.stop(); }
            else if (++pane.polls > 30) poll.stop();
        }
    }
    onSuspendedChanged: { if (suspended) { delay.stop(); hold.stop(); want(""); } else hold.restart(); }
    // Autoplay turned off in the settings menu while a video runs: stop it now, the still stays on the screen.
    // Turned back on: play the selected game's video again.
    onAutoplayAllowedChanged: { if (!autoplayAllowed) { delay.stop(); want(""); } else delay.restart(); }

    function want(url) {
        if (url !== wantUrl) retries = 0;
        wantUrl = url;
        step.restart();
    }
    // One step toward wantUrl: wait while the player is loading, clear the old source first, then set the new one
    Timer {
        id: step
        interval: 50
        onTriggered: {
            if (pane.playUrl === pane.wantUrl) {
                if (pane.failed) pane.recover();
                return;
            }
            if (pane.busy) { step.restart(); return; }          // still loading the previous video: try again shortly
            if (pane.playUrl !== "") {                          // stop and clear first, give the player a moment to go idle
                video.stop();
                pane.playUrl = "";
                step.restart();
                return;
            }
            pane.playUrl = pane.wantUrl;
            if (pane.playUrl !== "") watchdog.restart();
        }
    }
    // The player failed, or did not start playing in time: clear it and load the video once more (a few times at most)
    function recover() {
        if (retries >= 3 || wantUrl === "") return;
        retries++;
        video.stop();
        playUrl = "";
        settle.restart();
    }
    Timer { id: settle; interval: 400; onTriggered: step.restart() }   // a longer pause after a failure before loading again
    onFailedChanged: if (failed && playUrl !== "") recover()
    Timer { id: watchdog; interval: 2500; onTriggered: if (pane.playUrl !== "" && video.playbackState !== 1) pane.recover() }

    // The end of a clip: hand the player the same video once more instead of letting it loop by itself (see the note at
    // `loops`). The source change goes through the usual step, so the player is only given the new source while idle.
    Connections {
        target: video
        function onStatusChanged() {
            if (video.status === MediaPlayer.EndOfMedia && pane.playUrl !== "" && !pane.suspended)
                pane.replay();
        }
    }
    function replay() {
        // Clearing playUrl also stops a second end-of-media signal from starting another reload
        video.stop();
        playUrl = "";
        live = false;
        step.restart();
    }
    // Back from a game: let the media service settle for a moment before the preview starts again; starting it at once
    // is the state that got the player stuck (see the note at `loops`).
    Timer { id: hold; interval: 1200; onTriggered: delay.restart() }

    // Keep the first frame of a running video as this game's still, so the pane can open on that frame from the next
    // selection on. The frame is decoded by the system retriever in the background, not read back from the screen:
    // grabbing the video item (grabToImage) crashes inside Qt's own scene graph readback on Android.
    Timer {
        id: grab
        interval: 300
        onTriggered: {
            if (!pane.cache || pane.playUrl === "" || !pane.live || pane.storedStill !== "") return;
            if (pane.cache.prefetchOne) pane.cache.prefetchOne(pane.playUrl);
        }
    }

    // Do not keep playing in the background while a game (another app) is in the foreground; start again when back
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive) { if (!pane.suspended) hold.restart(); }
            else { hold.stop(); delay.stop(); video.pause(); pane.want(""); }
        }
    }

    // Widescreen systems (PSP/GC/DC) only use pure black (black bars inside the frame) when a picture is really shown; with no video and no screenshot (the system icon is shown),
    // use the same translucent background as the other systems, so that the system pages look consistent
    Rectangle {
        anchors.fill: parent
        color: (pane.letterbox && (pane.stillUrl !== "" || pane.playUrl !== "")) ? "#000000" : Qt.rgba(0, 0, 0, 0.18)
    }

    // fallback: system icon (kept on the screen while the player starts, so the pane is not empty; the video covers it)
    Image {
        anchors.centerIn: parent
        width: parent.width * 0.4; height: parent.height * 0.5
        visible: pane.bare
        source: pane.fallbackIcon
        fillMode: Image.PreserveAspectFit
        opacity: 0.9
        mipmap: true
    }
    // still: the video's own first frame when one is kept, otherwise the game's screenshot; the video fades in over
    // it. In-game pictures fill the frame (widescreen systems keep their own ratio inside the black bars).
    Image {
        anchors.fill: parent
        visible: pane.artUrl !== ""
        source: pane.artUrl
        fillMode: pane.letterbox ? Image.PreserveAspectFit : Image.Stretch
        asynchronous: true
        opacity: pane.live ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutQuad } }
    }
    // video
    Video {
        id: video
        anchors.fill: parent
        // Visible as soon as it has a source, even while it loads: the output surface is then set up early, and the still above covers it until the first frame runs
        visible: pane.playUrl !== ""
        opacity: pane.live ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutQuad } }
        source: pane.playUrl
        autoPlay: true
        // One pass at a time: the clip is loaded again when it ends (see below) instead of letting the player loop by
        // itself. On Android the loop is done with a seek back to the beginning, which is a blocking call on the GUI
        // thread; after a game has run, the media service sometimes never answers it, and the whole frontend freezes
        // with it.
        loops: 1
        volume: (pane.suspended || pane.playUrl === "") ? 0 : pane.vol   // when leaving/switching, set the volume to zero first (then pause, and clear source last); after playback starts, kick re-applies the volume once, so that "playing but the volume stuck at 0" does not happen after returning from a game
        fillMode: pane.letterbox ? VideoOutput.PreserveAspectFit : VideoOutput.Stretch
    }
    // game logo
    Image {
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.bottom: parent.bottom; anchors.bottomMargin: 4
        width: Math.min(150, parent.width * 0.4); height: width * 0.45
        visible: pane.showLogo && pane.logoUrl !== ""
        source: pane.logoUrl
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignRight
        verticalAlignment: Image.AlignBottom
        asynchronous: true
    }
}
