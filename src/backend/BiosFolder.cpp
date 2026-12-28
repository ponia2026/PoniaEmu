// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "BiosFolder.h"

#include "AppSettings.h"
#include "bios_locate.h"

#include <QDir>
#include <QFileInfo>


namespace {

bool is_dir(const std::string& path)
{
    return QFileInfo(QString::fromStdString(path)).isDir();
}

QString bios_in(const QString& dir)
{
    return QString::fromStdString(ponia::bios_named_in(dir.toStdString(), is_dir));
}

// The search the player makes by itself; the code is shared with it (src/libretro-host/bios_locate.h)
QString search_upwards(const QString& game_dir)
{
    return QString::fromStdString(ponia::find_bios_upwards(game_dir.toStdString(), is_dir));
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
