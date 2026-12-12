// Parties on Windows: a WebSocket to the party server (WinHTTP), health read off Roblox's screen (Windows' own text
// recognition), and the party's health in a small panel over Roblox (a click-through window drawn with GDI).
#include "platform/os.hpp"

#include "modules/party/party.hpp"
#include "platform/win32/win32_util.hpp"

#include <objbase.h>
#include <winhttp.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

namespace nexus::platform {

namespace {

using win32::widen;

// ---------- the connection ----------

class WinWebSocket final : public WebSocket {
public:
    WinWebSocket(HINTERNET session, HINTERNET connection, HINTERNET socket) : session_(session), connection_(connection), socket_(socket) {}
    ~WinWebSocket() override {
        close();
        WinHttpCloseHandle(connection_);
        WinHttpCloseHandle(session_);
    }

    bool send(const std::string& bytes) override {
        return !closed_ && WinHttpWebSocketSend(socket_, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, const_cast<char*>(bytes.data()),
                                                DWORD(bytes.size())) == NO_ERROR;
    }

    std::optional<std::string> receive() override {
        std::string out;
        char buf[4096];
        while (!closed_) {
            DWORD got = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            if (WinHttpWebSocketReceive(socket_, buf, sizeof buf, &got, &type) != NO_ERROR || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;
            out.append(buf, got);
            if (type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) return out;
            if (out.size() > (1u << 20)) break;
        }
        return std::nullopt;
    }

    void close() override {
        if (!closed_.exchange(true)) WinHttpCloseHandle(socket_);  // a receive() waiting on another thread returns
    }

private:
    HINTERNET session_, connection_, socket_;
    std::atomic<bool> closed_ = false;
};

// ---------- reading the screen ----------

// The text reader, made once on each thread that reads, with COM set up for it.
struct OcrThread {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    winrt::Windows::Media::Ocr::OcrEngine engine{nullptr};
    OcrThread() {
        using winrt::Windows::Media::Ocr::OcrEngine;
        try {  // games write their HUDs in English; any language the PC has will do otherwise
            engine = OcrEngine::TryCreateFromLanguage(winrt::Windows::Globalization::Language(L"en-US"));
            if (!engine) engine = OcrEngine::TryCreateFromUserProfileLanguages();
        } catch (const winrt::hresult_error&) {
        }
    }
    ~OcrThread() {
        engine = nullptr;
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

// Part of `from`, enlarged `scale` times (GDI's HALFTONE), read by Windows. Black on white suits the HUD band: white words
// over bars of any colour. A close-up keeps the soft edges, dark on light: its big blocky letters read better that way.
std::optional<winrt::Windows::Media::Ocr::OcrResult> recognize(const winrt::Windows::Media::Ocr::OcrEngine& engine, HDC from, int x, int y,
                                                               int w, int h, double scale, bool black_on_white) {
    const int sw = int(w * scale), sh = int(h * scale);
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return std::nullopt;
    try {
        winrt::Windows::Storage::Streams::Buffer pixels(std::uint32_t(sw) * std::uint32_t(sh) * 4);
        const HDC mem = CreateCompatibleDC(from);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), sw, -sh, 1, 32, BI_RGB};
        void* bits = nullptr;
        const HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool copied = false;
        if (bmp) {
            const HGDIOBJ old = SelectObject(mem, bmp);
            SetStretchBltMode(mem, HALFTONE);
            SetBrushOrgEx(mem, 0, 0, nullptr);
            copied = StretchBlt(mem, 0, 0, sw, sh, from, x, y, w, h, SRCCOPY) != 0;
            GdiFlush();
            if (copied) {
                auto* out = pixels.data();
                const auto* in = static_cast<const unsigned char*>(bits);
                for (std::size_t i = 0; i < std::size_t(sw) * std::size_t(sh) * 4; i += 4) {
                    const int lum = (in[i] * 29 + in[i + 1] * 150 + in[i + 2] * 77) >> 8;
                    out[i] = out[i + 1] = out[i + 2] = std::uint8_t(black_on_white ? (lum > 170 ? 0 : 255) : 255 - lum);
                    out[i + 3] = 255;
                }
            }
            SelectObject(mem, old);
            DeleteObject(bmp);
        }
        DeleteDC(mem);
        if (!copied) return std::nullopt;
        pixels.Length(std::uint32_t(sw) * std::uint32_t(sh) * 4);
        using namespace winrt::Windows::Graphics::Imaging;
        return engine.RecognizeAsync(SoftwareBitmap::CreateCopyFromBuffer(pixels, BitmapPixelFormat::Bgra8, sw, sh, BitmapAlphaMode::Premultiplied))
            .get();
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}

// How full the health bar is, from its pixels on the rows just under the word HEALTH (x, y, ww, wh in `from`; the client
// area is w wide from `left`), which neither the words nor the marks between the bar's parts reach. The rows' middle answer.
std::optional<int> bar_health(HDC from, int left, int w, double x, double y, double ww, double wh) {
    const int top = int(std::ceil(y + wh * 1.1)), rows = int(y + wh * 1.35) - top + 1;
    std::vector<int> found;
    const HDC mem = CreateCompatibleDC(from);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -rows, 1, 32, BI_RGB};
    void* bits = nullptr;
    const HBITMAP bmp = rows > 0 && w > 0 ? CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (bmp) {
        const HGDIOBJ old = SelectObject(mem, bmp);
        if (BitBlt(mem, 0, 0, w, rows, from, left, top, SRCCOPY)) {
            GdiFlush();
            const auto* px = static_cast<const unsigned char*>(bits);
            for (int r = 0; r < rows; ++r)
                if (const auto health = party::health_from_bar(px + std::size_t(r) * std::size_t(w) * 4, w, int(x) - left, int(ww)))
                    found.push_back(*health);
        }
        SelectObject(mem, old);
        DeleteObject(bmp);
    }
    DeleteDC(mem);
    if (found.empty()) return std::nullopt;
    std::nth_element(found.begin(), found.begin() + std::ptrdiff_t(found.size() / 2), found.end());
    return found[found.size() / 2];
}

// The words on Roblox's HUD; in `from` the client area is w x h at (left, top). Deepwoken-style bars sit in the middle of
// the lower screen. If the word HEALTH is there, its line is read again close up (at the HUD's size the number in front
// of it often goes missing), and how full the bar under it is comes last. nullopt when the screen can't be read.
std::optional<std::string> read_hud(const winrt::Windows::Media::Ocr::OcrEngine& engine, HDC from, int left, int top, int w, int h) {
    const int bx = left + w * 30 / 100, by = top + h * 75 / 100;
    const auto band = recognize(engine, from, bx, by, w * 40 / 100, h * 17 / 100, 2, true);
    if (!band) return std::nullopt;
    std::string text;
    const auto add = [&text](const winrt::Windows::Media::Ocr::OcrResult& r) {
        for (const auto& line : r.Lines()) text += win32::narrow(std::wstring(line.Text())) + "\n";
    };
    add(*band);
    for (const auto& line : band->Lines())
        for (const auto& word : line.Words()) {
            if (_wcsicmp(word.Text().c_str(), L"HEALTH") != 0) continue;
            const auto r = word.BoundingRect();  // in the band's doubled pixels
            const double x = bx + r.X / 2, y = by + r.Y / 2, ww = r.Width / 2, wh = std::clamp(r.Height / 2.0, 6.0, 40.0);
            // Two sizes, as each misses a few numbers the other reads; the letters come out about 50 pixels tall.
            if (const auto a = recognize(engine, from, int(x - ww * 1.7), int(y - wh * 0.6), int(ww * 2.9), int(wh * 2.2), 50 / wh, false)) add(*a);
            if (const auto b = recognize(engine, from, int(x - ww * 2), int(y - wh), int(ww * 3.2), int(wh * 3), 54 / wh, false)) add(*b);
            // Last, as the first "N% HEALTH" counts: a number the reader got wins, and the bar fills in for one it missed,
            // like most below about half health, where the words sit on the bar's dark empty part.
            if (const auto bar = bar_health(from, left, w, x, y, ww, wh)) text += std::to_string(*bar) + "% HEALTH\n";
            return text;
        }
    return text;
}

// ---------- the panel over Roblox ----------

HFONT panel_font(double scale) {
    return CreateFontW(-int(15 * scale + 0.5), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

int panel_height(std::size_t rows, double scale) { return int(8 * scale + 0.5) * 2 + int(28 * scale + 0.5) * int(rows); }

// A dark box with each row's name, health bar and number, drawn off screen first so it never flickers.
void draw_panel(HDC dc, int w, int h, const std::vector<OverlayRow>& rows, double scale, HFONT font) {
    const auto px = [scale](double points) { return int(points * scale + 0.5); };
    const HDC mem = CreateCompatibleDC(dc);
    const HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    const HGDIOBJ old_bmp = SelectObject(mem, bmp);
    const auto fill = [&](RECT r, COLORREF c) {
        const HBRUSH b = CreateSolidBrush(c);
        FillRect(mem, &r, b);
        DeleteObject(b);
    };
    fill({0, 0, w, h}, RGB(20, 20, 24));
    const HGDIOBJ old_font = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);
    const int pad = px(8), row = px(28), name_w = px(105), pct_w = px(40);
    for (int i = 0; i < int(rows.size()); ++i) {
        const auto& r = rows[std::size_t(i)];
        const int top = pad + i * row, mid = top + row / 2;
        SetTextColor(mem, RGB(235, 235, 240));
        RECT name{pad, top, r.bar ? pad + name_w : w - pad, top + row};
        DrawTextW(mem, widen(r.name).c_str(), -1, &name, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (!r.bar) continue;
        const RECT bar{pad + name_w + px(6), mid - px(5), w - pad - pct_w, mid + px(5)};
        fill(bar, RGB(55, 55, 62));
        if (r.health >= 0) {
            RECT part = bar;
            part.right = bar.left + (bar.right - bar.left) * r.health / 100;
            fill(part, r.health > 60 ? RGB(76, 175, 80) : r.health > 30 ? RGB(255, 179, 0) : RGB(229, 57, 53));
        }
        RECT pct{w - pad - pct_w, top, w - pad, top + row};
        const std::wstring word = r.health >= 0 ? std::to_wstring(r.health) + L"%" : L"?";
        DrawTextW(mem, word.c_str(), -1, &pct, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_font);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

class OverlayWindow {
public:
    explicit OverlayWindow(Overlay::Where where) : where_(where), thread_([this] { run(); }) {}
    ~OverlayWindow() {
        {
            std::lock_guard lock(mutex_);
            quit_ = true;
            if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
        thread_.join();
    }
    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    void show(std::vector<OverlayRow> rows, int seconds) {
        std::lock_guard lock(mutex_);
        rows_ = std::move(rows);
        seconds_ = seconds;
        until_ = {};
        if (hwnd_) PostMessageW(hwnd_, WM_APP, 0, 0);
    }

private:
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
        if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        switch (m) {
            case WM_TIMER:
            case WM_APP:
                if (self) self->place(h);
                return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                const HDC dc = BeginPaint(h, &ps);
                RECT r{};
                GetClientRect(h, &r);
                if (self) self->paint(dc, r.right, r.bottom);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_NCHITTEST: return HTTRANSPARENT;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            default: return DefWindowProcW(h, m, wp, lp);
        }
    }

    void run() {
        static const ATOM window_class = [] {
            WNDCLASSW wc{};
            wc.lpfnWndProc = proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"NexusPartyOverlay";
            return RegisterClassW(&wc);
        }();
        const DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        const HWND h = window_class ? CreateWindowExW(ex, L"NexusPartyOverlay", L"Nexus party", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                                      GetModuleHandleW(nullptr), this)
                                    : nullptr;
        if (!h) return;
        SetLayeredWindowAttributes(h, 0, 230, LWA_ALPHA);
        {
            std::lock_guard lock(mutex_);
            if (quit_) {
                DestroyWindow(h);
                return;
            }
            hwnd_ = h;
        }
        SetTimer(h, 1, 250, nullptr);  // follows Roblox: in front or not, and where its window is
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
        if (font_) DeleteObject(font_);
    }

    void place(HWND self) {
        const HWND front = GetForegroundWindow();
        if (front != front_) {  // checking the process is slow; the window in front rarely changes
            front_ = front;
            front_is_roblox_ = front && win32::is_roblox_window(front);
        }
        RECT rc{};
        POINT origin{};
        const bool over_roblox = front_is_roblox_ && !IsIconic(front) && GetClientRect(front, &rc) && ClientToScreen(front, &origin);
        {
            std::lock_guard lock(mutex_);
            const auto now = Clock::now();
            if (over_roblox && seconds_ > 0 && !rows_.empty() && until_ == Clock::time_point{})
                until_ = now + std::chrono::seconds(seconds_);  // from when it's first on screen
            if (until_ != Clock::time_point{} && now >= until_) rows_.clear();
            drawn_ = rows_;
        }
        if (drawn_.empty() || !over_roblox) {
            ShowWindow(self, SW_HIDE);
            return;
        }
        scale_ = GetDpiForWindow(front) / 96.0;
        const int margin = int(12 * scale_ + 0.5), w = width(self), h = panel_height(drawn_.size(), scale_);
        // Left: a third of the way down, clear of Roblox's buttons, the quest list and the bars at the bottom.
        const int y = where_ == Overlay::Where::Left ? rc.bottom * 35 / 100 : rc.bottom - margin - h;
        SetWindowPos(self, HWND_TOPMOST, origin.x + margin, origin.y + y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(self, nullptr, FALSE);
    }

    // Health bars take a set width; lines of text only, as wide as the longest.
    int width(HWND self) {
        if (std::ranges::any_of(drawn_, [](const OverlayRow& r) { return r.bar; })) return int(250 * scale_ + 0.5);
        const HDC dc = GetDC(self);
        const HGDIOBJ old = SelectObject(dc, font());
        LONG widest = 0;
        for (const auto& r : drawn_) {
            const auto text = widen(r.name);
            SIZE size{};
            GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &size);
            widest = std::max(widest, size.cx);
        }
        SelectObject(dc, old);
        ReleaseDC(self, dc);
        return int(widest) + 2 * int(8 * scale_ + 0.5);  // draw_panel's padding on both sides
    }

    HFONT font() {
        if (!font_ || font_scale_ != scale_) {
            if (font_) DeleteObject(font_);
            font_ = panel_font(scale_);
            font_scale_ = scale_;
        }
        return font_;
    }

    void paint(HDC dc, int w, int h) { draw_panel(dc, w, h, drawn_, scale_, font()); }

    using Clock = std::chrono::steady_clock;
    const Overlay::Where where_;
    std::mutex mutex_;  // guards rows_, seconds_, until_, quit_, hwnd_
    std::vector<OverlayRow> rows_;
    int seconds_ = 0;
    Clock::time_point until_{};
    bool quit_ = false;
    HWND hwnd_ = nullptr;
    // the window's own thread only
    std::vector<OverlayRow> drawn_;
    HWND front_ = nullptr;
    bool front_is_roblox_ = false;
    double scale_ = 1, font_scale_ = 0;
    HFONT font_ = nullptr;
    std::thread thread_;  // last, so everything above is ready when it starts
};

}  // namespace

core::Result<std::unique_ptr<WebSocket>> connect_websocket(const std::string& host, int port, const std::string& path,
                                                           const std::string& protocol) {
    const HINTERNET session = WinHttpOpen(L"Nexus/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return win32::win_error("party_failed", "Couldn't open an internet connection");
    BOOL fast = TRUE;  // try IPv4 while IPv6 is still trying: without it, a PC with no IPv6 waits out the 5 s timeout
    WinHttpSetOption(session, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fast, sizeof fast);
    // 30 s with nothing heard means the connection is gone: the party's own messages come at least every 5 s.
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 30000);
    const HINTERNET connection = WinHttpConnect(session, widen(host).c_str(), INTERNET_PORT(port), 0);
    const HINTERNET req = connection ? WinHttpOpenRequest(connection, L"GET", widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                                          WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                     : nullptr;
    const std::wstring headers = L"Sec-WebSocket-Protocol: " + widen(protocol) + L"\r\n";
    DWORD status = 0, size = sizeof status;
    const bool upgraded = req && WinHttpSetOption(req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
                          WinHttpSendRequest(req, headers.c_str(), DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                          WinHttpReceiveResponse(req, nullptr) &&
                          WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                              &status, &size, WINHTTP_NO_HEADER_INDEX) &&
                          status == 101;
    const HINTERNET socket = upgraded ? WinHttpWebSocketCompleteUpgrade(req, 0) : nullptr;
    if (req) WinHttpCloseHandle(req);
    if (!socket) {
        if (connection) WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return core::Error{"party_failed", "Couldn't reach " + host};
    }
    return std::unique_ptr<WebSocket>(std::make_unique<WinWebSocket>(session, connection, socket));
}

std::optional<std::string> read_roblox_hud() {
    const HWND w = GetForegroundWindow();
    RECT rc{};
    POINT origin{};
    if (!w || IsIconic(w) || !win32::is_roblox_window(w) || !GetClientRect(w, &rc) || !ClientToScreen(w, &origin) || rc.right < 320 ||
        rc.bottom < 240)
        return std::nullopt;
    thread_local OcrThread ocr;
    if (!ocr.engine) return std::nullopt;  // this PC has no text recognition language
    const HDC screen = GetDC(nullptr);
    auto text = read_hud(ocr.engine, screen, origin.x, origin.y, rc.right, rc.bottom);
    ReleaseDC(nullptr, screen);
    return text;
}

struct Overlay::Impl {
    explicit Impl(Overlay::Where where) : window(where) {}
    OverlayWindow window;
};

Overlay::Overlay(Where where) : impl_(std::make_unique<Impl>(where)) {}
Overlay::~Overlay() = default;
void Overlay::show(std::vector<OverlayRow> rows, int seconds) { impl_->window.show(std::move(rows), seconds); }

}  // namespace nexus::platform
