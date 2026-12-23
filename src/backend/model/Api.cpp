// Pegasus Frontend
// Copyright (C) 2017-2019  Mátyás Mustoha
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


#include "Api.h"

#include "AppSettings.h"
#include "Log.h"
#include "model/gaming/Assets.h"
#include "model/gaming/GameFile.h"

#include <QTimer>


namespace model {
ApiObject::ApiObject(const backend::CliArgs&, QObject* parent)
    : QObject(parent)
    , m_launch_game_file(nullptr)
    , m_collections(new CollectionListModel(this))
    , m_all_games(new GameListModel(this))
{
    connect(&m_memory, &model::Memory::dataChanged,
            this, &ApiObject::memoryChanged);

    // Once per run, after the event loop has started
    QTimer::singleShot(0, this, [this] { m_update.check(); });
}

void ApiObject::clearGameData()
{
    Q_ASSERT(m_collections);
    m_collections->update({});

    Q_ASSERT(m_all_games);
    m_all_games->update({});
}

void ApiObject::setGameData(std::vector<model::Collection*>&& collections, std::vector<model::Game*>&& games)
{
    Q_ASSERT(m_all_games && m_all_games->entries().empty());
    Q_ASSERT(m_collections && m_collections->entries().empty());

    QStringList preview_videos;
    for (model::Game* const game : std::as_const(games)) {
        game->moveToThread(thread());
        game->setParent(this);

        connect(game, &model::Game::launchFileSelectorRequested,
                this, &ApiObject::onGameFileSelectorRequested);
        connect(game, &model::Game::favoriteChanged,
                this, &ApiObject::onGameFavoriteChanged);

        for (model::GameFile* const gamefile : game->filesModel()->entries()) {
            connect(gamefile, &model::GameFile::launchRequested,
                    this, &ApiObject::onGameFileLaunchRequested);
        }

        preview_videos.append(game->assets().videoList());
    }

    for (model::Collection* const coll : std::as_const(collections)) {
        coll->moveToThread(thread());
        coll->setParent(this);
    }

    m_all_games->update(std::move(games));
    m_collections->update(std::move(collections));

    Log::info(LOGMSG("%1 games found").arg(m_all_games->count()));
    m_cores.scan(m_collections->entries());
    m_videoPosters.prefetch(preview_videos);
    emit gamedataReady();
}

void ApiObject::onGameFileSelectorRequested()
{
    auto game = static_cast<model::Game*>(QObject::sender());
    emit eventSelectGameFile(game);
}

void ApiObject::onGameFileLaunchRequested()
{
    if (m_launch_game_file)
        return;

    auto* const gamefile = static_cast<model::GameFile*>(QObject::sender());
    // Its core is not installed: the theme asks to download it instead (the player could not start anyway)
    if (m_cores.requestForGame(*gamefile))
        return;

    m_launch_game_file = gamefile;
    emit launchGameFile(m_launch_game_file);
}

void ApiObject::onGameLaunchOk()
{
    Q_ASSERT(m_launch_game_file);
    emit gameFileLaunched(m_launch_game_file);
}

void ApiObject::onGameLaunchError(QString msg)
{
    Q_ASSERT(m_launch_game_file);
    m_launch_game_file = nullptr;
    m_launch_error = msg;
    emit launchErrorChanged();
    emit eventLaunchError(msg);
}

void ApiObject::onPlayerStoppedWithProblem(QString msg)
{
    // No event here: the frontend is being rebuilt after the game, and it reads launchError when it is back
    m_launch_error = msg;
    emit launchErrorChanged();
}

void ApiObject::clearLaunchError()
{
    if (m_launch_error.isEmpty())
        return;
    m_launch_error.clear();
    emit launchErrorChanged();
}

void ApiObject::onGameProcessFinished()
{
    Q_ASSERT(m_launch_game_file);
    emit gameFileFinished(m_launch_game_file);
    m_launch_game_file = nullptr;
}

void ApiObject::onGameFavoriteChanged()
{
    emit favoritesChanged();
}

void ApiObject::onLocaleChanged()
{
    emit retranslationRequested();
}

void ApiObject::onThemeChanged(QString theme_dir)
{
    m_memory.changeTheme(theme_dir);
}

bool ApiObject::autoplayVideoPreviews() const
{
    return AppSettings::general.autoplay_video_previews;
}

void ApiObject::onAutoplayVideoPreviewsChanged()
{
    emit autoplayVideoPreviewsChanged();
}

bool ApiObject::compressColourRange() const
{
    return AppSettings::general.compress_colour_range;
}
} // namespace model
