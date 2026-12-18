// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "StillGrabber.h"

#include "VideoPosterCache.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QMetaObject>
#include <QStringBuilder>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>


namespace {
constexpr int POSTER_WIDTH = 320;
// A clip that shows no picture in this much playing is left alone for a while: a few of them (old Atari ones) never
// show anything, and playing each of them to the end at every start is exactly what would make browsing slow.
constexpr int ITEM_TIMEOUT_MS = 5000;
// A moment between two clips: the preview video on the screen keeps the decoder for itself in between
constexpr int NEXT_GAP_MS = 120;

QString local_path(const QString& path)
{
    const QUrl url(path);
    return url.isLocalFile() ? url.toLocalFile() : path;
}
} // namespace


namespace model {

StillGrabber& StillGrabber::instance()
{
    static StillGrabber grabber;
    return grabber;
}

StillGrabber::StillGrabber(QObject* parent)
    : QObject(parent)
    , m_player(new QMediaPlayer(this))
    , m_sink(new QVideoSink(this))
    , m_gap(new QTimer(this))
    , m_timeout(new QTimer(this))
{
    m_player->setVideoSink(m_sink);

    connect(m_sink, &QVideoSink::videoFrameChanged, this, &StillGrabber::onFrame);
    // A clip the player cannot open at all is skipped at once instead of waiting for the timeout
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString&){
        if (m_running && !m_finishing && error != QMediaPlayer::NoError)
            finish(false);
    });

    m_gap->setSingleShot(true);
    m_gap->setInterval(NEXT_GAP_MS);
    connect(m_gap, &QTimer::timeout, this, &StillGrabber::pump);

    m_timeout->setSingleShot(true);
    m_timeout->setInterval(ITEM_TIMEOUT_MS);
    connect(m_timeout, &QTimer::timeout, this, [this]{ finish(false); });
}

void StillGrabber::enqueue(const QStringList& video_paths)
{
    for (const QString& path : video_paths) {
        if (path.isEmpty() || m_queued.contains(path))
            continue;
        m_queue.append(path);
        m_queued.insert(path);
    }
    pump();
}

void StillGrabber::enqueueFirst(const QString& video_path)
{
    if (video_path.isEmpty())
        return;

    // Still to be taken, or already being taken: nothing to do
    if (m_current == video_path)
        return;

    if (m_queued.contains(video_path))
        m_queue.removeAll(video_path);
    m_queue.prepend(video_path);
    m_queued.insert(video_path);
    pump();
}

void StillGrabber::setAllowed(const bool allowed)
{
    if (m_allowed == allowed)
        return;
    m_allowed = allowed;
    pump();
}

void StillGrabber::setPaused(const bool paused)
{
    if (m_paused == paused)
        return;

    m_paused = paused;
    holdIfNeeded();
}

void StillGrabber::setPreviewPlaying(const bool playing)
{
    if (m_preview == playing)
        return;

    m_preview = playing;
    holdIfNeeded();
}

void StillGrabber::holdIfNeeded()
{
    if ((m_paused || m_preview) && m_running && !m_finishing) {
        // Nothing is thrown away: the video this was working on goes back to the front of the queue
        m_timeout->stop();
        m_player->stop();
        m_player->setSource(QUrl());
        if (!m_current.isEmpty())
            m_queue.prepend(m_current);
        m_current.clear();
        m_target.clear();
        m_best = QImage();
        m_running = false;
    } else if (!m_paused && !m_preview) {
        pump();
    }
}

void StillGrabber::pump()
{
    if (m_running || m_paused || m_preview || !m_allowed)
        return;

    while (!m_queue.isEmpty()) {
        const QString path = m_queue.takeFirst();
        m_queued.remove(path);

        const QString key = VideoPosterCache::keyFor(path);
        if (key.isEmpty())
            continue;

        const QString target = VideoPosterCache::cacheDir() % QLatin1Char('/') % key % QLatin1String(".jpg");
        if (QFileInfo::exists(target))
            continue;

        // Marked as a clip without a picture a while ago: left alone for a month, as on Android
        const QString none_marker = target % QLatin1String(".none");
        const QFileInfo marker(none_marker);
        if (marker.exists() && marker.lastModified().daysTo(QDateTime::currentDateTime()) < 30)
            continue;
        QFile::remove(none_marker);

        start(path, target);
        return;
    }

    VideoPosterCache::trimToLimit();
}

void StillGrabber::start(const QString& video_path, const QString& target)
{
    m_current = video_path;
    m_target = target;
    m_best = QImage();
    m_running = true;

    m_player->setSource(QUrl::fromLocalFile(local_path(video_path)));
    m_player->play();
    m_timeout->start();
}

void StillGrabber::onFrame(const QVideoFrame& frame)
{
    if (!m_running || m_finishing || !frame.isValid())
        return;

    const QImage image = frame.toImage();
    // Clips often open on black or fade in from it: the first moment that shows a picture is the one to keep
    if (image.isNull() || !still_shows_picture(image))
        return;

    m_best = image;
    m_finishing = true;
    // The player is stopped outside its own frame signal
    QMetaObject::invokeMethod(this, [this]{ finish(true); }, Qt::QueuedConnection);
}

void StillGrabber::finish(const bool keep)
{
    if (!m_running)
        return;

    m_timeout->stop();
    m_player->stop();
    m_player->setSource(QUrl());

    if (keep && !m_best.isNull()) {
        QImage poster = m_best;
        if (poster.width() > POSTER_WIDTH)
            poster = poster.scaledToWidth(POSTER_WIDTH, Qt::SmoothTransformation);
        if (!poster.save(m_target, "JPG", 82))
            QFile::remove(m_target);
    }
    if (!QFileInfo::exists(m_target)) {
        QFile marker(m_target % QLatin1String(".none"));
        marker.open(QIODevice::WriteOnly);
    }

    m_current.clear();
    m_target.clear();
    m_best = QImage();
    m_running = false;
    m_finishing = false;

    m_gap->start();
}

} // namespace model
