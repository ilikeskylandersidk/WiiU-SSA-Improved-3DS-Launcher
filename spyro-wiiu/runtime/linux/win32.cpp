// The Linux side of include/windows.h.

#include <windows.h>

#include <dirent.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <csetjmp>
#include <ctime>
#include <filesystem>
#include <string>

namespace {

struct HostThread {
    pthread_t id{};
    LPTHREAD_START_ROUTINE start = nullptr;
    void* argument = nullptr;
    std::atomic<int> owners{2}; // the handle and the thread itself
    bool joined = false;
};

void release(HostThread* t) {
    if (--t->owners == 0) delete t;
}

// ExitThread leaves the same way: no destructors run, as on Windows.
thread_local std::jmp_buf t_exit;

void* thread_main(void* argument) {
    auto* t = static_cast<HostThread*>(argument);
    if (setjmp(t_exit) == 0) t->start(t->argument);
    release(t);
    return nullptr;
}

} // namespace

HANDLE CreateThread(void*, size_t stack_size, LPTHREAD_START_ROUTINE start, void* argument, DWORD, DWORD*) {
    auto* t = new HostThread;
    t->start = start;
    t->argument = argument;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    if (stack_size != 0) pthread_attr_setstacksize(&attributes, stack_size);
    const int error = pthread_create(&t->id, &attributes, thread_main, t);
    pthread_attr_destroy(&attributes);
    if (error == 0) return t;
    delete t;
    errno = error;
    return nullptr;
}

void ExitThread(DWORD) { std::longjmp(t_exit, 1); }

DWORD WaitForSingleObject(HANDLE thread, DWORD) {
    auto* t = static_cast<HostThread*>(thread);
    if (!t->joined) pthread_join(t->id, nullptr);
    t->joined = true;
    return 0;
}

BOOL CloseHandle(HANDLE thread) {
    auto* t = static_cast<HostThread*>(thread);
    if (!t->joined) pthread_detach(t->id);
    release(t);
    return TRUE;
}

HANDLE GetCurrentThread() { return nullptr; }

void SetThreadDescription(HANDLE, const wchar_t* name) {
    char text[16]{};
    for (int i = 0; i < 15 && name[i]; ++i) text[i] = static_cast<char>(name[i]);
    pthread_setname_np(pthread_self(), text);
}

BOOL SetThreadPriority(HANDLE, int priority) {
    return setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), priority < 0 ? 5 : 0) == 0;
}

unsigned long GetLastError() { return static_cast<unsigned long>(errno); }

ULONGLONG GetTickCount64() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<ULONGLONG>(now.tv_sec) * 1000 + static_cast<ULONGLONG>(now.tv_nsec) / 1000000;
}

void QueryPerformanceCounter(LARGE_INTEGER* out) {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    out->QuadPart = static_cast<int64_t>(now.tv_sec) * 1000000000 + now.tv_nsec;
}

void QueryPerformanceFrequency(LARGE_INTEGER* frequency) { frequency->QuadPart = 1000000000; }

void* VirtualAlloc(void* address, size_t size, DWORD what, DWORD) {
    if (what == MEM_RESERVE) {
        void* p = mmap(address, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        return p == MAP_FAILED ? nullptr : p;
    }
    // Whole pages, as Windows does it.
    const uintptr_t page = 0x1000, begin = reinterpret_cast<uintptr_t>(address) & ~(page - 1);
    const uintptr_t end = (reinterpret_cast<uintptr_t>(address) + size + page - 1) & ~(page - 1);
    return mprotect(reinterpret_cast<void*>(begin), end - begin, PROT_READ | PROT_WRITE) == 0 ? address : nullptr;
}

int MultiByteToWideChar(UINT, DWORD, const char* text, int, wchar_t* out, int size) {
    int n = 0;
    for (const auto* p = reinterpret_cast<const unsigned char*>(text); *p && n + 1 < size;) {
        uint32_t c = *p++;
        const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3Fu >> more;
        for (int i = 0; i < more && (*p & 0xC0) == 0x80; ++i) c = c << 6 | (*p++ & 0x3F);
        out[n++] = static_cast<wchar_t>(c);
    }
    out[n++] = 0;
    return n;
}

DWORD GetModuleFileNameW(void*, wchar_t* out, DWORD size) {
    std::error_code error;
    const std::wstring path = std::filesystem::read_symlink("/proc/self/exe", error).wstring();
    const size_t n = path.copy(out, size - 1);
    out[n] = 0;
    return static_cast<DWORD>(n);
}

FILE* _wfopen(const char* path, const wchar_t* mode) {
    std::string narrow;
    for (; *mode; ++mode) narrow += static_cast<char>(*mode);
    return std::fopen(path, (narrow + "e").c_str());
}
