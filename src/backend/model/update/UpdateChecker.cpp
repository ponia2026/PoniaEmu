// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include "UpdateChecker.h"

#include "Log.h"
#include "model/internal/settings/Locales.h"
#include "ponia_version.h"
#ifdef Q_OS_ANDROID
#include "platform/AndroidHelpers.h"
#endif

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QVector>


namespace {
const QLatin1String DEFAULT_API("https://api.github.com/repos/ponia2026/PoniaEmu/releases/latest");
const QLatin1String LINUX_INSTALL_CMD("curl -fsSL https://raw.githubusercontent.com/ponia2026/PoniaEmu/qt6/etc/linux/install.sh | sh");

QString config_dir()
{
#ifdef Q_OS_ANDROID
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/poniaemu");
#endif
}

QString update_dir()
{
#ifdef Q_OS_ANDROID
    // Inside the app's own storage: the FileProvider can hand it to the system installer
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/update");
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/poniaemu/update");
#endif
}

// For testing against a local copy of a release: the environment variable PONIA_UPDATE_API, or the first line of
// update_api.txt in the config folder (~/.config/poniaemu/update_api.txt on Linux), replaces the GitHub API address.
// For a pre-release: https://api.github.com/repos/ponia2026/PoniaEmu/releases/tags/v1.1.0-rc1
// With such an address the checker is in test mode (see onReleaseJson).
QString api_url()
{
    QString url = qEnvironmentVariable("PONIA_UPDATE_API").trimmed();
    if (url.isEmpty()) {
        QFile f(config_dir() + QStringLiteral("/update_api.txt"));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            url = QString::fromUtf8(f.readLine()).trimmed();
    }
    return url.isEmpty() ? QString(DEFAULT_API) : url;
}

// End of the release file name for this system; empty when this system has no package
QString package_suffix()
{
    const QString arch = QSysInfo::buildCpuArchitecture();
#if defined(Q_OS_ANDROID)
    if (arch == QLatin1String("arm64")) return QStringLiteral("_v8a.apk");
    if (arch == QLatin1String("arm")) return QStringLiteral("_v7a.apk");
    return QString();
#elif defined(Q_OS_LINUX)
    if (arch == QLatin1String("x86_64")) return QStringLiteral("_linux-x86_64.tar.gz");
    if (arch == QLatin1String("arm64")) return QStringLiteral("_linux-arm64.tar.gz");
    // The 32-bit ARM packages are named after the Qt they are built against; the update has to be built against the same one
    // as this program, which is the Qt it was compiled with
    if (arch == QLatin1String("arm"))
        return QStringLiteral("_linux-armhf-qt%1.%2.tar.gz").arg(QT_VERSION_MAJOR).arg(QT_VERSION_MINOR);
    return QString();
#else
    Q_UNUSED(arch);
    return QString();
#endif
}

// "v1.2.3" or "1.2.3-rc" -> {1, 2, 3}
QVector<int> version_numbers(QString v)
{
    v = v.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V')))
        v.remove(0, 1);
    const int dash = v.indexOf(QLatin1Char('-'));
    if (dash >= 0)
        v.truncate(dash);
    QVector<int> out;
    for (const QString& part : v.split(QLatin1Char('.')))
        out << part.toInt();
    while (out.size() < 3)
        out << 0;
    return out;
}

bool is_newer(const QString& remote, const QString& local)
{
    const QVector<int> r = version_numbers(remote), l = version_numbers(local);
    for (int i = 0; i < qMin(r.size(), l.size()); ++i) {
        if (r[i] != l[i])
            return r[i] > l[i];
    }
    return r.size() > l.size();
}

// The "### What's new" section of the release notes, up to the next heading of the same or a higher level
// (its own sub-headings, such as "#### New", are part of it)
QString whats_new(const QString& body)
{
    QStringList out;
    int level = 0;   // heading level of the section, 0 = not inside
    for (const QString& raw : body.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        int hashes = 0;
        while (hashes < line.size() && line.at(hashes) == QLatin1Char('#'))
            ++hashes;
        const bool heading = hashes > 0 && hashes < line.size() && line.at(hashes) == QLatin1Char(' ');
        if (heading && level > 0 && hashes <= level)
            break;
        if (heading && level == 0) {
            if (line.contains(QLatin1String("what's new"), Qt::CaseInsensitive)
                || line.contains(QStringLiteral("what’s new"), Qt::CaseInsensitive))
                level = hashes;
            continue;
        }
        if (level > 0)
            out << line;
    }
    return out.join(QLatin1Char('\n')).trimmed();
}

QString sha256_of(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&f);
    return QString::fromLatin1(hash.result().toHex());
}

// SHA256SUMS.txt line "<hash>  <name>" (or "<hash> *<name>") for `name`; empty when not listed
QString expected_sha256(const QString& sums_path, const QString& name)
{
    QFile f(sums_path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        const int sp = line.indexOf(QLatin1Char(' '));
        if (sp <= 0)
            continue;
        QString file = line.mid(sp).trimmed();
        if (file.startsWith(QLatin1Char('*')))
            file.remove(0, 1);
        if (file == name)
            return line.left(sp).toLower();
    }
    return QString();
}
} // namespace


namespace model {

UpdateChecker::UpdateChecker(QObject* parent)
    : QObject(parent)
{}

QString UpdateChecker::currentVersion() const
{
    return QStringLiteral(PONIA_VERSION);
}

QString UpdateChecker::notes() const
{
    // The language of the app (zh-TW, pt-BR ...), then the language alone, then English, then the release notes
    const QString tag = Locales::currentTag();
    for (const QString& key : { tag, tag.section(QLatin1Char('-'), 0, 0), QStringLiteral("en") }) {
        const QString text = m_notes_by_lang.value(key);
        if (!text.isEmpty())
            return text;
    }
    return m_notes;
}

bool UpdateChecker::required() const
{
    if (m_postponed)
        return false;
    return m_state == QLatin1String("available") || m_state == QLatin1String("downloading")
        || m_state == QLatin1String("installing") || m_state == QLatin1String("restarting")
        || m_state == QLatin1String("error");
}

void UpdateChecker::setState(const QString& state, const QString& error)
{
    m_state = state;
    m_error = error;
    if (!error.isEmpty())
        Log::warning(LOGMSG("Update: %1").arg(error));
    emit changed();
}

void UpdateChecker::check()
{
    if (m_state != QLatin1String("idle"))
        return;
    if (package_suffix().isEmpty()) {
        Log::info(LOGMSG("Update: no packages are published for this system, not checking"));
        return;
    }
    if (!QDir().mkpath(update_dir()))
        return;

    m_state = QStringLiteral("checking");   // not shown: the dialog only appears when an update is found
    const QString url = api_url();
    Log::info(LOGMSG("Update: checking %1").arg(url));
    fetch(url, update_dir() + QStringLiteral("/release.json"), false,
          [this](const QString& error) { onReleaseJson(error); });
}

void UpdateChecker::onReleaseJson(const QString& error)
{
    m_state = QStringLiteral("idle");
    const QString json_path = update_dir() + QStringLiteral("/release.json");
    if (!error.isEmpty()) {   // offline or the server did not answer: stay quiet
        Log::info(LOGMSG("Update: check skipped (%1)").arg(error));
        QFile::remove(json_path);
        return;
    }

    QFile f(json_path);
    QJsonObject release;
    if (f.open(QIODevice::ReadOnly))
        release = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QFile::remove(json_path);

    const QString tag = release.value(QStringLiteral("tag_name")).toString();
    if (tag.isEmpty()) {
        Log::info(LOGMSG("Update: no release information in the answer"));
        return;
    }
    // Test mode (another release address was set, see api_url): pre-releases of the same version (v1.1.0-rc1, -rc2 ...)
    // carry the same program version, so there a package built from another commit also counts as an update.
    const bool testing = api_url() != QString(DEFAULT_API);
    const bool newer = is_newer(tag, currentVersion());
    const bool same_version = !newer && !is_newer(currentVersion(), tag);
    if (!newer && !(testing && same_version)) {
        Log::info(LOGMSG("Update: %1 is up to date (latest release: %2)").arg(currentVersion(), tag));
        return;
    }

    const QString suffix = package_suffix();
    m_asset_url.clear();
    m_sums_url.clear();
    m_whatsnew_url.clear();
    for (const QJsonValue& v : release.value(QStringLiteral("assets")).toArray()) {
        const QJsonObject asset = v.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
        if (name.endsWith(suffix) && m_asset_url.isEmpty()) {
            m_asset_name = name;
            m_asset_url = url;
        }
        else if (name == QLatin1String("SHA256SUMS.txt")) {
            m_sums_url = url;
        }
        else if (name == QLatin1String("whats-new.json")) {
            m_whatsnew_url = url;
        }
    }
    if (m_asset_url.isEmpty()) {
        Log::info(LOGMSG("Update: release %1 has no `*%2` package, not updating").arg(tag, suffix));
        return;
    }
    // File names end in <date>.<commit><suffix>: the same commit as this program means the same build
    if (!newer && m_asset_name.contains(QStringLiteral("." PONIA_GIT_SHORT) + suffix)) {
        Log::info(LOGMSG("Update: test mode, %1 is this build already").arg(m_asset_name));
        return;
    }
    if (!newer)
        Log::info(LOGMSG("Update: test mode, %1 is another build of the same version").arg(m_asset_name));

    m_latest = tag.startsWith(QLatin1Char('v')) ? tag.mid(1) : tag;
    m_notes = whats_new(release.value(QStringLiteral("body")).toString());
    m_notes_by_lang.clear();
    Log::info(LOGMSG("Update: %1 -> %2 (%3)").arg(currentVersion(), m_latest, m_asset_name));
    if (m_whatsnew_url.isEmpty()) {
        setState(QStringLiteral("available"));
        return;
    }

    // "What's new" in every language; without it the English part of the release notes is shown
    const QString path = update_dir() + QStringLiteral("/whats-new.json");
    fetch(m_whatsnew_url, path, false, [this, path](const QString& error) {
        QFile f(path);
        if (error.isEmpty() && f.open(QIODevice::ReadOnly)) {
            const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
            for (auto it = all.constBegin(); it != all.constEnd(); ++it)
                m_notes_by_lang.insert(it.key(), it.value().toString());
        }
        f.close();
        QFile::remove(path);
        if (!error.isEmpty())
            Log::info(LOGMSG("Update: no translated notes (%1)").arg(error));
        setState(QStringLiteral("available"));
    });
}

void UpdateChecker::start()
{
    if (m_state != QLatin1String("available") && m_state != QLatin1String("error")
        && m_state != QLatin1String("installing"))
        return;

    // The APK was already downloaded and checked, but the user left the system installer: just open it again
    if (m_state == QLatin1String("installing") && QFileInfo::exists(m_package_path)) {
        install();
        return;
    }

    m_progress = 0;
    emit progressChanged();
    setState(QStringLiteral("downloading"));

    if (m_sums_url.isEmpty()) {
        downloadPackage();
        return;
    }
    const QString sums_path = update_dir() + QStringLiteral("/SHA256SUMS.txt");
    QFile::remove(sums_path);
    fetch(m_sums_url, sums_path, false, [this](const QString& error) {
        if (!error.isEmpty()) {
            setState(QStringLiteral("error"), tr("Download failed: %1").arg(error));
            return;
        }
        downloadPackage();
    });
}

void UpdateChecker::downloadPackage()
{
    m_package_path = update_dir() + QLatin1Char('/') + m_asset_name;
    const QString part = m_package_path + QStringLiteral(".part");
    QFile::remove(part);
    fetch(m_asset_url, part, true, [this, part](const QString& error) {
        if (!error.isEmpty()) {
            QFile::remove(part);
            setState(QStringLiteral("error"), tr("Download failed: %1").arg(error));
            return;
        }
        const QString expected = expected_sha256(update_dir() + QStringLiteral("/SHA256SUMS.txt"), m_asset_name);
        if (!expected.isEmpty() && sha256_of(part) != expected) {
            QFile::remove(part);
            setState(QStringLiteral("error"), tr("The downloaded file is damaged. Please try again."));
            return;
        }
        QFile::remove(m_package_path);
        if (!QFile::rename(part, m_package_path)) {
            setState(QStringLiteral("error"), tr("Cannot write %1.").arg(m_package_path));
            return;
        }
        Log::info(LOGMSG("Update: downloaded %1%2").arg(m_package_path,
            expected.isEmpty() ? QStringLiteral(" (no checksum published)") : QStringLiteral(" (checksum OK)")));
        install();
    });
}

void UpdateChecker::install()
{
#if defined(Q_OS_ANDROID)
    const QString error = android::install_apk(m_package_path);
    if (!error.isEmpty()) {
        setState(QStringLiteral("error"), tr("Cannot open the installer: %1").arg(error));
        return;
    }
    // The system installer takes over; when it replaces the app, this process ends. If the user backs out of it,
    // the dialog stays and offers to open the installer again.
    setState(QStringLiteral("installing"));
#elif defined(Q_OS_LINUX)
    installLinux();
#else
    setState(QStringLiteral("error"), tr("Updating is not supported on this system."));
#endif
}

void UpdateChecker::installLinux()
{
    // The package holds bin/, lib/ and share/; the program runs from <prefix>/bin
    const QString prefix = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/.."));
    if (!QFileInfo(prefix + QStringLiteral("/bin")).isWritable() || !QFileInfo(prefix + QStringLiteral("/share")).isWritable()) {
        setState(QStringLiteral("error"),
            tr("No permission to write to %1. Update from a terminal with:\n%2").arg(prefix, QString(LINUX_INSTALL_CMD)));
        return;
    }

    setState(QStringLiteral("installing"));
    auto* tar = new QProcess(this);
    tar->setProcessChannelMode(QProcess::MergedChannels);
    connect(tar, &QProcess::finished, this, [this, tar, prefix](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromLocal8Bit(tar->readAll()).trimmed();
        tar->deleteLater();
        if (status != QProcess::NormalExit || code != 0) {
            setState(QStringLiteral("error"), tr("Installing failed: %1").arg(output.isEmpty() ? QString::number(code) : output));
            return;
        }
        QFile::remove(m_package_path);
        Log::info(LOGMSG("Update: installed %1 into %2, restarting").arg(m_latest, prefix));

        // Started by a systemd service (as on PoniaOS): a helper process would be stopped together with the service, and the
        // service is expected to start the program again (Restart=always), so just quit.
        if (qEnvironmentVariableIsSet("INVOCATION_ID")) {
            setState(QStringLiteral("restarting"));
            emit restartRequested();
            return;
        }
        // Start the new version once this process has ended (the display can only have one owner at a time)
        QStringList args { QStringLiteral("-c"),
            QStringLiteral("pid=$1; shift; while kill -0 \"$pid\" 2>/dev/null; do sleep 0.2; done; exec \"$@\""),
            QStringLiteral("poniaemu-restart"),
            QString::number(QCoreApplication::applicationPid()),
            QCoreApplication::applicationFilePath() };
        args << QCoreApplication::arguments().mid(1);
        if (!QProcess::startDetached(QStringLiteral("/bin/sh"), args)) {
            setState(QStringLiteral("error"), tr("The update is installed. Please start PoniaEmu again."));
            return;
        }
        setState(QStringLiteral("restarting"));
        emit restartRequested();
    });
    tar->start(QStringLiteral("tar"), { QStringLiteral("-xzf"), m_package_path, QStringLiteral("-C"), prefix });
}

void UpdateChecker::postpone()
{
    if (m_state != QLatin1String("error"))
        return;
    m_postponed = true;
    emit changed();
}

void UpdateChecker::fetch(const QString& url, const QString& dest_path, bool with_progress, Done done)
{
    m_done = std::move(done);
    m_fetch_progress = with_progress;

#ifdef Q_OS_ANDROID
    // Qt 6.4 on Android has no TLS backend without bundled OpenSSL: Java downloads it, this side polls.
    android::start_update_download(url, dest_path);
    if (!m_poll) {
        m_poll = new QTimer(this);
        m_poll->setInterval(250);
        connect(m_poll, &QTimer::timeout, this, &UpdateChecker::pollAndroid);
    }
    m_poll->start();
#else
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    m_out = new QFile(dest_path, this);
    if (!m_out->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_out;
        m_out = nullptr;
        const Done cb = std::move(m_done);
        cb(tr("Cannot write %1.").arg(dest_path));
        return;
    }

    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", QByteArrayLiteral("PoniaEmu/" PONIA_VERSION));
    req.setTransferTimeout(with_progress ? 30000 : 15000);   // time without any data, not the total time
    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (m_out && m_reply)
            m_out->write(m_reply->readAll());
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        if (m_fetch_progress && total > 0) {
            m_progress = qreal(got) / qreal(total);
            emit progressChanged();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        if (m_out) {
            m_out->write(reply->readAll());
            m_out->close();
            m_out->deleteLater();
            m_out = nullptr;
        }
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString error;
        if (reply->error() != QNetworkReply::NoError)
            error = reply->errorString();
        else if (http != 200)
            error = QStringLiteral("HTTP %1").arg(http);
        const Done cb = std::move(m_done);
        cb(error);
    });
#endif
}

void UpdateChecker::pollAndroid()
{
#ifdef Q_OS_ANDROID
    const QStringList p = android::poll_update_download().split(QLatin1Char('|'));
    if (p.size() < 4)
        return;
    const QString st = p[0];
    if (st == QLatin1String("running") || st == QLatin1String("idle")) {
        const qint64 got = p[1].toLongLong(), total = p[2].toLongLong();
        if (m_fetch_progress && total > 0) {
            m_progress = qreal(got) / qreal(total);
            emit progressChanged();
        }
        return;
    }
    m_poll->stop();
    const Done cb = std::move(m_done);
    cb(st == QLatin1String("error") ? p.mid(3).join(QLatin1Char('|')) : QString());
#endif
}

} // namespace model
