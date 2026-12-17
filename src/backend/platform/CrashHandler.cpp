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
#include <cstdio>

#if defined(__GLIBC__) || defined(__ANDROID__)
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
#if defined(__GLIBC__) || defined(__ANDROID__)
    // backtrace_symbols_fd() writes straight to the file descriptor, so it survives a broken heap.
    // The names come from the dynamic symbol table, which -rdynamic (see src/app/CMakeLists.txt) exports;
    // without it only the module and the offset are printed, and addr2line can still resolve them.
    void* frames[MAX_FRAMES];
    const int count = ::backtrace(frames, MAX_FRAMES);
    ::backtrace_symbols_fd(frames, count, STDERR_FILENO);
#else
    write_literal("(no backtrace support on this platform)\n");
#endif
}

void on_fatal_signal(int sig)
{
    static volatile sig_atomic_t already_crashed = 0;
    if (!already_crashed) {
        already_crashed = 1;
        write_literal("\n=== PoniaEmu crashed (");
        write_literal(sig == SIGSEGV ? "SIGSEGV" : sig == SIGABRT ? "SIGABRT"
                     : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL"
                     : sig == SIGFPE ? "SIGFPE" : "signal");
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
    const int signals[] = { SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE };
    for (const int sig : signals)
        std::signal(sig, on_fatal_signal);
}

} // namespace platform
