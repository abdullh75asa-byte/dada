#include "overlay.h"
#include "menu.h"
#include "log.h"
#include <d3d11.h>
#include <dxgi.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <MinHook.h>

#pragma comment(lib, "d3d11.lib")

typedef HRESULT(__stdcall* tPresent)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(__stdcall* tResize)(IDXGISwapChain*, UINT, UINT, UINT, UINT, UINT);

static tPresent oPresent; static tResize oResize;
static ID3D11Device* g_dev; static ID3D11DeviceContext* g_ctx;
static ID3D11RenderTargetView* g_rtv;
static HWND g_hwnd; static bool g_init, g_installed, g_flip;
static WNDPROC oWndProc;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static void ReleaseRT() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }

static bool CreateRT(IDXGISwapChain* sc) {
    if (!g_dev) return false;
    ReleaseRT();
    ID3D11Texture2D* bb = nullptr;
    if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&bb))) || !bb) return false;
    HRESULT hr = g_dev->CreateRenderTargetView(bb, nullptr, &g_rtv);
    bb->Release();
    return SUCCEEDED(hr);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!oWndProc) return DefWindowProcW(h, m, w, l);
    if (g_init && Menu::Open() && ImGui_ImplWin32_WndProcHandler(h, m, w, l))
        return true;
    return CallWindowProc(oWndProc, h, m, w, l);
}

static HRESULT __stdcall hkResize(IDXGISwapChain* sc, UINT a, UINT b, UINT c, UINT d, UINT e) {
    ReleaseRT();
    HRESULT hr = oResize(sc, a, b, c, d, e);
    if (SUCCEEDED(hr)) CreateRT(sc);
    return hr;
}

static void Draw() {
    if (!g_ctx || !g_rtv) return;
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (Menu::Open()) Menu::Render();
    Menu::RenderOverlay();
    ImGui::Render();
    g_ctx->OMSetRenderTargets(1, &g_rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

static void SafeTick() { __try { Menu::Tick(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static void SafeDraw() { __try { Draw(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }

static HRESULT __stdcall hkPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (!g_init) {
        AryaLog("present: first call");
        if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev)) || !g_dev)
            return oPresent(sc, sync, flags);

        g_dev->GetImmediateContext(&g_ctx);
        DXGI_SWAP_CHAIN_DESC d{}; sc->GetDesc(&d);
        g_hwnd = d.OutputWindow;
        g_flip = (d.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD ||
            d.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        AryaLog("present: hwnd=%p flip=%d", (void*)g_hwnd, (int)g_flip);

        if (g_hwnd) {
            CreateRT(sc);
            IMGUI_CHECKVERSION(); ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            io.MouseDrawCursor = true;
            Menu::LoadFont();
            ImGui_ImplWin32_Init(g_hwnd);
            ImGui_ImplDX11_Init(g_dev, g_ctx);
            Menu::Init();
            oWndProc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)WndProc);
            g_init = true;
            AryaLog("present: imgui ready");
        }
    }

    if (g_init && (g_flip || !g_rtv)) CreateRT(sc);

    if (GetAsyncKeyState(VK_INSERT) & 1) Menu::Toggle();
    if (GetAsyncKeyState(VK_END) & 1) Menu::RequestUnload();

    SafeTick();
    SafeDraw();
    return oPresent(sc, sync, flags);
}

bool Overlay::Install() {
    if (g_installed) return true;

    WNDCLASSEXW wc{ sizeof wc };
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"aryaDummy";
    RegisterClassExW(&wc);
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 8, 8,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!h) { AryaLog("install: no window"); return false; }

    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount = 1;
    d.BufferDesc.Width = 8;
    d.BufferDesc.Height = 8;
    d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = h;
    d.SampleDesc.Count = 1;
    d.Windowed = TRUE;
    d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL lvl;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &d, &sc, &dev, &lvl, &ctx);
    if (FAILED(hr) || !sc) {
        AryaLog("install: d3d11 create failed hr=%08lX", (unsigned long)hr);
        DestroyWindow(h);
        return false;
    }

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        sc->Release(); dev->Release(); ctx->Release(); DestroyWindow(h);
        AryaLog("install: minhook init failed %d", (int)st);
        return false;
    }

    void** vt = *(void***)sc;
    bool ok = MH_CreateHook(vt[8], &hkPresent, (void**)&oPresent) == MH_OK;
    AryaLog("install: present hook %d", (int)ok);
    if (ok && MH_CreateHook(vt[13], &hkResize, (void**)&oResize) != MH_OK) oResize = nullptr;
    if (ok) ok = MH_EnableHook(MH_ALL_HOOKS) == MH_OK;
    AryaLog("install: enable %d", (int)ok);

    sc->Release(); dev->Release(); ctx->Release();
    DestroyWindow(h);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    g_installed = ok;
    return ok;
}

void Overlay::Remove() {
    if (g_hwnd && oWndProc) { SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)oWndProc); oWndProc = nullptr; }
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    g_installed = false;
}

void Overlay::ToggleMenu() { Menu::Toggle(); }
bool Overlay::MenuOpen() { return Menu::Open(); }
void Overlay::SetClickThrough(bool) {}