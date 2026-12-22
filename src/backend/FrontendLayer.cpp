// Pegasus Frontend
// Copyright (C) 2017  Mátyás Mustoha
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


#include "FrontendLayer.h"

#include "Paths.h"
#include "imggen/BlurhashProvider.h"
#include "model/media/VideoPosterCache.h"
#include "utils/DiskCachedNAM.h"
#include "utils/StartupTimer.h"

#ifdef Q_OS_ANDROID
#include "platform/AndroidAppIconProvider.h"
#include "platform/AndroidHelpers.h"
#endif

#include <QFileInfo>
#include <QLibraryInfo>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickWindow>
#include <QWindow>
#include <memory>


namespace {

class DiskCachedNAMFactory : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager* create(QObject* parent) override;
};

QNetworkAccessManager* DiskCachedNAMFactory::create(QObject* parent)
{
    return utils::create_disc_cached_nam(parent);
}

} // namespace


FrontendLayer::FrontendLayer(QObject* const api_public, QObject* const api_private, QObject* parent)
    : QObject(parent)
    , m_api_public(api_public)
    , m_api_private(api_private)
    , m_engine(nullptr)
{
    // Note: the pointer to the Api is non-owning and constant during the runtime
}

void FrontendLayer::rebuild(bool after_game)
{
    Q_ASSERT(!m_engine);

    m_engine = new QQmlApplicationEngine(this);
    m_engine->addImportPath(QStringLiteral("lib/qml"));
    m_engine->addImportPath(QStringLiteral("qml"));
    // Modules emulating Qt 5 ones for older themes (see src/frontend/qmlcompat)
    m_engine->addImportPath(QStringLiteral("qrc:/qmlcompat"));
#ifdef Q_OS_ANDROID
    // On Android the plugins are libqml_*.so inside the APK, so the replacement qmldir of QtMultimedia must be the Android one (the plugin names differ)
    m_engine->addImportPath(QStringLiteral("qrc:/qmlcompat-android"));
#else
    // The replacement QtMultimedia module still loads the plugin of the real one.
    // Look for it in every import directory, keeping the import priority, so a bundled
    // Qt runtime (QML_IMPORT_PATH) wins over the system Qt that QLibraryInfo reports.
    // addPluginPath() prepends, so walk the list from the lowest priority entry.
    const QStringList import_dirs = m_engine->importPathList();
    for (auto it = import_dirs.crbegin(); it != import_dirs.crend(); ++it) {
        if (it->startsWith(QLatin1String("qrc:")) || it->startsWith(QLatin1Char(':')))
            continue;
        const QString dir = *it + QStringLiteral("/QtMultimedia");
        if (QFileInfo::exists(dir + QStringLiteral("/qmldir")))
            m_engine->addPluginPath(dir);
    }
#endif
    m_engine->setNetworkAccessManagerFactory(new DiskCachedNAMFactory);

    m_engine->addImageProvider(QStringLiteral("blurhash"), new BlurhashProvider);
    m_engine->addImageProvider(QStringLiteral("videoposters"), new model::VideoPosterProvider);
#ifdef Q_OS_ANDROID
    m_engine->addImageProvider(QStringLiteral("androidicons"), new AndroidAppIconProvider);
#endif

    m_engine->rootContext()->setContextProperty(QStringLiteral("api"), m_api_public);
    m_engine->rootContext()->setContextProperty(QStringLiteral("Api"), m_api_public);
    m_engine->rootContext()->setContextProperty(QStringLiteral("Internal"), m_api_private);
    m_engine->rootContext()->setContextProperty(QStringLiteral("PoniaAfterGame"), after_game);
    m_engine->load(QUrl(QStringLiteral("qrc:/frontend/main.qml")));

    // The time until the first frame is on the screen is what the user waits for: log it once per frontend.
    if (!m_engine->rootObjects().isEmpty()) {
        if (auto* window = qobject_cast<QQuickWindow*>(m_engine->rootObjects().constFirst())) {
            auto logged = std::make_shared<bool>(false);
            connect(window, &QQuickWindow::frameSwapped, this, [logged]{
                if (*logged)
                    return;
                *logged = true;
                startup::mark(QStringLiteral("first frame"));
#ifdef Q_OS_ANDROID
                // Until this point Qt only has white frames on the screen, so Android keeps its own splash screen in front
                android::frontend_ready();
#endif
                // The stills of the whole game list are collected only now, so that they do not hold up the start
                model::VideoPosterCache::allow_prefetch();
            });
        }
    }

    emit rebuildComplete();
}

void FrontendLayer::teardown()
{
    Q_ASSERT(m_engine);

    // signal forwarding
    connect(m_engine, &QQmlApplicationEngine::destroyed,
            this, &FrontendLayer::teardownComplete);

    m_engine->deleteLater();
    m_engine = nullptr;
}

void FrontendLayer::bringToFront()
{
    Q_ASSERT(m_engine);

    const auto root_objects = m_engine->rootObjects();
    if (root_objects.isEmpty())
        return;

    auto* const window = qobject_cast<QWindow*>(root_objects.first());
    if (!window)
        return;

    window->raise();
    window->requestActivate();
}

void FrontendLayer::clearCache()
{
    Q_ASSERT(m_engine);
    m_engine->clearComponentCache();
}
