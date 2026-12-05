#pragma once
#include <windows.h>
#include <string>
#include <cstdio>
#include <cstdarg>

static inline const char* AryaDir() {
    static char dir[MAX_PATH] = { 0 };
    if (!dir[0]) {
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&AryaDir, &m);
        GetModuleFileNameA(m, dir, MAX_PATH);
        char* s = strrchr(dir, '\\'); if (s) *s = 0;
    }
    return dir;
}

static inline void AryaLog(const char* fmt, ...) {
    char path[MAX_PATH + 24];
    snprintf(path, sizeof path, "%s\\arya_log.txt", AryaDir());
    FILE* f = fopen(path, "a");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}