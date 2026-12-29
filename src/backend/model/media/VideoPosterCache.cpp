// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "VideoPosterCache.h"

#include "Paths.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStringBuilder>
#include <QUrl>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <utility>

#ifdef Q_OS_ANDROID
#include <sys/resource.h>
#include <sys/types.h>
#include <unistd.h>

#include "platform/AndroidHelpers.h"
#else
#include "StillGrabber.h"
#endif


namespace {
constexpr int POSTER_WIDTH = 320;
constexpr qint64 CACHE_LIMIT_BYTES = 32LL * 1024 * 1024;
// What one still is expected to take; with more games than the base limit was sized for the limit grows by this much
// per game, up to the hard cap below
constexpr qint64 POSTER_BYTES_ALLOWED = 24LL * 1024;
constexpr qint64 CACHE_LIMIT_MAX_BYTES = 96LL * 1024 * 1024;
const QLatin1String SUBDIR("videoposters");
const QLatin1String SUFFIX(".jpg");

QString local_path(const QString& path)
{
    const QUrl url(path);
    return url.isLocalFile() ? url.toLocalFile() : path;
}

// The luma range of a still, measured on a thumbnail: a frame of one flat colour (a black or a white one) has none
std::pair<int, int> luma_range(const QImage& image)
{
    const QImage small = image.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    int min_lum = 255;
    int max_lum = 0;
    for (int y = 0; y < small.height(); ++y) {
        for (int x = 0; x < small.width(); ++x) {
            const QColor c = small.pixelColor(x, y);
            const int lum = (c.red() * 299 + c.green() * 587 + c.blue() * 114) / 1000;
            min_lum = std::min(min_lum, lum);
            max_lum = std::max(max_lum, lum);
        }
    }
    return { min_lum, max_lum };
}

} // namespace


namespace model {

// A still worth keeping: not one flat colour, and not the black a clip may open on (whose brightest pixel stays low
// even after the encoder's noise)
bool still_shows_picture(const QImage& image)
{
    if (image.isNull())
        return false;

    const auto [min_lum, max_lum] = luma_range(image);
    return max_lum - min_lum >= 8 && max_lum >= 32;
}

} // namespace model


namespace {

// ---- background prefetch (Android only) ----
// One frame of a video can be decoded on its own by the system retriever, without starting a player for it: that is
// quick enough to do for a whole game list in the background, so every game has its still from the first visit on.
#ifdef Q_OS_ANDROID
std::mutex g_queue_mutex;
QStringList g_queue;      // the order the stills are taken in
QSet<QString> g_queued;   // the same paths, for a queue that stays cheap to look into with thousands of games
bool g_worker_running = false;

// The whole list is queued at scan time, but nothing of it is taken before the frontend is on the screen: a still per
// game costs a lot of decoding, and the start of the app must not wait for it (a still is only needed from the first
// visit to a game on, and focusing a game still asks for its own still right away - see prefetchOne).
std::atomic<bool> g_bulk_allowed(false);

// Set while a game runs or the app is off the screen: the thread sleeps instead of decoding, and picks the queue up
// again when it is cleared (nothing is thrown away).
std::atomic<bool> g_paused(false);

void prefetch_loop()
{
    // Stills are background work: at the default priority the decoding competes with the emulator for the CPU.
    setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);

    // The frame is written by the Java side, which cannot create a directory, so the cache directory has to be there
    // before the first still is taken; a cache that was cleared once would otherwise stay empty for good.
    if (!QDir(model::VideoPosterCache::cacheDir()).mkpath(QLatin1String(".")))
        return;

    for (;;) {
        while (g_paused.load())
            std::this_thread::sleep_for(std::chrono::milliseconds(200));

        QString path;
        {
            std::lock_guard<std::mutex> lock(g_queue_mutex);
            if (g_queue.isEmpty()) {
                g_worker_running = false;
                break;
            }
            path = g_queue.takeFirst();
            g_queued.remove(path);
        }

        const QString key = model::VideoPosterCache::keyFor(path);
        if (key.isEmpty())
            continue;

        const QString target = model::VideoPosterCache::cacheDir() % QLatin1Char('/') % key % SUFFIX;
        if (QFileInfo::exists(target))
            continue;

        // A clip that showed no picture anywhere in the parts that were tried is not tried again for a month: some
        // clips (a few of the Atari ones) never show anything, and decoding twenty frames of them at every start is
        // exactly what makes the start slow.
        const QString none_marker = target % QLatin1String(".none");
        const QFileInfo marker_info(none_marker);
        if (marker_info.exists() && marker_info.lastModified().daysTo(QDateTime::currentDateTime()) < 30)
            continue;
        QFile::remove(none_marker);

        // Clips often open on black, or fade in from it, and a still taken during that fade is a grey smear instead of
        // the game. The clip is walked into in half-second steps and the first moment that shows a picture is taken; if
        // the moment half a second later shows one too, that one is taken instead (the first can be the very end of the
        // fade). Key frames are enough to find the spot, the frame itself is only decoded once it is known.
        const QString part = target % QLatin1String(".part");
        const QString src = local_path(path);
        const auto grab = [&](qint64 at, bool exact) {
            return android::grab_video_still(src, part, POSTER_WIDTH, at, exact).isEmpty();
        };
        const auto shows_picture_now = [&] { return model::still_shows_picture(QImage(part)); };

        qint64 found_us = -1;
        for (qint64 at = 0; at <= 6000000 && found_us < 0; at += 500000) {
            if (grab(at, false) && shows_picture_now())
                found_us = at;
        }
        // Nothing in the opening seconds: a long title sequence, so the later moments are tried as well
        for (const qint64 at : { qint64(10000000), qint64(15000000), qint64(20000000) }) {
            if (found_us >= 0)
                break;
            if (grab(at, false) && shows_picture_now())
                found_us = at;
        }

        if (found_us >= 0) {
            if (grab(found_us + 500000, true) && shows_picture_now()) {
                // part holds the frame half a second in, where a fade is over
            } else if (!grab(found_us, true) || !shows_picture_now()) {
                grab(found_us, false);   // last resort: the key frame that was found
            }
            if (QFileInfo::exists(part))
                QFile::rename(part, target);
        }
        QFile::remove(part);

        // Nothing anywhere: leave a marker so that this clip is skipped for a while (see above)
        if (!QFileInfo::exists(target)) {
            QFile marker(none_marker);
            marker.open(QIODevice::WriteOnly);
        }

        // One still at a time, and never at full speed: the frontend stays usable while the rest is collected
        std::this_thread::sleep_for(std::chrono::milliseconds(120));

        if (!g_bulk_allowed) {
            // The rest waits until the frontend is up (allow_prefetch); this item was asked for by name
            std::lock_guard<std::mutex> lock(g_queue_mutex);
            g_worker_running = false;
            break;
        }
    }

    model::VideoPosterCache::trimToLimit();
}
#endif
} // namespace


namespace model {

VideoPosterCache::VideoPosterCache(QObject* parent)
    : QObject(parent)
{
    trimToLimit();
}

QString VideoPosterCache::cacheDir()
{
    return paths::writableCacheDir() % QLatin1Char('/') % SUBDIR;
}

QString VideoPosterCache::keyFor(const QString& video_path)
{
    const QFileInfo info(local_path(video_path));
    if (!info.exists())
        return {};

    const QString ident = info.absoluteFilePath()
                          % QLatin1Char('|') % QString::number(info.size())
                          % QLatin1Char('|') % QString::number(info.lastModified().toMSecsSinceEpoch());
    return QString::fromLatin1(QCryptographicHash::hash(ident.toUtf8(), QCryptographicHash::Sha1).toHex());
}

static bool playable(const QString& video_url);

QString VideoPosterCache::posterSource(const QString& video_path) const
{
    const QString key = keyFor(video_path);
    if (key.isEmpty() || !playable(video_path))   // a still taken from a video that draws broken is broken as well
        return {};

    const QFileInfo file(cacheDir() % QLatin1Char('/') % key % SUFFIX);
    if (!file.exists() || file.size() == 0)
        return {};

    return QStringLiteral("image://videoposters/") % key;
}

void VideoPosterCache::prefetch(const QStringList& video_paths)
{
#ifdef Q_OS_ANDROID
    bool start = false;
    {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        for (const QString& path : video_paths) {
            if (!path.isEmpty() && !g_queued.contains(path)) {
                g_queue.append(path);
                g_queued.insert(path);
            }
        }
        // Not before the frontend is up (allow_prefetch): the start of the app comes first
        if (g_bulk_allowed && !g_worker_running && !g_queue.isEmpty()) {
            g_worker_running = true;
            start = true;
        }
    }
    if (start)
        std::thread(prefetch_loop).detach();
#else
    QStringList usable;
    for (const QString& p : video_paths)
        if (playable(p))
            usable.append(p);
    StillGrabber::instance().enqueue(usable);
#endif
}

void VideoPosterCache::allow_prefetch()
{
#ifdef Q_OS_ANDROID
    g_bulk_allowed = true;

    bool start = false;
    {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        if (!g_worker_running && !g_queue.isEmpty()) {
            g_worker_running = true;
            start = true;
        }
    }
    if (start)
        std::thread(prefetch_loop).detach();
#else
    StillGrabber::instance().setAllowed(true);
#endif
}

static bool playable_uncached(const QString& video_url)
{
#if defined(__arm__) && defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    QString path = video_url;
    if (path.startsWith(QLatin1String("file://"))) {
        path = QUrl::fromPercentEncoding(path.mid(7).toUtf8());
        if (path.size() > 2 && path[0] == QLatin1Char('/') && path[2] == QLatin1Char(':'))   // file:///C:/...
            path.remove(0, 1);
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return true;
    // The sample description sits in the movie header, at the start or at the end of the file
    const qint64 chunk = 512 * 1024;
    for (int part = 0; part < 2; ++part) {
        if (part == 1) {
            if (f.size() <= chunk)
                break;
            f.seek(f.size() - chunk);
        }
        const QByteArray d = f.read(chunk);
        for (int i = d.indexOf("avc1"); i >= 0; i = d.indexOf("avc1", i + 4)) {
            if (i + 32 > d.size())
                break;
            const auto* p = reinterpret_cast<const uchar*>(d.constData()) + i + 28;
            const int w = (p[0] << 8) | p[1];
            const int h = (p[2] << 8) | p[3];
            if (w > 16 && w < 4096 && h > 16 && h < 4096) {
                // A picture wider than square pixels make it (pixel aspect ratio above 1) is rescaled by the player and comes out broken
                const int pa = d.indexOf("pasp", i);
                if (pa > 0 && pa < i + 400 && pa + 12 <= d.size()) {
                    const auto* q = reinterpret_cast<const uchar*>(d.constData()) + pa + 4;
                    const quint32 hs = (quint32(q[0]) << 24) | (quint32(q[1]) << 16) | (quint32(q[2]) << 8) | q[3];
                    const quint32 vs = (quint32(q[4]) << 24) | (quint32(q[5]) << 16) | (quint32(q[6]) << 8) | q[7];
                    if (hs > vs && vs > 0)
                        return false;
                }
                return (w % 32) == 0;
            }
        }
    }
#else
    Q_UNUSED(video_url)
#endif
    return true;
}

static bool playable(const QString& video_url)
{
    static std::mutex m;
    static QHash<QString, bool> known;
    {
        std::lock_guard<std::mutex> lock(m);
        const auto it = known.constFind(video_url);
        if (it != known.constEnd())
            return it.value();
    }
    const bool ok = playable_uncached(video_url);
    std::lock_guard<std::mutex> lock(m);
    known.insert(video_url, ok);
    return ok;
}

bool VideoPosterCache::videoPlayable(const QString& video_url) const
{
    return playable(video_url);
}

void VideoPosterCache::prefetchOne(const QString& video_path)
{
#ifdef Q_OS_ANDROID
    if (video_path.isEmpty() || !posterSource(video_path).isEmpty())
        return;

    bool start = false;
    {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queue.removeAll(video_path);
        g_queue.prepend(video_path);
        g_queued.insert(video_path);
        if (!g_worker_running) {
            g_worker_running = true;
            start = true;
        }
    }
    if (start)
        std::thread(prefetch_loop).detach();
#else
    if (!video_path.isEmpty() && playable(video_path) && posterSource(video_path).isEmpty())
        StillGrabber::instance().enqueueFirst(video_path);
#endif
}

void VideoPosterCache::pause_prefetch(const bool paused)
{
#ifdef Q_OS_ANDROID
    // Only the flag is set: a sleeping thread costs nothing, and the loop picks the queue up again when it is cleared
    g_paused = paused;
#else
    StillGrabber::instance().setPaused(paused);
#endif
}

void VideoPosterCache::setPreviewPlaying(const bool playing)
{
#ifdef Q_OS_ANDROID
    Q_UNUSED(playing)
#else
    StillGrabber::instance().setPreviewPlaying(playing);
#endif
}

void VideoPosterCache::trimToLimit()
{
    QDir dir(cacheDir());
    if (!dir.mkpath(QLatin1String(".")))
        return;

    const QString filter = QStringLiteral("*") % SUFFIX;

    // The `.none` marks (clips that showed no picture) only mean something for a month (see the prefetch loop);
    // older ones are garbage, and they are never counted with the stills, so they would just stay.
    const QDateTime marker_limit = QDateTime::currentDateTime().addDays(-30);
    for (const QFileInfo& marker : dir.entryInfoList({ filter % QStringLiteral(".none") }, QDir::Files)) {
        if (marker.lastModified() < marker_limit)
            QFile::remove(marker.absoluteFilePath());
    }

    QFileInfoList files = dir.entryInfoList({ filter }, QDir::Files);
    if (files.isEmpty())
        return;

    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });

    qint64 total = 0;
    for (const QFileInfo& file : std::as_const(files))
        total += file.size();

    // A fixed limit would start throwing stills away again and again once there are more games than it was sized
    // for (each of them is decoded again at every start), so it grows with the cache: about one still per game.
    const qint64 limit = std::clamp<qint64>(
        qint64(files.size()) * qint64(POSTER_BYTES_ALLOWED), CACHE_LIMIT_BYTES, CACHE_LIMIT_MAX_BYTES);

    // Oldest first: drop whole files until the rest fits in the limit
    for (const QFileInfo& file : std::as_const(files)) {
        if (total <= limit)
            break;
        total -= file.size();
        QFile::remove(file.absoluteFilePath());
    }
}


VideoPosterProvider::VideoPosterProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{}

QImage VideoPosterProvider::requestImage(const QString& id, QSize* size, const QSize& requested_size)
{
    QImage image;
    image.load(VideoPosterCache::cacheDir() % QLatin1Char('/') % id % SUFFIX, "JPG");

    if (size)
        *size = image.size();

    if (!image.isNull() && requested_size.isValid())
        image = image.scaled(requested_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    return image;
}

} // namespace model
