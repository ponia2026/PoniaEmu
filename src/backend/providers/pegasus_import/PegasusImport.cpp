// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#include "PegasusImport.h"

#include <QDate>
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

Sections convert(const Sections& sections, QStringList* warnings)
{
    Sections out;
    out.reserve(sections.size());
    for (const auto& section : sections)
        out.emplace_back(section.first, convert_pairs(section.second, warnings));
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

QString convert_if_foreign(const QString& text, QStringList* warnings)
{
    const Sections sections = parse(text);
    if (!has_foreign_launch(sections))
        return QString();
    return dump(convert(sections, warnings), HEADER);
}

} // namespace pegasus_import
