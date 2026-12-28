// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "IdentService.h"

#include "BiosFolder.h"
#include "Log.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/core_choice.h>
#include <poniaident/dependencies.h>
#include <poniaident/l3.h>
#include <poniaident/metadata.h>
#include <poniaident/platform.h>
#include <poniaident/resolve.h>

#include <QFile>
#endif

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <mutex>
#include <thread>


namespace {
// Romset archives (`name.zip` / `name.7z`) of the folders one level below `root`, by lower-case romset name. Kept for a few minutes:
// listing every folder of a collection on each launch would be slow on an SD card. Used on the main thread only.
const QHash<QString, QString>& archives_below(const QString& root)
{
    struct Listing { QDateTime at; QHash<QString, QString> files; };
    static QHash<QString, Listing> cache;
    Listing& entry = cache[root];
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (entry.at.isValid() && entry.at.secsTo(now) < 300)
        return entry.files;
    entry.files.clear();
    entry.at = now;
    const QStringList filters { QStringLiteral("*.zip"), QStringLiteral("*.7z") };
    for (const QFileInfo& dir : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        for (const QFileInfo& file : QDir(dir.absoluteFilePath()).entryInfoList(filters, QDir::Files)) {
            const QString name = file.completeBaseName().toLower();
            if (!entry.files.contains(name))
                entry.files.insert(name, file.absoluteFilePath());
        }
    }
    return entry.files;
}

// The archive of `name` directly in `dir`, or an empty string
QString archive_in(const QString& dir, const QString& name)
{
    for (const QString& ext : { QStringLiteral(".zip"), QStringLiteral(".7z") }) {
        const QString path = dir + QLatin1Char('/') + name + ext;
        if (QFileInfo::exists(path))
            return path;
    }
    return QString();
}

} // namespace


struct IdentService::Impl {
    std::mutex mutex;   // guards everything below
#ifdef PONIA_WITH_IDENT
    poniaident::PlatformIndex index;
    poniaident::L3Results l3;   // real runs per build; empty when the build has no table
#endif
    bool loaded = false;
    bool loading = false;
    bool missing = false;       // built without the index, or it would not load: stop trying
    std::string pending_log;    // written by the worker thread, printed by the next call on the main thread (Log is not thread safe)
    bool pending_is_warning = false;

    // Prints what the worker thread left behind. The mutex must be held.
    void flush_log()
    {
        if (pending_log.empty())
            return;
        if (pending_is_warning)
            Log::warning(QStringLiteral("PoniaIdent"), QString::fromStdString(pending_log));
        else
            Log::info(QStringLiteral("PoniaIdent"), QString::fromStdString(pending_log));
        pending_log.clear();
    }

#ifdef PONIA_WITH_IDENT
    // Reads the index (a text file with one `romset<TAB>driver file` per line, built into the program). The mutex must be held.
    void load()
    {
        loading = true;
#ifdef PONIA_HAS_IDENT_INDEX
        // This is a static library: without a reference to its resource, the linker leaves the resource out
        Q_INIT_RESOURCE(poniaident_index);
        QByteArray bytes;
        {
            QFile file(QStringLiteral(":/poniaident/romset_to_sourcefile.tsv"));
            if (file.open(QIODevice::ReadOnly))
                bytes = file.readAll();
        }
        if (bytes.isEmpty()) {
            pending_log = "the platform index is missing from this build, ROM identification is off";
            missing = true;
        }
        else {
            const std::size_t count = index.load_text(std::string(bytes.constData(), std::size_t(bytes.size())));
            if (count == 0) {
                pending_log = "the platform index could not be read, ROM identification is off";
                pending_is_warning = true;
                missing = true;
            }
            else {
                pending_log = "platform index loaded: " + std::to_string(count) + " romsets";
                loaded = true;
                QFile deps(QStringLiteral(":/poniaident/romset_dependencies.tsv"));
                if (deps.open(QIODevice::ReadOnly)) {
                    const QByteArray text = deps.readAll();
                    const std::size_t lines = index.load_dependencies_text(std::string(text.constData(), std::size_t(text.size())));
                    pending_log += ", " + std::to_string(lines) + " dependencies";
                }
                QFile runs(QStringLiteral(":/poniaident/l3_results.tsv"));
                if (runs.open(QIODevice::ReadOnly)) {
                    const QByteArray text = runs.readAll();
                    const std::size_t lines = l3.load_text(std::string(text.constData(), std::size_t(text.size())));
                    pending_log += ", " + std::to_string(lines) + " real run lines";
                }
            }
        }
#else
        pending_log = "no platform index in this build, ROM identification is off";
        missing = true;
#endif
        loading = false;
    }
#endif
};


IdentService::IdentService()
    : m(new Impl)
{}

IdentService& IdentService::instance()
{
    static IdentService service;
    return service;
}

bool IdentService::ready() const
{
#ifdef PONIA_WITH_IDENT
    std::lock_guard<std::mutex> lock(m->mutex);
    return m->loaded;
#else
    return false;
#endif
}

void IdentService::preload()
{
#ifdef PONIA_WITH_IDENT
    {
        std::lock_guard<std::mutex> lock(m->mutex);
        m->flush_log();
        if (m->loading || m->loaded || m->missing)
            return;
    }
    Impl* impl = m;
    std::thread([impl]{
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (!impl->loaded && !impl->missing)
            impl->load();
    }).detach();
#endif
}

bool IdentService::advise(const QString& archive_path, const std::string& system_key, const GameCores& fields, Advice& out)
{
    // Which systems this applies to: MAME's own, and the FBNeo family
    const bool fbneo_family = system_key == "fbneo" || system_key == "neogeo" || system_key == "cps1" || system_key == "cps2";
    if (system_key != "mame" && !fbneo_family)
        return false;
    out = Advice();

#ifdef PONIA_WITH_IDENT
    // L0: the core fields of the game's metadata, read as PoniaIdent's METADATA.md defines them
    poniaident::MetadataFields game;
    if (!fields.core.isEmpty())
        game.emplace_back("x-core", fields.core.toStdString());
    if (!fields.core_default.isEmpty())
        game.emplace_back("x-core-default", fields.core_default.toStdString());
    if (!fields.core_tested.isEmpty())
        game.emplace_back("x-core-tested", fields.core_tested.toStdString());
    poniaident::MetadataCores cores = poniaident::metadata_cores({}, game, fields.has_generator);
    out.declared = cores.declared;
    // A collection of the FBNeo family that names no core has its system's default (PoniaIdent's system table: FBNeo) as a default
    // only: a driver rule of the index can replace it. MAME's own system gets none here, the platform index orders it.
    const std::string system_default = fbneo_family ? poniaident::default_core_for_system(system_key, poniaident::build_target()) : std::string();
    if (!cores.declared && !system_default.empty()) {
        cores.declared = true;
        cores.declaration.core = system_default;
        cores.declaration.source = "metadata-default";
        cores.declaration.confidence = "low";
    }
    for (const std::string& line : cores.problems)
        Log::warning(QStringLiteral("PoniaIdent"), LOGMSG("x-core-tested line not understood: `%1`").arg(QString::fromStdString(line)));

    std::lock_guard<std::mutex> lock(m->mutex);   // waits for the worker thread when it is still reading the index
    if (!m->loaded && !m->missing)
        m->load();
    m->flush_log();

    poniaident::ResolveInput in;
    in.path = archive_path.toUtf8().toStdString();
    in.target = poniaident::build_target();
    // L3: the game's own runs, and the table of real runs. The table is read for this build; runs on another build only count as a
    // hint there (PoniaIdent caps them), so results of more platforms can be added to the table without changing this code.
    in.max_layer = (cores.tested.empty() && m->l3.empty()) ? poniaident::Layer::L1 : poniaident::Layer::L3;
    if (!m->l3.empty())
        in.l3 = &m->l3;
    in.allow_full_mame = true;   // every build of this program ships mamearcade
    if (cores.declared)
        in.declaration = &cores.declaration;
    in.tested = cores.tested;
    if (m->loaded) {
        const poniaident::Platform& platform = m->index.classify(in.path);
        in.platform = &platform;
        if (platform.known)
            out.platform = QString::fromStdString(platform.platform);
    }
    const poniaident::Resolution r = poniaident::resolve_core(in);
    for (const poniaident::ResolvedCore& option : r.options) {
        if (!option.core.empty() && std::find(out.cores.begin(), out.cores.end(), option.core) == out.cores.end())
            out.cores.push_back(option.core);
    }
    if (out.cores.empty() && cores.declared)
        out.cores.push_back(cores.declaration.core);
    out.confidence = QString::fromStdString(r.confidence);
    out.decided_by = QString::fromLatin1(poniaident::layer_name(r.decided_by));
    out.reason = QString::fromStdString(r.reason);
#else
    // Without PoniaIdent: the core the game names, else the one its collection names, else FBNeo for its family
    Q_UNUSED(archive_path);
    const QString first = !fields.core.isEmpty() ? fields.core : fields.core_default.section(QLatin1Char(' '), 0, 0);
    out.declared = !first.isEmpty();
    if (out.declared)
        out.cores.push_back(first.toStdString());
    else if (fbneo_family)
        out.cores.push_back("fbneo");
#endif
    // Only the metadata or the index make an answer: FBNeo alone is what the player does anyway
    return !out.cores.empty() && (out.declared || !out.platform.isEmpty());
}

bool IdentService::needs(const QString& archive_path, Needs& out)
{
    out = Needs();
#ifdef PONIA_WITH_IDENT
    std::vector<poniaident::Dependency> deps;
    {
        std::lock_guard<std::mutex> lock(m->mutex);
        if (!m->loaded && !m->missing)
            m->load();
        m->flush_log();
        if (!m->loaded)
            return false;
        deps = m->index.dependencies(archive_path.toUtf8().toStdString());
    }
    if (deps.empty())
        return false;

    const QFileInfo game(archive_path);
    const QString game_dir = game.absolutePath();
    const QString bios = bios_folder::find(archive_path);   // the folder the player is told to use, see ProcessLauncher
    QDir root(game_dir);
    const bool has_root = root.cdUp();

    // Where each needed set is (the front end's part: PoniaIdent names the sets, this program knows the folders). A set next to the
    // game or in the BIOS folder is seen by the player as it is; one in another folder of the collection is handed to it.
    std::vector<std::string> nearby;   // lower-case romset names found anywhere, sorted: what dependency_needs() takes
    for (const poniaident::Dependency& dep : deps) {
        const QString name = QString::fromStdString(dep.name);
        bool found = !archive_in(game_dir, name).isEmpty()
            || (!bios.isEmpty() && (!archive_in(bios, name).isEmpty() || !archive_in(bios + QStringLiteral("/fbneo"), name).isEmpty()
                                    || !archive_in(bios + QStringLiteral("/mame2003-plus"), name).isEmpty()));
        if (!found) {
            const QString other = has_root ? archives_below(root.absolutePath()).value(name.toLower()) : QString();
            if (!other.isEmpty()) {
                out.elsewhere << other;
                found = true;
            }
        }
        if (found)
            nearby.push_back(name.toLower().toStdString());
    }
    std::sort(nearby.begin(), nearby.end());

    // PoniaIdent's judgement of what a set that is nowhere means: a bios is "likely" needed, a parent or a device "maybe" (a merged
    // romset carries those files). It is only used to word a failed start, so both are worth naming, a bios first.
    const std::vector<poniaident::DependencyNeed> judged = poniaident::dependency_needs(deps, nearby, nullptr);
    for (const char* wanted : { "likely", "maybe" }) {
        for (const poniaident::DependencyNeed& need : judged) {
            if (!need.found && need.needed == wanted)
                out.missing << QString::fromStdString(need.name);
        }
    }
    if (!out.elsewhere.isEmpty() || !out.missing.isEmpty()) {
        Log::info(LOGMSG("PoniaIdent: `%1` needs romsets kept elsewhere: %2; found nowhere: %3")
            .arg(game.fileName(),
                 out.elsewhere.isEmpty() ? QStringLiteral("-") : out.elsewhere.join(QStringLiteral(", ")),
                 out.missing.isEmpty() ? QStringLiteral("-") : out.missing.join(QStringLiteral(", "))));
    }
    return !out.elsewhere.isEmpty() || !out.missing.isEmpty();
#else
    Q_UNUSED(archive_path);
    return false;
#endif
}
