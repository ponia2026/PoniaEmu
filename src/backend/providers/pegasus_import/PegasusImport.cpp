// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "PegasusImport.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/layout.h>
#include <poniaident/metadata.h>
#endif

#include <QDate>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <cmath>


namespace pegasus_import {

const QString HEADER = QStringLiteral("# Ponia metadata (Pegasus-compatible superset), one file per platform folder");

namespace {
const QRegularExpression& rx_key()
{
    static const QRegularExpression rx(QStringLiteral(R"(^([^\s:#][^:]*?)\s*:\s?(.*)$)"));
    return rx;
}

bool is_section_key(const QString& key)
{
    return key == QLatin1String("collection") || key == QLatin1String("game");
}

QString rstrip(const QString& s)
{
    int end = s.size();
    while (end > 0 && s.at(end - 1).isSpace())
        --end;
    return s.left(end);
}

// 20240115 -> 2024-01-15, 2024-1-5 -> 2024-01-05, 2024 -> 2024, 96-5-24 -> 1996-05-24; anything else -> null string
QString norm_date(const QString& value)
{
    static const QRegularExpression rx_date8(QStringLiteral(R"(^(\d{4})(\d{2})(\d{2})$)"));
    static const QRegularExpression rx_date(QStringLiteral(R"(^(\d{4})(?:-(\d{1,2})(?:-(\d{1,2}))?)?$)"));
    static const QRegularExpression rx_date_yy(QStringLiteral(R"(^(\d{2})-(\d{1,2})-(\d{1,2})$)"));

    const QString v = value.trimmed();
    auto m = rx_date8.match(v);
    if (m.hasMatch())
        return m.captured(1) + QLatin1Char('-') + m.captured(2) + QLatin1Char('-') + m.captured(3);

    m = rx_date.match(v);
    if (m.hasMatch()) {
        QString out = m.captured(1);
        if (!m.captured(2).isEmpty())
            out += QStringLiteral("-%1").arg(m.captured(2).toInt(), 2, 10, QLatin1Char('0'));
        if (!m.captured(3).isEmpty())
            out += QStringLiteral("-%1").arg(m.captured(3).toInt(), 2, 10, QLatin1Char('0'));
        return out;
    }

    m = rx_date_yy.match(v);
    if (m.hasMatch()) {
        const int yy = m.captured(1).toInt(), mo = m.captured(2).toInt(), d = m.captured(3).toInt();
        if (1 <= mo && mo <= 12 && 1 <= d && d <= 31) {
            // A two-digit year not later than the current one is 20yy, otherwise 19yy.
            const int century = yy <= QDate::currentDate().year() % 100 ? 2000 : 1900;
            return QStringLiteral("%1-%2-%3").arg(century + yy)
                .arg(mo, 2, 10, QLatin1Char('0')).arg(d, 2, 10, QLatin1Char('0'));
        }
    }
    return QString();
}

// 85% -> 85%, 0.85 -> 85%, 85 -> 85%; anything else -> null string
QString norm_rating(const QString& value)
{
    static const QRegularExpression rx_pct(QStringLiteral(R"(^\d{1,3}%$)"));
    static const QRegularExpression rx_float(QStringLiteral(R"(^(?:0?\.\d+|1(?:\.0+)?|0)$)"));
    static const QRegularExpression rx_int(QStringLiteral(R"(^\d{1,3}$)"));

    const QString v = value.trimmed();
    if (rx_pct.match(v).hasMatch())
        return v;
    if (rx_float.match(v).hasMatch())
        return QStringLiteral("%1%").arg(int(std::nearbyint(v.toDouble() * 100)));   // halves to even, like Python round()
    if (rx_int.match(v).hasMatch() && v.toInt() <= 100)
        return QStringLiteral("%1%").arg(v.toInt());
    return QString();
}

Pairs convert_pairs(const Pairs& pairs, QStringList* warnings)
{
    static const QSet<QString> EMPTY_VALUES {
        QStringLiteral("n/a"), QStringLiteral("na"), QStringLiteral("none"), QStringLiteral("unknown"),
    };
    const auto warn = [warnings](const QString& key, const QString& value) {
        if (warnings)
            *warnings << QStringLiteral("%1: %2").arg(key, value);
    };

    Pairs out;
    for (const auto& kv : pairs) {
        QString key = kv.first;
        QString value = kv.second;
        if (key == QLatin1String("launch"))   // the player is chosen from the platform, not from a launch command
            continue;
        if (EMPTY_VALUES.contains(value.trimmed().toLower()))
            continue;
        // "ignore-files:" with nothing behind it: the reader would log an error and ignore the entry anyway
        if (value.trimmed().isEmpty() && !is_section_key(key))
            continue;

        if (key == QLatin1String("release") || key == QLatin1String("releasedate")) {
            const QString date = norm_date(value);
            if (date.isNull()) {
                warn(key, value);
                if (key == QLatin1String("releasedate"))
                    continue;
                out.emplace_back(key, value);
                continue;
            }
            key = QStringLiteral("release");
            value = date;
        }
        else if (key == QLatin1String("rating")) {
            const QString rating = norm_rating(value);
            if (rating.isNull())
                warn(key, value);
            else
                value = rating;
        }
        out.emplace_back(key, value);
    }

    // `releasedate` may collide with an existing `release`: keep the first one
    Pairs result;
    bool has_release = false;
    for (auto& kv : out) {
        if (kv.first == QLatin1String("release")) {
            if (has_release)
                continue;
            has_release = true;
        }
        result.emplace_back(std::move(kv));
    }
    return result;
}
} // namespace


Sections parse(const QString& text)
{
    Sections sections;
    Pairs* cur = nullptr;

    QString body = text;
    if (body.startsWith(QChar(0xFEFF)))
        body.remove(0, 1);
    body.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    body.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    const QStringList lines = body.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        if (raw.trimmed().isEmpty())
            continue;
        if (raw.at(0) == QLatin1Char(' ') || raw.at(0) == QLatin1Char('\t')) {   // continuation of the previous value
            if (cur && !cur->empty())
                cur->back().second += QLatin1Char('\n') + raw.trimmed();
            continue;
        }
        if (raw.startsWith(QLatin1Char('#')))
            continue;

        const auto m = rx_key().match(raw);
        if (!m.hasMatch())
            continue;
        const QString key = m.captured(1).trimmed();
        const QString value = rstrip(m.captured(2));

        if (is_section_key(key)) {
            sections.emplace_back(key, Pairs());
            cur = &sections.back().second;
        }
        else if (!cur) {   // keys before any section belong to an implicit collection
            sections.emplace_back(QStringLiteral("collection"), Pairs());
            cur = &sections.back().second;
        }
        cur->emplace_back(key, value);
    }
    return sections;
}

QString dump(const Sections& sections, const QString& header)
{
    QStringList out;
    if (!header.isEmpty())
        out << header << QString();
    for (const auto& section : sections) {
        for (const auto& kv : section.second) {
            const QStringList lines = kv.second.split(QLatin1Char('\n'));
            out << (lines.first().isEmpty()
                ? kv.first + QLatin1Char(':')
                : kv.first + QStringLiteral(": ") + lines.first());
            for (int i = 1; i < lines.size(); ++i)
                out << QStringLiteral("  ") + lines.at(i);
        }
        out << QString();
    }
    return out.join(QLatin1String("\r\n")) + QLatin1String("\r\n");
}

QString generator_of(const QString& text)
{
    // The comment lines at the top of the file; "# source-dir:" of an app-folder copy is one of them
    QString body = text;
    if (body.startsWith(QChar(0xFEFF)))
        body.remove(0, 1);
#ifdef PONIA_WITH_IDENT
    poniaident::GeneratorMark mark;
    return poniaident::find_generator(body.toUtf8().toStdString(), mark) ? QString::fromStdString(mark.app) : QString();
#else
    static const QLatin1String prefix("# generator:");
    for (const QString& raw : body.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (!line.startsWith(QLatin1Char('#')))
            break;
        if (line.startsWith(prefix))
            return line.mid(prefix.size()).simplified().section(QLatin1Char(' '), 0, 0);
    }
    return QString();
#endif
}

bool may_rewrite(const QString& text)
{
    QString body = text;
    if (body.startsWith(QChar(0xFEFF)))
        body.remove(0, 1);
#ifdef PONIA_WITH_IDENT
    // PoniaIdent's ownership rule (METADATA.md, section 2): only a file whose generator line names this program
    poniaident::MetadataFile file;
    poniaident::read_metadata(body.toUtf8().toStdString(), file);
    return poniaident::may_rewrite(file, "PoniaEmu");
#else
    return generator_of(body) == QLatin1String("PoniaEmu");
#endif
}

bool is_old_import(const QString& text)
{
    QString body = text;
    if (body.startsWith(QChar(0xFEFF)))
        body.remove(0, 1);
    if (!body.startsWith(HEADER) || !generator_of(body).isEmpty())
        return false;
    for (const QString& line : body.split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("files:")))
            return false;
    }
    return true;
}

QString with_generator(const QString& content, const QString& generator)
{
    const int eol = content.indexOf(QLatin1String("\r\n"));
    if (eol < 0 || !content.startsWith(HEADER))
        return content;
#ifdef PONIA_WITH_IDENT
    // "<app> <version> [<mode>]" written the way PoniaIdent writes the line
    const QStringList parts = generator.simplified().split(QLatin1Char(' '));
    poniaident::GeneratorMark mark;
    mark.app = parts.value(0).toStdString();
    mark.version = parts.value(1).toStdString();
    mark.mode = parts.mid(2).join(QLatin1Char(' ')).toStdString();
    const QString line = QString::fromStdString(poniaident::generator_line(mark));
#else
    const QString line = QStringLiteral("# generator: ") + generator;
#endif
    return content.left(eol + 2) + line + QStringLiteral("\r\n") + content.mid(eol + 2);
}

QString carry_over(const QString& old_text, const QString& new_text, bool keep_core)
{
    // What another program may add to a file it did not write (PoniaIdent METADATA.md): runs, and a core a person confirmed
    QHash<QString, Pairs> kept;   // game file -> x-core-tested / x-core of the old file
    for (const auto& section : parse(old_text)) {
        if (section.first != QLatin1String("game"))
            continue;
        QString file;
        Pairs fields;
        for (const auto& kv : section.second) {
            if (kv.first == QLatin1String("file"))
                file = kv.second.trimmed();
            else if (kv.first == QLatin1String("x-core-tested") || (keep_core && kv.first == QLatin1String("x-core")))
                fields.push_back(kv);
        }
        if (!file.isEmpty() && !fields.empty())
            kept.insert(file, fields);
    }
    if (kept.isEmpty())
        return new_text;

    Sections sections = parse(new_text);
    for (auto& section : sections) {
        if (section.first != QLatin1String("game"))
            continue;
        QString file;
        bool has_core = false;
        bool has_tested = false;
        for (const auto& kv : section.second) {
            if (kv.first == QLatin1String("file"))
                file = kv.second.trimmed();
            has_core = has_core || kv.first == QLatin1String("x-core");
            has_tested = has_tested || kv.first == QLatin1String("x-core-tested");
        }
        const auto it = kept.constFind(file);
        if (it == kept.cend())
            continue;
        for (const auto& kv : it.value()) {
            if ((kv.first == QLatin1String("x-core") && !has_core) || (kv.first == QLatin1String("x-core-tested") && !has_tested))
                section.second.push_back(kv);
        }
    }
    // The comment lines at the top of the new text stay as they are
    QStringList header;
    for (const QString& line : new_text.split(QLatin1String("\r\n"))) {
        if (!line.startsWith(QLatin1Char('#')))
            break;
        header << line;
    }
    return dump(sections, header.join(QLatin1String("\r\n")));
}

QString declared_core(const QString& launch)
{
    // PoniaIdent reads the launch command (core_from_launch: the first "<name>_libretro", FB Alpha and FBA as fbneo, "mame" as the
    // current MAME, a year-versioned MAME under its own name); what is left is turned into this program's core ids
    QString core;
#ifdef PONIA_WITH_IDENT
    core = QString::fromStdString(poniaident::core_from_launch(launch.toUtf8().toStdString()).core);
#else
    static const QRegularExpression rx(QStringLiteral(R"(([A-Za-z0-9_\-]+)_libretro)"), QRegularExpression::CaseInsensitiveOption);
    core = rx.match(launch).captured(1).toLower();
    if (core == QLatin1String("mame"))
        core = QStringLiteral("mamearcade");
#endif
    // Builds of one core for another renderer are the same core here
    if (core == QLatin1String("mupen64plus_next_gles3") || core == QLatin1String("mupen64plus_next_gles2"))
        return QStringLiteral("mupen64plus_next");
    return core;
}

Sections convert(const Sections& sections, QStringList* warnings)
{
    // The launch command is dropped (the player is chosen from the platform), but the core it names is what the pack's author
    // tested the games with. As PoniaIdent's METADATA.md defines it, a game's own launch becomes `x-core` (a core chosen for this
    // game) and the collection's becomes `x-core-default` with its source (a default the other layers may replace).
    Sections out;
    out.reserve(sections.size());
    for (const auto& section : sections) {
        Pairs pairs = convert_pairs(section.second, warnings);
        const bool collection = section.first == QLatin1String("collection");
        const QString field = collection ? QStringLiteral("x-core-default") : QStringLiteral("x-core");
        QString core;
        bool has_core = false;
        for (const auto& kv : section.second) {
            if (kv.first == QLatin1String("launch"))
                core = declared_core(kv.second);
            else if (kv.first == field)
                has_core = true;
        }
        if (!core.isEmpty() && !has_core)
            pairs.emplace_back(field, collection ? core + QStringLiteral(" pegasus-collection") : core);
        out.emplace_back(section.first, std::move(pairs));
    }
    return out;
}

bool has_foreign_launch(const Sections& sections)
{
    for (const auto& section : sections) {
        for (const auto& kv : section.second) {
            if (kv.first != QLatin1String("launch"))
                continue;
            const QString cmd = kv.second.trimmed();
            if (cmd.contains(QLatin1String("retroarch"), Qt::CaseInsensitive)
                || cmd.startsWith(QLatin1String("am start"))
                || cmd.contains(QLatin1String("{env.appdir}")))
                return true;
        }
    }
    return false;
}

namespace {
// "FBNeo" or "MAME" when the collection's launch command runs a core of that family, otherwise empty
QString arcade_family_of(const QString& launch)
{
#ifdef PONIA_WITH_IDENT
    // The family of the core the command names, as PoniaIdent reads it
    const std::string family = poniaident::core_from_launch(launch.toUtf8().toStdString()).family;
    if (family == "fbneo")
        return QStringLiteral("FBNeo");
    if (family == "mame")
        return QStringLiteral("MAME");
    if (!family.empty())
        return QString();
#endif
    // A command that names no Libretro core (a standalone emulator): the engine's name in it
    const QString l = launch.toLower();
    if (l.contains(QLatin1String("fbneo")) || l.contains(QLatin1String("fbalpha")) || l.contains(QLatin1String("fba_libretro")))
        return QStringLiteral("FBNeo");
    if (l.contains(QLatin1String("mame")))
        return QStringLiteral("MAME");
    return QString();
}

void set_pair(Pairs& pairs, const QString& key, const QString& value)
{
    for (auto& kv : pairs) {
        if (kv.first == key) {
            kv.second = value;
            return;
        }
    }
    pairs.emplace_back(key, value);
}
} // namespace

void merge_arcade_collections(Sections& sections, const QString& folder_name)
{
    const QString folder = folder_name.toLower();
    for (auto& section : sections) {
        if (section.first != QLatin1String("collection"))
            continue;
        Pairs& pairs = section.second;
        QString name, launch;
        for (const auto& kv : pairs) {
            if (kv.first == QLatin1String("collection"))
                name = kv.second;
            else if (kv.first == QLatin1String("launch"))
                launch = kv.second;
        }
        const QString family = arcade_family_of(launch);
        if (family.isEmpty() || name.isEmpty() || name.startsWith(QLatin1String("Arcade - ")))
            continue;

        // A pack that splits its arcade games by genre (collections called "<genre> arcade") or whose folder is named after the engine
        // ("FBNEO STG V", "MAME FTG hack") belongs to the engine's own collection, which is how the Ponia folder scheme keeps arcade: the
        // genre stays in each game's `genre`, and collections of the same name merge into one card by themselves.
        const bool genre_split = name.endsWith(QStringLiteral("街机")) || name.endsWith(QStringLiteral("街機"))
            || name.endsWith(QLatin1String("arcade"), Qt::CaseInsensitive);
        const bool named_after_engine = folder.startsWith(family.toLower());
        if (!genre_split && !named_after_engine)
            continue;

        const bool hack = folder.contains(QLatin1String("hack")) || name.contains(QLatin1String("hack"), Qt::CaseInsensitive);
        const QString target = family + (hack ? QStringLiteral(" hack") : QString());
        const int sort = family == QLatin1String("MAME") ? (hack ? 11 : 10) : (hack ? 13 : 12);
        set_pair(pairs, QStringLiteral("collection"), QStringLiteral("Arcade - ") + target);
        set_pair(pairs, QStringLiteral("shortname"), target);
        set_pair(pairs, QStringLiteral("sort-by"), QStringLiteral("%1").arg(sort, 3, 10, QLatin1Char('0')));
    }
}

QString convert_if_foreign(const QString& text, QStringList* warnings, const QString& folder_name)
{
    Sections sections = parse(text);
    if (!has_foreign_launch(sections))
        return QString();
    merge_arcade_collections(sections, folder_name);   // before convert(): it needs the launch command that convert() drops
    return dump(convert(sections, warnings), HEADER);
}

} // namespace pegasus_import
