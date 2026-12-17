// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>

#include "providers/GameDataCache.h"


class test_GameDataCache : public QObject
{
    Q_OBJECT

private slots:
    void missing_dir();
    void video_in_media_changes_fingerprint();
    void new_system_dir_changes_fingerprint();
    void unchanged_dir_keeps_fingerprint();
};


namespace {

// Directory timestamps may only have a coarse resolution on some filesystems
void next_timestamp()
{
    QThread::msleep(50);
}

bool write_file(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write("x");
    return true;
}

} // namespace


void test_GameDataCache::missing_dir()
{
    QVERIFY(GameDataCache::gameDirFingerprint(QStringLiteral("/no/such/dir/for/this/test")).isEmpty());
}


// A video added to a game that is already known touches only media/<title>, not media itself
void test_GameDataCache::video_in_media_changes_fingerprint()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("media/Sonic")));
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("Sonic")));

    const QJsonObject before = GameDataCache::gameDirFingerprint(tmp.path());
    QVERIFY(!before.isEmpty());

    next_timestamp();
    QVERIFY(write_file(QDir(tmp.path()).filePath(QStringLiteral("media/Sonic/video.mp4"))));

    const QJsonObject after = GameDataCache::gameDirFingerprint(tmp.path());
    QVERIFY(before != after);
}


// A game that is added as a new directory
void test_GameDataCache::new_system_dir_changes_fingerprint()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("Sonic")));

    const QJsonObject before = GameDataCache::gameDirFingerprint(tmp.path());
    QVERIFY(!before.isEmpty());

    next_timestamp();
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("Knuckles")));

    QVERIFY(before != GameDataCache::gameDirFingerprint(tmp.path()));
}


void test_GameDataCache::unchanged_dir_keeps_fingerprint()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("media/Sonic")));

    QVERIFY(GameDataCache::gameDirFingerprint(tmp.path()) == GameDataCache::gameDirFingerprint(tmp.path()));
}


QTEST_MAIN(test_GameDataCache)
#include "test_GameDataCache.moc"
