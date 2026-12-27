// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include <QString>
#include <QStringList>


namespace providers {
namespace pegasus {

// The collection the Ponia folder scheme keeps arcade games in: "Arcade - MAME" / "Arcade - FBNeo", with " hack" for a modified-games folder
struct ArcadeTarget {
    QString name;
    QString short_name;
    QString sort_by;
};

// "MAME" or "FBNeo" for the engine an `x-system` value names, otherwise empty
inline QString arcade_family_of_system(const QString& x_system)
{
    const QString s = x_system.trimmed().toLower();
    if (s == QLatin1String("mame") || s == QLatin1String("arcade") || s == QLatin1String("mamearcade")
        || s == QLatin1String("mame2003") || s == QLatin1String("mame2003plus") || s == QLatin1String("mame2003_plus")
        || s == QLatin1String("mame2010"))
        return QStringLiteral("MAME");
    if (s == QLatin1String("fbneo") || s == QLatin1String("fba") || s == QLatin1String("fbalpha"))
        return QStringLiteral("FBNeo");
    return QString();
}

// Decides whether the only collection of a Ponia metadata file belongs to the engine's own arcade collection. That is so when every game
// of the file names the same engine in `x-system` and the collection is not already the engine's own one. The file itself is not changed:
// the collection is only read under the engine's name, so that user-made arcade folders end up on the same card as the rest.
// `systems`: the `x-system` value of each game that has one; `games`: the number of games in the file
inline bool arcade_target_for(const QString& collection, const QString& folder_name, const QStringList& systems, int games,
                              int collections, ArcadeTarget& out)
{
    if (collections != 1 || collection.trimmed().isEmpty() || games <= 0 || systems.size() != games)
        return false;

    QString family;
    for (const QString& system : systems) {
        const QString f = arcade_family_of_system(system);
        if (f.isEmpty() || (!family.isEmpty() && f != family))
            return false;
        family = f;
    }

    const bool hack = folder_name.contains(QLatin1String("hack"), Qt::CaseInsensitive)
        || collection.contains(QLatin1String("hack"), Qt::CaseInsensitive);
    const QString target = family + (hack ? QStringLiteral(" hack") : QString());
    const int sort = family == QLatin1String("MAME") ? (hack ? 11 : 10) : (hack ? 13 : 12);
    if (collection.trimmed().compare(QStringLiteral("Arcade - ") + target, Qt::CaseInsensitive) == 0)
        return false;   // already the engine's own collection
    out.name = QStringLiteral("Arcade - ") + target;
    out.short_name = target;
    out.sort_by = QStringLiteral("%1").arg(sort, 3, 10, QLatin1Char('0'));
    return true;
}

} // namespace pegasus
} // namespace providers
