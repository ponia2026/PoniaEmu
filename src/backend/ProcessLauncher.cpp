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


#include "ProcessLauncher.h"

#include "BiosFolder.h"
#include "IdentService.h"
#include "Log.h"
#include "ponia_systems.h"
#include "model/cores/GameSystem.h"
#include "ponia_cores.h"
#include "ScriptRunner.h"
#include "model/gaming/Collection.h"
#include "model/gaming/Game.h"
#include "model/gaming/GameFile.h"
#include "platform/TerminalKbd.h"
#include "utils/CommandTokenizer.h"
#include "utils/PathTools.h"

#ifdef Q_OS_ANDROID
#include "platform/AndroidHelpers.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <QRegularExpression>


namespace {
static constexpr auto SEPARATOR = "----------------------------------------";

void replace_env_vars(QString& param)
{
    const auto env = QProcessEnvironment::systemEnvironment();
    const QRegularExpression rx_env(QStringLiteral("{env.([^}]+)}"));

    auto match = rx_env.match(param);
    while (match.hasMatch()) {
        const int from = match.capturedStart();
        const int len = match.capturedLength();
        param.replace(from, len, env.value(match.captured(1)));

        const int match_offset = match.capturedStart() + match.capturedLength();
        match = rx_env.match(param, match_offset);
    }
}

void replace_variables(QString& param, const QFileInfo& finfo)
{
    const QString abs_path = finfo.absoluteFilePath();

#ifdef Q_OS_ANDROID
    const QString uri_str = android::to_content_uri(abs_path);
#else
    const QString uri_str = QUrl::fromLocalFile(abs_path).toString(QUrl::FullyEncoded);
#endif

    param
        .replace(QLatin1String("{file.path}"), ::pretty_path(finfo))
        .replace(QLatin1String("{file.uri}"), uri_str)
        .replace(QLatin1String("{file.name}"), finfo.fileName())
        .replace(QLatin1String("{file.basename}"), finfo.completeBaseName())
        .replace(QLatin1String("{file.dir}"), ::pretty_dir(finfo));

#ifdef Q_OS_ANDROID
    const QString document_uri_str = android::to_document_uri(abs_path);
    param.replace(QLatin1String("{file.documenturi}"), document_uri_str);
#endif

    replace_env_vars(param);
}

bool contains_slash(const QString& str)
{
    return str.contains(QChar('/')) || str.contains(QChar('\\'));
}

QString serialize_command(const QString& cmd, const QStringList& args)
{
    return (QStringList(QDir::toNativeSeparators(cmd)) + args).join(QLatin1String("`,`"));
}

QString processerror_to_string(QProcess::ProcessError error)
{
    switch (error) {
        case QProcess::FailedToStart:
            return LOGMSG("Could not launch `%1`. Either the program is missing, "
                          "or you don't have the permission to run it.");
        case QProcess::Crashed:
            return LOGMSG("The external program `%1` has crashed");
        case QProcess::Timedout:
            return LOGMSG("The command `%1` did not start in a reasonable amount of time");
        case QProcess::ReadError:
        case QProcess::WriteError:
            // We don't communicate with the launched process at the moment
            Q_UNREACHABLE();
            break;
        default:
            return LOGMSG("Running the command `%1` failed due to an unknown error");
    }
}

// What the person playing should read when the built-in player stops with one of its exit codes (see ponia_play.cpp).
// Empty = nothing to tell.
QString player_exit_message(int exitcode, const QStringList& missing_romsets = {})
{
    // The game was refused and PoniaIdent knows what it needs that is not there: name it instead of the general text
    if (exitcode == 42 && !missing_romsets.isEmpty()) {
        return QCoreApplication::translate("ProcessLauncher",
            "This game also needs %1, which was not found. Put %1 (.zip or .7z) next to the game or into the BIOS folder of your ROM folder, then try again.")
            .arg(missing_romsets.join(QStringLiteral(", ")));
    }
    switch (exitcode) {
        // Every text says what happened and what the person can do about it; there is no place to pick or install a core by hand,
        // so none of them sends the person there.
        case 2:
            return QCoreApplication::translate("ProcessLauncher",
                "This game needs an emulator that is missing, so it cannot start. Update or reinstall PoniaEmu, then try again.");
        case 3:
            return QCoreApplication::translate("ProcessLauncher",
                "This game's emulator could not be loaded; its file may be damaged. Reinstalling PoniaEmu usually fixes this.");
        case 4:
            return QCoreApplication::translate("ProcessLauncher",
                "The screen or sound could not be prepared for the game. Close other apps that use the display or audio, then try again.");
        case 5:
            return QCoreApplication::translate("ProcessLauncher",
                "The game file could not be opened. It may be damaged, made for another system, or stored where PoniaEmu cannot read it. Check the file, then try again.");
        case 6:
            return QCoreApplication::translate("ProcessLauncher",
                "This system needs a graphics chip with OpenGL ES 3, which this device does not have, so its games cannot run here.");
        case 42:
            return QCoreApplication::translate("ProcessLauncher",
                "This game could not be started: some of its files are missing or do not match, or the emulator does not support this version of the game. Try another, complete copy of the game.");
        default:
            return QString();
    }
}

#ifdef Q_OS_ANDROID
// Where the player leaves its exit code (src/libretro-host/player_main.cpp): <app files>/saves, the folder PlayerActivity gives it as --save-dir
QString player_exit_file()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/saves/.last_exit");
}
#endif

// The same for a program that did not start at all: the log keeps the technical sentence, the person playing gets this one.
QString start_failure_message(QProcess::ProcessError error)
{
    switch (error) {
        case QProcess::FailedToStart:
            return QCoreApplication::translate("ProcessLauncher",
                "The game could not be started: PoniaEmu could not find or run the program that runs it. Reinstall PoniaEmu, then try again.");
        case QProcess::Timedout:
            return QCoreApplication::translate("ProcessLauncher",
                "The game did not start in a reasonable time. Please try again.");
        default:
            return QCoreApplication::translate("ProcessLauncher",
                "The game could not be started because of an unknown problem. Please try again.");
    }
}

// The core fields of a game's metadata (PoniaIdent METADATA.md), as the metadata reader kept them: x-core, x-core-tested and the
// generator mark of the game, x-core-default of the game (the reader copies its file's collection default into it), else of a collection.
// An older file may have x-core in its collection block only: without a generator line that is a default anyway.
IdentService::GameCores game_cores(const model::Game& game)
{
    const auto first_of = [](const QVariantMap& extra, const char* key) {
        return extra.value(QString::fromLatin1(key)).toStringList().value(0).trimmed();
    };
    const QVariantMap& extra = game.extraMap();
    IdentService::GameCores out;
    out.core = first_of(extra, "core").toLower();
    out.core_default = first_of(extra, "core-default");
    out.core_tested = extra.value(QStringLiteral("core-tested")).toStringList().join(QLatin1Char('\n')).trimmed();
    out.has_generator = extra.contains(QStringLiteral("ponia-generator"));
    if (out.core_default.isEmpty()) {
        for (const model::Collection* coll : game.collectionsModel()->entries()) {
            out.core_default = first_of(coll->extraMap(), "core-default");
            if (out.core_default.isEmpty())
                out.core_default = first_of(coll->extraMap(), "core");
            if (!out.core_default.isEmpty())
                break;
        }
    }
    return out;
}

// The order of cores for an arcade ROM as player options (" --try-cores a,b,c"), empty when there is nothing to add: PoniaIdent's
// resolve_core over the game's metadata (L0, and L3 when the game carries its own runs) and the platform index (L1).
QString try_cores_option(const model::GameFile& file, const std::string& system_key)
{
    QString option;
    const QFileInfo info = file.fileinfo();
    IdentService::Advice advice;
    if (IdentService::instance().advise(info.absoluteFilePath(), system_key, game_cores(*file.parentGame()), advice)) {
        QStringList ids;
        for (const std::string& core : advice.cores)
            ids << QString::fromStdString(core);
        option = QStringLiteral(" --try-cores ") + ids.join(QLatin1Char(','));
        Log::info(LOGMSG("PoniaIdent: `%1` (platform `%2`, %3), cores to try: %4; %5 confidence, decided by %6: %7")
            .arg(info.fileName(),
                 advice.platform.isEmpty() ? QStringLiteral("unknown") : advice.platform,
                 advice.declared ? QStringLiteral("the metadata names a core") : QStringLiteral("nothing declared"),
                 ids.join(QStringLiteral(", ")),
                 advice.confidence.isEmpty() ? QStringLiteral("no") : advice.confidence,
                 advice.decided_by.isEmpty() ? QStringLiteral("-") : advice.decided_by,
                 advice.reason.isEmpty() ? QStringLiteral("-") : advice.reason));
    }
    return option;
}

// The romsets an arcade game needs that are kept in another folder of the collection, as player options (" --dep \"path\"" each);
// the ones found nowhere go to `missing`, so a failed start can name them.
QString needed_romsets_option(const model::GameFile& file, const std::string& system_key, QStringList& missing)
{
    const bool arcade = system_key == "mame" || system_key == "fbneo" || system_key == "neogeo"
                     || system_key == "cps1" || system_key == "cps2";
    if (!arcade)
        return QString();
    IdentService::Needs needs;
    if (!IdentService::instance().needs(file.fileinfo().absoluteFilePath(), needs))
        return QString();
    missing = needs.missing;
    QString option;
    for (const QString& path : needs.elsewhere)
        option += QStringLiteral(" --dep \"") + path + QLatin1Char('"');
    return option;
}

// The BIOS folder of the game as a player option (" --bios-dir \"path\""), empty when there is none: the BIOS folder of the tree the
// game lives in (the folder the person added holds the game), with Ponia.Roms/BIOS as the fallback (see BiosFolder.h). The player
// then does not have to guess it from the game's path.
QString bios_dir_option(const model::GameFile& file)
{
    const QString dir = bios_folder::find(file.fileinfo().absoluteFilePath());
    return dir.isEmpty() ? QString() : QStringLiteral(" --bios-dir \"") + dir + QLatin1Char('"');
}

#ifdef Q_OS_ANDROID
QString pretty_android_exception(const QString& error)
{
    if (error.startsWith(QLatin1String("android.content.ActivityNotFoundException"))) {
        return LOGMSG(
            "The Android activity you are trying to launch does not exist. "
            "Here is the full error message: %1"
        );
    }
    if (error.startsWith(QLatin1String("java.lang.SecurityException:"))) {
        return LOGMSG(
            "The Android system refused to run the launch command. "
            "This usually happens when you try to use native paths on Android 10 or later. "
            "Here is the full error message: %1"
        );
    }
    return LOGMSG("Failed to run the launch command: %1");
}

// What the person playing reads when Android could not start a game; the log keeps the technical text above.
QString android_launch_message(const QString& error)
{
    if (error.startsWith(QLatin1String("android.content.ActivityNotFoundException"))) {
        return QCoreApplication::translate("ProcessLauncher",
            "The app that should run this game is not installed on this device.");
    }
    if (error.startsWith(QLatin1String("java.lang.SecurityException:"))) {
        return QCoreApplication::translate("ProcessLauncher",
            "Android did not allow this game to be started. Games with their own launch command may not run on Android 10 or newer.");
    }
    return QCoreApplication::translate("ProcessLauncher",
        "The game could not be started. Please try again. (The technical details are written to the log.)");
}
#endif // Q_OS_ANDROID
} // namespace


namespace helpers {
QString abs_launchcmd(const QString& cmd, const QString& base_dir)
{
    Q_ASSERT(!cmd.isEmpty());

    if (!contains_slash(cmd))
        return cmd;

    return ::clean_abs_path(QFileInfo(base_dir, cmd));
}

QString abs_workdir(const QString& workdir, const QString& base_dir, const QString& fallback_workdir)
{
    if (workdir.isEmpty())
        return fallback_workdir;

    return ::clean_abs_path(QFileInfo(base_dir, workdir));
}
} // namespace helpers


ProcessLauncher::ProcessLauncher(QObject* parent)
    : QObject(parent)
    , m_process(nullptr)
    , m_waiting_after_teardown(false)
{}

void ProcessLauncher::onLaunchRequested(const model::GameFile* q_gamefile)
{
    Q_ASSERT(q_gamefile);

    const model::GameFile& gamefile = *q_gamefile;
    const model::Game& game = *gamefile.parentGame();
    m_missing_romsets.clear();

    QString launch_cmd_str = game.launchCmd();
    // No launch command given: known systems automatically use the built-in Libretro player (decided by the collection short name/name)
    if (launch_cmd_str.trimmed().isEmpty()) {
        const std::string key = ponia::system_key_for_game(game, &gamefile.fileinfo());
        if (!key.empty() && key != "ports") {   // Ports have no core; they need their own launch command
            const char* standalone = nullptr;
#ifdef Q_OS_ANDROID
            standalone = ponia::standalone_launch_cmd(key);   // PSP / GameCube: hand over to an installed standalone emulator app
            if (standalone && key == "psp") {
                // PPSSPP controls: mapped by "position" (south=✕ east=○ west=□ north=△), hotkeys SELECT+START quit / +R1 save state / +L1 load state; L2 alone = PPSSPP main menu (+X resolution / +Y FPS / +R2 fast forward / +L2 rewind cannot be done in PPSSPP, so they are dropped).
                // Only overwritten the first time a PSP game is launched from Ponia (it is not known when the user installs PPSSPP, and the user's own tweaks should not be wiped every time); changing the version number = overwrite once more.
                // Android key codes: A96 B97 X99 Y100 L1 102 R1 103 START108; on such gamepads "Back/Select" is often mapped to BACK(4) instead of SELECT(109) by the system key layout, so bind both;
                // L2/R2 are axes, not keys, on such gamepads: axis code = 4000 + axis number*2 (LTRIGGER=17 -> 4034, RTRIGGER=18 -> 4036).
                const QString marker = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/psp_controls_v3.done");
                if (!QFileInfo::exists(marker)) {
                    const char* ini =
                        "[ControlMapping]\n"
                        "Up = 10-4033,10-19\nDown = 10-4032,10-20\nLeft = 10-4031,10-21\nRight = 10-4030,10-22\n"
                        "Cross = 10-96\nCircle = 10-97\nSquare = 10-99\nTriangle = 10-100\n"
                        "Start = 10-108\nSelect = 10-4,10-109\nL = 10-102\nR = 10-103\n"
                        "An.Up = 10-4003\nAn.Down = 10-4002\nAn.Left = 10-4001\nAn.Right = 10-4000\n"
                        "Pause = 10-104,10-4034\nExit App = 10-4:10-108,10-109:10-108\n"
                        "Save State = 10-4:10-103,10-109:10-103\nLoad State = 10-4:10-102,10-109:10-102\n";
                    QDir().mkpath(QStringLiteral("/sdcard/PSP/SYSTEM"));
                    QFile f(QStringLiteral("/sdcard/PSP/SYSTEM/controls.ini"));
                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        f.write(ini); f.close();
                        QDir().mkpath(QFileInfo(marker).absolutePath());
                        QFile m(marker); if (m.open(QIODevice::WriteOnly)) m.close();
                    }
                }
            }
#endif
            if (standalone)
                launch_cmd_str = QString::fromUtf8(standalone);
            else
                launch_cmd_str = QStringLiteral("poniaplay --system ") + QString::fromStdString(key)
                               + QStringLiteral(" --content \"{file.path}\"")
                               + try_cores_option(gamefile, key)
                               + needed_romsets_option(gamefile, key, m_missing_romsets)
                               + bios_dir_option(gamefile);
        }
    }

    const QString raw_launch_cmd =
#if defined(Q_OS_LINUX) && defined(PEGASUS_INSIDE_FLATPAK)
        QLatin1String("flatpak-spawn --host ") + launch_cmd_str;
#else
        launch_cmd_str;
#endif


    // TODO: in the future, check the gamefile's own launch command first

    QStringList args = ::utils::tokenize_command(raw_launch_cmd);
    for (QString& arg : args)
        replace_variables(arg, gamefile.fileinfo());

    QString command = args.isEmpty() ? QString() : args.takeFirst();
    if (command.isEmpty()) {
        const QString message = LOGMSG("Cannot launch the game `%1` because there is no launch command defined for it.")
            .arg(game.title());
        Log::warning(message);
        emit processLaunchError(QCoreApplication::translate("ProcessLauncher",
            "This game cannot be started: its collection does not say which emulator to run it with."));
        return;
    }
    // Built-in Libretro player: the bare command `poniaplay` prefers the copy next to the main program (found wherever it is installed)
    if (command == QLatin1String("poniaplay")) {
        const QString sibling = QCoreApplication::applicationDirPath() + QLatin1String("/poniaplay");
        if (QFileInfo::exists(sibling))
            command = sibling;
    }
    command = helpers::abs_launchcmd(command, game.launchCmdBasedir());

#ifdef Q_OS_ANDROID
    const bool is_player = (command == QLatin1String("poniaplay"));   // built-in player: opens PlayerActivity
    const bool android_command_valid = is_player || command.toLower() == QLatin1String("am");
    const bool android_args_valid = is_player || (!args.isEmpty() && args.first().toLower() == QLatin1String("start"));
    if (!android_command_valid || !android_args_valid) {
        Log::warning(LOGMSG("Only 'am start' commands are supported at the moment"));
        emit processLaunchError(QCoreApplication::translate("ProcessLauncher",
            "This game's launch command is not supported on Android."));
        return;
    }
#endif

#ifdef Q_OS_WINDOWS
    const QFileInfo command_finfo(command);
    if (command_finfo.isShortcut()) {
        args = QStringList {
            QStringLiteral("/q"),
            QStringLiteral("/c"),
            command,
        } + args;
        command = QStringLiteral("cmd");
    }
#endif

    const QString default_workdir = contains_slash(command)
        ? QFileInfo(command).absolutePath()
        : gamefile.fileinfo().absolutePath();

    QString workdir = game.launchWorkdir();
    replace_variables(workdir, gamefile.fileinfo());
    workdir = helpers::abs_workdir(workdir, game.launchCmdBasedir(), default_workdir);


    beforeRun(gamefile.fileinfo().absoluteFilePath());
    runProcess(command, args, workdir);
}

void ProcessLauncher::runProcess(const QString& command, const QStringList& args, const QString& workdir)
{
    Log::info(LOGMSG("Executing command: [`%1`]").arg(serialize_command(command, args)));
    Log::info(LOGMSG("Working directory: `%3`").arg(::pretty_path(workdir)));

#ifndef Q_OS_ANDROID
    Q_ASSERT(!m_process);
    // When the frontend has to give up the screen (KMS/DRM consoles), that must be finished BEFORE the program starts: a program
    // that starts first (a small core loads in a blink) can find the screen still owned by the frontend, or have the frontend's
    // cleanup run over its picture. The Backend then calls startPending() when the screen is free.
    if (m_before_start) {
        m_pending_command = command;
        m_pending_args = args;
        m_pending_workdir = workdir;
        m_has_pending = true;
        if (m_before_start())
            return;
        m_has_pending = false;
    }
#endif
    startProcessNow(command, args, workdir);
}

void ProcessLauncher::startPending()
{
    if (!m_has_pending)
        return;
    m_has_pending = false;
    startProcessNow(m_pending_command, m_pending_args, m_pending_workdir);
#ifndef Q_OS_ANDROID
    // Same as when the frontend is torn down after the program started (onTeardownComplete): while the program has the screen
    // nothing else is processed, and the end of the program is reported from here.
    if (!m_process)   // it could not be started: processLaunchError was reported
        return;
    m_waiting_after_teardown = true;
    m_process->waitForFinished(-1);
    m_waiting_after_teardown = false;
    emit processFinished();
#endif
}

void ProcessLauncher::startProcessNow(const QString& command, const QStringList& args, const QString& workdir)
{
#ifndef Q_OS_ANDROID
    Q_ASSERT(!m_process);
    m_process = new QProcess(this);

    // set up signals and slots
    connect(m_process, &QProcess::started, this, &ProcessLauncher::onProcessStarted);
    connect(m_process, &QProcess::errorOccurred, this, &ProcessLauncher::onProcessError);
    connect(m_process, static_cast<void(QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, &ProcessLauncher::onProcessFinished);

    // run the command
    m_running_player = (QFileInfo(command).completeBaseName() == QLatin1String("poniaplay"));
    m_process->setProcessChannelMode(QProcess::ForwardedChannels);
    m_process->setInputChannelMode(QProcess::ForwardedInputChannel);
    m_process->setWorkingDirectory(workdir);
    m_process->start(command, args, QProcess::ReadOnly);
    m_process->waitForStarted(-1);

#else // Q_OS_ANDROID
    m_running_player = (command == QLatin1String("poniaplay"));
    if (m_running_player)
        QFile::remove(player_exit_file());   // what the last game left behind is not about this one
    const QString result = (command == QLatin1String("poniaplay"))
        ? android::launch_player(args)
        : android::run_am_call(args);
    if (result.isEmpty()) {
        emit processLaunchOk();
        Log::info(LOGMSG("Activity finished"));
    }
    else {
        const QString message = pretty_android_exception(result).arg(result);
        emit processLaunchError(android_launch_message(result));
        Log::warning(message);
        afterRun();
    }

#endif // Q_OS_ANDROID
}

void ProcessLauncher::onAndroidReturned()
{
#ifdef Q_OS_ANDROID
    // The built-in player is an activity of its own: it left its exit code in a file (player_main.cpp), the way the Linux process
    // would have reported it. A code that means a problem is worded for the player before the frontend is told the game is over.
    if (m_running_player) {
        m_running_player = false;
        const QString path = player_exit_file();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            const int code = QString::fromUtf8(file.readAll()).trimmed().toInt();
            file.close();
            QFile::remove(path);
            if (code != 0) {
                Log::warning(LOGMSG("The built-in player has finished with error code %1").arg(code));
                const QString text = player_exit_message(code, m_missing_romsets);
                if (!text.isEmpty())
                    emit playerStoppedWithProblem(text);
            }
        }
    }
#endif
    emit processFinished();
}

void ProcessLauncher::onTeardownComplete()
{
#ifndef Q_OS_ANDROID
    // the program may have finished while the delayed teardown was running,
    // in which case processFinished was already emitted
    if (!m_process)
        return;

    m_waiting_after_teardown = true;
    m_process->waitForFinished(-1);
    m_waiting_after_teardown = false;
#endif
    emit processFinished();
}

void ProcessLauncher::onProcessStarted()
{
    Q_ASSERT(m_process);
    Log::info(LOGMSG("Process %1 started").arg(m_process->processId()));
    Log::info(SEPARATOR);
    emit processLaunchOk();
}

void ProcessLauncher::onProcessError(QProcess::ProcessError error)
{
    Q_ASSERT(m_process);

    const QString message = processerror_to_string(error).arg(m_process->program());

    switch (m_process->state()) {
        case QProcess::Starting:
        case QProcess::NotRunning:
            // A program that crashes after it has started is reported here with the state already "not running", and finished()
            // follows: it does the cleanup. Cleaning up here as well would delete the process twice and take the frontend down with it.
            if (error == QProcess::Crashed) {
                Log::warning(message);
                emit processRuntimeError(message);
                break;
            }
            emit processLaunchError(start_failure_message(error));
            Log::warning(message);
            afterRun(); // finished() won't run
            break;

        case QProcess::Running:
            emit processRuntimeError(message);
            break;
    }
}

void ProcessLauncher::onProcessFinished(int exitcode, QProcess::ExitStatus exitstatus)
{
    Q_ASSERT(m_process);
    Log::info(SEPARATOR);

    switch (exitstatus) {
        case QProcess::NormalExit:
            if (exitcode == 0)
                Log::info(LOGMSG("The external program has finished cleanly"));
            else if (exitcode == 42)
                // poniaplay stopped before opening a window: the romset does not fit the core's version (files missing).
                // Nothing failed, so say what is actually wrong instead of only the number.
                Log::warning(QLatin1String("The game data does not match the emulator core (files of the romset are missing), "
                                           "the core's error page was skipped"));
            else
                Log::warning(LOGMSG("The external program has finished with error code %1").arg(exitcode));
            if (m_running_player && exitcode != 0) {
                const QString text = player_exit_message(exitcode, m_missing_romsets);
                if (!text.isEmpty())
                    emit playerStoppedWithProblem(text);
            }
            break;
        case QProcess::CrashExit:
            Log::warning(LOGMSG("The external program has crashed"));
            break;
    }

    afterRun();

    // if the frontend was kept alive, nobody else will report the finish
    if (!m_waiting_after_teardown)
        emit processFinished();
}

void ProcessLauncher::beforeRun(const QString& game_path)
{
    TerminalKbd::enable();
    ScriptRunner::run(ScriptEvent::PROCESS_STARTED, { game_path });
}

void ProcessLauncher::afterRun()
{
#ifndef Q_OS_ANDROID
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
#endif

    ScriptRunner::run(ScriptEvent::PROCESS_FINISHED);
    TerminalKbd::disable();
}
