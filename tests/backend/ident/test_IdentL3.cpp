// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#include <QtTest/QtTest>

#include "IdentService.h"


class test_IdentL3 : public QObject {
    Q_OBJECT

private slots:
    void table_of_real_runs_is_read();
};

// The table of real runs built into the program is read: a romset that nothing else vouches for, but that the table records as
// started on one core, is answered with that core first and the answer says it comes from L3. The romset is one the table holds a
// single batch of runs for; if the table later holds more evidence for it, pick another one. Skipped in a build without PoniaIdent.
void test_IdentL3::table_of_real_runs_is_read()
{
    IdentService& service = IdentService::instance();
    service.preload();
    IdentService::Advice a;
    if (!service.advise(QStringLiteral("/roms/progear.zip"), "mame", IdentService::GameCores(), a))
        QSKIP("built without PoniaIdent");
    QVERIFY(!a.cores.empty());
    QCOMPARE(QString::fromStdString(a.cores.front()), QStringLiteral("mame2003_plus"));
    QCOMPARE(a.decided_by, QStringLiteral("L3"));
}

QTEST_MAIN(test_IdentL3)
#include "test_IdentL3.moc"
