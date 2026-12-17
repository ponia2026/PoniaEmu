// Pegasus Frontend
// Copyright (C) 2017-2018  Mátyás Mustoha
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


#pragma once

#include "types/GamepadKeyId.h"
#include "types/KeyEventType.h"
#include "utils/HashMap.h"
#include "utils/NoCopyNoMove.h"

#include <QString>
#include <QVector>
#include <QKeySequence>
#include <functional>
#include <map>
#include <memory>

namespace providers { class Provider; }


namespace appsettings {

struct General {
    const QString DEFAULT_LOCALE;
    const QString DEFAULT_THEME;

    bool portable = false;
    bool fullscreen = true;
    bool mouse_support = true;
    bool verify_files = true;
    // Off by default: the game list is restored from the cache file, which is dropped as soon as the game
    // directories or the media in them change (see GameDataCache). A full scan at every launch costs several
    // seconds on a TV box, and only hides the list until it is done.
    // Stored under the key `rescan-on-launch`: every version up to 1.1.0 wrote the same setting as
    // `scan-on-launch` with `true` (that was the old default), so keeping the old name would let each upgraded
    // settings file override this default again. The old key is ignored on purpose.
    bool scan_on_launch = false;
#ifdef Q_OS_ANDROID
    // Android runs games as separate apps, so the frontend does not need to be torn down (and tearing it down
    // deadlocks in ~QMediaPlayer on Qt 6.4: the screen stays black after the game ends).
    int hide_delay_after_launch = -1; // seconds; negative: never hide
#else
    int hide_delay_after_launch = 0; // seconds; negative: never hide
#endif
    bool show_missing_games = false;
    // Play the selected game's preview video in the game page. On by default: it is what the game page is
    // for, and the pane shows the video's still until the player really runs. Themes may ignore this.
    bool autoplay_video_previews = true;
    // Squeeze the frontend's colours into 16..235 so a capture stick or a streaming tool that expands the
    // range back to 0..255 (OBS does, always) shows the theme as it was designed. It only helps when the box
    // sends full range down a chain that expands it a second time (the Allwinner H618 on Android 12 does),
    // so it stays off; the theme decides what to do with it. There is no settings menu entry for it yet:
    // write `general.compress-colour-range: true` in settings.txt and restart.
    bool compress_colour_range = false;
    QString locale;
    QString theme;

    General();
    NO_COPY_NO_MOVE(General)
};


class Keys {
public:
    Keys();
    NO_COPY_NO_MOVE(Keys)

    void add_key(KeyEvent, QKeySequence);
    void del_key(KeyEvent, const QKeySequence&);
    void clear(KeyEvent);
    void resetAll();

    const QVector<QKeySequence>& at(KeyEvent) const;
    const QVector<QKeySequence>& operator[](KeyEvent) const;

private:
    HashMap<KeyEvent, QVector<QKeySequence>, EnumHash> m_event_keymap;
};

} // namespace appsettings


struct AppSettings {
    static appsettings::General general;
    static appsettings::Keys keys;

    static void load_config();
    static void save_config();
    static void load_providers();
    static void parse_gamedirs(const std::function<void(const QString&)>&);

    static const std::vector<std::unique_ptr<providers::Provider>>& providers();
    static const std::map<QKeySequence, QString> gamepadButtonNames;
};
