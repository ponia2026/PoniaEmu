// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include <QtTest/QtTest>

#include "BiosFolder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>


namespace {
void touch(const QString& path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("x");
}
} // namespace


class test_BiosFolder : public QObject {
    Q_OBJECT

private slots:
    void bios_of_the_root();
    void single_system_folder_added();
    void nearest_root_wins();
    void ponia_roms_as_root();
    void ponia_roms_is_the_fallback();
    void file_outside_every_root();
    void nothing_found();
};

void test_BiosFolder::bios_of_the_root()
{
    // An EmuELEC drive added as a game folder: its bios sits beside the system folders
    QTemporaryDir t;
    touch(t.path() + "/EEROMS/fbneo/kof95.zip");
    touch(t.path() + "/EEROMS/bios/neogeo.zip");
    const QStringList roots { t.path() + "/EEROMS" };
    QCOMPARE(bios_folder::find(roots, t.path() + "/EEROMS/fbneo/kof95.zip"), t.path() + "/EEROMS/bios");
    // A game further down the tree, and a root written with a trailing slash
    touch(t.path() + "/EEROMS/fbneo/hack/a.zip");
    QCOMPARE(bios_folder::find({ t.path() + "/EEROMS/" }, t.path() + "/EEROMS/fbneo/hack/a.zip"), t.path() + "/EEROMS/bios");
}

void test_BiosFolder::single_system_folder_added()
{
    // Only one system folder was added: the tree's bios is beside it
    QTemporaryDir t;
    touch(t.path() + "/EEROMS/fbneo/kof95.zip");
    touch(t.path() + "/EEROMS/bios/neogeo.zip");
    QCOMPARE(bios_folder::find({ t.path() + "/EEROMS/fbneo" }, t.path() + "/EEROMS/fbneo/kof95.zip"), t.path() + "/EEROMS/bios");
}

void test_BiosFolder::nearest_root_wins()
{
    // Two roots, one inside the other: the one nearest to the game holds its tree
    QTemporaryDir t;
    touch(t.path() + "/card/EEROMS/mame/a.zip");
    QDir().mkpath(t.path() + "/card/bios");
    QDir().mkpath(t.path() + "/card/EEROMS/bios");
    const QStringList roots { t.path() + "/card", t.path() + "/card/EEROMS" };
    QCOMPARE(bios_folder::find(roots, t.path() + "/card/EEROMS/mame/a.zip"), t.path() + "/card/EEROMS/bios");
}

void test_BiosFolder::ponia_roms_as_root()
{
    QTemporaryDir t;
    touch(t.path() + "/Ponia.Roms/FC/a.zip");
    QDir().mkpath(t.path() + "/Ponia.Roms/BIOS");
    QCOMPARE(bios_folder::find({ t.path() + "/Ponia.Roms" }, t.path() + "/Ponia.Roms/FC/a.zip"), t.path() + "/Ponia.Roms/BIOS");
}

void test_BiosFolder::ponia_roms_is_the_fallback()
{
    // The root has no bios of its own: Ponia.Roms/BIOS next to it is used (the library keeps its BIOS beside the game folders)
    QTemporaryDir t;
    touch(t.path() + "/Games/FC/a.zip");
    QDir().mkpath(t.path() + "/Ponia.Roms/BIOS");
    QCOMPARE(bios_folder::find({ t.path() + "/Games" }, t.path() + "/Games/FC/a.zip"), t.path() + "/Ponia.Roms/BIOS");
}

void test_BiosFolder::file_outside_every_root()
{
    QTemporaryDir t;
    touch(t.path() + "/Other/FC/a.zip");
    QDir().mkpath(t.path() + "/Ponia.Roms/BIOS");
    QDir().mkpath(t.path() + "/Games/bios");
    // Not under any added folder: nothing is taken from them, the fallback finds Ponia.Roms/BIOS
    QCOMPARE(bios_folder::find({ t.path() + "/Games" }, t.path() + "/Other/FC/a.zip"), t.path() + "/Ponia.Roms/BIOS");
    // A folder whose name only starts like a root is not that root
    QCOMPARE(bios_folder::find({ t.path() + "/Oth" }, t.path() + "/Other/FC/a.zip"), t.path() + "/Ponia.Roms/BIOS");
}

void test_BiosFolder::nothing_found()
{
    QTemporaryDir t;
    touch(t.path() + "/Roms/FC/a.zip");
    QVERIFY(bios_folder::find({ t.path() + "/Roms" }, t.path() + "/Roms/FC/a.zip").isEmpty());
    QVERIFY(bios_folder::find({}, t.path() + "/Roms/FC/a.zip").isEmpty());
}

QTEST_MAIN(test_BiosFolder)
#include "test_BiosFolder.moc"
