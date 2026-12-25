// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "EmuelecImportProvider.h"

#include "EmuelecImport.h"
#include "Log.h"
#include "Paths.h"
#include "providers/SearchContext.h"
#include "providers/pegasus_import/PegasusImport.h"
#include "utils/PathTools.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/declaration.h>
#endif

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QSet>

#include <mutex>


#ifdef PONIA_HAS_IDENT_EMUELEC
// The resource lives in a static library: without a reference to it the linker leaves it out. Q_INIT_RESOURCE cannot be used inside a
// namespace, hence this function at file level.
static void init_ident_resources()
{
    Q_INIT_RESOURCE(poniaident_index);
}
#endif


namespace {
const QLatin1String GAMELIST("gamelist.xml");
const QLatin1String PEGASUS_NAME("metadata.pegasus.txt");
const QLatin1String DST_NAME("metadata.ponia.txt");

// Folders of an EmuELEC drive that are never a system (PoniaMDM converters/emuelec.py SKIP_DIRS)
bool is_infrastructure(const QString& folder)
{
    static const QSet<QString> names {
        "bios", "bezels", "downloads", "savestates", "screenshots", "splash", "bgm",
        "system volume information", "$recycle.bin",
    };
    return folder.startsWith(QLatin1Char('.')) || names.contains(folder.toLower());
}

// A file this program or PoniaMDM wrote: both start with the same header line
bool is_ours(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QString first = QString::fromUtf8(file.readLine());
    if (first.startsWith(QChar(0xFEFF)))
        first.remove(0, 1);
    if (first.startsWith(QLatin1String("# source-dir: ")))
        first = QString::fromUtf8(file.readLine());
    return first.trimmed() == ::pegasus_import::HEADER;
}

// Where the converted copy goes when the folder cannot be written to (the same place and naming as Pegasus Import)
QString imported_copy_path(const QString& clean_dir)
{
    const QString name = QString::fromLatin1(QCryptographicHash::hash(clean_dir.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    return paths::writableConfigDir() + QStringLiteral("/imported/") + name + QStringLiteral(".metadata.ponia.txt");
}

// The system folders of a game folder: the folder itself when it holds a gamelist (a single system was added), and the folders one
// level below it. Empty when none of them has a gamelist: then it is no EmuELEC drive and nothing is converted.
QStringList system_dirs_of(const QString& root)
{
    QStringList out;
    bool any_gamelist = false;
    const QDir dir(root);
    if (dir.exists(GAMELIST)) {
        out << QDir::cleanPath(dir.absolutePath());
        any_gamelist = true;
    }
    for (const QFileInfo& sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (is_infrastructure(sub.fileName()))
            continue;
        out << QDir::cleanPath(sub.absoluteFilePath());
        any_gamelist = any_gamelist || QFileInfo::exists(sub.absoluteFilePath() + QLatin1Char('/') + GAMELIST);
    }
    return any_gamelist ? out : QStringList();
}

#ifdef PONIA_WITH_IDENT
// The EmuELEC system definitions of every release (PoniaIdent), built into the program
const poniaident::EmuelecTable* emuelec_table()
{
    static poniaident::EmuelecTable table;
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef PONIA_HAS_IDENT_EMUELEC
        init_ident_resources();
        QFile file(QStringLiteral(":/poniaident/emuelec_systems.tsv"));
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = file.readAll();
            table.load_text(std::string(bytes.constData(), std::size_t(bytes.size())));
        }
#endif
    });
    return table.empty() ? nullptr : &table;
}
#endif

// The default core of each system folder (lower-case name -> core), as the EmuELEC release the folder names point at defines it
// (PoniaIdent L0). Only an answer that is "medium" or better and names one core counts; a tie between releases or a definition that
// starts a standalone emulator gives none, and the platform index decides at launch.
QHash<QString, QString> system_cores(const QStringList& system_dirs)
{
    QHash<QString, QString> out;
#ifdef PONIA_WITH_IDENT
    const poniaident::EmuelecTable* table = emuelec_table();
    if (!table)
        return out;
    std::vector<std::string> names;
    for (const QString& path : system_dirs)
        names.push_back(QFileInfo(path).fileName().toStdString());
    const poniaident::EmuelecResult result = poniaident::rank_emuelec(names, *table);
    if (result.confidence != "medium" && result.confidence != "high")
        return out;
    for (const poniaident::Declaration& d : result.declarations) {
        if (d.game.empty() && !d.core.empty() && !d.ambiguous)
            out.insert(QString::fromStdString(d.system), QString::fromStdString(d.core));
    }
#else
    Q_UNUSED(system_dirs);
#endif
    return out;
}

QDateTime newest_change(const QString& dir_path)
{
    const QFileInfo dir(dir_path);
    const QFileInfo gamelist(dir_path + QLatin1Char('/') + GAMELIST);
    QDateTime t = dir.lastModified();
    if (gamelist.exists() && gamelist.lastModified() > t)
        t = gamelist.lastModified();
    return t;
}
} // namespace


namespace providers {
namespace emuelec_import {

EmuelecImportProvider::EmuelecImportProvider(QObject* parent)
    : Provider(QLatin1String("emuelec_import"), QStringLiteral("EmuELEC Import"), PROVIDER_FLAG_HIDE_PROGRESS, parent)
{}

void EmuelecImportProvider::prepare(SearchContext& sctx)
{
    int converted = 0;
    QSet<QString> done;
    for (const QString& root : sctx.root_game_dirs()) {
        const QStringList dirs = system_dirs_of(root);
        if (dirs.isEmpty())
            continue;
        const QHash<QString, QString> cores = system_cores(dirs);

        for (const QString& dir_path : dirs) {
            if (done.contains(dir_path))
                continue;
            done.insert(dir_path);
            const QDir dir(dir_path);
            if (dir.exists(PEGASUS_NAME))
                continue;   // Pegasus Import's job
            const QString dst_path = dir.filePath(DST_NAME);
            const QString copy_path = imported_copy_path(dir_path);
            const bool own_file = dir.exists(DST_NAME);
            if (own_file && !is_ours(dst_path))
                continue;   // written by hand or by another tool: never overwritten

            // Converted before and nothing changed since: the file stays as it is
            const QFileInfo previous(own_file ? dst_path : copy_path);
            if (previous.exists() && previous.lastModified() >= newest_change(dir_path))
                continue;

            QString gamelist;
            if (dir.exists(GAMELIST)) {
                QFile file(dir.filePath(GAMELIST));
                if (!file.open(QIODevice::ReadOnly)) {
                    Log::warning(display_name(), LOGMSG("Cannot read `%1`").arg(::pretty_path(file.fileName())));
                    continue;
                }
                gamelist = QString::fromUtf8(file.readAll());
            }
            QStringList warnings;
            const QString content = ::emuelec_import::convert_system(dir_path, gamelist,
                cores.value(QFileInfo(dir_path).fileName().toLower()), &warnings);
            for (const QString& w : warnings)
                Log::warning(display_name(), w);
            if (content.isEmpty())
                continue;

            const QByteArray bytes = content.toUtf8();
            QSaveFile dst(dst_path);
            if (dst.open(QIODevice::WriteOnly) && dst.write(bytes) == bytes.size() && dst.commit()) {
                ++converted;
                Log::info(display_name(), LOGMSG("Converted `%1`").arg(::pretty_path(dir_path)));
                continue;
            }
            // The folder is read-only for the app (a removable card on Android): keep the converted copy in the app's own folder;
            // the metadata reader uses it for this folder, with paths relative to the folder
            QDir().mkpath(QFileInfo(copy_path).absolutePath());
            QSaveFile copy(copy_path);
            const QByteArray marked = QByteArray("# source-dir: ") + dir_path.toUtf8() + '\n' + bytes;
            if (!copy.open(QIODevice::WriteOnly) || copy.write(marked) != marked.size() || !copy.commit()) {
                Log::warning(display_name(), LOGMSG("Cannot write the converted metadata of `%1`").arg(::pretty_path(dir_path)));
                continue;
            }
            ++converted;
            Log::info(display_name(), LOGMSG("Converted `%1` into the app folder").arg(::pretty_path(dir_path)));
        }
    }
    if (converted > 0)
        Log::info(display_name(), LOGMSG("%1 system folders converted").arg(converted));
}

} // namespace emuelec_import
} // namespace providers
