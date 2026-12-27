// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include <QtTest/QtTest>

#include "providers/pegasus_metadata/ArcadeCollection.h"

using providers::pegasus::ArcadeTarget;
using providers::pegasus::arcade_target_for;


class test_ArcadeCollection : public QObject {
    Q_OBJECT

private slots:
    void own_folder_joins_the_engine_collection();
    void hack_folder_keeps_its_own_card();
    void fbneo_games();
    void mixed_engines_stay_apart();
    void games_without_a_system_stay_apart();
    void already_named_by_the_scheme();
    void several_collections_in_one_file();
    void other_systems_stay_apart();
};

void test_ArcadeCollection::own_folder_joins_the_engine_collection()
{
    ArcadeTarget t;
    QVERIFY(arcade_target_for("Arcade - PoniaIdent samples", "Arcade.Test", { "mame", "mame" }, 2, 1, t));
    QCOMPARE(t.name, QString("Arcade - MAME"));
    QCOMPARE(t.short_name, QString("MAME"));
    QCOMPARE(t.sort_by, QString("010"));
}

void test_ArcadeCollection::hack_folder_keeps_its_own_card()
{
    ArcadeTarget t;
    QVERIFY(arcade_target_for("My games", "MAME hack", { "mame" }, 1, 1, t));
    QCOMPARE(t.name, QString("Arcade - MAME hack"));
    QCOMPARE(t.sort_by, QString("011"));
}

void test_ArcadeCollection::fbneo_games()
{
    ArcadeTarget t;
    QVERIFY(arcade_target_for("Neo", "neo", { "fbneo", "FBNeo" }, 2, 1, t));
    QCOMPARE(t.name, QString("Arcade - FBNeo"));
    QCOMPARE(t.sort_by, QString("012"));
}

void test_ArcadeCollection::mixed_engines_stay_apart()
{
    ArcadeTarget t;
    QVERIFY(!arcade_target_for("Mixed", "x", { "mame", "fbneo" }, 2, 1, t));
}

void test_ArcadeCollection::games_without_a_system_stay_apart()
{
    ArcadeTarget t;
    QVERIFY(!arcade_target_for("Some", "x", { "mame" }, 2, 1, t));
    QVERIFY(!arcade_target_for("Some", "x", {}, 0, 1, t));
}

void test_ArcadeCollection::already_named_by_the_scheme()
{
    ArcadeTarget t;
    QVERIFY(!arcade_target_for("Arcade - MAME", "MAME", { "mame" }, 1, 1, t));
}

void test_ArcadeCollection::several_collections_in_one_file()
{
    ArcadeTarget t;
    QVERIFY(!arcade_target_for("A", "x", { "mame" }, 1, 2, t));
}

void test_ArcadeCollection::other_systems_stay_apart()
{
    ArcadeTarget t;
    QVERIFY(!arcade_target_for("NES", "x", { "nes" }, 1, 1, t));
}

QTEST_MAIN(test_ArcadeCollection)
#include "test_ArcadeCollection.moc"
