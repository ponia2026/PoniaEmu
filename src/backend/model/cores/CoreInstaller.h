// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026
// First-run Libretro core downloader: finds the cores the collections need but the device lacks, asks the theme to
// show a consent dialog (api.cores.needed), downloads them from the Libretro buildbot and unpacks them into the
// cores directory that PoniaPlay searches.
#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>
#include <QString>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace model {
class Collection;
class GameFile;

class CoreInstaller : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool needed READ needed NOTIFY changed)               // show the consent dialog
    Q_PROPERTY(int missingCount READ missingCount NOTIFY changed)
    Q_PROPERTY(int totalKb READ totalKb NOTIFY changed)              // approximate download size
    Q_PROPERTY(QStringList missingNames READ missingNames NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)              // idle | downloading | done | error
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)  // 0..1 over all cores
    Q_PROPERTY(QString current READ current NOTIFY progressChanged)  // core being downloaded
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed)
    Q_PROPERTY(bool requested READ requested NOTIFY changed)         // the dialog was asked for by a game whose core is missing
    // Set by a theme that shows the download dialog; only then is a game with a missing core held back to ask again
    Q_PROPERTY(bool promptSupported READ promptSupported WRITE setPromptSupported NOTIFY changed)

public:
    explicit CoreInstaller(QObject* parent = nullptr);

    bool needed() const;
    int missingCount() const { return int(m_missing.size()); }
    int totalKb() const;
    QStringList missingNames() const;
    QString state() const { return m_state; }
    qreal progress() const { return m_progress; }
    QString current() const { return m_current; }
    QString errorText() const { return m_error; }
    bool requested() const { return m_requested; }
    bool promptSupported() const { return m_prompt_supported; }
    void setPromptSupported(bool);

    // Called when the game data is ready.
    void scan(const std::vector<model::Collection*>& collections);
    // Called before a game is launched. When it would start the built-in player with a core that is not installed,
    // the download dialog is shown again (even after an earlier "Later") and true is returned: do not launch.
    bool requestForGame(const model::GameFile& file);

    Q_INVOKABLE void start();     // user agreed: download everything that is missing
    Q_INVOKABLE void dismiss();   // user declined: do not ask again until the set of missing cores changes
    Q_INVOKABLE void acknowledge();   // user confirmed the "done" or "error" message: back to idle (the frontend is rebuilt after every game, so this must not live in the theme)

signals:
    void changed();
    void progressChanged();

private:
    void evaluate();                 // which of the systems seen by scan() lack their core
    void unpackBundled();            // Android: the cores that came with the APK (see CorePack.h), unpacked in the background
    void downloadNext();
    void onReplyFinished();
    void installZip(const QByteArray& zip);   // unpack + write the .so, then continue with the next core
    void installPack(const QByteArray& zip);  // store a data pack (a core's data files) as it is, then continue
    void finishDownload(const QByteArray& data);   // a core or a data pack, by the item being downloaded
    void pollAndroidDownload();
    void finish(const QString& state, const QString& error = QString());
    QString signature() const;

    QNetworkAccessManager* m_net = nullptr;
    QNetworkReply* m_reply = nullptr;
    std::vector<QString> m_missing;     // core ids
    QString m_state = QStringLiteral("idle");
    QString m_error;
    QString m_current;
    qreal m_progress = 0;
    int m_index = 0;
    bool m_declined = false;
    bool m_requested = false;
    bool m_prompt_supported = false;
    std::vector<QString> m_queue;
    QSet<QString> m_systems;           // the systems the games need, kept so the check can be made again once the bundled cores are unpacked
    bool m_unpacking = false;          // the bundled cores are being unpacked: nothing is "missing" before that is done
    QTimer* m_poll = nullptr;          // Android: polls the Java downloader
    QString m_zip_path;
};
} // namespace model
