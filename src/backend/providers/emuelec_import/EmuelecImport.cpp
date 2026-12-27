// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "EmuelecImport.h"

#include "providers/pegasus_import/PegasusImport.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/declaration.h>
#endif

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>


namespace {

// The platform table of the Ponia folder scheme (PoniaMDM backend/ponia_mdm/platforms.py): collection name, sort order and the
// extensions a folder of that platform holds. Platforms with `merged` share one collection and tell their games apart by `x-system`.
struct Platform {
    const char* key;
    const char* collection;
    const char* sort;
    const char* exts;
    const char* merged;
};

const Platform PLATFORMS[] = {
    {"MAME", "Arcade - MAME", "010", "zip 7z", nullptr},
    {"FBNeo", "Arcade - FBNeo", "012", "zip 7z", nullptr},
    {"GB", "GB", "016", "gb zip", nullptr},
    {"GBC", "GBC", "017", "gbc zip", nullptr},
    {"GBA", "GBA", "018", "gba zip", nullptr},
    {"NDS", "NDS", "019", "nds zip", nullptr},
    {"FC", "FC", "022", "nes fds zip 7z", nullptr},
    {"SFC", "SFC", "026", "sfc smc zip 7z", nullptr},
    {"N64", "N64", "030", "z64 n64 v64 zip", nullptr},
    {"NGC", "NGC", "031", "iso gcm ciso rvz gcz", nullptr},
    {"GG", "GG", "035", "gg zip", nullptr},
    {"SMS", "SMS", "036", "sms zip", nullptr},
    {"MD", "MD", "037", "md gen smd bin zip", nullptr},
    {"SS", "SS", "041", "cue chd iso", nullptr},
    {"DC", "DC", "042", "cdi gdi chd cue", nullptr},
    {"PSP", "PSP", "043", "iso cso pbp", nullptr},
    {"PS1", "PS1", "045", "cue chd pbp iso m3u", nullptr},
    {"PCE", "PCE", "054", "pce sgx cue chd zip", nullptr},
    {"WS", "WS", "060", "ws wsc zip", nullptr},
    {"NGPC", "NGPC", "058", "ngp ngc zip", nullptr},
    {"LYNX", "LYNX", "062", "lnx zip", nullptr},
    {"VB", "VB", "029", "vb zip", nullptr},
    {"ATARI2600", "ATARI", "063", "a26 bin zip 7z", "atari2600"},
    {"ATARI5200", "ATARI", "063", "a52 bin zip 7z", "atari5200"},
    {"ATARI7800", "ATARI", "063", "a78 bin zip 7z", "atari7800"},
    {"DOS", "DOS", "069", "zip exe bat com", nullptr},
    {"AppleII", "AppleII", "071", "dsk do po woz zip", nullptr},
    {"Pico8", "Pico8", "072", "p8 png", nullptr},
    {"Ports", "Ports", "080", "sh", nullptr},
};

const Platform* find_platform(const QString& key)
{
    for (const Platform& p : PLATFORMS) {
        if (key == QLatin1String(p.key))
            return &p;
    }
    return nullptr;
}

// Folder names of several front ends, normalised (lower case, letters, digits and CJK only, without "hack")
const QHash<QString, QString>& aliases()
{
    static const QHash<QString, QString> table = [] {
        const std::pair<const char*, const char*> rows[] = {
            {"FC", "fc famicom nes nesh fds 红白机 紅白機 任天堂"},
            {"SFC", "sfc snes snesh snesmsu1 superfamicom 超任 超级任天堂"},
            {"GB", "gb gbh gameboy"}, {"GBC", "gbc gbch gameboycolor"}, {"GBA", "gba gbah gameboyadvance"},
            {"NDS", "nds ds"}, {"N64", "n64 nintendo64"}, {"NGC", "ngc gc gamecube"},
            {"MD", "md megadrive genesis genh megadrivejapan megadrivemsu 世嘉"},
            {"SMS", "sms mastersystem"}, {"GG", "gg gamegear gamegearh"},
            {"SS", "ss saturn segasaturn"}, {"DC", "dc dreamcast"}, {"PSP", "psp pspminis"},
            {"PS1", "ps1 psx psone playstation"}, {"PCE", "pce pcengine tg16 supergrafx pcenginecd tg16cd"},
            {"MAME", "mame arcade 街机 街機 mame2003 mame2010"},
            {"FBNeo", "fbneo fba fbalpha cps1 cps2 cps3 neogeo capcom pgm2"},
            {"ATARI2600", "atari2600 a2600"}, {"ATARI5200", "atari5200"}, {"ATARI7800", "atari7800"},
            {"WS", "ws wsc wonderswan wonderswancolor"}, {"NGPC", "ngp ngpc"}, {"LYNX", "lynx atarilynx"},
            {"VB", "vb virtualboy"}, {"DOS", "dos pc msdos"}, {"AppleII", "appleii apple2 apple"},
            {"Pico8", "pico8"}, {"Ports", "ports"},
        };
        QHash<QString, QString> out;
        for (const auto& row : rows) {
            for (const QString& alias : QString::fromUtf8(row.second).split(QLatin1Char(' '), Qt::SkipEmptyParts))
                out.insert(alias, QString::fromLatin1(row.first));
        }
        return out;
    }();
    return table;
}

const QRegularExpression& rx_hack()
{
    static const QRegularExpression rx(QStringLiteral("(?:^|[\\s_\\-\\(\\[])hacks?(?:$|[\\s_\\-\\)\\]])|改版|修改版"),
                                       QRegularExpression::CaseInsensitiveOption);
    return rx;
}

// Romsets that are a system or a device, not a game (PoniaMDM detect.ARCADE_BIOS)
const QSet<QString>& arcade_bios()
{
    static const QSet<QString> names {
        "neogeo", "pgm", "skns", "konamigx", "taitofx1", "megaplay", "megatech", "decocass",
        "cvs", "playch10", "stvbios", "naomi", "naomigd", "awbios", "hng64", "nmk004", "ym2608",
        "cpzn1", "cpzn2", "tps", "midssio", "aristmk5", "isgsm", "f355dlx", "ar_bios", "qsound",
        "pgm2", "cchip", "bubsys", "coh1000c", "coh1002m", "coh3002c", "kviper", "sys246",
    };
    return names;
}

QString ext_of(const QString& name)
{
    const QString low = name.toLower();
    if (low.endsWith(QLatin1String(".p8.png")))
        return QStringLiteral("p8");
    const int dot = low.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : low.mid(dot + 1);
}

QString stem_of(const QString& name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? name : name.left(dot);
}

// ES writes dates as 19940101T000000 and 1970-01-01 for "unknown"; a year alone when month and day are both 01
QString release_of(const QString& value)
{
    static const QRegularExpression rx(QStringLiteral("^(\\d{4})(\\d{2})(\\d{2})"));
    const QRegularExpressionMatch m = rx.match(value);
    if (!m.hasMatch() || m.captured(1) == QLatin1String("1970"))
        return QString();
    if (m.captured(2) == QLatin1String("01") && m.captured(3) == QLatin1String("01"))
        return m.captured(1);
    return m.captured(1) + QLatin1Char('-') + m.captured(2) + QLatin1Char('-') + m.captured(3);
}

// ES ratings are 0..1
QString rating_of(const QString& value)
{
    bool ok = false;
    const double f = value.toDouble(&ok);
    if (!ok || f <= 0.0 || f > 1.0)
        return QString();
    return QString::number(static_cast<int>(std::lround(f * 100))) + QLatin1Char('%');
}

QString players_of(const QString& value)
{
    static const QRegularExpression rx(QStringLiteral("^\\d+([\\-–]\\d+)?$"));
    QString v = value;
    v.remove(QLatin1Char(' '));
    return rx.match(v).hasMatch() ? v : QString();
}

// A multi-line description: each line trimmed, blank lines kept as "." (an empty line inside a value in the Pegasus format)
QString description_of(const QString& value)
{
    if (value.trimmed().isEmpty())
        return QString();   // no description: nothing is written, not a lone "."
    QStringList lines = value.trimmed().split(QLatin1Char('\n'));
    for (QString& line : lines) {
        line = line.trimmed();
        if (line.isEmpty())
            line = QStringLiteral(".");
    }
    return lines.join(QLatin1Char('\n'));
}

struct Entry {
    QString platform;
    bool hack = false;
    QString title;
    QString file;          // relative to the system folder, '/' separated
    QString core;          // the game's own <core>, as a core id of this program
    ::pegasus_import::Pairs pairs;   // developer, publisher, ...
    ::pegasus_import::Pairs assets;  // assets.* -> path relative to the system folder
};

// The media files of a system folder named by the convention of EmuELEC drives: images/<game>-image.png, -thumb, -marquee
// and videos/<game>-video.mp4, where <game> is the base name of the game's file. They are listed once per folder (by lower-case file
// name), not looked for one by one: a collection has thousands of games and the card is slow.
class ConventionMedia {
public:
    explicit ConventionMedia(const QDir& dir)
    {
        for (const char* folder : { "images", "videos" }) {
            const QDir sub(dir.filePath(QString::fromLatin1(folder)));
            for (const QString& name : sub.entryList(QDir::Files))
                m_files.insert(name.toLower(), QString::fromLatin1(folder) + QLatin1Char('/') + name);
        }
    }

    // The path of the `kind` file ("image", "thumb", "marquee", "video") of the game with this base name, relative to the system
    // folder, or an empty string
    QString find(const QString& stem, const char* kind) const
    {
        static const QStringList picture { QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp") };
        static const QStringList movie { QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("webm"), QStringLiteral("mov") };
        const QString base = stem.toLower() + QLatin1Char('-') + QString::fromLatin1(kind) + QLatin1Char('.');
        for (const QString& ext : (QLatin1String(kind) == QLatin1String("video") ? movie : picture)) {
            const auto it = m_files.constFind(base + ext);
            if (it != m_files.cend())
                return it.value();
        }
        return QString();
    }

private:
    QHash<QString, QString> m_files;   // lower-case file name -> path relative to the system folder
};

// The text of an XML element as written in a gamelist.xml, decoded the way PoniaIdent decodes it (the five named entities, numeric
// references and CDATA; anything else is kept as written), so the paths and cores of both sides name the same games
QString xml_text(const QString& raw)
{
#ifdef PONIA_WITH_IDENT
    return QString::fromUtf8(poniaident::xml_text(raw.toUtf8().toStdString()).c_str());
#else
    QString text = raw;
    static const QRegularExpression rx_cdata(QStringLiteral(R"(<!\[CDATA\[(.*?)\]\]>)"), QRegularExpression::DotMatchesEverythingOption);
    text.replace(rx_cdata, QStringLiteral("\\1"));
    text.replace(QLatin1String("&lt;"), QLatin1String("<")).replace(QLatin1String("&gt;"), QLatin1String(">"))
        .replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&apos;"), QLatin1String("'"))
        .replace(QLatin1String("&amp;"), QLatin1String("&"));
    return text;
#endif
}

// A thumbnail is the box, the image is the screenshot (or the box when there is no thumbnail); the marquee is the logo, the video
// as it is. The same four as PoniaMDM writes.
void set_assets(Entry& e, const QString& thumb, const QString& image, const QString& marquee, const QString& video)
{
    const std::pair<const char*, QString> assets[] = {
        {"assets.box_front", thumb.isEmpty() ? image : thumb},
        {"assets.screenshot", thumb.isEmpty() ? QString() : image},
        {"assets.logo", marquee},
        {"assets.video", video},
    };
    for (const auto& kv : assets) {
        if (!kv.second.isEmpty())
            e.assets.emplace_back(QString::fromLatin1(kv.first), kv.second);
    }
}

// One <game> of a gamelist.xml: the child elements by tag name
using GameTags = QHash<QString, QString>;

// The games of a gamelist.xml, read leniently: a gamelist edited by hand often holds a stray "&" or an entity XML does not know,
// which a strict parser stops at, losing every game after it. PoniaIdent reads it the same way.
std::vector<GameTags> read_gamelist(const QString& text)
{
    static const QRegularExpression rx_game(QStringLiteral(R"(<game(?:\s[^>]*)?>(.*?)</game>)"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression rx_tag(QStringLiteral(R"(<([A-Za-z_][\w.\-]*)(?:\s[^>]*)?>(.*?)</\1>)"), QRegularExpression::DotMatchesEverythingOption);
    std::vector<GameTags> games;
    auto games_it = rx_game.globalMatch(text);
    while (games_it.hasNext()) {
        const QString block = games_it.next().captured(1);
        GameTags tags;
        auto tag_it = rx_tag.globalMatch(block);
        while (tag_it.hasNext()) {
            const QRegularExpressionMatch m = tag_it.next();
            tags.insert(m.captured(1), xml_text(m.captured(2)).trimmed());
        }
        games.push_back(std::move(tags));
    }
    return games;
}

} // namespace


namespace emuelec_import {

QString platform_from_folder(const QString& folder_name)
{
    static const QRegularExpression rx_drop(QStringLiteral("[^0-9a-z\\x{4e00}-\\x{9fff}]+"));
    QString n = folder_name;
    n.replace(rx_hack(), QStringLiteral(" "));
    n = n.toLower();
    n.remove(rx_drop);
    return aliases().value(n);
}

bool is_hack(const QString& name)
{
    return rx_hack().match(name).hasMatch();
}

QString title_from(const QString& file_name)
{
    static const QRegularExpression rx_tail(QStringLiteral("(?:[\\s_\\-]*[\\(\\[]?hacks?[\\)\\]]?)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression rx_groups(QStringLiteral("\\s*[\\(\\[][^\\)\\]]*[\\)\\]]"));
    QString s = stem_of(file_name);
    s.remove(rx_tail);
    s.replace(rx_hack(), QStringLiteral(" "));
    QString cleaned = s;
    cleaned.remove(rx_groups);
    // strip(" -_")
    while (!cleaned.isEmpty() && QStringLiteral(" -_").contains(cleaned.front()))
        cleaned.remove(0, 1);
    while (!cleaned.isEmpty() && QStringLiteral(" -_").contains(cleaned.back()))
        cleaned.chop(1);
    return (cleaned.isEmpty() ? s : cleaned).trimmed();
}

QString core_id(const QString& emuelec_core)
{
    const QString core = emuelec_core.trimmed();
    if (core.isEmpty())
        return QString();
    return ::pegasus_import::declared_core(core + QStringLiteral("_libretro"));
}

QString convert_system(const QString& system_dir, const QString& gamelist, const QString& system_default,
                       const QHash<QString, QString>& game_cores, QStringList* warnings, QStringList* notes)
{
    const QDir dir(system_dir);
    const QString folder = dir.dirName();
    QString platform = platform_from_folder(folder);
    if (platform.isEmpty())
        platform = folder.toUpper();
    const Platform* plat = find_platform(platform);
    const bool hack_system = is_hack(folder);
    const bool arcade = platform == QLatin1String("MAME") || platform == QLatin1String("FBNeo");
    static const QSet<QString> hack_dirs { QStringLiteral("ips"), QStringLiteral("hack"), QStringLiteral("hacks") };

    const ConventionMedia conventional(dir);
    std::vector<Entry> entries;
    QSet<QString> listed;   // lower-case paths relative to the folder
    int missing = 0;

    for (const GameTags& g : read_gamelist(gamelist)) {
        QString path = g.value(QStringLiteral("path"));
        if (path.isEmpty() || g.value(QStringLiteral("hidden")).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
            continue;
        path.replace(QLatin1Char('\\'), QLatin1Char('/'));
        const QString rel = QDir::cleanPath(path.startsWith(QLatin1String("./")) ? path.mid(2) : path);
        listed.insert(rel.toLower());
        const QFileInfo info(dir.filePath(rel));
        if (!info.isFile()) {
            ++missing;
            continue;
        }
        const QString base = info.fileName();
        bool hack = hack_system || is_hack(stem_of(base));
        for (const QString& part : rel.toLower().split(QLatin1Char('/')).mid(0, rel.count(QLatin1Char('/'))))
            hack = hack || hack_dirs.contains(part);

        Entry e;
        e.platform = platform;
        e.hack = hack;
        e.title = g.value(QStringLiteral("name"));
        if (e.title.isEmpty())
            e.title = title_from(base);
        // A system or device romset, not a game: left out of the list
        if (e.title.trimmed().startsWith(QLatin1String("[BIOS]"), Qt::CaseInsensitive)
            || (arcade && arcade_bios().contains(stem_of(base).toLower())))
            continue;
        e.file = rel;
        e.core = core_id(game_cores.value(rel));

        const std::pair<const char*, QString> fields[] = {
            {"developer", g.value(QStringLiteral("developer"))},
            {"publisher", g.value(QStringLiteral("publisher"))},
            {"genre", g.value(QStringLiteral("genre"))},
            {"players", players_of(g.value(QStringLiteral("players")))},
            {"release", release_of(g.value(QStringLiteral("releasedate")))},
            {"rating", rating_of(g.value(QStringLiteral("rating")))},
            {"description", description_of(g.value(QStringLiteral("desc")))},
        };
        for (const auto& kv : fields) {
            if (!kv.second.isEmpty())
                e.pairs.emplace_back(QString::fromLatin1(kv.first), kv.second);
        }

        // Images are used where they are: a thumbnail is the box, the screenshot is the image then (or the box when there is no thumbnail)
        const auto media = [&](const char* tag) {
            QString t = g.value(QString::fromLatin1(tag));
            if (t.isEmpty())
                return QString();
            t.replace(QLatin1Char('\\'), QLatin1Char('/'));
            const QString clean = QDir::cleanPath(dir.filePath(t));
            return QFileInfo(clean).isFile() ? dir.relativeFilePath(clean) : QString();
        };
        // What the gamelist names, when the file is there; else the file the naming convention gives
        const QString stem = stem_of(base);
        const auto pick = [&](const char* tag, const char* kind) {
            const QString named = media(tag);
            return named.isEmpty() ? conventional.find(stem, kind) : named;
        };
        set_assets(e, pick("thumbnail", "thumb"), pick("image", "image"), pick("marquee", "marquee"), pick("video", "video"));
        entries.push_back(std::move(e));
    }
    // A gamelist often lists far more games than the card holds (a scraped list of a whole collection): a note, not a problem
    if (missing > 0 && notes)
        *notes << QStringLiteral("%1/gamelist.xml: %2 listed files are not in the folder").arg(folder).arg(missing);

    // Files the gamelist does not name: taken when the platform is known and the extension is one of its own
    if (plat) {
        const QStringList exts = QString::fromLatin1(plat->exts).split(QLatin1Char(' '));
        for (const QFileInfo& info : dir.entryInfoList(QDir::Files, QDir::Name)) {
            const QString name = info.fileName();
            if (listed.contains(name.toLower()) || !exts.contains(ext_of(name)))
                continue;
            if (arcade && arcade_bios().contains(stem_of(name).toLower()))
                continue;
            Entry e;
            e.platform = platform;
            e.hack = hack_system || is_hack(stem_of(name));
            e.title = title_from(name);
            e.file = name;
            const QString stem = stem_of(name);
            set_assets(e, conventional.find(stem, "thumb"), conventional.find(stem, "image"), conventional.find(stem, "marquee"),
                       conventional.find(stem, "video"));
            entries.push_back(std::move(e));
        }
    }
    if (entries.empty())
        return QString();

    // One collection per platform and hack flag (PoniaMDM writer.write_inplace), each listing its files
    std::map<std::pair<QString, bool>, std::vector<const Entry*>> groups;
    for (const Entry& e : entries)
        groups[{e.platform, e.hack}].push_back(&e);

    // "<core> <source>": the core as a core id of this program, its source as it is
    const QString default_core = core_id(system_default.section(QLatin1Char(' '), 0, 0));
    const QString default_source = system_default.section(QLatin1Char(' '), 1).trimmed();
    ::pegasus_import::Sections sections;
    for (auto& group : groups) {
        const QString& key = group.first.first;
        const bool hack = group.first.second;
        std::vector<const Entry*>& games = group.second;
        const Platform* p = find_platform(key);

        ::pegasus_import::Pairs head;
        if (p) {
            head.emplace_back(QStringLiteral("collection"), QString::fromUtf8(p->collection) + (hack && !p->merged ? QStringLiteral(" hack") : QString()));
            if (!p->merged)
                head.emplace_back(QStringLiteral("shortname"), key + (hack ? QStringLiteral(" hack") : QString()));
            head.emplace_back(QStringLiteral("sort-by"), QString::fromLatin1(p->sort));
        }
        else {
            head.emplace_back(QStringLiteral("collection"), key);
            head.emplace_back(QStringLiteral("sort-by"), QStringLiteral("099"));
        }
        QStringList files;
        for (const Entry* e : games)
            files << e->file;
        files.removeDuplicates();
        files.sort();
        head.emplace_back(QStringLiteral("files"), QLatin1Char('\n') + files.join(QLatin1Char('\n')));
        // The system's default, in the collection block: the metadata reader gives it to the games of this file only
        if (!default_core.isEmpty())
            head.emplace_back(QStringLiteral("x-core-default"),
                              default_source.isEmpty() ? default_core : default_core + QLatin1Char(' ') + default_source);
        sections.emplace_back(QStringLiteral("collection"), std::move(head));

        std::stable_sort(games.begin(), games.end(), [](const Entry* a, const Entry* b) {
            return a->title.toLower() < b->title.toLower();
        });
        QSet<QString> seen;
        for (const Entry* e : games) {
            if (seen.contains(e->file)) {
                if (warnings)
                    *warnings << QStringLiteral("%1/%2: listed twice").arg(folder, e->file);
                continue;
            }
            seen.insert(e->file);
            ::pegasus_import::Pairs pairs;
            pairs.emplace_back(QStringLiteral("game"), e->title);
            pairs.emplace_back(QStringLiteral("file"), e->file);
            pairs.insert(pairs.end(), e->pairs.begin(), e->pairs.end());
            if (p)
                pairs.emplace_back(QStringLiteral("x-system"), p->merged ? QString::fromLatin1(p->merged) : key.toLower());
            if (!e->core.isEmpty())
                pairs.emplace_back(QStringLiteral("x-core"), e->core);
            pairs.insert(pairs.end(), e->assets.begin(), e->assets.end());
            sections.emplace_back(QStringLiteral("game"), std::move(pairs));
        }
    }
    return ::pegasus_import::dump(sections, ::pegasus_import::HEADER);
}

} // namespace emuelec_import
