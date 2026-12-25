// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "PegasusImportProvider.h"

#include "Log.h"
#include "PegasusImport.h"
#include "providers/SearchContext.h"
#include "utils/PathTools.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSaveFile>
#include <QCryptographicHash>
#include <QFileInfo>

#include "Paths.h"


namespace {
const QLatin1String SRC_NAME("metadata.pegasus.txt");
const QLatin1String DST_NAME("metadata.ponia.txt");

// The folders the metadata provider reads: each game folder and the folders one level below it
QStringList candidate_dirs(const QStringList& gamedirs)
{
    QStringList out;
    for (const QString& dir_path : gamedirs) {
        out << dir_path;
        QDirIterator sub_it(dir_path, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::FollowSymlinks);
        while (sub_it.hasNext())
            out << sub_it.next();
    }
    out.removeDuplicates();
    return out;
}
} // namespace


namespace providers {
namespace pegasus_import {

PegasusImportProvider::PegasusImportProvider(QObject* parent)
    : Provider(QLatin1String("pegasus_import"), QStringLiteral("Pegasus Import"), PROVIDER_FLAG_HIDE_PROGRESS, parent)
{}

void PegasusImportProvider::prepare(SearchContext& sctx)
{
    int converted = 0;
    for (const QString& dir_path : candidate_dirs(sctx.root_game_dirs())) {
        const QDir dir(dir_path);
        if (!dir.exists(SRC_NAME))
            continue;
        // A file converted before the declared core was kept: convert it again (below), but only when that adds a core, and keep the
        // old file next to it in case someone had edited it
        bool refresh = false;
        if (dir.exists(DST_NAME)) {
            QFile old(dir.filePath(DST_NAME));
            if (!old.open(QIODevice::ReadOnly) || !::pegasus_import::is_outdated_conversion(QString::fromUtf8(old.readAll())))
                continue;
            refresh = true;
        }

        const QString src_path = dir.filePath(SRC_NAME);
        QFile src(src_path);
        if (!src.open(QIODevice::ReadOnly)) {
            Log::warning(display_name(), LOGMSG("Cannot read `%1`").arg(::pretty_path(src_path)));
            continue;
        }
        QStringList warnings;
        const QString content = ::pegasus_import::convert_if_foreign(QString::fromUtf8(src.readAll()), &warnings, dir.dirName());
        src.close();
        if (content.isEmpty())   // plain Pegasus metadata: read as it is
            continue;

        const QString dst_path = dir.filePath(DST_NAME);
        if (refresh) {
            if (!content.contains(QLatin1String("\nx-core:")))
                continue;   // no launch names a core: the old conversion is as good as a new one
            const QString backup = dst_path + QStringLiteral(".bak");
            QFile::remove(backup);
            if (!QFile::copy(dst_path, backup)) {
                Log::warning(display_name(), LOGMSG("Cannot keep a copy of `%1`, it is not converted again").arg(::pretty_path(dst_path)));
                continue;
            }
            Log::info(display_name(), LOGMSG("`%1` was converted by an older version; converting again (the old file is kept as `%2`)")
                .arg(::pretty_path(dst_path), ::pretty_path(backup)));
        }
        QSaveFile dst(dst_path);
        const QByteArray bytes = content.toUtf8();
        if (!dst.open(QIODevice::WriteOnly) || dst.write(bytes) != bytes.size() || !dst.commit()) {
            // The folder is read-only for the app (a removable card on Android): keep the converted copy in the app's
            // own folder instead; the metadata reader uses it for this folder, with paths relative to the folder
            const QString clean_dir = QDir::cleanPath(dir.absolutePath());
            const QString name = QString::fromLatin1(QCryptographicHash::hash(clean_dir.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
            const QString copy_path = paths::writableConfigDir() + QStringLiteral("/imported/") + name + QStringLiteral(".metadata.ponia.txt");
            QDir().mkpath(QFileInfo(copy_path).absolutePath());
            QSaveFile copy(copy_path);
            const QByteArray marked = QByteArray("# source-dir: ") + clean_dir.toUtf8() + '\n' + bytes;
            if (!copy.open(QIODevice::WriteOnly) || copy.write(marked) != marked.size() || !copy.commit()) {
                Log::warning(display_name(), LOGMSG("Cannot write `%1`; the original metadata is used instead")
                    .arg(::pretty_path(dst_path)));
                continue;
            }
            ++converted;
            Log::info(display_name(), LOGMSG("Converted `%1` into the app folder (%2 values not understood, kept as they were)")
                .arg(::pretty_path(src_path)).arg(warnings.size()));
            continue;
        }
        ++converted;
        Log::info(display_name(), LOGMSG("Converted `%1` (%2 values not understood, kept as they were)")
            .arg(::pretty_path(src_path)).arg(warnings.size()));
    }
    if (converted > 0)
        Log::info(display_name(), LOGMSG("%1 folders converted").arg(converted));
}

} // namespace pegasus_import
} // namespace providers
