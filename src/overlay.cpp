#include "overlay.h"

#include <d3d11.h>
#include <dxgi.h>

#include <MinHook.h>

#include <algorithm>
#include <chrono>
#include <cstdint>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "imgui.h"
#include "log.h"

namespace overlay {
namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

PresentFn g_origPresent = nullptr;
ResizeBuffersFn g_origResize = nullptr;
void* g_presentTarget = nullptr;
void* g_resizeTarget = nullptr;

HWND g_targetWindow = nullptr;
std::wstring g_fontPath;
std::function<void(float, HWND)> g_draw;

IDXGISwapChain* g_swap = nullptr;  // the swapchain we draw on (not owned)
ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
HWND g_hwnd = nullptr;
bool g_imguiReady = false;
bool g_failed = false;
std::chrono::steady_clock::time_point g_last;

// Pixel sampling (SetSamplePoints): a 4x1 CPU-readable copy of chosen back-buffer pixels.
constexpr int kMaxSamples = 4;
std::vector<std::pair<float, float>> g_points;
std::vector<unsigned> g_colors;
ID3D11Texture2D* g_staging = nullptr;
DXGI_FORMAT g_stagingFormat = DXGI_FORMAT_UNKNOWN;
bool g_copyPending = false;
bool g_formatLogged = false;

bool Readable(DXGI_FORMAT f) {
    return f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM ||
           f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_R10G10B10A2_UNORM;
}

unsigned ToRgb(DXGI_FORMAT f, uint32_t px) {
    if (f == DXGI_FORMAT_R10G10B10A2_UNORM)
        return ((px >> 2) & 0xFF) << 16 | ((px >> 12) & 0xFF) << 8 | ((px >> 22) & 0xFF);
    const unsigned a = px & 0xFF, b = (px >> 8) & 0xFF, c = (px >> 16) & 0xFF;
    if (f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) return c << 16 | b << 8 | a;  // B,G,R in memory
    return a << 16 | b << 8 | c;  // R,G,B in memory
}

// Collects the copy made last frame (if the GPU is done with it), then copies this frame's pixels.
void SamplePixels() {
    if (g_points.empty()) return;
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) || !back) return;
    D3D11_TEXTURE2D_DESC bd{};
    back->GetDesc(&bd);
    if (!Readable(bd.Format) || bd.SampleDesc.Count != 1) {
        if (!g_formatLogged) LOG("overlay: picture format %d (samples %u) can't be read; shop page check off", bd.Format, bd.SampleDesc.Count);
        g_formatLogged = true;
        back->Release();
        return;
    }
    if (g_staging && g_stagingFormat != bd.Format) {
        g_staging->Release();
        g_staging = nullptr;
        g_copyPending = false;
    }
    if (!g_staging) {
        D3D11_TEXTURE2D_DESC sd{};
        sd.Width = kMaxSamples;
        sd.Height = 1;
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = bd.Format;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(g_device->CreateTexture2D(&sd, nullptr, &g_staging))) {
            back->Release();
            return;
        }
        g_stagingFormat = bd.Format;
        if (!g_formatLogged) LOG("overlay: reading the picture (format %d) for the shop page check", bd.Format);
        g_formatLogged = true;
    }
    if (g_copyPending) {
        D3D11_MAPPED_SUBRESOURCE m{};
        if (g_context->Map(g_staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m) == S_OK) {
            const auto* px = static_cast<const uint32_t*>(m.pData);
            g_colors.clear();
            for (size_t i = 0; i < g_points.size() && i < kMaxSamples; ++i) g_colors.push_back(ToRgb(g_stagingFormat, px[i]));
            g_context->Unmap(g_staging, 0);
            g_copyPending = false;
        }
    }
    if (!g_copyPending) {
        for (size_t i = 0; i < g_points.size() && i < kMaxSamples; ++i) {
            const UINT x = static_cast<UINT>(std::min(0.9999f, std::max(0.0f, g_points[i].first)) * bd.Width);
            const UINT y = static_cast<UINT>(std::min(0.9999f, std::max(0.0f, g_points[i].second)) * bd.Height);
            D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
            g_context->CopySubresourceRegion(g_staging, 0, static_cast<UINT>(i), 0, 0, back, 0, &box);
        }
        g_copyPending = true;
    }
    back->Release();
}

void CreateRtv() {
    ID3D11Texture2D* back = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&back))) && back) {
        g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
        back->Release();
    }
}

bool InitImGui(IDXGISwapChain* swap) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swap->GetDesc(&desc))) return false;
    // Only draw on a real game window: ours (this process), visible, and at least 640x360.
    // This skips splash screens and tiny helper swapchains.
    HWND out = desc.OutputWindow;
    DWORD pid = 0;
    GetWindowThreadProcessId(out, &pid);
    RECT rc{};
    GetClientRect(out, &rc);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(out) || rc.right - rc.left < 640 || rc.bottom - rc.top < 360)
        return false;
    if (g_targetWindow && out != g_targetWindow && GetAncestor(out, GA_ROOT) != g_targetWindow) return false;
    if (FAILED(swap->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_device)))) {
        LOG("overlay: swapchain is not DirectX 11; overlay disabled");
        g_failed = true;
        return false;
    }
    g_device->GetImmediateContext(&g_context);
    g_swap = swap;
    g_hwnd = desc.OutputWindow;
    CreateRtv();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no imgui.ini next to the game
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse;
    if (!g_fontPath.empty() && GetFileAttributesW(g_fontPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        char utf8[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, g_fontPath.c_str(), -1, utf8, sizeof utf8, nullptr, nullptr);
        if (io.Fonts->AddFontFromFileTTF(utf8, 20.0f)) LOG("overlay: font %ls", g_fontPath.c_str());
        else LOG("overlay: could not load font %ls; using built-in", g_fontPath.c_str());
    } else if (!g_fontPath.empty()) {
        LOG("overlay: font file %ls not found; using built-in", g_fontPath.c_str());
    }
    if (!ImGui_ImplWin32_Init(g_hwnd) || !ImGui_ImplDX11_Init(g_device, g_context)) {
        LOG("overlay: ImGui backend init failed; overlay disabled");
        g_failed = true;
        return false;
    }
    g_last = std::chrono::steady_clock::now();
    g_imguiReady = true;
    LOG("overlay: ready on window %p (%ux%u)", g_hwnd, desc.BufferDesc.Width, desc.BufferDesc.Height);
    return true;
}

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* swap, UINT sync, UINT flags) {
    if (!g_failed && !(flags & DXGI_PRESENT_TEST)) {
        if (!g_imguiReady) InitImGui(swap);
        if (g_imguiReady && swap == g_swap) {
            auto now = std::chrono::steady_clock::now();
            float dt = std::chrono::duration<float>(now - g_last).count();
            g_last = now;
            if (!g_rtv) CreateRtv();
            SamplePixels();  // the game's picture, before we draw on it
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            if (g_draw) g_draw(dt, g_hwnd);
            ImGui::Render();
            if (g_rtv) {
                g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            }
        }
    }
    return g_origPresent(swap, sync, flags);
}

HRESULT STDMETHODCALLTYPE HookResize(IDXGISwapChain* swap, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    if (swap == g_swap && g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;  // recreated on the next Present
    }
    return g_origResize(swap, count, w, h, fmt, flags);
}

LRESULT CALLBACK DummyProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

// Creates a throwaway device+swapchain on a hidden window just to read the vtable addresses.
bool FindSwapchainVtable(void** present, void** resize) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DummyProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SurvivalModDummyDX11";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 8, 8, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) return false;
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    IDXGISwapChain* swap = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                               D3D11_SDK_VERSION, &sd, &swap, &dev, &fl, &ctx);
    bool ok = SUCCEEDED(hr) && swap;
    if (ok) {
        void** vtbl = *reinterpret_cast<void***>(swap);
        *present = vtbl[8];
        *resize = vtbl[13];
    } else {
        LOG("overlay: dummy D3D11 device failed (0x%08X)", static_cast<unsigned>(hr));
    }
    if (swap) swap->Release();
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return ok;
}

}  // namespace

bool Install(HWND targetWindow, std::function<void(float, HWND)> drawFn, const std::wstring& fontPath) {
    g_targetWindow = targetWindow;
    g_fontPath = fontPath;
    g_draw = std::move(drawFn);
    if (!FindSwapchainVtable(&g_presentTarget, &g_resizeTarget)) return false;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        LOG("overlay: MinHook init failed (%d)", st);
        return false;
    }
    if (MH_CreateHook(g_presentTarget, reinterpret_cast<void*>(&HookPresent), reinterpret_cast<void**>(&g_origPresent)) != MH_OK ||
        MH_CreateHook(g_resizeTarget, reinterpret_cast<void*>(&HookResize), reinterpret_cast<void**>(&g_origResize)) != MH_OK) {
        LOG("overlay: could not hook Present/ResizeBuffers");
        return false;
    }
    if (MH_EnableHook(g_presentTarget) != MH_OK || MH_EnableHook(g_resizeTarget) != MH_OK) {
        LOG("overlay: could not enable hooks");
        return false;
    }
    LOG("overlay: hooked Present at %p", g_presentTarget);
    return true;
}

void Uninstall() {
    if (g_presentTarget) MH_DisableHook(g_presentTarget);
    if (g_resizeTarget) MH_DisableHook(g_resizeTarget);
}
void SetSamplePoints(const std::vector<std::pair<float, float>>& points) {
    if (points == g_points) return;
    g_points = points;
    g_colors.clear();
    g_copyPending = false;
}

bool SampledColors(std::vector<unsigned>& out) {
    if (g_colors.size() != g_points.size() || g_colors.empty()) return false;
    out = g_colors;
    return true;
}

}  // namespace overlay
