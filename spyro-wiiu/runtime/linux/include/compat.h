#pragma once

// Included before everything else on Linux: the few C runtime names of Windows
// the shared code uses.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#define _fseeki64 fseeko
#define _ftelli64 ftello
#define _mkgmtime timegm
#define _strdup strdup
#define localtime_s(out, seconds) localtime_r(seconds, out)

inline int _putenv_s(const char* name, const char* value) { return setenv(name, value, 1); }
FILE* _wfopen(const char* path, const wchar_t* mode); // win32.cpp
