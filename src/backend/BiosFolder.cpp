// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "BiosFolder.h"

#include "AppSettings.h"

#include <QDir>
#include <QFileInfo>


namespace {

QString bios_in(const QString& dir)
{
    for (const QString& name : { QStringLiteral("BIOS"), QStringLiteral("bios"), QStringLiteral("Bios") }) {
        const QString path = dir + QLatin1Char('/') + name;
        if (QFileInfo(path).isDir())
            return path;
    }
    return QString();
}

// What the player finds by itself (src/libretro-host/bios_sync.h, find_bios_dir; that header is for POSIX only and is not included
// here, so change both together): going up from the game's folder, at most 6 levels, Ponia.Roms/BIOS, and a folder named bios above
// the game's own folder
QString search_upwards(const QString& game_dir)
{
    QDir dir(game_dir);
    for (int i = 0; i < 6; ++i) {
        if (dir.dirName() == QLatin1String("Ponia.Roms") && QFileInfo(dir.filePath(QStringLiteral("BIOS"))).isDir())
            return dir.filePath(QStringLiteral("BIOS"));
        if (QFileInfo(dir.filePath(QStringLiteral("Ponia.Roms/BIOS"))).isDir())
            return dir.filePath(QStringLiteral("Ponia.Roms/BIOS"));
        if (i >= 1) {
            const QString found = bios_in(dir.path());
            if (!found.isEmpty())
                return found;
        }
        if (!dir.cdUp())
            break;
    }
    return QString();
}

} // namespace


namespace bios_folder {

QString find(const QStringList& roots, const QString& game_file)
{
    const QString file = QDir::cleanPath(QFileInfo(game_file).absoluteFilePath());
    QString root;
    for (const QString& candidate : roots) {
        const QString clean = QDir::cleanPath(QFileInfo(candidate).absoluteFilePath());
        const bool holds = file.startsWith(clean + QLatin1Char('/'));
        if (holds && clean.size() > root.size())
            root = clean;
    }
    if (!root.isEmpty()) {
        QString found = bios_in(root);
        if (found.isEmpty())
            found = bios_in(QFileInfo(root).absolutePath());
        if (!found.isEmpty())
            return found;
    }
    return search_upwards(QFileInfo(file).absolutePath());
}

QString find(const QString& game_file)
{
    QStringList roots;
    AppSettings::parse_gamedirs([&roots](const QString& line) {
        if (!line.trimmed().isEmpty())
            roots << line.trimmed();
    });
    return find(roots, game_file);
}

} // namespace bios_folder
