// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>


namespace model {

// Whether a frame is worth keeping as a still: neither one flat colour (a black or a white frame) nor a frame that
// stays dark even after the encoder's noise. Exposed for the tests.
bool still_shows_picture(const QImage& image);


// Still picture cache for the preview videos shown on the game page.
//
// Bringing up a decoder and switching the player to a new file takes a moment, and on small devices that moment
// is long enough for the frame to stay empty. A still of the video can be put on the screen immediately instead,
// and the running video is faded in over it. Where the system can decode a single frame by itself (Android) the
// whole list is also filled in ahead of time on a background thread, so the very first visit to a game already has
// a still; that thread runs at low priority and waits while a game runs or the app is off the screen.
//
// Files are named after the video file (path, size and modification time), so a replaced video gets a new entry
// and the old one is dropped by the size limit.
class VideoPosterCache : public QObject {
    Q_OBJECT

public:
    explicit VideoPosterCache(QObject* parent = nullptr);

    // image:// URL of the stored still, or an empty string while this video has no still yet
    Q_INVOKABLE QString posterSource(const QString& video_path) const;
    // Take the stills of the videos that have none yet, one after the other in the background. Videos added by later
    // calls are picked up as well. Only used where the system can decode a single frame cheaply (Android).
    void prefetch(const QStringList& video_paths);
    // The same for one video, taken next instead of at the end of the queue (the game on the screen right now)
    Q_INVOKABLE void prefetchOne(const QString& video_path);
    // Let the queue behind prefetch() run: called once the frontend is on the screen, so that the start of the app
    // does not compete with decoding a still for every game
    static void allow_prefetch();
    // Hold the queue while a game runs or the app is off the screen (the thread sleeps, nothing is thrown away)
    static void pause_prefetch(bool paused);
    // False for a video this device would draw with broken lines: on 32-bit ARM Linux (OpenGL ES 2 only) an H.264 picture
    // whose width is not a multiple of 32, or whose pixels are wider than square, comes out sheared. Always true elsewhere and for anything that cannot be read.
    Q_INVOKABLE bool videoPlayable(const QString& video_url) const;
    // A preview video is playing: the stills wait until it stops (where the player takes them; no effect on Android)
    Q_INVOKABLE void setPreviewPlaying(bool playing);

    static QString cacheDir();
    static QString keyFor(const QString& video_path);
    // Drop the oldest stills while the cache is larger than the limit
    static void trimToLimit();
};


// Serves the stills above to QML as image://videoposters/<key>
class VideoPosterProvider : public QQuickImageProvider {
public:
    VideoPosterProvider();

    QImage requestImage(const QString&, QSize*, const QSize&) override;
};

} // namespace model
