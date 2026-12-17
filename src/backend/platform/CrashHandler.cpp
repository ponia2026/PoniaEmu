// PoniaEmu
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

#include "CrashHandler.h"

#include <csignal>
#include <cstddef>
#include <cstdio>

#if defined(__GLIBC__)
#include <execinfo.h>
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace {

constexpr int MAX_FRAMES = 64;

void write_literal(const char* text)
{
    // Not strlen(): this runs while the heap may already be corrupt.
    std::size_t len = 0;
    while (text[len])
        len++;
#if defined(__unix__) || defined(__APPLE__)
    const ssize_t ignored = ::write(STDERR_FILENO, text, len);
    (void)ignored;
#else
    std::fwrite(text, 1, len, stderr);
    std::fflush(stderr);
#endif
}

void print_backtrace()
{
#if defined(__GLIBC__)
    // backtrace_symbols_fd() writes straight to the file descriptor, so it survives a broken heap.
    // The names come from the dynamic symbol table, which -rdynamic (see the CMake files) exports;
    // without it only the module and the offset are printed, and addr2line can still resolve those.
    void* frames[MAX_FRAMES];
    const int count = ::backtrace(frames, MAX_FRAMES);
    ::backtrace_symbols_fd(frames, count, STDERR_FILENO);
#else
    write_literal("(no backtrace support on this platform)\n");
#endif
}

const char* signal_name(int sig)
{
    switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGABRT: return "SIGABRT";
        case SIGILL:  return "SIGILL";
        case SIGFPE:  return "SIGFPE";
#ifdef SIGBUS
        case SIGBUS:  return "SIGBUS";
#endif
        default:      return "signal";
    }
}

void on_fatal_signal(int sig)
{
    static volatile sig_atomic_t already_crashed = 0;
    if (!already_crashed) {
        already_crashed = 1;
        write_literal("\n=== crashed (");
        write_literal(signal_name(sig));
        write_literal("), backtrace of the dying thread: ===\n");
        print_backtrace();
        write_literal("=== end of backtrace ===\n");
    }

    // Keep the original behaviour (and the original exit status) for whoever watches the process.
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

} // namespace

namespace platform {

void install_crash_handler()
{
    std::signal(SIGSEGV, on_fatal_signal);
    std::signal(SIGABRT, on_fatal_signal);
    std::signal(SIGILL, on_fatal_signal);
    std::signal(SIGFPE, on_fatal_signal);
#ifdef SIGBUS
    std::signal(SIGBUS, on_fatal_signal);
#endif
}

} // namespace platform
