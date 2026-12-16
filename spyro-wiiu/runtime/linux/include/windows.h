#pragma once

// The small part of the Windows API that the shared parts of the runtime use,
// for the Linux build (win32.cpp). Only what is needed, and only as far as it
// is needed: this is not a general replacement.

#include <cstdint>
#include <cstddef>
#include <cwchar>

#define WINAPI
#define CALLBACK
#define MAX_PATH 4096
#define INFINITE 0xFFFFFFFFu
#define FALSE 0
#define TRUE 1

using BYTE = uint8_t;
using BOOL = int;
using UINT = uint32_t;
using DWORD = uint32_t;
using ULONG = uint32_t;
using LONG = int32_t;
using ULONGLONG = uint64_t;
using ULONG_PTR = uintptr_t;
using HANDLE = void*;
using PUCHAR = unsigned char*;
using NTSTATUS = int32_t;
using LPTHREAD_START_ROUTINE = DWORD (*)(void*);
using HWND = struct HWND__*;
union LARGE_INTEGER {
    int64_t QuadPart;
};
struct RECT {
    LONG left, top, right, bottom;
};

// Threads. Handles are only good for WaitForSingleObject and CloseHandle.
constexpr DWORD STACK_SIZE_PARAM_IS_A_RESERVATION = 0x10000;
constexpr int THREAD_PRIORITY_BELOW_NORMAL = -1;
HANDLE CreateThread(void*, size_t stack_size, LPTHREAD_START_ROUTINE start, void* argument, DWORD, DWORD*);
[[noreturn]] void ExitThread(DWORD code);
DWORD WaitForSingleObject(HANDLE thread, DWORD milliseconds); // waits without end
BOOL CloseHandle(HANDLE thread);
HANDLE GetCurrentThread();
void SetThreadDescription(HANDLE, const wchar_t* name); // the calling thread
BOOL SetThreadPriority(HANDLE, int priority);           // the calling thread
unsigned long GetLastError();

// Timers: there are none, callers then sleep (precisely, on Linux).
constexpr DWORD CREATE_WAITABLE_TIMER_HIGH_RESOLUTION = 2, TIMER_ALL_ACCESS = 0x1F0003;
inline HANDLE CreateWaitableTimerExW(void*, void*, DWORD, DWORD) { return nullptr; }
inline BOOL SetWaitableTimer(HANDLE, const LARGE_INTEGER*, LONG, void*, void*, BOOL) { return FALSE; }
ULONGLONG GetTickCount64();
void QueryPerformanceCounter(LARGE_INTEGER* now);
void QueryPerformanceFrequency(LARGE_INTEGER* frequency);

// Memory: one reservation, then parts of it made usable.
constexpr DWORD MEM_COMMIT = 0x1000, MEM_RESERVE = 0x2000, PAGE_NOACCESS = 1, PAGE_READWRITE = 4;
void* VirtualAlloc(void* address, size_t size, DWORD what, DWORD protection);

// Text and files. The program's own path, as wide characters.
constexpr UINT CP_UTF8 = 65001;
int MultiByteToWideChar(UINT, DWORD, const char* text, int, wchar_t* out, int size);
DWORD GetModuleFileNameW(void*, wchar_t* out, DWORD size);
