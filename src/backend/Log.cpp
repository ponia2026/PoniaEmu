// Pegasus Frontend
// Copyright (C) 2017-2018  Mátyás Mustoha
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


#include "Log.h"

#include "AppSettings.h"
#include "Paths.h"

#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QTextStream>

#if defined(Q_OS_ANDROID) && defined(QT_DEBUG)
#include <android/log.h>
#endif // defined(Q_OS_ANDROID) && defined(QT_DEBUG)


LogSink::LogSink() = default;
LogSink::~LogSink() = default;


namespace logsinks {

class QtLog : public LogSink {
public:
    void info(const QString& msg) override {
        qInfo().noquote().nospace() << msg;
    }
    void warning(const QString& msg) override {
        qWarning().noquote().nospace() << msg;
    }
    void error(const QString& msg) override {
        qWarning().noquote().nospace() << msg;
    }
};


class Terminal : public LogSink {
public:
    Terminal()
        : m_stream(stdout)
    {
    }

    void info(const QString& msg) override {
        colorlog(m_pre_info, msg);
    }
    void warning(const QString& msg) override {
        colorlog(m_pre_warning, msg);
    }
    void error(const QString& msg) override {
        colorlog(m_pre_error, msg);
    }

private:
    QTextStream m_stream;

#ifdef Q_OS_WIN
    static constexpr auto m_pre_info = "[i]";
    static constexpr auto m_pre_warning = "[w]";
    static constexpr auto m_pre_error = "[e]";
    static constexpr auto m_fmt_reset = "";
#else
    static constexpr auto m_pre_info = "[i]";
    static constexpr auto m_pre_warning = "\x1b[93m[w]";
    static constexpr auto m_pre_error = "\x1b[91m[e]";
    static constexpr auto m_fmt_reset = "\x1b[0m";
#endif

    void colorlog(const char* const prefix, const QString& msg) {
        m_stream << prefix << QChar(' ') << msg << m_fmt_reset << Qt::endl;
    }
};


class LogFile : public LogSink {
public:
    LogFile()
        : m_file(default_log_path())
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            Log::warning(LOGMSG("Could not open `%1` for writing, file logging disabled.")
                         .arg(m_file.fileName()));
            return;
        }

        m_stream.setDevice(&m_file);
    }

    void info(const QString& msg) override {
        if (Q_UNLIKELY(!m_file.isOpen()))
            return;

        datelog(m_marker_info, msg);
        m_stream.flush();   // written at once: a log that only appears when the program ends cannot explain a hang or a dead input
    }
    void warning(const QString& msg) override {
        if (Q_UNLIKELY(!m_file.isOpen()))
            return;

        datelog(m_marker_warning, msg);
        m_stream.flush();
    }
    void error(const QString& msg) override {
        if (Q_UNLIKELY(!m_file.isOpen()))
            return;

        datelog(m_marker_error, msg);
        m_stream.flush();
    }

private:
    QFile m_file;
    QTextStream m_stream;

    static constexpr auto m_marker_info = "[i]";
    static constexpr auto m_marker_warning = "[w]";
    static constexpr auto m_marker_error = "[e]";

    QString default_log_path() {
        return paths::writableConfigDir() + QLatin1String("/lastrun.log");
    }

    void datelog(const char* const marker, const QString& msg) {
        m_stream << QDateTime::currentDateTime().toString(Qt::ISODate) << QChar(' ')
                 << marker << QChar(' ')
                 << msg << QChar('\n');
    }
};

#if defined(Q_OS_ANDROID) && defined(QT_DEBUG)
class AndroidLogcat : public LogSink {
public:
    AndroidLogcat() {}

    void info(const QString& msg) override {
        write_log(ANDROID_LOG_DEBUG, m_marker_info, msg);
    }
    void warning(const QString& msg) override {
        write_log(ANDROID_LOG_WARN, m_marker_warning, msg);
    }
    void error(const QString& msg) override {
        write_log(ANDROID_LOG_ERROR, m_marker_error, msg);
    }

private:
    static constexpr auto m_appname = "poniaemu";
    static constexpr auto m_marker_info = "[i] ";
    static constexpr auto m_marker_warning = "[w] ";
    static constexpr auto m_marker_error = "[e] ";

    void write_log(const int prio, const char* const prefix, const QString& msg) {
        const QString out = QLatin1String(prefix) + msg;
        __android_log_write(prio, m_appname, out.toLocal8Bit().constData());
    }
};
#endif // defined(Q_OS_ANDROID) && defined(QT_DEBUG)
} // namespace logsinks


namespace {

// Qt's eglfs backend never says the real reason when another program owns the display: it just fails every page flip and
// repeats the same warning for every frame, which buries the rest of the log. Report the cause once, then keep count.
struct QtMessageFilter {
    bool flip_reported = false;
    int flips_dropped = 0;
    bool no_hw_decoder_reported = false;
};

QtMessageFilter& qt_message_filter()
{
    static QtMessageFilter filter;
    return filter;
}

void on_qt_message(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    QtMessageFilter& filter = qt_message_filter();

    if (type == QtMsgType::QtWarningMsg) {
        if (msg.contains(QLatin1String("Could not queue DRM page flip"))
            || msg.contains(QLatin1String("Could not set DRM mode"))) {
            if (!filter.flip_reported) {
                filter.flip_reported = true;
                Log::warning(msg);
                Log::warning(QLatin1String("The display cannot be updated (see above); further messages of this kind are left out."));
                return;
            }
            ++filter.flips_dropped;
            if (filter.flips_dropped == 1000)
                Log::warning(QLatin1String("Still cannot update the display (1000 more warnings left out)"));
            return;
        }
    }

    // Qt Multimedia says "No HW decoder found" for every video it opens, which is several times a second while video previews play
    // on a device without hardware decoding. It is the normal case there, so it is said once.
    if (type == QtMsgType::QtInfoMsg && msg.contains(QLatin1String("No HW decoder found"))) {
        if (filter.no_hw_decoder_reported)
            return;
        filter.no_hw_decoder_reported = true;
    }

    const QString prepared_msg = qFormatLogMessage(type, context, msg);
    switch (type) {
        case QtMsgType::QtDebugMsg:
        case QtMsgType::QtInfoMsg:
            Log::info(prepared_msg);
            break;
        case QtMsgType::QtWarningMsg:
            Log::warning(prepared_msg);
            break;
        case QtMsgType::QtCriticalMsg:
        case QtMsgType::QtFatalMsg:
            Log::error(prepared_msg);
            break;
        default:
            Q_UNREACHABLE();
            break;
    }
}

} // namespace


std::vector<std::unique_ptr<LogSink>> Log::m_sinks {};

void Log::init(bool silent)
{
    if (!silent) {
        m_sinks.emplace_back(new logsinks::Terminal());
        #if defined(Q_OS_ANDROID) && defined(QT_DEBUG)
        m_sinks.emplace_back(new logsinks::AndroidLogcat);
        #endif // defined(Q_OS_ANDROID) && defined(QT_DEBUG)
    }

    m_sinks.emplace_back(new logsinks::LogFile());

    // redirect Qt messages to the Log too
    qInstallMessageHandler(on_qt_message);
}

void Log::init_qttest()
{
    // QtTests only notice messages made through QDebug
    m_sinks.emplace_back(new logsinks::QtLog());
}

void Log::close()
{
    m_sinks.clear();
}

#define FORALLSINK_CALLER(method) \
    void Log::method(const QString& message) \
    { \
        for (const auto& sink : m_sinks) \
            sink->method(message); \
    } \
    void Log::method(const QString& tag, const QString& message) \
    { \
        const QString combi_msg = QStringLiteral("%1: %2").arg(tag, message); \
        Log::method(combi_msg); \
    }
FORALLSINK_CALLER(info)
FORALLSINK_CALLER(warning)
FORALLSINK_CALLER(error)
