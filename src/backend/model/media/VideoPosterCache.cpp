// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#include "VideoPosterCache.h"

#include "Log.h"
#include "Paths.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringBuilder>
#include <QUrl>
#include <algorithm>
#include <utility>


namespace {
constexpr int POSTER_WIDTH = 320;
constexpr qint64 CACHE_LIMIT_BYTES = 32LL * 1024 * 1024;
const QLatin1String SUBDIR("videoposters");
const QLatin1String SUFFIX(".jpg");

QString local_path(const QString& path)
{
    const QUrl url(path);
    return url.isLocalFile() ? url.toLocalFile() : path;
}

// A still that is only one flat colour is a failed capture (a black or white frame), not a picture of the game
bool is_blank(const QImage& image)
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
    return max_lum - min_lum < 8;
}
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

QString VideoPosterCache::posterSource(const QString& video_path) const
{
    const QString key = keyFor(video_path);
    if (key.isEmpty())
        return {};

    const QFileInfo file(cacheDir() % QLatin1Char('/') % key % SUFFIX);
    if (!file.exists() || file.size() == 0)
        return {};

    return QStringLiteral("image://videoposters/") % key;
}

void VideoPosterCache::savePoster(const QString& video_path, const QImage& image)
{
    if (image.isNull())
        return;

    const QString key = keyFor(video_path);
    if (key.isEmpty() || m_saved.contains(key))
        return;

    m_saved.insert(key);
    store(key, image);
}

void VideoPosterCache::store(const QString& key, const QImage& image)
{
    if (is_blank(image))
        return;

    QImage poster = image;
    if (poster.width() > POSTER_WIDTH)
        poster = poster.scaledToWidth(POSTER_WIDTH, Qt::SmoothTransformation);

    QDir dir(cacheDir());
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        Log::warning(LOGMSG("Video posters: cannot create the cache directory"));
        return;
    }

    if (!poster.save(dir.filePath(key % SUFFIX), "JPG", 82)) {
        Log::warning(LOGMSG("Video posters: cannot write a still"));
        return;
    }

    trimToLimit();
}

void VideoPosterCache::trimToLimit()
{
    QDir dir(cacheDir());
    if (!dir.exists())
        return;

    const QString filter = QStringLiteral("*") % SUFFIX;
    QFileInfoList files = dir.entryInfoList({ filter }, QDir::Files);
    if (files.isEmpty())
        return;

    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });

    qint64 total = 0;
    for (const QFileInfo& file : std::as_const(files))
        total += file.size();

    // Oldest first: drop whole files until the rest fits in the limit
    for (const QFileInfo& file : std::as_const(files)) {
        if (total <= CACHE_LIMIT_BYTES)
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
