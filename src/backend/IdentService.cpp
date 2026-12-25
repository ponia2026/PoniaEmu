// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "IdentService.h"

#include "Log.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/platform.h>

#include <QFile>
#endif

#include <algorithm>
#include <mutex>
#include <thread>


struct IdentService::Impl {
    std::mutex mutex;   // guards everything below
#ifdef PONIA_WITH_IDENT
    poniaident::PlatformIndex index;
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

bool IdentService::advise(const QString& archive_path, const std::string& system_key, const QString& declared_core, Advice& out)
{
    // Which systems this applies to: MAME's own, and the FBNeo family
    const bool fbneo_family = system_key == "fbneo" || system_key == "neogeo" || system_key == "cps1" || system_key == "cps2";
    if (system_key != "mame" && !fbneo_family)
        return false;

    // L0 comes first: the core the collection's own launch command named (kept by the Pegasus import as `x-core`). Without one, a
    // collection of the FBNeo family is taken at its word and starts with FBNeo.
    out = Advice();
    const std::string first = !declared_core.isEmpty() ? declared_core.toStdString() : fbneo_family ? std::string("fbneo") : std::string();
    if (!first.empty()) {
        out.cores.push_back(first);
        out.declared = !declared_core.isEmpty();
    }

#ifdef PONIA_WITH_IDENT
    // L1 adds the cores to fall back on (or the whole order when nothing was declared), from the archive's file name
    std::lock_guard<std::mutex> lock(m->mutex);   // waits for the worker thread when it is still reading the index
    if (!m->loaded && !m->missing)
        m->load();
    m->flush_log();
    if (m->loaded) {
        const poniaident::Platform& platform = m->index.classify(archive_path.toUtf8().toStdString());
        if (platform.known) {
            out.platform = QString::fromStdString(platform.platform);
            for (const std::string& core : platform.cores) {
                if (std::find(out.cores.begin(), out.cores.end(), core) == out.cores.end())
                    out.cores.push_back(core);
            }
        }
    }
#else
    Q_UNUSED(archive_path);
#endif
    // Only a declaration or the index make an answer: FBNeo alone is what the player does anyway
    return !out.cores.empty() && (out.declared || !out.platform.isEmpty());
}
