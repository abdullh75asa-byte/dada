#include "menu.h"
#include "lua.h"
#include "payloads.h"
#include "config.h"
#include "log.h"
#include <cstdio>
#include <deque>
#include <cmath>
#include <string>

namespace {
    // ---------- ألوان الهوية ----------
    const ImU32 C_ACC = IM_COL32(145, 145, 145, 255);
    const ImU32 C_CONT = IM_COL32(0, 0, 0, 204);      // rgba(0,0,0,.8)
    const ImU32 C_CHROME = IM_COL32(0, 0, 0, 235);
    const ImU32 C_SEL = IM_COL32(145, 145, 145, 51); // rgba(145,145,145,.2)
    const ImU32 C_TXT = IM_COL32(255, 255, 255, 255);
    const ImU32 C_DIM = IM_COL32(255, 255, 255, 140);
    const ImU32 C_LINE = IM_COL32(255, 255, 255, 230);
    const ImU32 C_TRACK = IM_COL32(46, 46, 46, 255);

    bool g_open, g_unload;
    int  g_page = 0;
    int  g_tab[16] = { 0 };
    int  g_sel = 0;
    float g_scroll = 0.f;
    ImVec2 g_pos{ 0, 0 };
    bool g_posInit = false;

    float hlY = 0.f, hlH = 0.f, hlTY = 0.f, hlTH = 0.f;
    int   hlPage = -1, hlTab = -1;

    ImFont* g_font = nullptr;
    ImFont* g_fontB = nullptr;

    struct Note { std::string m; int t; float life; };
    std::deque<Note> g_notes;

    struct Esp { float x, y; std::string l; int d; };
    std::vector<Esp> g_esp;
    struct Plr { int id; std::string name; int d; };
    std::vector<Plr> g_players;
    int g_selPlayer = -1;

    bool  s_esp;
    float s_speed = 3.f, s_espdist = 500.f;
    int   sel_veh, sel_wep;
    std::vector<const char*> v_veh = { "adder", "zentorno", "sultan", "kuruma", "bati" };
    std::vector<const char*> v_wep = { "WEAPON_PISTOL", "WEAPON_CARBINERIFLE", "WEAPON_HEAVYSNIPER" };

    struct Tab { const char* n; std::vector<Item> i; };
    struct Page { const char* n; std::vector<Tab> t; };
    std::vector<Page> g_pages;

    Item Btn(const char* l, const char* p) { return { l, T::Btn, p, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr }; }
    Item Chk(const char* l, const char* v, const char* p = nullptr) { return { l, T::Chk, p, v, 0, 0, nullptr, nullptr, nullptr, nullptr }; }
    Item ChkSt(const char* l, bool* st) { return { l, T::Chk, nullptr, nullptr, 0, 0, nullptr, nullptr, nullptr, st }; }
    Item Sld(const char* l, float mn, float mx, float* v) { return { l, T::Sld, nullptr, nullptr, mn, mx, v, nullptr, nullptr, nullptr }; }
    Item Cmb(const char* l, std::vector<const char*>* o, int* s, const char* p) { return { l, T::Cmb, p, nullptr, 0, 0, nullptr, o, s, nullptr }; }
    Item Sep(const char* l) { return { l, T::Sep, nullptr, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr }; }

    std::string Subst(const char* p, int id, const char* str, float f) {
        std::string s = p ? p : ""; char b[32];
        auto rep = [&](const char* tok, const std::string& v) {
            size_t i; while ((i = s.find(tok)) != std::string::npos) s.replace(i, strlen(tok), v);
            };
        rep("@ID@", std::to_string(id));
        rep("@STR@", str ? str : "");
        snprintf(b, sizeof b, "%.1f", f); rep("@FLT@", b);
        return s;
    }

    const char* TickLua = R"LUA(
do
  local esp, plr = "", ""
  local mc = GetEntityCoords(PlayerPedId())
  local maxd = _aryaEspDist or 500.0
  local n, m = 0, 0
  for _, pid in ipairs(GetActivePlayers()) do
    local p = GetPlayerPed(pid)
    if pid ~= PlayerId() and DoesEntityExist(p) then
      local c = GetEntityCoords(p) local d = #(mc - c)
      if m < 100 then m = m + 1; plr = plr .. pid .. "|" .. (GetPlayerName(pid) or "?") .. "|" .. math.floor(d) .. ";" end
      if n < 15 and d < maxd then
        local b = GetWorldPositionOfEntityBone(p, GetPedBoneIndex(p, 31086))
        local x, y = GetScreenCoordFromWorldCoord(b.x, b.y, b.z + 0.5)
        if x then n = n + 1; esp = esp .. string.format("%.4f,%.4f,%s,%d;", x, y, (GetPlayerName(pid) or "?"), math.floor(d)) end
      end
    end
  end
  _aryaEsp = esp _aryaPlayers = plr
end
)LUA";

    // ---------- مساعدات ----------
    float U(float v) { return v * (ImGui::GetIO().DisplaySize.y / 100.0f); }
    ImU32 A(int a) { return IM_COL32(145, 145, 145, a); }

    void Text(ImDrawList* dl, ImVec2 p, ImU32 c, const char* s) {
        dl->AddText(p, c, s);
    }
    void TextC(ImDrawList* dl, float cx, float y, ImU32 c, const char* s) {
        dl->AddText({ cx - ImGui::CalcTextSize(s).x * 0.5f, y }, c, s);
    }
    void TextR(ImDrawList* dl, float rx, float y, ImU32 c, const char* s) {
        dl->AddText({ rx - ImGui::CalcTextSize(s).x, y }, c, s);
    }

    void Activate(Item& it);
}

void Menu::Notify(const std::string& m, int t) { g_notes.push_back({ m, t, 4.f }); }
void Menu::Toggle() { g_open = !g_open; }
void Menu::RequestUnload() { g_unload = true; }
bool Menu::Open() { return g_open; }
int Menu::SelPlayer() { return g_selPlayer; }

void Menu::LoadFont() {
    ImGuiIO& io = ImGui::GetIO();
    std::string dir = AryaDir();
    const char* regs[] = { "\\assets\\Montserrat-Medium.ttf", "\\assets\\Montserrat-Regular.ttf",
                           "\\assets\\Montserrat-SemiBold.ttf", "\\assets\\Montserrat-Bold.ttf" };
    const char* bolds[] = { "\\assets\\Montserrat-Bold.ttf", "\\assets\\Montserrat-SemiBold.ttf" };
    float px = U(1.12f); if (px < 9.f) px = 12.f;

    ImFontConfig fc; fc.OversampleH = 2; fc.PixelSnapH = true;

    for (const char* r : regs) {
        std::string p = dir + r;
        if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        g_font = io.Fonts->AddFontFromFileTTF(p.c_str(), px, &fc);
        if (g_font) break;
    }
    for (const char* r : bolds) {
        std::string p = dir + r;
        if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        g_fontB = io.Fonts->AddFontFromFileTTF(p.c_str(), px, &fc);
        if (g_fontB) break;
    }
    if (!g_font) g_font = io.Fonts->AddFontDefault();
    if (!g_fontB) g_fontB = g_font;
}

void Menu::Init() {
    g_pages = {
    { "Player", {
        { "Player", {
            Chk("NoClip", "noClipOn", L::Noclip),
            Sld("NoClip Speed", 1.f, 20.f, &s_speed),
            Btn("Health", "SetEntityHealth(PlayerPedId(),200)"),
            Btn("Armor", "SetPedArmour(PlayerPedId(),100)"),
            Btn("Revive", L::Revive),
            Chk("Godmode", "godmodeOn", L::Godmode),
            Sep("Teleport"),
            Btn("Waypoint", L::TpWaypoint),
        }},
        { "Misc", {
            Btn("Clear Tasks", L::ClearTasks),
            Chk("No Ragdoll", "noRagOn", "CreateThread(function() while noRagOn do Wait(0) SetPedCanRagdoll(PlayerPedId(),false) end end)"),
            Chk("Super Jump", "superJumpOn", "CreateThread(function() while superJumpOn do Wait(0) SetSuperJumpThisFrame(PlayerId()) end end)"),
            Chk("Stamina", "stamOn", "CreateThread(function() while stamOn do ResetPlayerStamina(PlayerId()) Wait(0) end end)"),
            Chk("Fast Run", "fastOn", "CreateThread(function() while fastOn do SetRunSprintMultiplierForPlayer(PlayerId(),10.0) Wait(0) end end)"),
            Chk("Invisible", "invisOn", "SetEntityVisible(PlayerPedId(), invisOn)"),
        }},
    }},
    { "Online", {
        { "Safe", {
            Btn("Spectate", L::Spectate),
            Btn("Teleport To", L::TpToPlayer),
            Btn("Explode", L::ExplodePlayer),
            Btn("Kill", L::KillPlayer),
            Btn("Cage", L::CagePlayer),
            Btn("Steal Inv", L::StealInv),
        }},
    }},
    { "Server", {
        { "General", {
            Btn("Explode Nearby", L::ExplodeNearby),
            Chk("Kill All", "killAllOn", L::KillAll),
            Chk("Voice Proximity", "voiceProxOn", L::VoiceProx),
            Chk("Auto Loot", "autoLootOn", L::AutoLoot),
        }},
    }},
    { "Weapons", {
        { "Spawner", {
            Btn("Loadout", "for _,w in ipairs({'WEAPON_PISTOL','WEAPON_CARBINERIFLE','WEAPON_PUMPSHOTGUN'}) do GiveWeaponToPed(PlayerPedId(),GetHashKey(w),250,false,true) end"),
            Btn("Remove All", "RemoveAllPedWeapons(PlayerPedId(),true)"),
            Sep("List"),
            Cmb("Weapon", &v_wep, &sel_wep, L::GiveWeapon),
        }},
    }},
    { "Vehicle", {
        { "Spawner", {
            Sep("List"),
            Cmb("Vehicle", &v_veh, &sel_veh, L::SpawnVehicle),
        }},
        { "Custom", {
            Btn("Repair", L::Repair),
            Btn("Clean", "if IsPedInAnyVehicle(PlayerPedId(),false) then SetVehicleDirtLevel(GetVehiclePedIsUsing(PlayerPedId()),0.0) end"),
        }},
    }},
    { "Visuals", {
        { "ESP", {
            ChkSt("Player ESP", &s_esp),
            Sld("ESP Distance", 50.f, 1500.f, &s_espdist),
        }},
    }},
    { "Settings", {
        { "Config", {
            Btn("Save Config", "__save"),
            Btn("Load Config", "__load"),
            Btn("Rescan Lua", "__rescan"),
            Btn("Self Test", "_aryaOut = 'test: '..tostring(type(PlayerPedId))..'/'..tostring(type(CreateThread))..'/'..tostring(type(SetEntityCoords))"),
        }},
    }},
    };
}

namespace {
    void Activate(Item& it) {
        switch (it.type) {
        case T::Btn: {
            std::string lua = Subst(it.payload, SelPlayer(), it.sel && it.opts ? (*it.opts)[*it.sel] : nullptr, s_speed);
            if (lua == "__save") { Config::Save(); Menu::Notify("Saved", 1); }
            else if (lua == "__load") { Config::Load(); Menu::Notify("Loaded", 1); }
            else if (lua == "__rescan") { Lua::Refresh(); Menu::Notify("Rescanned", 1); }
            else { Lua::Exec(lua); Menu::Notify(std::string(it.label) + " sent", 1); }
        } break;
        case T::Chk: {
            bool v = it.state ? !*it.state : false;
            if (it.state) *it.state = v;
            if (it.var) Lua::Exec(std::string(it.var) + " = " + (v ? "true" : "false"));
            if (v && it.payload) Lua::Exec(Subst(it.payload, SelPlayer(), nullptr, s_speed));
            Menu::Notify(std::string(it.label) + (v ? " ON" : " OFF"), v ? 1 : 3);
        } break;
        case T::Cmb:
            Lua::Exec(Subst(it.payload, SelPlayer(), (*it.opts)[*it.sel], s_speed));
            Menu::Notify(std::string(it.label) + " sent", 1);
            break;
        default: break;
        }
    }
}

void Menu::Tick() {
    static float acc = 0.f;
    static int miss = 0;

    acc += ImGui::GetIO().DeltaTime;
    if (acc < 0.25f) return;
    acc = 0.f;

    if (!Lua::Ready()) {
        if (++miss >= 12) { miss = 0; Lua::Refresh(); }
        return;
    }
    miss = 0;

    if (g_open || s_esp)
        Lua::Exec(std::string("_aryaEspDist = ") + std::to_string((int)s_espdist) + "\n" + TickLua);

    std::string e, p, o;
    Lua::Snapshot(e, p, o);

    g_esp.clear();
    size_t s = 0;
    while (s < e.size()) {
        size_t end = e.find(';', s); if (end == std::string::npos) break;
        std::string rec = e.substr(s, end - s); s = end + 1;
        float x, y; char name[64]{}; int d;
        if (sscanf_s(rec.c_str(), "%f,%f,%63[^,],%d", &x, &y, name, (unsigned)sizeof name, &d) == 4)
            g_esp.push_back({ x, y, name, d });
    }

    g_players.clear();
    s = 0;
    while (s < p.size()) {
        size_t end = p.find(';', s); if (end == std::string::npos) break;
        std::string rec = p.substr(s, end - s); s = end + 1;
        int id, d; char name[64]{};
        if (sscanf_s(rec.c_str(), "%d|%63[^|]|%d", &id, name, (unsigned)sizeof name, &d) == 3)
            g_players.push_back({ id, name, d });
    }

    if (!o.empty()) Menu::Notify(o, 1);
}

void Menu::Render() {
    ImGuiIO& io = ImGui::GetIO();
    const float W = U(31);
    if (!g_posInit) { g_pos = { U(20.5f), U(35.f) }; g_posInit = true; }

    Tab& tab = g_pages[g_page].t[g_tab[g_page]];
    if (g_sel >= (int)tab.i.size()) g_sel = (int)tab.i.size() - 1;
    if (g_sel < 0) g_sel = 0;

    const float hHdr = U(9.63f), hTab = U(2.72f), hTitle = U(2.72f), hFoot = U(2.35f);
    const float hRow = U(2.72f), maxCont = U(32.5f), padX = U(0.85f), padL = U(0.55f);

    float need = 0.f;
    for (auto& it : tab.i) need += (it.type == T::Sep ? U(1.6f) : hRow);
    if (g_page == 1) need += hRow;
    const float cont = need > maxCont ? maxCont : need;

    ImGui::SetNextWindowPos(g_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ W, hHdr + hTab + hTitle + cont + hFoot }, ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, U(0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, C_CONT);

    ImGui::Begin("##arya", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    ImGui::PushFont(g_font);

    // ---------- الهيدر ----------
    ImVec2 hMin = o, hMax{ o.x + W, o.y + hHdr };
    dl->AddRectFilledMultiColor(hMin, hMax, IM_COL32(20, 20, 20, 255), IM_COL32(32, 32, 32, 255),
        IM_COL32(10, 10, 10, 255), IM_COL32(14, 14, 14, 255));
    dl->AddRectFilled({ o.x, hMax.y }, { o.x + W, hMax.y + U(0.14f) }, C_ACC);

    ImGui::PushFont(g_fontB);
    float hb = ImGui::GetFontSize();
    TextC(dl, o.x + W * 0.5f, o.y + hHdr * 0.5f - hb * 0.75f, C_TXT, "ARYA");
    ImGui::PopFont();
    TextC(dl, o.x + W * 0.5f, o.y + hHdr * 0.5f + U(0.35f), C_DIM, Lua::Status());

    ImGui::SetCursorScreenPos(hMin);
    ImGui::InvisibleButton("##hdr", { W, hHdr });
    if (ImGui::IsItemActive()) g_pos.x += io.MouseDelta.x, g_pos.y += io.MouseDelta.y;

    // ---------- شريط اللوا ----------
    float y = hMax.y + U(0.14f);
    if (!Lua::Ready()) { dl->AddRectFilled({ o.x, y }, { o.x + W, y + U(1.5f) }, IM_COL32(150, 40, 40, 200)); TextC(dl, o.x + W * 0.5f, y + U(0.2f), C_TXT, "LUA OFF"); y += U(1.5f); }

    // ---------- التابات ----------
    int nTabs = (int)g_pages[g_page].t.size();
    float tw = W / (float)nTabs;
    dl->AddRectFilled({ o.x, y }, { o.x + W, y + hTab }, IM_COL32(0, 0, 0, 255));
    for (int t = 0; t < nTabs; ++t) {
        ImVec2 r0{ o.x + tw * t, y }, r1{ o.x + tw * (t + 1), y + hTab };
        bool act = (t == g_tab[g_page]);
        ImGui::PushID(1000 + t);
        ImGui::SetCursorScreenPos(r0);
        ImGui::InvisibleButton("##t", { tw, hTab });
        if (ImGui::IsItemClicked()) { g_tab[g_page] = t; g_sel = 0; g_scroll = 0; hlPage = -1; }
        ImGui::PopID();

        if (act) {
            dl->AddRectFilled(r0, r1, A(90));
            dl->AddRectFilled(r0, { r1.x, r1.y - hTab + U(0.12f) }, IM_COL32(0, 0, 0, 180));
            dl->AddRectFilled({ r0.x, r1.y - U(0.12f) }, r1, IM_COL32(0, 0, 0, 180));
        }
        ImGui::PushFont(act ? g_fontB : g_font);
        TextC(dl, (r0.x + r1.x) * 0.5f, y + hTab * 0.5f - ImGui::GetFontSize() * 0.5f, C_TXT, g_pages[g_page].t[t].n);
        ImGui::PopFont();
    }
    y += hTab;
    dl->AddRectFilled({ o.x, y }, { o.x + W, y + U(0.18f) }, C_ACC);
    y += U(0.18f);

    // ---------- عنوان السكشن ----------
    dl->AddRectFilled({ o.x, y }, { o.x + W, y + hTitle }, IM_COL32(0, 0, 0, 255));
    TextC(dl, o.x + W * 0.5f, y + hTitle * 0.5f - ImGui::GetFontSize() * 0.5f, C_TXT, tab.n);
    y += hTitle;

    // ---------- المحتوى ----------
    float cTop = y;
    dl->PushClipRect({ o.x, cTop }, { o.x + W, cTop + cont }, true);
    dl->AddRectFilled({ o.x, cTop }, { o.x + W, cTop + cont }, C_CONT);

    float cy = cTop - g_scroll;
    float hlTgtY = 0.f, hlTgtH = 0.f;
    int   idx = 0;

    for (int i = 0; i < (int)tab.i.size(); ++i) {
        Item& it = tab.i[i];

        if (it.type == T::Sep) {
            float h = U(1.6f);
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos({ o.x, cy });
            ImGui::InvisibleButton("##s", { W, h });
            ImGui::PopID();
            float mid = cy + h * 0.5f;
            ImGui::PushFont(g_fontB);
            ImVec2 ts = ImGui::CalcTextSize(it.label);
            TextC(dl, o.x + W * 0.5f, mid - ts.y * 0.5f, C_TXT, it.label);
            float lx = o.x + W * 0.5f - ts.x * 0.5f - U(1.1f);
            float rx = o.x + W * 0.5f + ts.x * 0.5f + U(1.1f);
            dl->AddLine({ o.x + padX, mid }, { lx, mid }, C_LINE, 1.f);
            dl->AddLine({ rx, mid }, { o.x + W - padX, mid }, C_LINE, 1.f);
            ImGui::PopFont();
            cy += h;
            continue;
        }

        ImVec2 r0{ o.x, cy }, r1{ o.x + W, cy + hRow };
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(r0);
        ImGui::InvisibleButton("##r", { W, hRow });
        bool hov = ImGui::IsItemHovered();
        bool act = (i == g_sel);
        if (hov && g_sel != i) g_sel = i;
        if (ImGui::IsItemClicked()) Activate(it);
        ImGui::PopID();

        if (act) { hlTgtY = cy; hlTgtH = hRow; }

        float ty = cy + hRow * 0.5f - ImGui::GetFontSize() * 0.5f;
        ImGui::PushFont(act ? g_fontB : g_font);
        Text(dl, { o.x + padL, ty }, C_TXT, it.label);
        ImGui::PopFont();

        float rx = o.x + W - padX;

        if (it.type == T::Chk && it.state) {
            bool v = *it.state;
            float tw2 = U(3.45f), th2 = U(1.65f);
            ImVec2 t0{ rx - tw2, cy + hRow * 0.5f - th2 * 0.5f }, t1{ rx, cy + hRow * 0.5f + th2 * 0.5f };
            dl->AddRectFilled(t0, t1, C_TRACK, th2 * 0.5f);
            float k = U(1.28f);
            float kx = v ? t1.x - k - U(0.17f) : t0.x + U(0.17f);
            dl->AddCircleFilled({ kx + k * 0.5f, (t0.y + t1.y) * 0.5f }, k * 0.5f,
                v ? C_ACC : IM_COL32(255, 255, 255, 255));
        }
        else if (it.type == T::Sld && it.val) {
            float bw = U(6.5f), bh = U(0.24f), th = U(0.65f);
            float t0x = rx - bw - U(2.9f);
            float cyc = cy + hRow * 0.5f;
            char vb[32]; snprintf(vb, sizeof vb, "%.1f", *it.val);
            TextR(dl, t0x - U(0.65f), ty, C_TXT, vb);

            ImGui::PushID(2000 + i);
            ImGui::SetCursorScreenPos({ t0x, cyc - th });
            ImGui::InvisibleButton("##sl", { bw, th * 2.f });
            if (ImGui::IsItemActive() || (act && (ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow)))) {
                float mx = io.MousePos.x;
                if (act && !ImGui::IsItemActive())
                    *it.val += (ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.f : -1.f) * io.DeltaTime * ((it.max - it.min) * 0.4f);
                else
                    *it.val = it.min + (it.max - it.min) * ((mx - t0x) / bw);
                if (*it.val < it.min) *it.val = it.min;
                if (*it.val > it.max) *it.val = it.max;
            }
            ImGui::PopID();

            float pct = (*it.val - it.min) / (it.max - it.min);
            dl->AddRectFilled({ t0x, cyc - bh * 0.5f }, { t0x + bw, cyc + bh * 0.5f }, C_TRACK, bh);
            dl->AddRectFilled({ t0x, cyc - bh * 0.5f }, { t0x + bw * pct, cyc + bh * 0.5f }, C_TXT, bh);
            dl->AddCircleFilled({ t0x + bw * pct, cyc }, th * 0.5f, C_TXT);
        }
        else if (it.type == T::Cmb && it.opts && it.sel) {
            ImGui::PushID(3000 + i);
            float aw = U(1.1f);
            ImGui::SetCursorScreenPos({ rx - aw * 2.f, cy + hRow * 0.5f - U(0.7f) });
            ImGui::InvisibleButton("##l", { aw, U(1.4f) });
            if (ImGui::IsItemClicked()) *it.sel = (*it.sel + (int)it.opts->size() - 1) % (int)it.opts->size();
            ImGui::SetCursorScreenPos({ rx - aw, cy + hRow * 0.5f - U(0.7f) });
            ImGui::InvisibleButton("##r", { aw, U(1.4f) });
            if (ImGui::IsItemClicked()) *it.sel = (*it.sel + 1) % (int)it.opts->size();
            ImGui::PopID();

            const char* cur = (*it.opts)[*it.sel];
            ImVec2 cs = ImGui::CalcTextSize(cur);
            TextR(dl, rx - aw * 1.25f, ty, C_TXT, cur);
            Text(dl, { rx - aw * 2.25f - cs.x + U(1.25f), ty }, C_DIM, "<");
            Text(dl, { rx - aw * 0.75f, ty }, C_DIM, ">");
        }
        else if (it.type == T::Btn && it.sel == nullptr) {
            // سهم فرعي للعناصر اللي بتفتح
        }

        cy += hRow;
    }

    // سطر التارجت في صفحة Online
    if (g_page == 1) {
        ImVec2 r0{ o.x, cy }, r1{ o.x + W, cy + hRow };
        ImGui::PushID(9000);
        ImGui::SetCursorScreenPos(r0);
        ImGui::InvisibleButton("##tg", { W, hRow });
        if (ImGui::IsItemClicked()) {
            if (g_players.empty()) g_selPlayer = -1;
            else {
                int cur = -1;
                for (int i = 0; i < (int)g_players.size(); ++i) if (g_players[i].id == g_selPlayer) cur = i;
                cur = (cur + 1) % ((int)g_players.size() + 1);
                g_selPlayer = (cur == 0) ? -1 : g_players[cur - 1].id;
            }
        }
        ImGui::PopID();
        float ty = cy + hRow * 0.5f - ImGui::GetFontSize() * 0.5f;
        Text(dl, { o.x + padL, ty }, C_DIM, "Target");
        std::string tn = "none";
        if (g_selPlayer > 0)
            for (auto& p : g_players) if (p.id == g_selPlayer) tn = p.name + " [" + std::to_string(p.d) + "m]";
        TextR(dl, o.x + W - padX, ty, C_TXT, tn.c_str());
        cy += hRow;
    }

    // شريط التحديد
    if (hlPage != g_page || hlTab != g_tab[g_page]) { hlY = hlTY = hlTgtY; hlH = hlTH = hlTgtH; hlPage = g_page; hlTab = g_tab[g_page]; }
    else {
        float k = io.DeltaTime * 14.f; if (k > 1.f) k = 1.f;
        hlY += (hlTgtY - hlY) * k;
        hlH += (hlTgtH - hlH) * k;
    }
    dl->AddRectFilled({ o.x, hlY }, { o.x + W, hlY + hlH }, C_SEL);
    dl->AddRectFilled({ o.x, hlY }, { o.x + W, hlY + U(0.12f) }, C_ACC);
    dl->AddRectFilled({ o.x, hlY + hlH - U(0.12f) }, { o.x + W, hlY + hlH }, C_ACC);

    dl->PopClipRect();

    // سكرول بالعجلة
    if (ImGui::IsWindowHovered() && need > maxCont) {
        g_scroll -= io.MouseWheel * U(2.f);
        float mxs = need - maxCont;
        if (g_scroll < 0) g_scroll = 0;
        if (g_scroll > mxs) g_scroll = mxs;
    }
    else if (need <= maxCont) g_scroll = 0;

    // كيبورد
    if (g_open) {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_S)) {
            int n = (int)tab.i.size();
            do { g_sel = (g_sel + 1) % n; } while (tab.i[g_sel].type == T::Sep && n > 1);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_W)) {
            int n = (int)tab.i.size();
            do { g_sel = (g_sel + n - 1) % n; } while (tab.i[g_sel].type == T::Sep && n > 1);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter) && g_sel < (int)tab.i.size()) Activate(tab.i[g_sel]);
    }

    // ---------- الفوتر ----------
    float fy = cTop + cont;
    dl->AddRectFilled({ o.x, fy }, { o.x + W, fy + hFoot }, C_CHROME);
    float tyf = fy + hFoot * 0.5f - ImGui::GetFontSize() * 0.5f;
    Text(dl, { o.x + padX, tyf }, C_TXT, "ARYA");
    char pg[32]; snprintf(pg, sizeof pg, "%d/%d", g_page + 1, (int)g_pages.size());
    TextR(dl, o.x + W - padX, tyf, C_TXT, pg);

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void Menu::RenderOverlay() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImVec2 sz = ImGui::GetIO().DisplaySize;

    if (s_esp) {
        for (auto& e : g_esp) {
            ImVec2 p{ e.x * sz.x, e.y * sz.y };
            if (p.x < 0 || p.y < 0 || p.x > sz.x || p.y > sz.y) continue;
            dl->AddRect({ p.x - 14, p.y - 22 }, { p.x + 14, p.y + 6 }, IM_COL32(190, 120, 255, 220), 0, 0, 1.4f);
            dl->AddText({ p.x - 14, p.y + 8 }, C_TXT, e.l.c_str());
            char d[16]; snprintf(d, sizeof d, "%dm", e.d);
            dl->AddText({ p.x - 14, p.y + 22 }, C_DIM, d);
        }
    }

    // إشعارات أعلى الشاشة بنفس ستايل الـ UI
    float y = U(2.05f);
    for (auto it = g_notes.begin(); it != g_notes.end();) {
        ImVec2 ts = ImGui::CalcTextSize(it->m.c_str());
        float w = ts.x + U(2.1f), h = U(2.3f);
        float x = sz.x * 0.5f - w * 0.5f;
        ImU32 accent = it->t == 2 ? IM_COL32(200, 70, 70, 255) : C_ACC;
        dl->AddRectFilled({ x, y }, { x + w, y + h }, IM_COL32(15, 15, 16, 240), U(0.32f));
        dl->AddRectFilled({ x, y + h - U(0.1f) }, { x + w, y + h }, accent);
        dl->AddText({ x + U(1.05f), y + h * 0.5f - ts.y * 0.5f }, C_TXT, it->m.c_str());
        y += h + U(0.55f);
        it->life -= ImGui::GetIO().DeltaTime;
        if (it->life <= 0) it = g_notes.erase(it); else ++it;
    }
}