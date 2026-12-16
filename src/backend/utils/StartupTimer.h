// PoniaEmu
// Copyright (C) 2026 Equuleus Works
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.


#pragma once

#include "Log.h"

#include <QElapsedTimer>
#include <QString>


// One clock for the whole start, so the log lines can be compared between runs ("Startup: <step> at <ms>").
// The clock starts at its first use, which is the first statement of main(); anything before that (process
// creation, library loading) is only visible in the system log of the platform.
namespace startup {

inline qint64 ms()
{
    static QElapsedTimer timer;
    if (!timer.isValid())
        timer.start();
    return timer.elapsed();
}

inline void mark(const QString& step)
{
    Log::info(QStringLiteral("Startup: %1 at %2ms").arg(step, QString::number(ms())));
}

} // namespace startup
