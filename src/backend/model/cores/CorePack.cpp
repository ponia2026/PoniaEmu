// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "CorePack.h"

#ifdef Q_OS_ANDROID
#include <QDebug>
#include "archive.h"
#include "ponia_version.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#endif


namespace corepack {

#ifdef Q_OS_ANDROID
namespace {
// Reading a known file of assets:/ works with Qt (only listing a folder there is unreliable); it is copied out because the 7z
// reader works on a file path.
bool copy_asset(const QString& asset, const QString& dest)
{
    QFile in(asset);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    QFile::remove(dest);
    QFile out(dest);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    QByteArray buffer(1 << 20, Qt::Uninitialized);
    for (;;) {
        const qint64 n = in.read(buffer.data(), buffer.size());
        if (n < 0) {
            out.close();
            QFile::remove(dest);
            return false;
        }
        if (n == 0)
            break;
        if (out.write(buffer.constData(), n) != n) {
            out.close();
            QFile::remove(dest);
            return false;
        }
    }
    return true;
}
} // namespace
#endif


bool unpack_bundled(const QString& cores_dir)
{
#ifdef Q_OS_ANDROID
    const QString stamp_path = cores_dir + QStringLiteral("/.pack-stamp");
    const QString stamp = QStringLiteral(PONIA_ASSET_STAMP);
    {
        QFile f(stamp_path);
        if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).trimmed() == stamp)
            return false;
    }

    QDir().mkpath(cores_dir);
    const QString tmp = QDir::cleanPath(cores_dir + QStringLiteral("/../packs")) + QStringLiteral("/Cores.7z");
    QDir().mkpath(QFileInfo(tmp).absolutePath());

    bool did = false;
    if (copy_asset(QStringLiteral("assets:/packs/Cores.7z"), tmp)) {
        std::string err;
        if (ponia::archive_extract_all(tmp.toStdString(), cores_dir.toStdString(), err, 1ull << 30)) {
            qInfo().noquote() << "The core pack of this build is unpacked into" << cores_dir;
            did = true;
        }
        else {
            qWarning().noquote() << "The core pack could not be unpacked (" << QString::fromStdString(err) << "); the cores are downloaded when a game needs one";
            QFile::remove(tmp);
            return false;   // no stamp: the next start tries again
        }
        QFile::remove(tmp);
    }
    // A build without a pack gets a stamp too, so the asset is not looked for at every start
    QFile f(stamp_path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(stamp.toUtf8());
    return did;
#else
    Q_UNUSED(cores_dir);
    return false;
#endif
}

} // namespace corepack
