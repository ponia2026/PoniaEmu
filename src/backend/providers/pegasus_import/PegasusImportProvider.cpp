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
#include "ponia_version.h"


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
    // The second header line of what this provider writes (PoniaIdent METADATA.md): this program rewrites only its own files
    static const QString generator = QStringLiteral("PoniaEmu " PONIA_VERSION " pegasus-import");
    int converted = 0;
    for (const QString& dir_path : candidate_dirs(sctx.root_game_dirs())) {
        const QDir dir(dir_path);
        if (!dir.exists(SRC_NAME))
            continue;

        // A metadata.ponia.txt next to it that another program (or a person) wrote is left as it is
        const QString dst_path = dir.filePath(DST_NAME);
        QString old_text;
        bool old_has_generator = false;
        bool old_import = false;
        if (dir.exists(DST_NAME)) {
            QFile old(dst_path);
            if (!old.open(QIODevice::ReadOnly))
                continue;
            old_text = QString::fromUtf8(old.readAll());
            const QString writer = ::pegasus_import::generator_of(old_text);
            old_has_generator = writer == QLatin1String("PoniaEmu");
            // A file an earlier version of this import wrote, before the generator line existed, is this program's too: it gets the line now
            old_import = !old_has_generator && ::pegasus_import::is_old_import(old_text);
            if (!old_has_generator && !old_import)
                continue;
        }

        const QString src_path = dir.filePath(SRC_NAME);
        QFile src(src_path);
        if (!src.open(QIODevice::ReadOnly)) {
            Log::warning(display_name(), LOGMSG("Cannot read `%1`").arg(::pretty_path(src_path)));
            continue;
        }
        QStringList warnings;
        const QString converted_text = ::pegasus_import::convert_if_foreign(QString::fromUtf8(src.readAll()), &warnings, dir.dirName());
        src.close();
        if (converted_text.isEmpty())   // plain Pegasus metadata: read as it is
            continue;
        QString content = ::pegasus_import::with_generator(converted_text, generator);

        // The copy in the app's own folder, used when the folder cannot be written to (a removable card on Android): only this
        // program writes there, so it is always this program's to rewrite
        const QString clean_dir = QDir::cleanPath(dir.absolutePath());
        const QString name = QString::fromLatin1(QCryptographicHash::hash(clean_dir.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
        const QString copy_path = paths::writableConfigDir() + QStringLiteral("/imported/") + name + QStringLiteral(".metadata.ponia.txt");
        const QString mark = QStringLiteral("# source-dir: ") + clean_dir + QLatin1Char('\n');
        QString copy_text;
        if (old_text.isEmpty()) {
            QFile copy(copy_path);
            if (copy.open(QIODevice::ReadOnly)) {
                copy_text = QString::fromUtf8(copy.readAll());
                if (copy_text.startsWith(mark))
                    copy_text.remove(0, mark.size());
            }
        }

        // Runs and a confirmed core that another program added are kept (METADATA.md); nothing to do when the result is the same
        const QString& previous = old_text.isEmpty() ? copy_text : old_text;
        if (!previous.isEmpty()) {
            const bool keep_core = old_has_generator || !::pegasus_import::generator_of(previous).isEmpty();
            content = ::pegasus_import::carry_over(previous, content, keep_core);
            if (content == previous)
                continue;
        }
        // An earlier conversion is kept next to the new one, in case someone had edited it
        if (old_import) {
            const QString backup = dst_path + QStringLiteral(".bak");
            QFile::remove(backup);
            if (!QFile::copy(dst_path, backup)) {
                Log::warning(display_name(), LOGMSG("Cannot keep a copy of `%1`, it is not converted again").arg(::pretty_path(dst_path)));
                continue;
            }
            Log::info(display_name(), LOGMSG("`%1` was converted by an older version; converting again (the old file is kept as `%2`)")
                .arg(::pretty_path(dst_path), ::pretty_path(backup)));
        }

        const QByteArray bytes = content.toUtf8();
        QSaveFile dst(dst_path);
        if (dst.open(QIODevice::WriteOnly) && dst.write(bytes) == bytes.size() && dst.commit()) {
            ++converted;
            Log::info(display_name(), LOGMSG("Converted `%1` (%2 values not understood, kept as they were)")
                .arg(::pretty_path(src_path)).arg(warnings.size()));
            continue;
        }
        if (!old_text.isEmpty()) {
            Log::warning(display_name(), LOGMSG("Cannot write `%1`; the earlier conversion is used").arg(::pretty_path(dst_path)));
            continue;
        }
        // The folder is read-only for the app: keep the converted copy in the app's own folder instead; the metadata reader uses it
        // for this folder, with paths relative to the folder
        QDir().mkpath(QFileInfo(copy_path).absolutePath());
        QSaveFile copy(copy_path);
        const QByteArray marked = mark.toUtf8() + bytes;
        if (!copy.open(QIODevice::WriteOnly) || copy.write(marked) != marked.size() || !copy.commit()) {
            Log::warning(display_name(), LOGMSG("Cannot write `%1`; the original metadata is used instead")
                .arg(::pretty_path(dst_path)));
            continue;
        }
        ++converted;
        Log::info(display_name(), LOGMSG("Converted `%1` into the app folder (%2 values not understood, kept as they were)")
            .arg(::pretty_path(src_path)).arg(warnings.size()));
    }
    if (converted > 0)
        Log::info(display_name(), LOGMSG("%1 folders converted").arg(converted));
}

} // namespace pegasus_import
} // namespace providers
