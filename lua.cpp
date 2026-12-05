#include "lua.h"
#include "log.h"
#include <windows.h>
#include <psapi.h>
#include <MinHook.h>
#include <vector>
#include <string>
#include <deque>
#include <mutex>
#include <cstdio>
#include <cstring>
#include <cstdlib>

typedef void* lua_State;

typedef int (*t_loadstring)(lua_State*, const char*);
typedef int (*t_pcall)(lua_State*, int, int, int);
typedef int (*t_pcallk)(lua_State*, int, int, int, intptr_t, void*);
typedef int (*t_resume)(lua_State*, lua_State*, int, int*);
typedef const char* (*t_tolstring)(lua_State*, int, size_t*);
typedef void (*t_settop)(lua_State*, int);
typedef int (*t_gettop)(lua_State*);
typedef int (*t_checkstack)(lua_State*, int);
typedef int (*t_getglobal)(lua_State*, const char*);
typedef void (*t_copy)(lua_State*, int, int);
typedef int (*t_type)(lua_State*, int);
typedef void (*t_createtable)(lua_State*, int, int);
typedef int (*t_setmetatable)(lua_State*, int);
typedef int (*t_getfield)(lua_State*, int, const char*);
typedef void (*t_setfield)(lua_State*, int, const char*);
typedef void (*t_rawgeti)(lua_State*, int, long long);
typedef void (*t_rawseti)(lua_State*, int, long long);
typedef const char* (*t_setupvalue)(lua_State*, int, int);
typedef int (*t_getstack)(lua_State*, int, void*);
typedef int (*t_getinfo)(lua_State*, const char*, void*);
typedef const char* (*t_getupvalue)(lua_State*, int, int);

static const int REG = -1001000;      // LUA_REGISTRYINDEX (5.3/5.4)
static const int ENV_REF = 4242;      // مفتاح جدول الإيفيرونمنت بتاعنا

struct lua_DebugX {
    int event;
    const char* name;
    const char* namewhat;
    const char* what;
    const char* source;
    size_t srclen;
    int currentline;
    int linedefined;
    int lastlinedefined;
    unsigned char nups;
    unsigned char nparams;
    char isvararg;
    char istailcall;
    unsigned short ftransfer;
    unsigned short ntransfer;
    char short_src[60];
    void* i_ci;
};

namespace {
    t_loadstring p_loadstring = nullptr;
    t_pcall p_pcall = nullptr;
    t_pcallk p_pcallk = nullptr;
    t_resume p_resume = nullptr;
    t_tolstring p_tolstring = nullptr;
    t_settop p_settop = nullptr;
    t_gettop p_gettop = nullptr;
    t_checkstack p_checkstack = nullptr;
    t_getglobal p_getglobal = nullptr;
    t_copy p_copy = nullptr;
    t_type p_type = nullptr;
    t_createtable p_createtable = nullptr;
    t_setmetatable p_setmetatable = nullptr;
    t_getfield p_getfield = nullptr;
    t_setfield p_setfield = nullptr;
    t_rawgeti p_rawgeti = nullptr;
    t_rawseti p_rawseti = nullptr;
    t_setupvalue p_setupvalue = nullptr;
    t_getstack p_getstack = nullptr;
    t_getinfo p_getinfo = nullptr;
    t_getupvalue p_getupvalue = nullptr;

    t_pcall o_pcall = nullptr;
    t_pcallk o_pcallk = nullptr;
    t_resume o_resume = nullptr;

    lua_State* g_state = nullptr;
    bool g_hooked = false;
    bool g_hasEnv = false;
    bool g_envTried = false;
    bool g_natives = false;
    int g_depth = 0;
    ULONGLONG g_lastRun = 0, g_lastRead = 0;
    char g_status[192] = "init...";

    std::mutex g_mx;
    std::deque<std::string> g_queue;
    std::string c_esp, c_plr, c_out;

    bool PlausibleState(void* p) {
        if (!p || (uintptr_t)p < 0x10000 || ((uintptr_t)p & 7)) return false;
        __try {
            uint8_t tt = *((uint8_t*)p + 8);
            if (tt != 8 && tt != 9) return false;
            void* top = *(void**)((uintptr_t)p + 0x10);
            void* G = *(void**)((uintptr_t)p + 0x18);
            return top && G && (uintptr_t)top > 0x10000 && (uintptr_t)G > 0x10000;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void PushCopy(lua_State* L, int idx) {
        p_copy(L, idx, p_gettop(L) + 1);
    }

    // ندوّر على _ENV بتاع سكربت شغال ونعمل منه إيفيرونمنت بينا (__index بيشاور عليه)
    bool BuildEnv(lua_State* L) {
        if (!p_getstack || !p_getinfo || !p_getupvalue) return false;
        int base = p_gettop(L);
        lua_DebugX ar{};
        for (int lvl = 0; lvl < 12; ++lvl) {
            if (!p_getstack(L, lvl, &ar)) break;
            if (!p_getinfo(L, "f", &ar)) continue;
            if (p_getupvalue(L, -1, 1)) {
                if (p_type(L, -1) == 5) {                 // 5 = LUA_TTABLE
                    p_createtable(L, 0, 1);               // E
                    p_createtable(L, 0, 1);               // E, mt
                    PushCopy(L, -3);                      // E, mt, env
                    p_setfield(L, -2, "__index");         // E, mt
                    p_setmetatable(L, -2);                // E
                    PushCopy(L, -1);
                    p_rawseti(L, REG, ENV_REF);           // E
                    p_getfield(L, -1, "PlayerPedId");
                    g_natives = (p_type(L, -1) == 6);     // 6 = LUA_TFUNCTION
                    p_settop(L, base);
                    return true;
                }
                p_settop(L, p_gettop(L) - 1);
            }
            p_settop(L, p_gettop(L) - 1);
        }
        p_settop(L, base);
        return false;
    }

    bool Run(lua_State* L, const std::string& code) {
        if (!L || !p_loadstring || !o_pcall) return false;
        int top = p_gettop ? p_gettop(L) : 0;
        if (p_checkstack && !p_checkstack(L, 20)) return false;
        if (p_loadstring(L, code.c_str()) != 0) { p_settop(L, top); return false; }
        if (g_hasEnv) {
            p_rawgeti(L, REG, ENV_REF);
            p_setupvalue(L, -2, 1);                       // بيشيل القيمة لوحده
        }
        int r = o_pcall(L, 0, 0, 0);
        p_settop(L, top);
        return r == 0;
    }

    std::string ReadGlobal(lua_State* L, const char* name) {
        if (!L || !p_tolstring || !p_gettop) return {};
        int top = p_gettop(L);
        if (p_checkstack) p_checkstack(L, 8);
        if (g_hasEnv) { p_rawgeti(L, REG, ENV_REF); p_getfield(L, -1, name); }
        else if (p_getglobal) p_getglobal(L, name);
        else return {};
        size_t len = 0;
        const char* s = p_tolstring(L, -1, &len);
        std::string out = s ? std::string(s, len) : "";
        p_settop(L, top);
        return out;
    }

    void RunQueue(lua_State* L) {
        for (int n = 0; n < 3; ++n) {
            std::string code;
            {
                std::lock_guard<std::mutex> lk(g_mx);
                if (g_queue.empty()) return;
                code = std::move(g_queue.front());
                g_queue.pop_front();
            }
            Run(L, code);
        }
    }

    void ReadGlobals(lua_State* L) {
        std::string e = ReadGlobal(L, "_aryaEsp");
        std::string p = ReadGlobal(L, "_aryaPlayers");
        std::string o = ReadGlobal(L, "_aryaOut");
        {
            std::lock_guard<std::mutex> lk(g_mx);
            c_esp = std::move(e);
            c_plr = std::move(p);
            if (!o.empty()) c_out += o;
        }
        if (!o.empty()) Run(L, "_aryaOut = \"\"");
    }

    // بيتنفذ على ثريد اللعبة
    void Enter(lua_State* L) {
        if (g_depth != 1) return;
        if (!PlausibleState(L)) return;
        g_state = L;

        if (!g_hasEnv && !g_envTried) {
            g_envTried = true;
            if (BuildEnv(L)) { g_hasEnv = true; AryaLog("lua: env adopted, natives=%d", (int)g_natives); }
            else AryaLog("lua: env NOT found");
        }

        ULONGLONG now = GetTickCount64();
        if (now - g_lastRun > 80) { g_lastRun = now; RunQueue(L); }
        if (now - g_lastRead > 200) { g_lastRead = now; ReadGlobals(L); }
    }

    int hk_resume(lua_State* L, lua_State* from, int nargs, int* nres) {
        g_depth++;
        __try { Enter(L); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        int r = o_resume(L, from, nargs, nres);
        g_depth--;
        return r;
    }

    int hk_pcallk(lua_State* L, int nargs, int nres, int msgh, intptr_t ctx, void* k) {
        g_depth++;
        __try { Enter(L); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        int r = o_pcallk(L, nargs, nres, msgh, ctx, k);
        g_depth--;
        return r;
    }

    int hk_pcall(lua_State* L, int nargs, int nres, int msgh) {
        g_depth++;
        __try { Enter(L); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        int r = o_pcall(L, nargs, nres, msgh);
        g_depth--;
        return r;
    }

    bool InstallHooks() {
        if (g_hooked) return true;
        MH_STATUS st = MH_Initialize();
        if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) return false;

        bool ok = false;
        if (p_resume && MH_CreateHook(p_resume, &hk_resume, (void**)&o_resume) == MH_OK) ok = true;
        if (p_pcallk && MH_CreateHook(p_pcallk, &hk_pcallk, (void**)&o_pcallk) == MH_OK) ok = true;
        if (p_pcall && MH_CreateHook(p_pcall, &hk_pcall, (void**)&o_pcall) == MH_OK) ok = true;
        if (!ok || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) return false;

        g_hooked = true;
        AryaLog("lua: hooks installed");
        return true;
    }
}

const char* Lua::Status() { return g_status; }
bool Lua::Ready() { return g_state != nullptr && g_hooked; }
bool Lua::NativesOk() { return g_natives; }

void Lua::Refresh() {
    if (g_hooked) return;

    p_loadstring = nullptr; p_pcall = nullptr; p_pcallk = nullptr; p_resume = nullptr;
    p_tolstring = nullptr; p_settop = nullptr; p_gettop = nullptr; p_checkstack = nullptr;
    p_getglobal = nullptr; p_copy = nullptr; p_type = nullptr; p_createtable = nullptr;
    p_setmetatable = nullptr; p_getfield = nullptr; p_setfield = nullptr;
    p_rawgeti = nullptr; p_rawseti = nullptr; p_setupvalue = nullptr;
    p_getstack = nullptr; p_getinfo = nullptr; p_getupvalue = nullptr;

    std::vector<HMODULE> mods(256);
    DWORD need = 0;
    for (;;) {
        if (!EnumProcessModules(GetCurrentProcess(), mods.data(),
            (DWORD)(mods.size() * sizeof(HMODULE)), &need)) {
            snprintf(g_status, sizeof g_status, "lua: EnumProcessModules failed");
            return;
        }
        if (need <= mods.size() * sizeof(HMODULE)) break;
        mods.resize(need / sizeof(HMODULE) + 32);
    }

    HMODULE luaMod = nullptr;
    for (size_t i = 0; i < need / sizeof(HMODULE); ++i) {
        char name[MAX_PATH]{};
        if (!GetModuleBaseNameA(GetCurrentProcess(), mods[i], name, MAX_PATH)) continue;
        if (!strstr(name, "lua")) continue;

        p_loadstring = (t_loadstring)GetProcAddress(mods[i], "luaL_loadstring");
        p_pcall = (t_pcall)GetProcAddress(mods[i], "lua_pcall");
        p_pcallk = (t_pcallk)GetProcAddress(mods[i], "lua_pcallk");
        p_resume = (t_resume)GetProcAddress(mods[i], "lua_resume");
        p_tolstring = (t_tolstring)GetProcAddress(mods[i], "lua_tolstring");
        p_settop = (t_settop)GetProcAddress(mods[i], "lua_settop");
        p_gettop = (t_gettop)GetProcAddress(mods[i], "lua_gettop");
        p_checkstack = (t_checkstack)GetProcAddress(mods[i], "lua_checkstack");
        p_getglobal = (t_getglobal)GetProcAddress(mods[i], "lua_getglobal");
        p_copy = (t_copy)GetProcAddress(mods[i], "lua_copy");
        p_type = (t_type)GetProcAddress(mods[i], "lua_type");
        p_createtable = (t_createtable)GetProcAddress(mods[i], "lua_createtable");
        p_setmetatable = (t_setmetatable)GetProcAddress(mods[i], "lua_setmetatable");
        p_getfield = (t_getfield)GetProcAddress(mods[i], "lua_getfield");
        p_setfield = (t_setfield)GetProcAddress(mods[i], "lua_setfield");
        p_rawgeti = (t_rawgeti)GetProcAddress(mods[i], "lua_rawgeti");
        p_rawseti = (t_rawseti)GetProcAddress(mods[i], "lua_rawseti");
        p_setupvalue = (t_setupvalue)GetProcAddress(mods[i], "lua_setupvalue");
        p_getstack = (t_getstack)GetProcAddress(mods[i], "lua_getstack");
        p_getinfo = (t_getinfo)GetProcAddress(mods[i], "lua_getinfo");
        p_getupvalue = (t_getupvalue)GetProcAddress(mods[i], "lua_getupvalue");

        if (p_loadstring && p_pcall && p_resume) { luaMod = mods[i]; break; }
    }

    if (!luaMod) {
        snprintf(g_status, sizeof g_status, "lua: NOT FOUND (no lua module)");
        AryaLog("lua: module not found");
        return;
    }

    if (!InstallHooks()) {
        snprintf(g_status, sizeof g_status, "lua: hook failed");
        AryaLog("lua: hook install failed");
        return;
    }

    snprintf(g_status, sizeof g_status, "lua: hooked, waiting for thread");
}

bool Lua::Init() { Refresh(); return Ready(); }

void Lua::Exec(const std::string& code) {
    if (!g_hooked) return;
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_queue.size() > 64) g_queue.pop_front();
    g_queue.push_back(code);
}

void Lua::Snapshot(std::string& esp, std::string& players, std::string& out) {
    std::lock_guard<std::mutex> lk(g_mx);
    esp = c_esp;
    players = c_plr;
    out = c_out;
    c_out.clear();
}

void Lua::Shutdown() { g_state = nullptr; }