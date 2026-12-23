// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "IdentService.h"

#include "Log.h"

#ifdef PONIA_WITH_IDENT
#include <poniaident/core_choice.h>
#include <poniaident/identify.h>
#include <poniaident/layout.h>

#include <QFile>
#include <QtCore/qglobal.h>
#endif

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>


struct IdentService::Impl {
    std::mutex mutex;   // guards everything below
#ifdef PONIA_WITH_IDENT
    std::unique_ptr<poniaident::Identifier> ident;
#endif
    bool loading = false;
    bool pack_missing = false;   // built without a pack, or it would not load: stop trying
    bool drop_when_loaded = false;   // release() came while the pack was still loading
    std::string pending_log;     // written by the worker thread, printed by the next call on the main thread (Log is not thread safe)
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
};

namespace {
#ifdef PONIA_WITH_IDENT
poniaident::Target build_target()
{
#if defined(Q_OS_ANDROID)
#  if defined(__aarch64__)
    return poniaident::Target::AndroidV8a;
#  else
    return poniaident::Target::AndroidV7a;
#  endif
#else
#  if defined(__x86_64__)
    return poniaident::Target::LinuxX64;
#  elif defined(__aarch64__)
    return poniaident::Target::LinuxArm64;
#  else
    return poniaident::Target::LinuxArm32;
#  endif
#endif
}
#endif
} // namespace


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
    return bool(m->ident);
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
        m->drop_when_loaded = false;   // wanted again: a release that came earlier no longer applies
        if (m->loading || m->ident || m->pack_missing)
            return;
        m->loading = true;
    }

#ifdef PONIA_HAS_IDENT_PACK
    // This is a static library: without a reference to its resource, the linker leaves the resource out
    Q_INIT_RESOURCE(poniaident_pack);
#endif

    Impl* impl = m;
    std::thread([impl]{
        // The pack is a Qt resource (CMake embeds it when the build could fetch it); a build without it has nothing to load
        QByteArray bytes;
        {
            QFile file(QStringLiteral(":/poniaident/poniaident-arcade.pidb"));
            if (file.open(QIODevice::ReadOnly))
                bytes = file.readAll();
        }

        std::unique_ptr<poniaident::Identifier> ident;
        std::string log;
        bool warn = false;
        bool missing = false;
        if (bytes.isEmpty()) {
            log = "no answer pack in this build, ROM identification is off";
            missing = true;
        }
        else {
            ident.reset(new poniaident::Identifier);
            ident->set_target(build_target());
            ident->set_use_full_mame(false);   // PoniaEmu does not ship full MAME; its answers then name the cores we do have
            std::string err;
            if (!ident->load_pack_memory(bytes.constData(), std::size_t(bytes.size()), err)) {
                log = "the answer pack could not be read (" + err + "), ROM identification is off";
                warn = true;
                missing = true;
                ident.reset();
            }
            else {
                log = "answer pack loaded: " + std::to_string(ident->set_count()) + " sets";
            }
        }
        bytes.clear();

        std::lock_guard<std::mutex> lock(impl->mutex);
        if (impl->drop_when_loaded)   // a game started while this was loading: it needs the memory more
            ident.reset();
        impl->ident = std::move(ident);
        impl->loading = false;
        impl->pack_missing = missing;
        impl->pending_log = log;
        impl->pending_is_warning = warn;
    }).detach();
#endif
}

void IdentService::release()
{
#ifdef PONIA_WITH_IDENT
    std::lock_guard<std::mutex> lock(m->mutex);
    m->flush_log();
    m->ident.reset();
    if (m->loading)
        m->drop_when_loaded = true;   // dropped as soon as it lands
#endif
}

bool IdentService::advise(const QString& archive_path, const std::string& system_key, const QString& folder_name, Advice& out)
{
#ifdef PONIA_WITH_IDENT
    // Which dat family may answer: MAME for a MAME folder, anything for a plain "arcade" folder. FBNeo-family systems are declared by
    // the collection and are not looked up (the pack holds no FBNeo data, and a MAME list would only call such a romset incomplete).
    std::string family;
    if (system_key == "mame") {
        const poniaident::FolderClass klass = poniaident::classify_folder(folder_name.toStdString());
        if (klass.kind != poniaident::FolderKind::arcade_open)
            family = "mame";
    }
    else {
        return false;
    }

    std::lock_guard<std::mutex> lock(m->mutex);
    m->flush_log();
    if (!m->ident)
        return false;

    m->ident->set_system(family);
    poniaident::Identification result;
    std::string err;
    if (!m->ident->identify(archive_path.toUtf8().toStdString(), result, err))
        return false;
    if (result.candidates.empty())
        return false;

    const poniaident::Candidate& best = result.candidates.front();
    if (best.confidence != poniaident::Confidence::certain && best.confidence != poniaident::Confidence::probable)
        return false;   // weak and unknown are not answers

    out = Advice();
    for (const poniaident::CoreOption& option : result.core_choice.options) {
        if (option.available)
            out.cores.push_back(option.core);
    }
    if (out.cores.empty())
        return false;
    out.set = QString::fromStdString(best.set);
    out.confidence = best.confidence == poniaident::Confidence::certain ? QStringLiteral("certain") : QStringLiteral("probable");
    out.verified = result.core_choice.verified;
    return true;
#else
    Q_UNUSED(archive_path);
    Q_UNUSED(system_key);
    Q_UNUSED(folder_name);
    Q_UNUSED(out);
    return false;
#endif
}
