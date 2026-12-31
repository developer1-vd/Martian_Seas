#include "crash.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <sstream>

#include "accounts.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <unistd.h>
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define MS_BACKTRACE 1
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
extern char** environ;
#endif

#ifndef MARTIAN_SEAS_VERSION
#define MARTIAN_SEAS_VERSION "dev"
#endif

namespace {

std::string crashPath() { return dataDir() + "/crash.txt"; }
std::string queuePath() { return dataDir() + "/crash_reports.txt"; }

// Everything the handler needs, made ready before any crash: it may not allocate.
char gPath[1024];
char gExe[2048];
long long gStartMs = 0;
bool gRestarted = false;
volatile std::sig_atomic_t gWritten = 0;  // the report is already written

long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
void put(int fd, const char* s) {
    size_t n = std::strlen(s);
    while (n > 0) {
        ssize_t w = write(fd, s, n);
        if (w <= 0) return;
        s += w, n -= size_t(w);
    }
}

const char* sigName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (a bad memory access)";
        case SIGABRT: return "SIGABRT (aborted)";
        case SIGFPE: return "SIGFPE (a maths error)";
        case SIGILL: return "SIGILL (a bad instruction)";
        case SIGBUS: return "SIGBUS (a bad memory access)";
        default: return "a signal";
    }
}

void restart() {
    // Not again if it crashed straight away, or if this game is already the restarted one:
    // a crash every start would otherwise loop.
    if (gRestarted || !gExe[0] || nowMs() - gStartMs < 5000) return;
    static char* env[1024];
    static char flag[] = "MARTIAN_SEAS_CRASHED=1";
    size_t n = 0;
    for (char** e = environ; e && *e && n < 1022; ++e) env[n++] = *e;
    env[n++] = flag;
    env[n] = nullptr;
    char* argv[] = {gExe, nullptr};
    execve(gExe, argv, env);
}

void onSignal(int sig) {
    int fd = gWritten ? -1 : open(gPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    gWritten = 1;
    if (fd >= 0) {
        put(fd, "Martian Seas " MARTIAN_SEAS_VERSION " crashed: ");
        put(fd, sigName(sig));
        put(fd, "\n");
#if defined(MS_BACKTRACE)
        void* frames[48];
        int k = backtrace(frames, 48);
        backtrace_symbols_fd(frames, k, fd);
#endif
        close(fd);
    }
    restart();
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

#if defined(_WIN32)
LONG WINAPI onException(EXCEPTION_POINTERS* ex) {
    HANDLE h = CreateFileA(gPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[256];
        DWORD code = ex && ex->ExceptionRecord ? ex->ExceptionRecord->ExceptionCode : 0;
        void* at = ex && ex->ExceptionRecord ? ex->ExceptionRecord->ExceptionAddress : nullptr;
        HMODULE base = GetModuleHandleA(nullptr);
        int n = std::snprintf(buf, sizeof buf, "Martian Seas " MARTIAN_SEAS_VERSION " crashed: exception 0x%08lx at %p (base %p)\n",
                              (unsigned long)code, at, (void*)base);
        DWORD w = 0;
        if (n > 0) WriteFile(h, buf, DWORD(n), &w, nullptr);
        CloseHandle(h);
    }
    if (!gRestarted && gExe[0] && nowMs() - gStartMs >= 5000) {
        SetEnvironmentVariableA("MARTIAN_SEAS_CRASHED", "1");
        STARTUPINFOA si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (CreateProcessA(gExe, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

}  // namespace

void installCrashHandler() {
#if !defined(__EMSCRIPTEN__)
    if (std::getenv("MARTIAN_SEAS_NO_CRASH_HANDLER")) return;
    std::snprintf(gPath, sizeof gPath, "%s", crashPath().c_str());
    gStartMs = nowMs();
    gRestarted = std::getenv("MARTIAN_SEAS_CRASHED") != nullptr;
#if defined(_WIN32)
    GetModuleFileNameA(nullptr, gExe, sizeof gExe - 1);
    SetUnhandledExceptionFilter(onException);
#else
#if defined(__APPLE__)
    uint32_t size = sizeof gExe;
    if (_NSGetExecutablePath(gExe, &size) != 0) gExe[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", gExe, sizeof gExe - 1);
    gExe[n > 0 ? n : 0] = 0;
#endif
    for (int sig : {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS}) signal(sig, onSignal);
#endif
    std::set_terminate([] {
        // an exception nobody caught: say what it was, then crash the usual way
        std::string what = "an exception";
        if (auto e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception& ex) {
                what = std::string("an exception: ") + ex.what();
            } catch (...) {
            }
        }
        if (FILE* f = std::fopen(gPath, "w")) {
            std::fprintf(f, "Martian Seas " MARTIAN_SEAS_VERSION " stopped on %s\n", what.c_str());
            std::fclose(f);
        }
        gWritten = 1;
#if !defined(_WIN32)
        restart();
#endif
        std::abort();
    });
#endif
}

bool takeCrashReport(std::string& text) {
    std::ifstream f(crashPath(), std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    f.close();
    std::remove(crashPath().c_str());
    text.clear();
    // keep file names but not the folders they are in (they can hold a user's name)
    std::string line;
    while (std::getline(ss, line)) {
        size_t paren = line.find('(');
        size_t cut = line.find_last_of("/\\", paren == std::string::npos ? std::string::npos : paren);
        if (cut != std::string::npos) line = line.substr(cut + 1);
        text += line + "\n";
    }
    if (text.size() > 6000) text.resize(6000);
    return true;
}

void queueCrashReport(const std::string& json) {
    std::ofstream f(queuePath(), std::ios::app | std::ios::binary);
    f << json << "\n";
}

std::string takeQueuedCrashReports() {
    std::ifstream f(queuePath(), std::ios::binary);
    if (!f) return "";
    std::stringstream ss;
    ss << f.rdbuf();
    f.close();
    std::remove(queuePath().c_str());
    return ss.str();
}

void requeueCrashReports(const std::string& lines) {
    if (lines.empty()) return;
    std::ofstream f(queuePath(), std::ios::app | std::ios::binary);
    f << lines;
}
