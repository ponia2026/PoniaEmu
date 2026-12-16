// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QSet>
#include <QString>
#include <QStringList>


namespace model {

// Still picture cache for the preview videos shown on the game page.
//
// Bringing up a decoder and switching the player to a new file takes a moment, and on small devices that moment
// is long enough for the frame to stay empty. A still of the first frame can be put on the screen immediately
// instead, and the running video is faded in over it. The still is taken from a video that is already playing, and
// where the system can decode a single frame by itself the whole list is also filled in ahead of time in the
// background, so the very first visit to a game already has a still.
//
// Files are named after the video file (path, size and modification time), so a replaced video gets a new entry
// and the old one is dropped by the size limit.
class VideoPosterCache : public QObject {
    Q_OBJECT

public:
    explicit VideoPosterCache(QObject* parent = nullptr);

    // image:// URL of the stored still, or an empty string while this video has no still yet
    Q_INVOKABLE QString posterSource(const QString& video_path) const;
    // Store an image as the still of this video (a video keeps the first still it was given)
    Q_INVOKABLE void savePoster(const QString& video_path, const QImage& image);
    // Take the stills of the videos that have none yet, one after the other in the background. Videos added by later
    // calls are picked up as well. Only used where the system can decode a single frame cheaply (Android).
    void prefetch(const QStringList& video_paths);
    // The same for one video, taken next instead of at the end of the queue (the game on the screen right now)
    Q_INVOKABLE void prefetchOne(const QString& video_path);
    // Let the queue behind prefetch() run: called once the frontend is on the screen, so that the start of the app
    // does not compete with decoding a still for every game
    static void allow_prefetch();

    static QString cacheDir();
    static QString keyFor(const QString& video_path);
    // Drop the oldest stills while the cache is larger than the limit
    static void trimToLimit();

private:
    void store(const QString& key, const QImage& image);

    QSet<QString> m_saved;    // videos that already got a still in this run
};


// Serves the stills above to QML as image://videoposters/<key>
class VideoPosterProvider : public QQuickImageProvider {
public:
    VideoPosterProvider();

    QImage requestImage(const QString&, QSize*, const QSize&) override;
};

} // namespace model
