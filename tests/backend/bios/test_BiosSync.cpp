// SPDX-License-Identifier: GPL-2.0-or-later
// Ponia.Roms/BIOS: folder lookup, linking into the system directory, routing of root-level zips, MAME staging directory.

#include <QtTest/QtTest>

#include "bios_sync.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace {
void touch(const QString& path, const QByteArray& data = "x")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
std::string s(const QString& q) { return q.toStdString(); }
} // namespace

class test_BiosSync : public QObject {
    Q_OBJECT
private slots:
    void find_roms_bios_folder();
    void find_emuelec_bios_folder();
    void find_explicit_wins();
    void find_none();
    void sync_tree_and_root_zips();
    void sync_keeps_user_files();
    void mame_stage();
};

void test_BiosSync::find_roms_bios_folder()
{
    QTemporaryDir t;
    touch(t.path() + "/Ponia.Roms/FBNeo/kof95.zip");
    QDir().mkpath(t.path() + "/Ponia.Roms/BIOS");
    QCOMPARE(QString::fromStdString(ponia::find_bios_dir(s(t.path() + "/Ponia.Roms/FBNeo/kof95.zip"), "")), t.path() + "/Ponia.Roms/BIOS");
}

void test_BiosSync::find_emuelec_bios_folder()
{
    // An EmuELEC / EmulationStation drive: bios next to the system folders, not inside Ponia.Roms
    QTemporaryDir t;
    touch(t.path() + "/EEROMS/fbneo/kof95.zip");
    touch(t.path() + "/EEROMS/bios/neogeo.zip");
    QCOMPARE(QString::fromStdString(ponia::find_bios_dir(s(t.path() + "/EEROMS/fbneo/kof95.zip"), "")), t.path() + "/EEROMS/bios");
    // A game in a folder below the system folder finds it too
    touch(t.path() + "/EEROMS/fbneo/hack/a.zip");
    QCOMPARE(QString::fromStdString(ponia::find_bios_dir(s(t.path() + "/EEROMS/fbneo/hack/a.zip"), "")), t.path() + "/EEROMS/bios");
    // A folder named bios inside the game's own folder is not the BIOS folder: a system may keep its own files there
    QTemporaryDir u;
    touch(u.path() + "/Roms/fbneo/a.zip");
    QDir().mkpath(u.path() + "/Roms/fbneo/bios");
    QVERIFY(ponia::find_bios_dir(s(u.path() + "/Roms/fbneo/a.zip"), "").empty());
    // The nearest wins: an EmuELEC bios folder before a Ponia.Roms folder further up
    QTemporaryDir v;
    touch(v.path() + "/EEROMS/mame/a.zip");
    QDir().mkpath(v.path() + "/EEROMS/bios");
    QDir().mkpath(v.path() + "/Ponia.Roms/BIOS");
    QCOMPARE(QString::fromStdString(ponia::find_bios_dir(s(v.path() + "/EEROMS/mame/a.zip"), "")), v.path() + "/EEROMS/bios");
}

void test_BiosSync::find_explicit_wins()
{
    QTemporaryDir t, u;
    QDir().mkpath(t.path() + "/Ponia.Roms/BIOS");
    QCOMPARE(QString::fromStdString(ponia::find_bios_dir(s(t.path() + "/Ponia.Roms/a/b.zip"), s(u.path()))), u.path());
}

void test_BiosSync::find_none()
{
    QTemporaryDir t;
    touch(t.path() + "/Roms/FC/a.zip");
    QVERIFY(ponia::find_bios_dir(s(t.path() + "/Roms/FC/a.zip"), "").empty());
}

void test_BiosSync::sync_tree_and_root_zips()
{
    QTemporaryDir t;
    touch(t.path() + "/bios/scph5501.bin", "ps1");
    touch(t.path() + "/bios/dc/dc_boot.bin", "dc");
    touch(t.path() + "/bios/neogeo.zip", "ng");
    touch(t.path() + "/bios/README.md", "doc");
    const QString sys = t.path() + "/sys";
    const int n = ponia::sync_bios(s(t.path() + "/bios"), s(sys));
    QVERIFY(n >= 5);
    QCOMPARE(QFile(sys + "/scph5501.bin").size(), 3);
    QCOMPARE(QFile(sys + "/dc/dc_boot.bin").size(), 2);
    QVERIFY(QFile::exists(sys + "/neogeo.zip"));
    QVERIFY(QFile::exists(sys + "/fbneo/neogeo.zip"));
    QVERIFY(QFile::exists(sys + "/mame2003-plus/neogeo.zip"));
    QVERIFY(!QFile::exists(sys + "/README.md"));
    // running again succeeds with the same result
    QVERIFY(ponia::sync_bios(s(t.path() + "/bios"), s(sys)) >= 5);
    QCOMPARE(QFile(sys + "/dc/dc_boot.bin").size(), 2);
}

void test_BiosSync::sync_keeps_user_files()
{
    QTemporaryDir t;
    touch(t.path() + "/bios/scph5501.bin", "from-bios");
    touch(t.path() + "/sys/scph5501.bin", "mine");
    ponia::sync_bios(s(t.path() + "/bios"), s(t.path() + "/sys"));
    QFile f(t.path() + "/sys/scph5501.bin");
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), QByteArray("mine"));
}

void test_BiosSync::mame_stage()
{
    QTemporaryDir t;
    touch(t.path() + "/roms/sf2.zip", "parent");
    touch(t.path() + "/roms/sf2m4.zip", "clone");
    touch(t.path() + "/bios/neogeo.zip", "ng");
    const std::string out = ponia::stage_mame_content(s(t.path() + "/roms/sf2m4.zip"), s(t.path() + "/bios"), s(t.path() + "/stage"));
    QCOMPARE(QString::fromStdString(out), t.path() + "/stage/sf2m4.zip");
    QVERIFY(QFile::exists(t.path() + "/stage/sf2m4.zip"));
    QVERIFY(QFile::exists(t.path() + "/stage/sf2.zip"));       // parent is carried along
    QVERIFY(QFile::exists(t.path() + "/stage/neogeo.zip"));    // BIOS is present too
    // A BIOS set next to the game is used before the one of the same name in the BIOS folder; the other BIOS sets still come from the folder
    touch(t.path() + "/own/neogeo.zip", "own");
    touch(t.path() + "/own/kof95.zip", "game");
    touch(t.path() + "/bios/stvbios.zip", "stv");
    const std::string own = ponia::stage_mame_content(s(t.path() + "/own/kof95.zip"), s(t.path() + "/bios"), s(t.path() + "/stage_own"));
    QCOMPARE(QString::fromStdString(own), t.path() + "/stage_own/kof95.zip");
    QFile staged(t.path() + "/stage_own/neogeo.zip");
    QVERIFY(staged.open(QIODevice::ReadOnly));
    QCOMPARE(staged.readAll(), QByteArray("own"));
    QVERIFY(QFile::exists(t.path() + "/stage_own/stvbios.zip"));
    // staging another game: links of the previous one must be removed
    touch(t.path() + "/roms2/other.zip", "o");
    ponia::stage_mame_content(s(t.path() + "/roms2/other.zip"), s(t.path() + "/bios"), s(t.path() + "/stage"));
    QVERIFY(!QFile::exists(t.path() + "/stage/sf2m4.zip"));
    QVERIFY(QFile::exists(t.path() + "/stage/other.zip"));
}

QTEST_MAIN(test_BiosSync)
#include "test_BiosSync.moc"
