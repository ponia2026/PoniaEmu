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


#include "SearchContext.h"

#include "AppSettings.h"
#include "Log.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"
#include "model/gaming/GameFile.h"
#include "model/cores/GameSystem.h"
#include "ponia_cores.h"
#include "utils/DiskCachedNAM.h"
#include "utils/PathTools.h"
#include "utils/StdHelpers.h"

#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslSocket>


namespace {
QStringList read_game_dirs()
{
    QStringList game_dirs;

    AppSettings::parse_gamedirs([&game_dirs](const QString& line){
        const QFileInfo finfo(line);
        if (finfo.isDir())
            game_dirs.append(::clean_abs_path(finfo));
        else
            // A drive that is not mounted yet (or a folder that was removed) leaves the scan with nothing to find there.
            // Say so once, otherwise "no games" looks like a bug in the program.
            Log::warning(LOGMSG("Game directory `%1` is not available, skipping it").arg(line));
    });

    game_dirs.removeDuplicates();
    return game_dirs;
}
} // namespace


namespace providers {
SearchContext::SearchContext(QObject* parent)
    : SearchContext(read_game_dirs(), parent)
{}

SearchContext::SearchContext(QStringList game_dirs, QObject* parent)
    : QObject(parent)
    , m_root_game_dirs(std::move(game_dirs))
    , m_pending_downloads(0)
{}

SearchContext& SearchContext::pegasus_add_game_dir(QString path)
{
    m_pegasus_game_dirs.append(std::move(path));
    m_pegasus_game_dirs.removeDuplicates();  // TODO: optimize?
    return *this;
}

model::Collection* SearchContext::get_or_create_collection(const QString& name)
{
    const auto it = m_collections.find(name);
    if (it != m_collections.cend())
        return it->second;

    auto* const new_ptr = new model::Collection(name);
    m_collections.emplace(name, new_ptr);
    return new_ptr;
}

model::Game* SearchContext::create_game_for(model::Collection& collection)
{
    auto* const game_ptr = new model::Game();
    (*game_ptr)
        .setLaunchCmd(collection.commonLaunchCmd())
        .setLaunchWorkdir(collection.commonLaunchWorkdir())
        .setLaunchCmdBasedir(collection.commonLaunchCmdBasedir());

    m_collection_games[&collection].emplace_back(game_ptr);
    return game_ptr;
}

model::Game* SearchContext::create_game()
{
    auto* const game_ptr = new model::Game();
    m_parentless_games.emplace_back(game_ptr);
    return game_ptr;
}

std::vector<model::Game*> SearchContext::games_by_slug(const QString& slug) const
{
    std::vector<model::Game*> found_games;
    for (const auto& pair : m_game_entries) {
        if (pair.first->slug() == slug) 
            found_games.emplace_back(pair.first);
    }
    return found_games;
}

model::Game* SearchContext::game_by_filepath(const QString& can_path) const
{
    model::GameFile* const entry_ptr = gamefile_by_filepath(can_path);
    return entry_ptr
        ? entry_ptr->parentGame()
        : nullptr;
}

model::Game* SearchContext::game_by_uri(const QString& uri) const
{
    model::GameFile* const entry_ptr = gamefile_by_uri(uri);
    return entry_ptr
        ? entry_ptr->parentGame()
        : nullptr;
}

model::GameFile* SearchContext::gamefile_by_filepath(const QString& can_path) const
{
    const auto it = m_filepath_to_gamefile.find(can_path);
    return it != m_filepath_to_gamefile.cend()
        ? it->second
        : nullptr;
}

model::GameFile* SearchContext::gamefile_by_uri(const QString& uri) const
{
    const auto it = m_uri_to_gamefile.find(uri);
    return it != m_uri_to_gamefile.cend()
        ? it->second
        : nullptr;
}

model::GameFile* SearchContext::game_add_filepath(model::Game& game, QString can_path)
{
    model::GameFile* const registered_ptr = gamefile_by_filepath(can_path);
    if (registered_ptr)
        return registered_ptr;

    auto* const entry_ptr = new model::GameFile(can_path, game);
    m_game_entries[&game].emplace_back(entry_ptr);
    m_filepath_to_gamefile.emplace(can_path, entry_ptr);

    if (game.title().isEmpty()) {
        game.setTitle(entry_ptr->name())
            .setSortBy(entry_ptr->name());
    }

    return entry_ptr;
}

model::GameFile* SearchContext::game_add_uri(model::Game& game, QString uri)
{
    model::GameFile* const registered_ptr = gamefile_by_uri(uri);
    if (registered_ptr)
        return registered_ptr;

    auto* const entry_ptr = new model::GameFile(uri, game);
    entry_ptr->setUri(uri);
    m_game_entries[&game].emplace_back(entry_ptr);
    m_uri_to_gamefile.emplace(uri, entry_ptr);
    m_filepath_to_gamefile.emplace(::clean_abs_path(entry_ptr->fileinfo()), entry_ptr); // backwards compatibility with old relative path database
    return entry_ptr;
}

SearchContext& SearchContext::game_add_to(model::Game& game, model::Collection& collection)
{
    m_collection_games[&collection].emplace_back(&game);
    VEC_REMOVE_VALUE(m_parentless_games, &game);

    if (game.launchCmd().isEmpty())
        game.setLaunchCmd(collection.commonLaunchCmd());
    if (game.launchWorkdir().isEmpty())
        game.setLaunchWorkdir(collection.commonLaunchWorkdir());
    if (game.launchCmdBasedir().isEmpty())
        game.setLaunchCmdBasedir(collection.commonLaunchCmdBasedir());

    return *this;
}

void SearchContext::finalize_cleanup_games()
{
    // remove parentless games
    for (model::Game* const game_ptr : m_parentless_games) {
        Log::warning(LOGMSG("The game '%1' does not belong to any collections, ignored").arg(game_ptr->title()));
        m_game_entries.erase(game_ptr);
        delete game_ptr;
    }

    // Hide the systems that cannot run on this build (see the exclusion list in ponia_cores.h): their games are dropped here,
    // the collections that become empty are removed by the cleanup below. Games with their own launch command are kept
    // (so a Port is only shown when it has one).
    HashMap<model::Game*, std::vector<std::pair<QString, QString>>> collections_of;
    for (const auto& pair : m_collection_games) {
        for (model::Game* const game_ptr : pair.second)
            collections_of[game_ptr].emplace_back(pair.first->shortName(), pair.first->name());
    }
    std::vector<model::Game*> hidden_games;
    for (const auto& pair : m_game_entries) {
        model::Game* const game_ptr = pair.first;
        const bool has_launch_cmd = !game_ptr->launchCmd().isEmpty();
        const QFileInfo file = pair.second.empty() ? QFileInfo() : pair.second.front()->fileinfo();
        const std::string key = ponia::system_key_from_parts(game_ptr->extraMap(), file, collections_of[game_ptr]);
        // Ports are not supported: they are hidden even when they have a launch command of their own.
        // Other games with a launch command are kept; the rest are hidden when their system is not available here
        // (a collection whose games are all hidden disappears).
        if (key == "ports") {
            hidden_games.push_back(game_ptr);
            continue;
        }
        if (has_launch_cmd)
            continue;
        if (!key.empty() && ponia::system_hidden(key))
            hidden_games.push_back(game_ptr);
    }
    for (model::Game* const game_ptr : hidden_games) {
        m_game_entries.erase(game_ptr);
        delete game_ptr;
    }
    if (!hidden_games.empty())
        Log::info(LOGMSG("%1 games hidden: their system is not available on this build").arg(hidden_games.size()));

    // Remove entryless games
    for (auto& pair : m_collection_games) {
        std::vector<model::Game*>& game_list = pair.second;
        VEC_REMOVE_IF(game_list, [this](model::Game* const ptr){ return m_game_entries.count(ptr) == 0; });
    }

    // Remove empty game lists
    std::vector<model::Collection*> empty_list_keys;
    empty_list_keys.reserve(m_collection_games.size());
    for (auto& pair : m_collection_games) {
        if (pair.second.empty())
            empty_list_keys.push_back(pair.first);
    }
    for (model::Collection* const key : empty_list_keys)
        m_collection_games.erase(key);
}

void SearchContext::finalize_cleanup_collections()
{
    std::vector<model::Collection*> deleted_collections;

    // Find gameless collections
    for (const auto& pair : m_collections) {
        model::Collection* const coll_ptr = pair.second;

        const auto game_list_it = m_collection_games.find(coll_ptr);
        if (game_list_it != m_collection_games.cend())
            continue;

        Log::warning(LOGMSG("The collection '%1' has no valid games, ignored").arg(pair.first));
        deleted_collections.emplace_back(coll_ptr);
    }

    // Remove invalid collections
    for (model::Collection* const coll_ptr : deleted_collections) {
        m_collections.erase(coll_ptr->name());
        delete coll_ptr;
    }
}

void SearchContext::finalize_apply_lists()
{
    // Apply game entries
    for (auto& pair : m_game_entries) {
        Q_ASSERT(!pair.second.empty());
        pair.first->setFiles(std::move(pair.second));
    }

    // Apply collections to games
    HashMap<model::Game*, std::vector<model::Collection*>> game_collections;
    for (const auto& pair : m_collection_games) {
        for (model::Game* const game_ptr : pair.second)
            game_collections[game_ptr].emplace_back(pair.first);
    }
    for (auto& pair : game_collections) {
        VEC_REMOVE_DUPLICATES(pair.second);
        pair.first->setCollections(std::move(pair.second));
    }

    // Apply games to collections
    for (auto& pair : m_collection_games) {
        VEC_REMOVE_DUPLICATES(pair.second);
        pair.first->setGames(std::move(pair.second));
    }
}

std::pair<std::vector<model::Collection*>, std::vector<model::Game*>> SearchContext::finalize(QObject* const parent)
{
    // TODO: C++17

    finalize_cleanup_games();
    finalize_cleanup_collections();
    finalize_apply_lists();


    std::vector<model::Game*> games;
    games.reserve(m_game_entries.size());

    for (const auto& pair : m_game_entries) {
        model::Game& game = *pair.first;

        game.developerList().removeDuplicates();
        game.publisherList().removeDuplicates();
        game.genreList().removeDuplicates();
        game.tagList().removeDuplicates();

        games.emplace_back(pair.first);
    }
    if (parent) {
        for (model::Game* game : games) {
            game->moveToThread(parent->thread());
            game->setParent(parent);
        }
    }


    std::vector<model::Collection*> collections;
    collections.reserve(m_collections.size());
    for (auto& pair : m_collections)
        collections.emplace_back(pair.second);

    if (parent) {
        for (model::Collection* coll : collections) {
            coll->moveToThread(parent->thread());
            coll->setParent(parent);
        }
    }


    std::sort(collections.begin(), collections.end(), model::sort_collections);
    std::sort(games.begin(), games.end(), model::sort_games);

    return std::make_pair(std::move(collections), std::move(games));
}


SearchContext& SearchContext::enable_network()
{
    Q_ASSERT(!m_netman);

    if (!QSslSocket::supportsSsl()) {
        Log::warning(LOGMSG("Secure connection (SSL) support not available, downloading metadata is not possible"));
        return *this;
    }

    // TODO: C++14
    m_netman = utils::create_disc_cached_nam(this);
    return *this;
}

bool SearchContext::has_network() const
{
    return !!m_netman;
}

bool SearchContext::has_pending_downloads() const
{
    return m_pending_downloads > 0;
}

SearchContext& SearchContext::schedule_download(
    const QUrl& url,
    const std::function<void(QNetworkReply* const)>& on_finish_callback)
{
    Q_ASSERT(m_netman);
    Q_ASSERT(url.isValid());

    m_pending_downloads++;

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
#if (QT_VERSION >= QT_VERSION_CHECK(5, 15, 0))
    request.setTransferTimeout(10000);
#endif

    QNetworkReply* const reply = m_netman->get(request);
    emit downloadScheduled();

    QObject::connect(reply, &QNetworkReply::finished,
        this, [this, reply, on_finish_callback]{
            on_finish_callback(reply);
            m_pending_downloads--;
            emit downloadCompleted();
        });

    return *this;
}
} // namespace providers
