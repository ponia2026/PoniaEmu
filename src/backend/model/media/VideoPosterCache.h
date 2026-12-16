// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QSet>
#include <QString>


namespace model {

// Still picture cache for the preview videos shown on the game page.
//
// Bringing up a decoder and switching the player to a new file takes a moment, and on small devices that moment
// is long enough for the frame to stay empty. A still of the first frame can be put on the screen immediately
// instead, and the running video is faded in over it. The still is taken from a video that is already playing,
// so keeping the cache up to date needs no decoding of its own.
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

    static QString cacheDir();
    static QString keyFor(const QString& video_path);

private:
    void store(const QString& key, const QImage& image);
    static void trimToLimit();

    QSet<QString> m_saved;    // videos that already got a still in this run
};


// Serves the stills above to QML as image://videoposters/<key>
class VideoPosterProvider : public QQuickImageProvider {
public:
    VideoPosterProvider();

    QImage requestImage(const QString&, QSize*, const QSize&) override;
};

} // namespace model
