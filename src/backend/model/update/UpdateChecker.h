// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QTimer;


namespace model {

// App update, checked once at startup against the latest GitHub release.
// No network, no newer release or no package for this system: nothing happens (only a log line).
// A newer release with a package for this system: the update is mandatory, the frontend shows its notes and only
// offers to update. If the update fails, the user may retry or go on and be asked again at the next start.
class UpdateChecker : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString state READ state NOTIFY changed)              // idle | checking | available | downloading | installing | restarting | error
    Q_PROPERTY(bool required READ required NOTIFY changed)           // show the update dialog
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)              // "What's new" part of the release notes (Markdown)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)  // 0..1 while downloading
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed)

public:
    explicit UpdateChecker(QObject* parent = nullptr);

    QString state() const { return m_state; }
    bool required() const;
    QString currentVersion() const;
    QString latestVersion() const { return m_latest; }
    QString notes() const;
    qreal progress() const { return m_progress; }
    QString errorText() const { return m_error; }

    void check();                 // called once at startup
    Q_INVOKABLE void start();     // download and install
    Q_INVOKABLE void postpone();  // only after a failure: go on with the old version for now

signals:
    void changed();
    void progressChanged();
    void restartRequested();      // the new version is installed (Linux): the frontend quits, a helper starts it again

private:
    using Done = std::function<void(const QString& error)>;
    void fetch(const QString& url, const QString& dest_path, bool with_progress, Done done);
    void pollAndroid();
    void onReleaseJson(const QString& error);
    void downloadPackage();
    void install();
    void installLinux();
    void setState(const QString& state, const QString& error = QString());

    QNetworkAccessManager* m_net = nullptr;
    QNetworkReply* m_reply = nullptr;
    QFile* m_out = nullptr;
    QTimer* m_poll = nullptr;
    Done m_done;
    bool m_fetch_progress = false;

    QString m_state = QStringLiteral("idle");
    QString m_error;
    QString m_latest;
    QString m_notes;                          // "What's new" from the release notes (English)
    QHash<QString, QString> m_notes_by_lang;  // from whats-new.json: locale tag -> text
    QString m_whatsnew_url;
    QString m_asset_name;
    QString m_asset_url;
    QString m_sums_url;
    QString m_package_path;
    qreal m_progress = 0;
    bool m_postponed = false;
};

} // namespace model
