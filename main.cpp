#include <windows.h>
#include <tlhelp32.h>
#include <string>
#include <cstdio>

#pragma comment(linker, "/ENTRY:wmainCRTStartup")

static void EnableDebugPriv() {
    HANDLE t = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) return;
    LUID luid{};
    if (LookupPrivilegeValueW(nullptr, L"SeDebugPrivilege", &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(t, FALSE, &tp, sizeof tp, nullptr, nullptr);
    }
    CloseHandle(t);
}

static DWORD Find() {
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{ sizeof pe };
    if (Process32FirstW(snap, &pe)) {
        do {
            if (wcsstr(pe.szExeFile, L"GTAProcess")) { pid = pe.th32ProcessID; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) { printf("usage: AryaInjector <dll>\n"); return 1; }

    wchar_t full[MAX_PATH]{};
    if (!GetFullPathNameW(argv[1], MAX_PATH, full, nullptr)) {
        printf("[!] bad dll path\n"); getchar(); return 1;
    }
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) {
        printf("[!] dll not found\n"); getchar(); return 1;
    }

    EnableDebugPriv();

    DWORD pid = Find();
    if (!pid) { printf("[!] GTAProcess not running - open FiveM and join a server\n"); getchar(); return 1; }

    HANDLE p = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
        PROCESS_CREATE_THREAD | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) {
        printf("[!] OpenProcess failed (%lu) - run as Administrator\n", GetLastError());
        getchar(); return 1;
    }

    size_t bytes = (wcslen(full) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem) {
        printf("[!] VirtualAllocEx failed (%lu)\n", GetLastError());
        CloseHandle(p); getchar(); return 1;
    }
    if (!WriteProcessMemory(p, mem, full, bytes, nullptr)) {
        printf("[!] WriteProcessMemory failed (%lu)\n", GetLastError());
        VirtualFreeEx(p, mem, 0, MEM_RELEASE); CloseHandle(p); getchar(); return 1;
    }

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    auto load = (LPTHREAD_START_ROUTINE)GetProcAddress(k32, "LoadLibraryW");
    HANDLE th = CreateRemoteThread(p, nullptr, 0, load, mem, 0, nullptr);

    if (th) {
        WaitForSingleObject(th, 8000);
        printf("[OK] injected -> %lu\n", pid);
        CloseHandle(th);
    }
    else printf("[!] CreateRemoteThread failed (%lu)\n", GetLastError());

    CloseHandle(p);
    return th ? 0 : 1;
}