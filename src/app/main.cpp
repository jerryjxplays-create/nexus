// nexus.exe: the window, Direct3D 11 and the message loop. Opened plain it shows Play, Studio and Settings;
// opened by a Play button (a roblox link as the argument) it asks about FastFlags, then starts that game.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>

#include "app/app.hpp"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "shell/ui/kit.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resize_w = 0, g_resize_h = 0;
nexus::app::App* g_app = nullptr;

void create_target() {
    ID3D11Texture2D* back = nullptr;
    g_swap->GetBuffer(0, IID_PPV_ARGS(&back));
    g_device->CreateRenderTargetView(back, nullptr, &g_target);
    back->Release();
}

void release_target() {
    if (g_target) g_target->Release(), g_target = nullptr;
}

bool create_device(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swap,
                                               &g_device, &got, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED)  // no usable GPU: software rendering is plenty for this window
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swap, &g_device,
                                           &got, &g_context);
    if (FAILED(hr)) return false;
    create_target();
    return true;
}

void release_device() {
    release_target();
    if (g_swap) g_swap->Release(), g_swap = nullptr;
    if (g_context) g_context->Release(), g_context = nullptr;
    if (g_device) g_device->Release(), g_device = nullptr;
}

std::wstring widen(const char* utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring w(std::size_t(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), n);
    return w;
}

COLORREF background_colorref() {
    float c[3] = {0, 0, 0};
    nexus::ui::background_rgb(c);
    return RGB(int(c[0] * 255.0f + 0.5f), int(c[1] * 255.0f + 0.5f), int(c[2] * 255.0f + 0.5f));
}

// What the app asks of the window.
class Win32Window final : public nexus::app::WindowHost {
public:
    explicit Win32Window(HWND hwnd) : hwnd_(hwnd) {}

    void post(nexus::app::Msg m, std::int64_t arg) override { PostMessageW(hwnd_, WM_APP + UINT(m), 0, LPARAM(arg)); }
    void set_title(const char* utf8) override { SetWindowTextW(hwnd_, widen(utf8).c_str()); }

    // The client area at w x h points for this monitor's DPI, centred where the window was, inside the work area.
    void resize_client(int w, int h) override {
        if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        const UINT dpi = GetDpiForWindow(hwnd_);
        RECT r{0, 0, MulDiv(w, int(dpi), 96), MulDiv(h, int(dpi), 96)};
        AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongW(hwnd_, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(hwnd_, GWL_EXSTYLE)), dpi);
        RECT cur{};
        GetWindowRect(hwnd_, &cur);
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT& work = mi.rcWork;
        const int ww = std::min(int(r.right - r.left), int(work.right - work.left));
        const int wh = std::min(int(r.bottom - r.top), int(work.bottom - work.top));
        const int x = std::clamp(int(cur.left + cur.right) / 2 - ww / 2, int(work.left), int(work.right) - ww);
        const int y = std::clamp(int(cur.top + cur.bottom) / 2 - wh / 2, int(work.top), int(work.bottom) - wh);
        SetWindowPos(hwnd_, nullptr, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void hide() override { ShowWindow(hwnd_, SW_HIDE); }
    void show_front() override {
        ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
    void quit() override { PostQuitMessage(0); }

    void set_dark(bool dark) override {
        const BOOL on = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof on);
        const unsigned rgb = nexus::ui::caption_rgb();
        const COLORREF caption = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
        DwmSetWindowAttribute(hwnd_, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &caption, sizeof caption);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    // The DX11 backend draws an ImTextureID as a shader resource view.
    std::uint64_t make_texture(const unsigned char* rgba, int w, int h) override {
        if (!g_device || !rgba || w <= 0 || h <= 0) return 0;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = UINT(w);
        d.Height = UINT(h);
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const D3D11_SUBRESOURCE_DATA data{rgba, UINT(w) * 4, 0};
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(g_device->CreateTexture2D(&d, &data, &tex))) return 0;
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = d.Format;
        v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        v.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView* srv = nullptr;
        const HRESULT hr = g_device->CreateShaderResourceView(tex, &v, &srv);
        tex->Release();
        return SUCCEEDED(hr) ? reinterpret_cast<std::uint64_t>(srv) : 0;
    }
    void free_texture(std::uint64_t t) override {
        if (t) reinterpret_cast<ID3D11ShaderResourceView*>(t)->Release();
    }

private:
    HWND hwnd_;
};

void render() {
    static bool rendering = false;  // the app resizes the window mid-frame, and WM_SIZE asks for a frame
    if (rendering) return;
    rendering = true;
    if (g_resize_w) {
        release_target();
        g_swap->ResizeBuffers(0, g_resize_w, g_resize_h, DXGI_FORMAT_UNKNOWN, 0);
        g_resize_w = g_resize_h = 0;
        create_target();
    }
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    g_app->frame();
    ImGui::Render();
    float clear[4] = {0, 0, 0, 1};
    nexus::ui::background_rgb(clear);
    g_context->OMSetRenderTargets(1, &g_target, nullptr);
    g_context->ClearRenderTargetView(g_target, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_swap->Present(1, 0);
    rendering = false;
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                g_resize_w = LOWORD(lp), g_resize_h = HIWORD(lp);
                if (g_app && g_swap && IsWindowVisible(hwnd)) render();  // keep drawing while the edge is dragged
            }
            return 0;
        case WM_GETMINMAXINFO: {
            const int dpi = int(GetDpiForWindow(hwnd));
            const auto m = g_app ? g_app->min_size() : nexus::app::Size{380, 300};
            MONITORINFO mi{};
            mi.cbSize = sizeof mi;
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize = {std::min(MulDiv(m.width, dpi, 96), int(mi.rcWork.right - mi.rcWork.left)),
                                   std::min(MulDiv(m.height, dpi, 96), int(mi.rcWork.bottom - mi.rcWork.top))};
            return 0;
        }
        case WM_DPICHANGED: {
            // shortcut: resizes the window but keeps the fonts rasterised for the first monitor's DPI.
            const auto* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_ERASEBKGND: {  // the theme's background, not white, before the first frame and while resizing
            RECT r{};
            GetClientRect(hwnd, &r);
            HBRUSH b = CreateSolidBrush(background_colorref());
            FillRect(reinterpret_cast<HDC>(wp), &r, b);
            DeleteObject(b);
            return 1;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;  // no Alt-key menu beep
            break;
        case WM_CLOSE:
            if (g_app && g_app->busy()) return 0;  // a launch is mid-sequence; it ends in seconds
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            if (msg > WM_APP && msg <= WM_APP + UINT(nexus::app::Msg::Server) && g_app) {
                g_app->on_message(nexus::app::Msg(msg - WM_APP), std::int64_t(lp));
                return 0;
            }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

std::string first_argument() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string out;
    if (argv && argc > 1) {
        const std::wstring w = argv[1];
        const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
        out.resize(n);
        WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), n, nullptr, nullptr);
    }
    LocalFree(argv);
    return out;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;  // WM_ERASEBKGND paints the theme's background
    wc.lpszClassName = L"NexusWindow";
    RegisterClassExW(&wc);

    const int dpi = int(GetDpiForSystem());
    const int w = MulDiv(1000, dpi, 96), h = MulDiv(640, dpi, 96);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Nexus", WS_OVERLAPPEDWINDOW, work.left + (work.right - work.left - w) / 2,
                                work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, instance, nullptr);
    Win32Window window(hwnd);  // the app sets the title bar's colours from the theme

    if (!create_device(hwnd)) {
        MessageBoxW(hwnd, L"Nexus needs Direct3D 11, which this PC couldn't start.", L"Nexus", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // nothing written next to the exe
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    wchar_t windows_dir[MAX_PATH];
    GetWindowsDirectoryW(windows_dir, MAX_PATH);
    const std::filesystem::path fonts = std::filesystem::path(windows_dir) / "Fonts";
    std::error_code ec;
    const auto first = [&](const char* a, const char* b) { return std::filesystem::exists(fonts / a, ec) ? fonts / a : fonts / b; };
    nexus::ui::setup(float(GetDpiForWindow(hwnd)) / 96.0f,
                     {fonts / "segoeui.ttf", fonts / "seguisb.ttf", first("CascadiaMono.ttf", "consola.ttf"), first("SegoeIcons.ttf", "segmdl2.ttf")});
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    std::filesystem::path reopen;
    {
        nexus::app::App app(window, first_argument());
        g_app = &app;
        ShowWindow(hwnd, show);
        UpdateWindow(hwnd);

        // Draw only when something happens (input, a stage change) or while a stage is animating;
        // hidden, the thread just sleeps until a message arrives.
        int frames_left = 2;
        for (bool running = true; running;) {
            const bool visible = IsWindowVisible(hwnd) && !IsIconic(hwnd);
            if (!(visible && app.animating()) && frames_left <= 0) {
                MsgWaitForMultipleObjectsEx(0, nullptr, visible ? 500 : INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                frames_left = 1;  // the 500 ms tick keeps the text caret blinking
            }
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) running = false;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                frames_left = 3;
            }
            if (!running || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
                frames_left = 0;
                continue;
            }
            render();
            --frames_left;
        }
        g_app = nullptr;
        reopen = app.reopen();
    }
    // Nexus updated itself: the new one opens once the app has let its files go, while this window is still in front
    // (so the new one opens in front too).
    if (!reopen.empty()) {
        AllowSetForegroundWindow(ASFW_ANY);
        ShellExecuteW(nullptr, nullptr, reopen.c_str(), L"--reopened", nullptr, SW_SHOWNORMAL);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_device();
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, instance);
    return 0;
}
