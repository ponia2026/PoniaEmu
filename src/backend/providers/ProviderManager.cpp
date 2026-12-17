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


#include "ProviderManager.h"

#include "AppSettings.h"
#include "GameDataCache.h"
#include "Log.h"
#include "Provider.h"
#include "SearchContext.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"

#include <QCoreApplication>
#include <QThread>
#include <QtConcurrent/QtConcurrent>

using ProviderPtr = providers::Provider*;


namespace {
// The game objects are made here, on the thread the scan runs on, while the Api (and behind it the QML engine) lives
// in the main thread and takes them over once the scan has finished. Qt only lets an object change threads from the
// thread it was created in, and this thread goes away with the scan, so this has to be done here, before the signal
// that hands the objects over - from the main thread alone the move is refused (and the QML engine aborts the app
// as soon as a binding touches an object of another thread).
void move_to_main_thread(const std::vector<model::Game*>& games,
                         const std::vector<model::Collection*>& collections)
{
    QThread* const thread = QCoreApplication::instance()->thread();

    for (model::Game* const game : games) {
        if (game)
            game->moveToThread(thread);
    }
    for (model::Collection* const collection : collections) {
        if (collection)
            collection->moveToThread(thread);
    }
}

std::vector<ProviderPtr> enabled_providers()
{
    std::vector<ProviderPtr> out;
    for (const auto& provider : AppSettings::providers()) {
        if (provider->enabled())
            out.emplace_back(provider.get());
    }
    return out;
}
} // namespace


ProviderManager::ProviderManager(QObject* parent)
    : QObject(parent)
{
    for (const auto& provider : AppSettings::providers()) {
        connect(provider.get(), &providers::Provider::progressChanged,
                this, &ProviderManager::onProviderProgressChanged);
    }
}

void ProviderManager::run(const bool force_refresh)
{
    Q_ASSERT(!m_future.isRunning());

    m_found_games.clear();
    m_found_collections.clear();

    m_future = QtConcurrent::run([this, force_refresh]{
        emit scanStarted();

        providers::SearchContext sctx;
        sctx.enable_network();

        QElapsedTimer run_timer;
        run_timer.start();

        const std::vector<ProviderPtr> providers = enabled_providers();

        for (const ProviderPtr& provider : providers)
            provider->prepare(sctx);

        if (!force_refresh && GameDataCache::load(sctx, providers)) {
            Log::info(LOGMSG("Skipping full scan due to game index cache"));

            for (const ProviderPtr& provider : providers) {
                if (provider->flags() & providers::PROVIDER_FLAG_CACHEABLE)
                    continue;

                Log::info(LOGMSG("Running lightweight provider after cache restore: %1")
                    .arg(provider->display_name()));
                provider->run(sctx);
            }

            QElapsedTimer finalize_timer;
            finalize_timer.start();
            // TODO: C++17
            std::tie(m_found_collections, m_found_games) = sctx.finalize();
            Log::info(LOGMSG("Game list cache restore took %1ms").arg(finalize_timer.elapsed()));
            move_to_main_thread(m_found_games, m_found_collections);

            m_current_progress = 1.f;
            m_current_stage = QString();
            emit scanProgressChanged(m_current_progress, m_current_stage);
            emit scanFinished();
            return;
        }
        
        size_t progress_sections = providers.size();
        for (const ProviderPtr provider : providers) {
            if (provider->flags() & providers::PROVIDER_FLAG_HIDE_PROGRESS)
                progress_sections--;
        }

        m_progress_step = 1.f / std::max<size_t>(progress_sections, 1);
        m_current_stage = QString();
        m_current_progress = 0.f;

        for (size_t i = 0; i < providers.size(); i++) {
            providers::Provider& provider = *providers[i];
            m_current_stage = provider.display_name();
            emit scanProgressChanged(m_current_progress, m_current_stage);

            QElapsedTimer provider_timer;
            provider_timer.start();

            provider.run(sctx);

            Log::info(provider.display_name(), LOGMSG("Finished searching in %1ms")
                .arg(QString::number(provider_timer.restart())));

            const bool has_progress = !(provider.flags() & providers::PROVIDER_FLAG_HIDE_PROGRESS);
            if (has_progress)
                m_current_progress += m_progress_step;
        }
        m_current_progress = 1.f;
        m_current_stage = QString();
        emit scanProgressChanged(m_current_progress, m_current_stage);


        if (sctx.has_pending_downloads()) {
            QElapsedTimer network_timer;
            network_timer.start();

            Log::info(LOGMSG("Waiting for online sources..."));

            QEventLoop loop;
            connect(&sctx, &providers::SearchContext::downloadCompleted,
                    &loop, [&loop, &sctx]{ if (!sctx.has_pending_downloads()) loop.quit(); });
            loop.exec();

            Log::info(LOGMSG("Waiting for online sources took %1ms").arg(network_timer.elapsed()));
        }


        QElapsedTimer finalize_timer;
        finalize_timer.start();

        // TODO: C++17
        std::tie(m_found_collections, m_found_games) = sctx.finalize();

        Log::info(LOGMSG("Game list post-processing took %1ms").arg(finalize_timer.elapsed()));
        // A scan that finds nothing is not worth remembering: it usually means the games were not reachable yet
        // (an external drive that is still being mounted at boot), and keeping the previous list lets the next
        // launch start from it instead of from an empty page.
        if (!m_found_games.empty())
            GameDataCache::save(sctx, providers, m_found_collections, m_found_games);
        else
            Log::info(LOGMSG("No games found, keeping the previous game index cache"));

        move_to_main_thread(m_found_games, m_found_collections);
        emit scanFinished();
    });
}

void ProviderManager::onProviderProgressChanged(float percent)
{
    if (m_current_stage.isEmpty())
        return;

    const float safe_percent = qBound(0.f, percent, 1.f);
    emit scanProgressChanged(m_current_progress + m_progress_step * safe_percent, m_current_stage);
}


void ProviderManager::onFavoritesChanged(const std::vector<model::Game*>& all_games) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameFavoriteChanged(all_games);
}

void ProviderManager::onGameLaunched(model::GameFile* const game) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameLaunched(game);
}

void ProviderManager::onGameFinished(model::GameFile* const game) const
{
    if (m_future.isRunning())
        return;

    for (const auto& provider : AppSettings::providers())
        provider->onGameFinished(game);
}
