// Pegasus Frontend
// Copyright (C) 2017-2019  Mátyás Mustoha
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


#include "DisplayRange.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>


namespace android {
namespace {

// Allwinner disp2 only; the file also carries the current range flag of the HDMI manager.
constexpr auto DISP_SYS_NODE = "/sys/class/disp/disp/attr/sys";

// The node is root-only, so the check and the switch both have to run through su. Prints a single word back.
// Note that dispconfig needs "rgb-8" (with the dash); "rgb8" silently does nothing.
constexpr auto CHECK_AND_FIX =
    "R=/sys/class/disp/disp/attr/sys; "
    "L=$(head -3 $R | grep 'mgr0:'); "
    "case \"$L\" in "
    "*\"range[full]\"*) echo OK; exit 0;; "
    "*\"range[limit]\"*) ;; "
    "*) echo UNKNOWN; exit 0;; "
    "esac; "
    "/vendor/bin/dispconfig -f yuv444-8 >/dev/null 2>&1; "
    "sleep 1; "
    "/vendor/bin/dispconfig -f rgb-8 >/dev/null 2>&1; "
    "L=$(head -3 $R | grep 'mgr0:'); "
    "case \"$L\" in *\"range[full]\"*) echo FIXED;; *) echo STILL-LIMITED;; esac";

QString su_path()
{
    // A regular PATH lookup finds nothing here: app processes get a reduced PATH and su lives in /system/xbin
    for (const char* path : {"/system/xbin/su", "/system/bin/su", "/sbin/su"}) {
        if (QFileInfo::exists(QString::fromLatin1(path)))
            return QString::fromLatin1(path);
    }
    return QStringLiteral("su");
}

} // namespace


void fix_hdmi_range_if_needed()
{
    if (!QFileInfo::exists(QString::fromLatin1(DISP_SYS_NODE)))
        return;

    // The switch blinks the picture for about a second, so it is done once the first frame is on the screen.
    QTimer::singleShot(1500, QCoreApplication::instance(), []{
        auto* proc = new QProcess;
        proc->setProcessChannelMode(QProcess::MergedChannels);

        QObject::connect(proc, &QProcess::finished, proc, [proc]{
            const QString answer = QString::fromLocal8Bit(proc->readAll()).trimmed();
            proc->deleteLater();

            if (answer == QLatin1String("FIXED"))
                qInfo().noquote() << "Display: the HDMI output was on limited range, switched it to full range.";
            else if (answer != QLatin1String("OK") && answer != QLatin1String("UNKNOWN"))
                qInfo().noquote() << "Display: could not set the HDMI range:" << answer;
        });
        QObject::connect(proc, &QProcess::errorOccurred, proc, [proc](QProcess::ProcessError){
            qInfo().noquote() << "Display: no usable su for the HDMI range check:" << proc->errorString();
            proc->deleteLater();
        });

        // The su of these boxes takes "su <uid> <command>" (su -c only works on the Magisk style ones)
        proc->start(su_path(), {QStringLiteral("0"), QStringLiteral("sh"), QStringLiteral("-c"),
                                 QString::fromLatin1(CHECK_AND_FIX)});
        QTimer::singleShot(10000, proc, [proc]{ proc->kill(); });   // a root prompt that nobody answers must not pile up
    });
}

} // namespace android
