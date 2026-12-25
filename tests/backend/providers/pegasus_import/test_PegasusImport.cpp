// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include <QtTest/QtTest>

#include "providers/pegasus_import/PegasusImport.h"


class test_PegasusImport : public QObject {
    Q_OBJECT

private slots:
    void windows_pack();
    void android_pack();
    void plain_pegasus_untouched();
    void normalise_values();
    void continuation_lines();
    void arcade_genre_pack_joins_the_engine_collection();
    void arcade_hack_folder();
    void arcade_other_packs_untouched();
    void empty_values_are_dropped();
    void declared_core_is_kept();
};

void test_PegasusImport::declared_core_is_kept()
{
    QCOMPARE(pegasus_import::declared_core(QStringLiteral(
        "am start -e LIBRETRO /data/data/com.retroarch.aarch64/cores/mamearcade_libretro_android.so -e CONFIGFILE x")),
        QStringLiteral("mamearcade"));
    // "mame" alone is full MAME; the cores named after a MAME version keep their names
    QCOMPARE(pegasus_import::declared_core(QStringLiteral("retroarch.exe -L cores\\mame_libretro.dll \"{file.path}\"")),
             QStringLiteral("mamearcade"));
    QCOMPARE(pegasus_import::declared_core(QStringLiteral("-e LIBRETRO /x/mame2003_plus_libretro_android.so")),
             QStringLiteral("mame2003_plus"));
    QCOMPARE(pegasus_import::declared_core(QStringLiteral("-e LIBRETRO /x/mupen64plus_next_gles3_libretro_android.so")),
             QStringLiteral("mupen64plus_next"));
    QVERIFY(pegasus_import::declared_core(QStringLiteral("am start -e ROM {file.path}")).isEmpty());

    // The collection's core goes to its games; a game's own launch wins
    const QString text = QStringLiteral(
        "collection:动作街机\n"
        "launch: am start --user 0\n"
        "  -e LIBRETRO /data/data/com.retroarch.aarch64/cores/mamearcade_libretro_android.so\n"
        "\n"
        "game: A\n"
        "file: ddsomj.zip\n"
        "\n"
        "game: B\n"
        "file: b.zip\n"
        "launch: am start -e LIBRETRO /data/data/x/cores/fbneo_libretro_android.so\n");
    const QString out = pegasus_import::convert_if_foreign(text, nullptr, QStringLiteral("MAME ACT"));
    QVERIFY(out.contains(QLatin1String("collection: Arcade - MAME\r\n")));
    QVERIFY(out.contains(QLatin1String("file: ddsomj.zip\r\nx-core: mamearcade\r\n")));
    QVERIFY(out.contains(QLatin1String("file: b.zip\r\nx-core: fbneo\r\n")));
    QVERIFY(!out.contains(QLatin1String("launch")));

    // What an older import wrote is converted again; the new output, and files someone else wrote, are not
    QVERIFY(!pegasus_import::is_outdated_conversion(out));
    QString old = out;
    old.remove(QStringLiteral("x-core: mamearcade\r\n")).remove(QStringLiteral("x-core: fbneo\r\n"));
    QVERIFY(pegasus_import::is_outdated_conversion(old));
    QVERIFY(!pegasus_import::is_outdated_conversion(QStringLiteral("collection: Arcade - MAME\r\ngame: A\r\nfile: a.zip\r\n")));
}

void test_PegasusImport::windows_pack()
{
    const QString text = QString(QChar(0xFEFF)) + QStringLiteral(   // UTF-8 BOM, as some packs have
        "collection: ATARI\n"
        "sort-by: 063\n"
        "launch: \"{env.appdir}\\RetroArch\\retroarch.exe\" -L \"{env.appdir}\\RetroArch\\cores\\stella_libretro.dll\" \"{file.path}\"\n"
        "\n"
        "game: Pong\n"
        "file: Pong (USA).7z\n"
        "sort-by: 001\n");
    const QString out = pegasus_import::convert_if_foreign(text);
    QVERIFY(!out.isEmpty());
    QCOMPARE(out, QStringLiteral(
        "# Ponia metadata (Pegasus-compatible superset), one file per platform folder\r\n"
        "\r\n"
        "collection: ATARI\r\n"
        "sort-by: 063\r\n"
        "x-core: stella\r\n"
        "\r\n"
        "game: Pong\r\n"
        "file: Pong (USA).7z\r\n"
        "sort-by: 001\r\n"
        "x-core: stella\r\n"
        "\r\n"));
}

void test_PegasusImport::android_pack()
{
    const QString text = QStringLiteral(
        "collection: DOS\n"
        "launch: am start --user 0\n"
        "  -n com.retroarch.aarch64/com.retroarch.browser.retroactivity.RetroActivityFuture\n"
        "  -e ROM {file.path}\n"
        "\n"
        "game: Doom\n"
        "file: doom.zip\n"
        "launch:\n"
        "  am start --user 0\n"
        "  -e ROM {file.path}\n");
    const QString out = pegasus_import::convert_if_foreign(text);
    QVERIFY(!out.isEmpty());
    QVERIFY(!out.contains(QLatin1String("launch")));
    QVERIFY(!out.contains(QLatin1String("am start")));
    QVERIFY(out.contains(QLatin1String("game: Doom\r\nfile: doom.zip\r\n")));
}

void test_PegasusImport::plain_pegasus_untouched()
{
    const QString text = QStringLiteral(
        "collection: NES\n"
        "launch: fceux \"{file.path}\"\n"
        "\n"
        "game: Contra\n"
        "file: contra.nes\n");
    QVERIFY(pegasus_import::convert_if_foreign(text).isEmpty());
    QVERIFY(pegasus_import::convert_if_foreign(QStringLiteral("collection: NES\nextensions: nes\n")).isEmpty());
}

void test_PegasusImport::normalise_values()
{
    const auto sections = pegasus_import::parse(QStringLiteral(
        "collection: X\n"
        "launch: retroarch -L core {file.path}\n"
        "game: A\n"
        "release: 19960524\n"
        "releasedate: 1997-01-01\n"
        "rating: 0.85\n"
        "developer: N/A\n"
        "game: B\n"
        "releasedate: 96-5-24\n"
        "rating: 85\n"
        "game: C\n"
        "release: someday\n"
        "rating: great\n"));
    QStringList warnings;
    const auto out = pegasus_import::convert(sections, &warnings);
    QCOMPARE(out.size(), size_t(4));

    const auto& a = out[1].second;
    QCOMPARE(a.size(), size_t(3));   // game, release (first one kept), rating; N/A dropped
    QCOMPARE(a[1].first, QStringLiteral("release"));
    QCOMPARE(a[1].second, QStringLiteral("1996-05-24"));
    QCOMPARE(a[2].second, QStringLiteral("85%"));

    const auto& b = out[2].second;
    QCOMPARE(b[1].first, QStringLiteral("release"));
    QCOMPARE(b[1].second, QStringLiteral("1996-05-24"));
    QCOMPARE(b[2].second, QStringLiteral("85%"));

    const auto& c = out[3].second;   // not understood: release kept, rating kept as it was
    QCOMPARE(c[1].second, QStringLiteral("someday"));
    QCOMPARE(c[2].second, QStringLiteral("great"));
    QCOMPARE(warnings.size(), 2);
}

void test_PegasusImport::continuation_lines()
{
    const auto sections = pegasus_import::parse(QStringLiteral(
        "extensions: nes\n"
        "launch: retroarch\n"
        "game: A\n"
        "description: line one\n"
        "  line two\n"
        "# comment\n"
        "file: a.nes\n"));
    QCOMPARE(sections.size(), size_t(2));
    QCOMPARE(sections[0].first, QStringLiteral("collection"));   // keys before any section: implicit collection
    QCOMPARE(sections[1].second[1].second, QStringLiteral("line one\nline two"));

    const QString out = pegasus_import::dump(pegasus_import::convert(sections), QString());
    QVERIFY(out.contains(QLatin1String("description: line one\r\n  line two\r\n")));
}


void test_PegasusImport::arcade_genre_pack_joins_the_engine_collection()
{
    // A genre collection whose launch runs FBNeo, in a folder named after the engine
    const QString text = QStringLiteral(
        "collection:射击街机\n"
        "sort-by:003\n"
        "extensions: 7z, zip\n"
        "ignore-files: \n"
        "launch: am start --user 0\n"
        "  -e LIBRETRO /data/data/com.retroarch.aarch64/cores/fbneo_libretro_android.so\n"
        "\n"
        "game: 魂斗罗\n"
        "file: contra.zip\n"
        "genre: Shoot-'Em-Up\n");
    const QString out = pegasus_import::convert_if_foreign(text, nullptr, QStringLiteral("FBNEO STG V"));
    QVERIFY(!out.isEmpty());
    QVERIFY(out.contains(QLatin1String("collection: Arcade - FBNeo\r\n")));
    QVERIFY(out.contains(QLatin1String("shortname: FBNeo\r\n")));
    QVERIFY(out.contains(QLatin1String("sort-by: 012\r\n")));
    QVERIFY(!out.contains(QLatin1String("射击街机")));
    QVERIFY(!out.contains(QLatin1String("launch")));
    QVERIFY(!out.contains(QLatin1String("ignore-files")));   // it had no value
    QVERIFY(out.contains(QLatin1String("genre: Shoot-'Em-Up\r\n")));   // the genre of each game stays
}

void test_PegasusImport::arcade_hack_folder()
{
    const QString text = QStringLiteral(
        "collection: Beat 'em up\n"
        "launch: am start -e LIBRETRO /data/data/x/cores/mame2003_plus_libretro_android.so\n"
        "game: A\n"
        "file: a.zip\n");
    const QString out = pegasus_import::convert_if_foreign(text, nullptr, QStringLiteral("MAME ACT hack"));
    QVERIFY(out.contains(QLatin1String("collection: Arcade - MAME hack\r\n")));
    QVERIFY(out.contains(QLatin1String("shortname: MAME hack\r\n")));
    QVERIFY(out.contains(QLatin1String("sort-by: 011\r\n")));
}

void test_PegasusImport::arcade_other_packs_untouched()
{
    // A console pack keeps its name even when its folder is called something else
    const QString nes = QStringLiteral(
        "collection: FC\n"
        "launch: am start -e LIBRETRO /data/data/x/cores/fceumm_libretro_android.so\n"
        "game: A\nfile: a.nes\n");
    QVERIFY(pegasus_import::convert_if_foreign(nes, nullptr, QStringLiteral("FBNeo")).contains(QLatin1String("collection: FC\r\n")));

    // An FBNeo launch in a collection that is not arcade-named and in a folder that is not named after the engine is left alone
    const QString other = QStringLiteral(
        "collection: Favourites\n"
        "launch: am start -e LIBRETRO /data/data/x/cores/fbneo_libretro_android.so\n"
        "game: A\nfile: a.zip\n");
    QVERIFY(pegasus_import::convert_if_foreign(other, nullptr, QStringLiteral("Mixed")).contains(QLatin1String("collection: Favourites\r\n")));

    // Already in the engine's collection
    const QString done = QStringLiteral(
        "collection: Arcade - FBNeo\n"
        "launch: am start -e LIBRETRO /data/data/x/cores/fbneo_libretro_android.so\n"
        "game: A\nfile: a.zip\n");
    const QString out = pegasus_import::convert_if_foreign(done, nullptr, QStringLiteral("FBNeo"));
    QVERIFY(out.contains(QLatin1String("collection: Arcade - FBNeo\r\n")));
    QVERIFY(!out.contains(QLatin1String("shortname")));   // nothing was added
}

void test_PegasusImport::empty_values_are_dropped()
{
    const auto sections = pegasus_import::parse(QStringLiteral(
        "collection: X\n"
        "launch: retroarch\n"
        "ignore-files:\n"
        "game: A\n"
        "description:\n"
        "file: a.zip\n"));
    const auto out = pegasus_import::convert(sections);
    QCOMPARE(out[0].second.size(), size_t(1));   // collection only: launch and the empty ignore-files are gone
    QCOMPARE(out[1].second.size(), size_t(2));   // game, file: the empty description is gone
}

QTEST_MAIN(test_PegasusImport)
#include "test_PegasusImport.moc"
