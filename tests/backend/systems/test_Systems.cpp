// SPDX-License-Identifier: GPL-2.0-or-later
// System alias -> system key -> core: pins the names used by the Ponia.Roms folder scheme.

#include <QtTest/QtTest>

#include "ponia_cores.h"
#include "ponia_systems.h"

#include <string>

class test_Systems : public QObject {
    Q_OBJECT

private slots:
    void folder_and_collection_names_data();
    void folder_and_collection_names();
    void core_for_system();
    void standalone_systems_have_no_builtin_core();
};

void test_Systems::folder_and_collection_names_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("key");

    // Atari: three folders, one system each; the collection name ATARI still means 2600
    QTest::newRow("atari2600") << "ATARI2600" << "atari2600";
    QTest::newRow("atari5200") << "ATARI5200" << "atari5200";
    QTest::newRow("atari7800") << "ATARI7800" << "atari7800";
    QTest::newRow("atari collection") << "ATARI" << "atari2600";
    QTest::newRow("a7800 alias") << "A7800" << "atari7800";
    // Arcade: split by engine, including the hack suffix
    QTest::newRow("fbneo") << "FBNeo" << "fbneo";
    QTest::newRow("fbneo hack") << "FBNeo hack" << "fbneo";
    QTest::newRow("mame") << "MAME" << "mame";
    QTest::newRow("mame hack") << "MAME hack" << "mame";
    QTest::newRow("legacy FBNEO ACT") << "FBNEO ACT" << "fbneo";
    // other folders
    QTest::newRow("fc hack") << "FC hack" << "fc";
    QTest::newRow("sfc hack") << "SFC hack" << "sfc";
    QTest::newRow("md") << "MD" << "genesis";
    QTest::newRow("md hack") << "MD hack" << "genesis";
    QTest::newRow("dreamcast") << "Dreamcast" << "dc";
    QTest::newRow("gamecube") << "GameCube" << "gc";
    // unknown names return an empty string (the next layer decides)
    QTest::newRow("unknown folder") << "Roms" << "";
    QTest::newRow("saturn") << "Saturn" << "saturn";
    QTest::newRow("psp") << "PSP" << "psp";
}

void test_Systems::folder_and_collection_names()
{
    QFETCH(QString, name);
    QFETCH(QString, key);
    QCOMPARE(QString::fromStdString(ponia::resolve_system(name.toStdString())), key);
}

namespace {
// The core tables differ per target; the checks name the target, so they give the same result on every build machine.
QString core_on(ponia::Target t, const char* sys)
{
    return QString::fromStdString(ponia::core_for_system_on(t, sys));
}
} // namespace

void test_Systems::core_for_system()
{
    constexpr auto T64 = ponia::Target::LinuxArm64;
    QCOMPARE(core_on(T64, "atari2600"), QStringLiteral("stella"));
    QCOMPARE(core_on(T64, "atari5200"), QStringLiteral("a5200"));
    QCOMPARE(core_on(T64, "atari7800"), QStringLiteral("prosystem"));
    QCOMPARE(core_on(T64, "fbneo"), QStringLiteral("fbneo"));
    // Full MAME (375 MB unpacked) is nobody's default any more: FBNeo recognises almost every romset it would
    QCOMPARE(core_on(T64, "mame"), QStringLiteral("fbneo"));
    QCOMPARE(core_on(ponia::Target::LinuxX64, "mame"), QStringLiteral("fbneo"));
    QCOMPARE(core_on(ponia::Target::AndroidV8a, "mame"), QStringLiteral("fbneo"));
    // 32-bit ARM, Linux and Android: the lighter mame2003_plus
    QCOMPARE(core_on(ponia::Target::LinuxArm32, "mame"), QStringLiteral("mame2003_plus"));
    QCOMPARE(core_on(ponia::Target::AndroidV7a, "mame"), QStringLiteral("mame2003_plus"));
    // so no target packs or downloads it on its own
    for (ponia::Target t : { ponia::Target::LinuxX64, ponia::Target::LinuxArm64, ponia::Target::LinuxArm32,
                             ponia::Target::AndroidV8a, ponia::Target::AndroidV7a }) {
        int n = 0;
        const ponia::SystemCore* systems = ponia::system_table(n);
        for (int i = 0; i < n; ++i)
            QVERIFY2(ponia::core_for_system_on(t, systems[i].sys) != "mamearcade", systems[i].sys);
    }
    // every matching core must be registered in the core table so the first download can find it
    for (const char* sys : { "atari5200", "atari7800" }) {
        const std::string cid = ponia::core_for_system_on(T64, sys);
        QVERIFY2(ponia::core_info(cid) != nullptr, sys);
        QVERIFY(!ponia::core_info(cid)->noncommercial);
    }
}

void test_Systems::standalone_systems_have_no_builtin_core()
{
    // No system uses a standalone emulator app: PSP uses libretro ppsspp, GameCube uses dolphin, Saturn uses yabasanshiro
    constexpr auto T64 = ponia::Target::LinuxArm64;
    QCOMPARE(core_on(T64, "psp"), QStringLiteral("ppsspp"));
    QVERIFY(ponia::standalone_launch_cmd("psp") == nullptr);
    QVERIFY(ponia::standalone_launch_cmd("gc") == nullptr);
    QCOMPARE(core_on(T64, "gc"), QStringLiteral("dolphin"));
    QVERIFY(ponia::standalone_launch_cmd("fc") == nullptr);
    QVERIFY(ponia::standalone_launch_cmd("saturn") == nullptr);
    QCOMPARE(core_on(T64, "saturn"), QStringLiteral("yabasanshiro"));
    // 32-bit ARM offers neither PSP nor GameCube
    QCOMPARE(core_on(ponia::Target::LinuxArm32, "psp"), QString());
    QCOMPARE(core_on(ponia::Target::LinuxArm32, "gc"), QString());
}

QTEST_MAIN(test_Systems)
#include "test_Systems.moc"
