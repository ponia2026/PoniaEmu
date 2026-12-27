// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include <QtTest/QtTest>

#include "providers/emuelec_import/EmuelecImport.h"


namespace {
void touch(const QString& path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}
} // namespace


class test_EmuelecImport : public QObject {
    Q_OBJECT

private slots:
    void gamelist_fields_and_images();
    void media_by_naming_convention();
    void gamelist_with_a_stray_ampersand();
    void game_cores_and_default();
    void files_the_gamelist_does_not_name();
    void folder_names();
};

void test_EmuelecImport::gamelist_fields_and_images()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + QStringLiteral("/fbneo");
    touch(dir + QStringLiteral("/mslug.zip"));
    touch(dir + QStringLiteral("/images/mslug-image.png"));
    touch(dir + QStringLiteral("/images/mslug-thumb.png"));
    touch(dir + QStringLiteral("/images/mslug-marquee.png"));
    touch(dir + QStringLiteral("/images/mslug-fanart.jpg"));
    touch(dir + QStringLiteral("/videos/mslug-video.mp4"));

    const QString gamelist = QStringLiteral(
        "<?xml version=\"1.0\"?>\n<gameList>\n"
        "\t<game>\n"
        "\t\t<path>./mslug.zip</path>\n"
        "\t\t<name>Metal Slug</name>\n"
        "\t\t<desc>First line.\n\n\t\tSecond paragraph.</desc>\n"
        "\t\t<image>./images/mslug-image.png</image>\n"
        "\t\t<video>./videos/mslug-video.mp4</video>\n"
        "\t\t<marquee>./images/mslug-marquee.png</marquee>\n"
        "\t\t<thumbnail>./images/mslug-thumb.png</thumbnail>\n"
        "\t\t<fanart>./images/mslug-fanart.jpg</fanart>\n"
        "\t\t<releasedate>19960418T000000</releasedate>\n"
        "\t\t<developer>Nazca</developer>\n"
        "\t\t<players>2</players>\n"
        "\t\t<rating>0.8</rating>\n"
        "\t</game>\n"
        "</gameList>\n");
    const QString out = emuelec_import::convert_system(dir, gamelist, QString(), {});
    QVERIFY(!out.isEmpty());
    QVERIFY(out.contains(QLatin1String("collection: Arcade - FBNeo\r\n")));
    QVERIFY(out.contains(QLatin1String("game: Metal Slug\r\nfile: mslug.zip\r\n")));
    QVERIFY(out.contains(QLatin1String("developer: Nazca\r\n")));
    QVERIFY(out.contains(QLatin1String("players: 2\r\n")));
    QVERIFY(out.contains(QLatin1String("release: 1996-04-18\r\n")));
    QVERIFY(out.contains(QLatin1String("rating: 80%\r\n")));
    QVERIFY(out.contains(QLatin1String("description: First line.\r\n  .\r\n  Second paragraph.\r\n")));
    // A thumbnail is the box, the image is the screenshot; marquee and video go as they are
    QVERIFY(out.contains(QLatin1String("assets.box_front: images/mslug-thumb.png\r\n")));
    QVERIFY(out.contains(QLatin1String("assets.screenshot: images/mslug-image.png\r\n")));
    QVERIFY(out.contains(QLatin1String("assets.logo: images/mslug-marquee.png\r\n")));
    // Fanart is not used: the gamelist names one, and the file is there, but only the four kinds above are written
    QVERIFY(!out.contains(QLatin1String("fanart")));
    QVERIFY(!out.contains(QLatin1String("background")));
    QVERIFY(out.contains(QLatin1String("assets.video: videos/mslug-video.mp4\r\n")));
    // The title is the gamelist's, not the file name's
    QVERIFY(!out.contains(QLatin1String("game: mslug\r\n")));
}

void test_EmuelecImport::media_by_naming_convention()
{
    // Files the gamelist does not name are found by their names: images/<game>-image|thumb|marquee.*, videos/<game>-video.*
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + QStringLiteral("/fbneo");
    touch(dir + QStringLiteral("/rtype.zip"));
    touch(dir + QStringLiteral("/images/rtype-image.png"));
    touch(dir + QStringLiteral("/images/rtype-thumb.png"));
    touch(dir + QStringLiteral("/images/rtype-marquee.png"));
    touch(dir + QStringLiteral("/images/rtype-fanart.jpg"));
    touch(dir + QStringLiteral("/videos/rtype-video.mp4"));
    touch(dir + QStringLiteral("/samsho.zip"));
    touch(dir + QStringLiteral("/images/SAMSHO-image.JPG"));   // the case of the names is not the same everywhere
    touch(dir + QStringLiteral("/other.zip"));
    touch(dir + QStringLiteral("/images/other2-image.png"));   // another game's file, not this one's

    // rtype is in the gamelist without media; samsho and other are not in it at all
    const QString gamelist = QStringLiteral(
        "<gameList><game><path>./rtype.zip</path><name>R-Type</name></game>"
        "<game><path>./gone.zip</path><name>Not here</name><image>./images/rtype-image.png</image></game></gameList>");
    const QString out = emuelec_import::convert_system(dir, gamelist, QString(), {});
    QVERIFY(out.contains(QLatin1String("game: R-Type\r\nfile: rtype.zip\r\n")));
    QVERIFY(out.contains(QLatin1String("assets.box_front: images/rtype-thumb.png\r\n")));
    QVERIFY(out.contains(QLatin1String("assets.screenshot: images/rtype-image.png\r\n")));
    QVERIFY(out.contains(QLatin1String("assets.logo: images/rtype-marquee.png\r\n")));
    QVERIFY(!out.contains(QLatin1String("rtype-fanart")));   // there is a fanart file, and it is left out
    QVERIFY(out.contains(QLatin1String("assets.video: videos/rtype-video.mp4\r\n")));
    QVERIFY(out.contains(QLatin1String("game: samsho\r\nfile: samsho.zip\r\nx-system: fbneo\r\nassets.box_front: images/SAMSHO-image.JPG\r\n")));
    QVERIFY(!out.contains(QLatin1String("other2")));
    QVERIFY(!out.contains(QLatin1String("Not here")));
}

void test_EmuelecImport::gamelist_with_a_stray_ampersand()
{
    // A gamelist edited by hand: a bare "&" and an entity XML does not define must not stop the list
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + QStringLiteral("/mame");
    touch(dir + QStringLiteral("/a&b.zip"));
    touch(dir + QStringLiteral("/c.zip"));
    touch(dir + QStringLiteral("/d.zip"));

    const QString gamelist = QStringLiteral(
        "<gameList>\n"
        "<game><path>./a&amp;b.zip</path><name>Rock &amp; Roll</name><desc>Q&A &nbsp; time</desc></game>\n"
        "<game><path>./c.zip</path><name><![CDATA[C <one>]]></name></game>\n"
        "<game><path>./d.zip</path><name>D&#33;</name></game>\n"
        "</gameList>\n");
    const QString out = emuelec_import::convert_system(dir, gamelist, QString(), {});
    QVERIFY(out.contains(QLatin1String("game: Rock & Roll\r\nfile: a&b.zip\r\n")));
    QVERIFY(out.contains(QLatin1String("description: Q&A &nbsp; time\r\n")));
    QVERIFY(out.contains(QLatin1String("game: C <one>\r\n")));
    QVERIFY(out.contains(QLatin1String("game: D!\r\n")));
}

void test_EmuelecImport::game_cores_and_default()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + QStringLiteral("/snes");
    touch(dir + QStringLiteral("/a.sfc"));
    touch(dir + QStringLiteral("/b.sfc"));

    const QString gamelist = QStringLiteral(
        "<gameList>\n"
        "<game><path>./a.sfc</path><name>A</name></game>\n"
        "<game><path>./b.sfc</path><name>B</name></game>\n"
        "</gameList>\n");
    QHash<QString, QString> cores;
    cores.insert(QStringLiteral("b.sfc"), QStringLiteral("snes9x2010"));
    const QString out = emuelec_import::convert_system(dir, gamelist, QStringLiteral("snes9x emuelec@v4.8"), cores);
    // The system default is the collection's; a game's own core is its x-core
    QVERIFY(out.contains(QLatin1String("x-core-default: snes9x emuelec@v4.8\r\n")));
    QVERIFY(out.contains(QLatin1String("game: B\r\nfile: b.sfc\r\nx-system: sfc\r\nx-core: snes9x2010\r\n")));
    QVERIFY(!out.contains(QLatin1String("game: A\r\nfile: a.sfc\r\nx-system: sfc\r\nx-core:")));
}

void test_EmuelecImport::files_the_gamelist_does_not_name()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString dir = tmp.path() + QStringLiteral("/fbneo");
    touch(dir + QStringLiteral("/listed.zip"));
    touch(dir + QStringLiteral("/Unlisted Game (World).zip"));
    touch(dir + QStringLiteral("/neogeo.zip"));        // a system set, not a game
    touch(dir + QStringLiteral("/readme.txt"));
    const QString gamelist = QStringLiteral("<gameList><game><path>./listed.zip</path><name>Listed</name></game></gameList>");
    const QString out = emuelec_import::convert_system(dir, gamelist, QString(), {});
    QVERIFY(out.contains(QLatin1String("game: Listed\r\nfile: listed.zip\r\n")));
    QVERIFY(out.contains(QLatin1String("game: Unlisted Game\r\nfile: Unlisted Game (World).zip\r\n")));
    QVERIFY(!out.contains(QLatin1String("neogeo.zip")));
    QVERIFY(!out.contains(QLatin1String("readme.txt")));
}

void test_EmuelecImport::folder_names()
{
    QCOMPARE(emuelec_import::platform_from_folder(QStringLiteral("famicom")), QStringLiteral("FC"));
    QCOMPARE(emuelec_import::platform_from_folder(QStringLiteral("megadrive")), QStringLiteral("MD"));
    QCOMPARE(emuelec_import::platform_from_folder(QStringLiteral("cps2")), QStringLiteral("FBNeo"));
    QCOMPARE(emuelec_import::platform_from_folder(QStringLiteral("arcade")), QStringLiteral("MAME"));
    QVERIFY(emuelec_import::platform_from_folder(QStringLiteral("somethingelse")).isEmpty());
    QVERIFY(emuelec_import::is_hack(QStringLiteral("nes hack")));
    QVERIFY(!emuelec_import::is_hack(QStringLiteral("nes")));
    QCOMPARE(emuelec_import::title_from(QStringLiteral("Sonic (USA) [!].zip")), QStringLiteral("Sonic"));
    QCOMPARE(emuelec_import::core_id(QStringLiteral("mame")), QStringLiteral("mamearcade"));
    QCOMPARE(emuelec_import::core_id(QStringLiteral("mame2003_plus")), QStringLiteral("mame2003_plus"));
}

QTEST_MAIN(test_EmuelecImport)
#include "test_EmuelecImport.moc"
