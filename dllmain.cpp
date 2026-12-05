#include <windows.h>
#include <string>
#include "log.h"
#include "lua.h"
#include "overlay.h"
#include "menu.h"
#include "payloads.h"
#include "auth.h"

static std::string ReadKey() {
    std::string k;
    std::string p = std::string(AryaDir()) + "\\key.txt";
    if (FILE* f = fopen(p.c_str(), "rb")) {
        char b[256]{}; fread(b, 1, sizeof b - 1, f); fclose(f); k = b;
        while (!k.empty() && (k.back() == '\n' || k.back() == '\r' || k.back() == ' ')) k.pop_back();
    }
    return k;
}

// بيرجّع bool فقط، مفيش كائنات في الفريم
static bool TryInstall() {
    bool ok = false;
    __try { ok = Overlay::Install(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    return ok;
}

// الاستدعاء اللي فيه كائنات بيحصل في دالة لوحدها، والـ __try حواليه بمؤشر
static AuthResult* AuthHeap(const std::string* key) {
    return new AuthResult(Auth(*key));
}

static AuthResult* TryAuth(const std::string* key) {
    AuthResult* r = nullptr;
    __try { r = AuthHeap(key); }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = nullptr; }
    return r;
}

static DWORD WINAPI Boot(LPVOID) {
    AryaLog("boot: start");

    AryaLog("boot: overlay install ...");
    bool ok = TryInstall();
    AryaLog("boot: overlay install -> %d", (int)ok);

    if (!ok) { Menu::Notify("overlay hook failed", 2); return 0; }
    Menu::Notify("injected - press INSERT", 1);

    Sleep(1500);
    std::string key = ReadKey();
    AryaLog("boot: key len %zu", key.size());

    for (int i = 0; i < 60 && !Lua::Ready(); ++i) { Lua::Init(); Sleep(1000); }
    AryaLog("boot: lua ready -> %d (%s)", (int)Lua::Ready(), Lua::Status());

    if (Lua::Ready()) {
        Lua::Exec(L::Bootstrap);
        if (!key.empty()) Lua::Exec("key = [[" + key + "]]");

        AuthResult* ar = TryAuth(&key);
        if (ar) {
            Menu::Notify(ar->ok ? "Auth OK: " + ar->user : "Auth: " + ar->err, ar->ok ? 1 : 2);
            AryaLog("boot: auth -> %d %s", (int)ar->ok, ar->err.c_str());
            delete ar;
        }
        else AryaLog("boot: auth EXCEPTION");
    }
    else Menu::Notify("lua not found - features off", 2);

    AryaLog("boot: done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        AryaLog("dll attached");
        CreateThread(nullptr, 0, Boot, nullptr, 0, nullptr);
    }
    return TRUE;
}