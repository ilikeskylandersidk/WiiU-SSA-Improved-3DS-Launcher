// Messages, crash reports and the hooks the generated code calls when
// something is wrong. Everything also goes to ssaport.log next to the exe.
// Based on Tekken-Tag-2-Recompiled's diagnostics.cpp (MIT, see LICENSE).

#include "cafe/generated.h"
#include "cafe/ppc_ops.h"
#include "cafe/runtime.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <share.h>
#else
#include <signal.h>
#include <ucontext.h>
#endif
#include <cstdarg>
#include <filesystem>
#include <mutex>
#include <set>

#ifndef _WIN32
extern "C" const char __ehdr_start; // where the program is in memory (the linker's)
#endif

namespace cafe {
namespace {

thread_local PPCContext* t_current = nullptr;
std::mutex g_log_mutex;
std::mutex g_stop_mutex; // never released: only the first stop is reported
FILE* g_log = nullptr;

void write_line(const char* text) {
    std::lock_guard lock(g_log_mutex);
    std::fprintf(stderr, "%s\n", text);
    if (g_log) {
        std::fprintf(g_log, "%s\n", text);
        std::fflush(g_log);
    }
}

void print_backtrace(const PPCContext& ctx) {
    log("  guest call chain:");
    uint32_t frame = ctx.r[1];
    for (int depth = 0; depth < 24; ++depth) {
        if (!guest_memory_committed(frame, 8)) break;
        const uint32_t back = ppc::ld32(guest_base(), frame);
        if (back == 0 || back <= frame || !guest_memory_committed(back, 8)) break;
        log("    0x%08X", ppc::ld32(guest_base(), back + 4));
        frame = back;
    }
}

// Ends the whole process: guest threads cannot be unwound.
[[noreturn]] void end_process(const PPCContext* ctx) {
    if (ctx) {
        print_guest_state(*ctx);
    }
    std::fflush(stderr);
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), 1);
#endif
    std::_Exit(1);
}

#ifdef _WIN32
LONG WINAPI on_crash(EXCEPTION_POINTERS* info) {
    g_stop_mutex.lock();
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    const auto base = guest_base();
    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2 &&
        reinterpret_cast<uint8_t*>(record.ExceptionInformation[1]) >= base &&
        reinterpret_cast<uint8_t*>(record.ExceptionInformation[1]) < base + (uint64_t{1} << 32)) {
        log("STOPPED: access to unmapped guest memory 0x%08X",
            static_cast<uint32_t>(reinterpret_cast<uint8_t*>(record.ExceptionInformation[1]) - base));
    } else {
        log("STOPPED: host crash, exception 0x%08lX", record.ExceptionCode);
    }
    end_process(t_current);
}
#else
void on_crash(int signal, siginfo_t* info, void* context) {
    g_stop_mutex.lock();
    const auto* at = static_cast<uint8_t*>(info->si_addr);
    const auto base = guest_base();
    if (base && at >= base && at < base + (uint64_t{1} << 32)) {
        log("STOPPED: access to unmapped guest memory 0x%08X", static_cast<uint32_t>(at - base));
    } else {
        const auto pc = static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP];
        log("STOPPED: host crash, signal %d at address %p, code at 0x%llX", signal, info->si_addr,
            static_cast<unsigned long long>(pc) - reinterpret_cast<uintptr_t>(&__ehdr_start));
    }
    end_process(t_current);
}
#endif

} // namespace

void open_log() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto file = std::filesystem::path(exe).parent_path() / "ssaport.log";
#ifdef _WIN32
    // Others may read the log while the game runs.
    g_log = _wfsopen(file.c_str(), L"w", _SH_DENYWR);
#else
    g_log = _wfopen(file.c_str(), L"w");
#endif
}

void log(const char* format, ...) {
    char line[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    write_line(line);
}

PPCContext* current_context() { return t_current; }
void set_current_context(PPCContext* ctx) { t_current = ctx; }

void print_guest_state(const PPCContext& ctx) {
    log("  lr=0x%08X ctr=0x%08X r1=0x%08X r3=0x%08X r4=0x%08X r5=0x%08X r6=0x%08X", ctx.lr,
        ctx.ctr, ctx.r[1], ctx.r[3], ctx.r[4], ctx.r[5], ctx.r[6]);
    print_backtrace(ctx);
}

void fatal(const char* format, ...) {
    g_stop_mutex.lock();
    char line[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    write_line("STOPPED:");
    write_line(line);
    end_process(t_current);
}

void install_fault_handler() {
#ifdef _WIN32
    SetUnhandledExceptionFilter(on_crash);
#else
    struct sigaction action{};
    action.sa_sigaction = on_crash;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE}) sigaction(signal, &action, nullptr);
#endif
}

} // namespace cafe

// ------------------------------------------------- hooks for generated code
extern "C" {

void cafe_ppc_trap(cafe::PPCContext& ctx, uint32_t address) {
    cafe::set_current_context(&ctx);
    cafe::fatal("game trap instruction at 0x%08X (an assertion in game code)", address);
}

void cafe_ppc_illegal(cafe::PPCContext& ctx, uint32_t address, uint32_t word, const char* reason) {
    cafe::set_current_context(&ctx);
    cafe::fatal("cannot execute instruction 0x%08X at 0x%08X: %s", word, address, reason);
}

void cafe_ppc_null_call(cafe::PPCContext& ctx, uint32_t address) {
    cafe::set_current_context(&ctx);
    cafe::fatal("call to address 0 at 0x%08X", address);
}

void cafe_ppc_bad_return(cafe::PPCContext& ctx, uint32_t expected) {
    cafe::set_current_context(&ctx);
    cafe::fatal("a call returned to 0x%08X instead of 0x%08X", ctx.lr, expected);
}

// Wii U system timer: a quarter of the 248.625 MHz bus clock.
uint64_t cafe_ppc_timebase(void) {
    constexpr uint64_t kTimerHz = 62'156'250;
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    const uint64_t t = now.QuadPart, f = frequency.QuadPart;
    return t / f * kTimerHz + t % f * kTimerHz / f;
}

void cafe_unimplemented_import(cafe::PPCContext& ctx, const char* module, const char* name) {
    cafe::set_current_context(&ctx);
    // SSAPORT_SKIP_MISSING=1 is for scouting only: missing functions do nothing
    // and return 0, to show what the game asks for next. The game's behaviour
    // after the first one cannot be relied on.
    static const bool skip = std::getenv("SSAPORT_SKIP_MISSING") != nullptr;
    if (skip) {
        static std::mutex seen_mutex;
        static std::set<const char*> seen;
        std::lock_guard lock(seen_mutex);
        if (seen.insert(name).second) {
            cafe::log("skipped: %s.%s (from 0x%08X)", module, name, ctx.lr - 4);
        }
        ctx.r[3] = 0;
        return;
    }
    cafe::fatal("FIRST UNIMPLEMENTED SYSTEM FUNCTION: %s.%s\n  called from 0x%08X", module, name,
                ctx.lr - 4);
}

} // extern "C"
