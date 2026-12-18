// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

class QMediaPlayer;
class QTimer;
class QVideoFrame;
class QVideoSink;


namespace model {

// Takes stills of the preview videos where a single frame cannot be decoded on its own (everything but Android, where
// the system retriever does it): a muted player is started for one video, the first frame that shows a picture is
// written to the cache, and the player is stopped again.
//
// A player per still is expensive, so this takes one video at a time on the main thread and only once the frontend is
// on the screen: the game on the screen is taken first (enqueueFirst), the rest of the list follows at a slow pace.
class StillGrabber : public QObject {
    Q_OBJECT

public:
    static StillGrabber& instance();

    void enqueue(const QStringList& video_paths);   // the whole list, taken after the game on the screen
    void enqueueFirst(const QString& video_path);   // the game on the screen right now
    void setAllowed(bool allowed);                  // the frontend is up: the list may be worked through
    void setPaused(bool paused);                    // a game runs or the app is off the screen: nothing is taken
    void setPreviewPlaying(bool playing);           // a preview video is on the screen: the decoder is left to it

private:
    explicit StillGrabber(QObject* parent = nullptr);

    void pump();
    void holdIfNeeded();
    void start(const QString& video_path, const QString& target);
    void finish(bool keep);
    void onFrame(const QVideoFrame& frame);

    QMediaPlayer* m_player = nullptr;
    QVideoSink* m_sink = nullptr;
    QTimer* m_gap = nullptr;        // a moment between two videos, and a safe place to stop the player
    QTimer* m_timeout = nullptr;    // a clip that shows no picture in this long is marked and not tried again soon

    QStringList m_queue;
    QSet<QString> m_queued;
    QString m_current;              // the video being taken right now
    QString m_target;               // where its still goes
    QImage m_best;                  // the first frame of it that showed a picture
    bool m_running = false;
    bool m_finishing = false;
    bool m_allowed = false;
    bool m_paused = false;
    bool m_preview = false;
};

} // namespace model
