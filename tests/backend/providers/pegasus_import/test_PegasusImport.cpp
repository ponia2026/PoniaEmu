// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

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
};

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
        "\r\n"
        "game: Pong\r\n"
        "file: Pong (USA).7z\r\n"
        "sort-by: 001\r\n"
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


QTEST_MAIN(test_PegasusImport)
#include "test_PegasusImport.moc"
