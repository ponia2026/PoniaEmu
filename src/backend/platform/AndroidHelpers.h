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


#pragma once

#include <QString>


namespace android {

const char* jni_classname();

QString primary_storage_path();
QStringList storage_paths();
bool has_external_storage_access();

QStringList granted_paths();
void request_saf_permission(const std::function<void()>&);

// Unpack the bundled themes under assets/themes/ of the APK into themes_dir (only unpacked again when the version changed)
void install_bundled_themes(const QString& themes_dir);

// End this process and start the app again a moment later (used when switching themes, to avoid the QMediaPlayer destruction hang)
void restart_app();

QString run_am_call(const QStringList&);
// Built-in Libretro player: opens PlayerActivity (separate process). Returns an empty string on success, otherwise an error message.
QString launch_player(const QStringList&);
// Download a file through the system TLS (Java HttpURLConnection): the Qt 6.4 Android build has no usable TLS backend. After start, poll for the progress.
void start_download(const QString& url, const QString& dest_path);
QString poll_download();   // "state|done|total|error"
// The same, on a separate channel for the app update (so it never mixes with a core download)
void start_update_download(const QString& url, const QString& dest_path);
QString poll_update_download();
// Open the system installer for a downloaded APK. Returns an empty string on success, otherwise an error message.
QString install_apk(const QString& path);
QString to_content_uri(const QString&);
QString to_document_uri(const QString&);
// Write one frame of a video file (at time_us) as a JPEG of at most `width` pixels wide to out_path.
// `exact` takes the frame of that moment; otherwise the nearest key frame (much cheaper) is taken.
// Returns an empty string on success, otherwise the error.
QString grab_video_still(const QString& path, const QString& out_path, int width, qint64 time_us, bool exact = false);

// Tell the system that the frontend has drawn its first frame, so that Android 12 may take its splash screen away
// (MainActivity keeps it in front until then, because Qt paints white in the meantime).
void frontend_ready();

} // namespace android
