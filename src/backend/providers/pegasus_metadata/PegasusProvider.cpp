// Pegasus Frontend
// Copyright (C) 2017-2020  Mátyás Mustoha
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.


#include "PegasusProvider.h"

#include "Log.h"
#include "Paths.h"
#include "providers/SearchContext.h"
#include "providers/pegasus_metadata/PegasusMetadata.h"
#include "providers/pegasus_metadata/PegasusFilter.h"
#include "utils/PathTools.h"
#include "utils/StdHelpers.h"

#include <QDirIterator>
#include <QFile>
#include <QHash>


namespace {
bool is_metadata_file(const QString& filename)
{
    // PoniaEmu: `metadata.ponia.txt` is an alias of `metadata.pegasus.txt`
    return filename == QLatin1String("metadata.pegasus.txt")
        || filename == QLatin1String("metadata.ponia.txt")
        || filename == QLatin1String("metadata.txt")
        || filename.endsWith(QLatin1String(".metadata.pegasus.txt"))
        || filename.endsWith(QLatin1String(".metadata.ponia.txt"))
        || filename.endsWith(QLatin1String(".metadata.txt"));
}

// Converted copies of foreign metadata for folders the app cannot write to (a removable card on Android). The first
// line of each names the folder it belongs to; see PegasusImportProvider.
const QString SOURCE_MARK = QStringLiteral("# source-dir: ");

QHash<QString, QString> find_imported_copies()
{
    QHash<QString, QString> result;   // folder -> converted file
    QDirIterator it(paths::writableConfigDir() + QLatin1String("/imported"), QDir::Files | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        it.next();
        QFile file(it.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString first = QString::fromUtf8(file.readLine()).trimmed();
        if (first.startsWith(SOURCE_MARK))
            result.insert(QDir::cleanPath(first.mid(SOURCE_MARK.size())), ::clean_abs_path(it.fileInfo()));
    }
    return result;
}

std::vector<QString> find_metafiles_in(const QString& dir_path, const QHash<QString, QString>& imported, QHash<QString, QString>& base_dirs)
{
    constexpr auto dir_filters = QDir::Files | QDir::NoDotAndDotDot;
    constexpr auto dir_flags = QDirIterator::FollowSymlinks;

    std::vector<QString> result;
    bool has_ponia_file = false;
    std::vector<QString> other_files;

    QDirIterator dir_it(dir_path, dir_filters, dir_flags);
    while (dir_it.hasNext()) {
        dir_it.next();
        const QString name = dir_it.fileName();
        if (!is_metadata_file(name))
            continue;
        QString path = ::clean_abs_path(dir_it.fileInfo());
        if (name.endsWith(QLatin1String("metadata.ponia.txt"))) {
            has_ponia_file = true;
            result.emplace_back(std::move(path));
        }
        else {
            other_files.emplace_back(std::move(path));
        }
    }

    // A folder that carries a Ponia metadata file is described by it alone: the Pegasus file next to it
    // may hold launch commands for another system, which would override the built-in launchers.
    const auto copy = imported.constFind(QDir::cleanPath(dir_path));
    if (!has_ponia_file && copy != imported.cend()) {
        result.emplace_back(copy.value());
        base_dirs.insert(copy.value(), dir_path);
    }
    else if (!has_ponia_file) {
        result.insert(result.end(),
            std::make_move_iterator(other_files.begin()),
            std::make_move_iterator(other_files.end()));
    }

    return result;
}

std::vector<QString> find_all_metafiles(const QStringList& gamedirs, QHash<QString, QString>& base_dirs)
{
    const QHash<QString, QString> imported = find_imported_copies();
    const QString global_metafile_dir = paths::writableConfigDir() + QLatin1String("/metafiles");
    std::vector<QString> result = find_metafiles_in(global_metafile_dir, QHash<QString, QString>(), base_dirs);

    result.reserve(result.size() + gamedirs.size());
    for (const QString& dir_path : gamedirs) {
        std::vector<QString> local_metafiles = find_metafiles_in(dir_path, imported, base_dirs);
        result.insert(result.end(),
            std::make_move_iterator(local_metafiles.begin()),
            std::make_move_iterator(local_metafiles.end()));

        // PoniaEmu: also look one level down, so adding the `Ponia.Roms` root folder
        // finds the per-platform metadata files in its subfolders.
        QDirIterator sub_it(dir_path, QDir::Dirs | QDir::NoDotAndDotDot);
        while (sub_it.hasNext()) {
            sub_it.next();
            std::vector<QString> sub_metafiles = find_metafiles_in(sub_it.filePath(), imported, base_dirs);
            result.insert(result.end(),
                std::make_move_iterator(sub_metafiles.begin()),
                std::make_move_iterator(sub_metafiles.end()));
        }
    }

    VEC_REMOVE_DUPLICATES(result);
    return result;
}
} // namespace


namespace providers {
namespace pegasus {

PegasusProvider::PegasusProvider(QObject* parent)
    : Provider(QLatin1String("pegasus_metafiles"), QStringLiteral("Ponia Metafiles"), PROVIDER_FLAG_INTERNAL | PROVIDER_FLAG_CACHEABLE, parent)
{}

Provider& PegasusProvider::run(SearchContext& sctx)
{
    QHash<QString, QString> base_dirs;   // converted copy -> the folder its paths are relative to
    const std::vector<QString> metafile_paths = find_all_metafiles(sctx.root_game_dirs(), base_dirs);
    if (metafile_paths.empty()) {
        Log::info(display_name(), LOGMSG("No metadata files found"));
        return *this;
    }

    const Metadata metahelper(display_name());
    std::vector<FileFilter> all_filters;

    const float progress_step = 1.f / metafile_paths.size();
    float progress = 0.f;

    for (const QString& path : metafile_paths) {
        Log::info(display_name(), LOGMSG("Found `%1`").arg(::pretty_path(path)));

        std::vector<FileFilter> filters = metahelper.apply_metafile(path, sctx, base_dirs.value(path));
        all_filters.insert(all_filters.end(),
            std::make_move_iterator(filters.begin()),
            std::make_move_iterator(filters.end()));

        progress += progress_step;
        emit progressChanged(progress);
    }

    for (FileFilter& filter : all_filters) {
        apply_filter(filter, sctx);

        for (QString& dir_path : filter.directories)
            sctx.pegasus_add_game_dir(dir_path);
    }

    return *this;
}

} // namespace pegasus
} // namespace providers
