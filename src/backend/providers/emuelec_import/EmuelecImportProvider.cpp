// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "EmuelecImportProvider.h"

#include "EmuelecImport.h"
#include "Log.h"
#include "Paths.h"
#include "ponia_version.h"
#include "providers/SearchContext.h"
#include "providers/pegasus_import/PegasusImport.h"
#include "utils/PathTools.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/declaration.h>
#include <poniaident/layout.h>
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

// Folders of a drive that are never a system: PoniaIdent's folder classes (bios, bezels, bgm, downloads, savestates...), plus hidden
// folders and the ones a file system keeps for itself
bool is_infrastructure(const QString& folder)
{
    if (folder.startsWith(QLatin1Char('.')))
        return true;
    static const QSet<QString> file_system { QStringLiteral("system volume information"), QStringLiteral("$recycle.bin") };
    if (file_system.contains(folder.toLower()))
        return true;
#ifdef PONIA_WITH_IDENT
    return poniaident::classify_folder(folder.toStdString()).kind == poniaident::FolderKind::infrastructure;
#else
    static const QSet<QString> names { QStringLiteral("bios"), QStringLiteral("bezels"), QStringLiteral("bgm"),
        QStringLiteral("downloads"), QStringLiteral("savestates"), QStringLiteral("screenshots"), QStringLiteral("splash") };
    return names.contains(folder.toLower());
#endif
}

// The first bytes of a file (its header lines), empty when it cannot be read
QString head_of(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(512)) : QString();
}

// The text of a file, empty when it cannot be read
QString read_text(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// Where the converted copy goes when the folder cannot be written to (the same place and naming as Pegasus Import)
QString imported_copy_path(const QString& clean_dir)
{
    const QString name = QString::fromLatin1(QCryptographicHash::hash(clean_dir.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    return paths::writableConfigDir() + QStringLiteral("/imported/") + name + QStringLiteral(".metadata.ponia.txt");
}

// The system folders of a game folder, when PoniaIdent's detect_layout takes it for an EmuELEC drive: the folder itself when it
// holds a gamelist (a single system was added), otherwise the folders one level below it. Empty for any other layout.
QStringList system_dirs_of(const QString& root)
{
    QStringList out;
    const QDir dir(root);
#ifdef PONIA_WITH_IDENT
    if (poniaident::detect_layout(QDir::cleanPath(dir.absolutePath()).toUtf8().toStdString()) != poniaident::Layout::emuelec)
        return out;
#else
    if (!dir.exists(GAMELIST))
        return out;
#endif
    if (dir.exists(GAMELIST)) {
        out << QDir::cleanPath(dir.absolutePath());
        return out;
    }
    for (const QFileInfo& sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (!is_infrastructure(sub.fileName()))
            out << QDir::cleanPath(sub.absoluteFilePath());
    }
    return out;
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

// What the drive declares (PoniaIdent L0, declare_emuelec), by lower-case system folder name
struct Declared {
    // "<core> <source>": the default the EmuELEC release the folder names point at gives the system. The source is "emuelec@<tag>"
    // when one release fits best, "emuelec-folder" when several tie and agree on the core (PoniaIdent METADATA.md). A definition with
    // no single core (it starts a standalone emulator first) gives none: the platform index decides at launch.
    QHash<QString, QString> defaults;
    // A game's own <core> in the gamelist, by the game's path relative to its system folder
    QHash<QString, QHash<QString, QString>> games;
};

// `drive`: the folder that holds the system folders (the one above a single system folder that was added)
Declared declared_by(const QString& drive)
{
    Declared out;
#ifdef PONIA_WITH_IDENT
    const poniaident::EmuelecTable* table = emuelec_table();
    if (!table)
        return out;
    poniaident::EmuelecResult result;
    std::string error;
    if (!poniaident::declare_emuelec(drive.toUtf8().toStdString(), *table, result, error)) {
        Log::warning(QStringLiteral("EmuELEC Import"), QString::fromStdString(error));
        return out;
    }
    for (const std::string& problem : result.problems)
        Log::warning(QStringLiteral("EmuELEC Import"), QString::fromStdString(problem));
    const QString source = result.tied_tags.size() > 1
        ? QStringLiteral("emuelec-folder")
        : QStringLiteral("emuelec@") + QString::fromStdString(result.version_tag);
    for (const poniaident::Declaration& d : result.declarations) {
        const QString system = QString::fromStdString(d.system);
        if (d.core.empty() || d.ambiguous)
            continue;
        if (d.game.empty()) {
            if (!result.version_tag.empty())
                out.defaults.insert(system, QString::fromStdString(d.core) + QLatin1Char(' ') + source);
            continue;
        }
        // "<system folder>/<path in it>", relative to the drive
        const QString game = QString::fromUtf8(d.game.c_str());
        const int slash = game.indexOf(QLatin1Char('/'));
        if (slash > 0)
            out.games[system].insert(game.mid(slash + 1), QString::fromStdString(d.core));
    }
#else
    Q_UNUSED(drive);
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
    // The second header line of what this provider writes (PoniaIdent METADATA.md)
    // The revision after the mode is raised whenever what this provider writes changes, so a file written by an earlier revision is
    // converted again even when the folder itself has not changed
    static const QString generator = QStringLiteral("PoniaEmu " PONIA_VERSION " emuelec-import r2");
    int converted = 0;
    QSet<QString> done;
    for (const QString& root : sctx.root_game_dirs()) {
        const QStringList dirs = system_dirs_of(root);
        if (dirs.isEmpty())
            continue;
        // What the drive declares reads every gamelist, so it is done only once a folder really needs converting
        const bool single_system = dirs.size() == 1 && dirs.first() == QDir::cleanPath(QDir(root).absolutePath());
        const QString drive = single_system ? QFileInfo(dirs.first()).absolutePath() : QDir::cleanPath(QDir(root).absolutePath());
        bool have_declared = false;
        Declared declared;

        for (const QString& dir_path : dirs) {
            if (done.contains(dir_path))
                continue;
            done.insert(dir_path);
            const QDir dir(dir_path);
            if (dir.exists(PEGASUS_NAME))
                continue;   // Pegasus Import's job
            const QString dst_path = dir.filePath(DST_NAME);
            const QString copy_path = imported_copy_path(dir_path);
            // Only a file this program wrote is written again (PoniaIdent METADATA.md); one written by another program, by hand or
            // before the generator line existed is left as it is
            const bool own_file = dir.exists(DST_NAME);
            const QString old_text = own_file ? read_text(dst_path) : QString();
            if (own_file && !::pegasus_import::may_rewrite(old_text))
                continue;

            // Converted before by this revision and nothing changed since: the file stays as it is
            const QFileInfo last_written(own_file ? dst_path : copy_path);
            if (last_written.exists() && last_written.lastModified() >= newest_change(dir_path)
                && head_of(last_written.absoluteFilePath()).contains(generator))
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
            if (!have_declared) {
                declared = declared_by(drive);
                have_declared = true;
            }
            QStringList warnings;
            QStringList notes;
            const QString converted_text = ::emuelec_import::convert_system(dir_path, gamelist,
                declared.defaults.value(QFileInfo(dir_path).fileName().toLower()),
                declared.games.value(QFileInfo(dir_path).fileName().toLower()), &warnings, &notes);
            for (const QString& w : warnings)
                Log::warning(display_name(), w);
            for (const QString& n : notes)
                Log::info(display_name(), n);
            if (converted_text.isEmpty())
                continue;
            QString content = ::pegasus_import::with_generator(converted_text, generator);

            // Runs and a confirmed core that another program added to the earlier conversion are kept (METADATA.md)
            const QString mark = QStringLiteral("# source-dir: ") + dir_path + QLatin1Char('\n');
            QString previous = old_text;
            if (!own_file) {
                previous = read_text(copy_path);
                if (previous.startsWith(mark))
                    previous.remove(0, mark.size());
            }
            if (!previous.isEmpty()) {
                content = ::pegasus_import::carry_over(previous, content, !::pegasus_import::generator_of(previous).isEmpty());
                if (content == previous)
                    continue;
            }

            const QByteArray bytes = content.toUtf8();
            QSaveFile dst(dst_path);
            if (dst.open(QIODevice::WriteOnly) && dst.write(bytes) == bytes.size() && dst.commit()) {
                ++converted;
                Log::info(display_name(), LOGMSG("Converted `%1`").arg(::pretty_path(dir_path)));
                continue;
            }
            if (own_file) {
                Log::warning(display_name(), LOGMSG("Cannot write `%1`; the earlier conversion is used").arg(::pretty_path(dst_path)));
                continue;
            }
            // The folder is read-only for the app (a removable card on Android): keep the converted copy in the app's own folder;
            // the metadata reader uses it for this folder, with paths relative to the folder
            QDir().mkpath(QFileInfo(copy_path).absolutePath());
            QSaveFile copy(copy_path);
            const QByteArray marked = mark.toUtf8() + bytes;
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
