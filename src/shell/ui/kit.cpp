#include "shell/ui/kit.hpp"

#include "shell/ui/lotus.hpp"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>

#include "imgui.h"

namespace nexus::ui {

namespace {

// Colour tokens. Both themes are black and white only; red is kept for mistakes.
namespace tok {
unsigned bg, panel, raised, hover, line, line_strong;
unsigned text, dim, faint;
unsigned accent, accent_hi, accent_lo, on_accent;  // the switch, the main button, the progress bar
unsigned go, scrub;
}  // namespace tok

Theme current_theme = Theme::Black;

void set_tokens(Theme t) {
    using namespace tok;
    if (t == Theme::White) {
        bg = 0xFFFFFF, panel = 0xF5F5F5, raised = 0xEBEBEB, hover = 0xE1E1E1, line = 0xDEDEDE, line_strong = 0xC2C2C2;
        text = 0x0A0A0A, dim = 0x5C5C5C, faint = 0x999999;
        accent = 0x0A0A0A, accent_hi = 0x2E2E2E, accent_lo = 0x000000, on_accent = 0xFFFFFF;
        go = 0x0A0A0A, scrub = 0xD32F2F;
    } else {
        bg = 0x000000, panel = 0x0E0E0E, raised = 0x1A1A1A, hover = 0x242424, line = 0x262626, line_strong = 0x3D3D3D;
        text = 0xF5F5F5, dim = 0xA3A3A3, faint = 0x666666;
        accent = 0xFFFFFF, accent_hi = 0xE6E6E6, accent_lo = 0xCCCCCC, on_accent = 0x000000;
        go = 0xF5F5F5, scrub = 0xF87171;
    }
}

constexpr Icon all_icons[] = {Icon::Settings, Icon::Game, Icon::Wrench, Icon::Play, Icon::Layers, Icon::Monitor,
                              Icon::Speed, Icon::Keyboard, Icon::Add, Icon::Package, Icon::Book, Icon::Palette,
                              Icon::Flag, Icon::Pen, Icon::Link, Icon::Info, Icon::Person, Icon::People};

ImU32 rgb(unsigned hex, float alpha = 1.0f) {
    return IM_COL32((hex >> 16) & 255, (hex >> 8) & 255, hex & 255, int(alpha * 255.0f + 0.5f));
}
ImVec4 vec(unsigned hex, float alpha = 1.0f) {
    return {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, alpha};
}

float S = 1.0f;
float px(float v) { return v * S; }

ImFont* f_body = nullptr;
ImFont* f_strong = nullptr;
ImFont* f_title = nullptr;
ImFont* f_hero = nullptr;
ImFont* f_small = nullptr;
ImFont* f_mono = nullptr;
ImFont* f_icon = nullptr;     // null when Windows has no icon font
ImFont* f_icon_lg = nullptr;
ImVec2 content_min;           // top-left of the settings page, for the footer under it

unsigned tone_hex(Tone t) {
    switch (t) {
        case Tone::Go: return tok::go;
        case Tone::Hold: return tok::accent;
        case Tone::Scrub: return tok::scrub;
        case Tone::Signal: return tok::accent;
        default: return tok::dim;
    }
}

ImVec2 text_size(ImFont* f, const char* s, float wrap = 0.0f) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, wrap, s); }

void draw_icon(ImDrawList* dl, ImFont* f, Icon icon, ImVec2 center, ImU32 col) {
    if (!f) return;
    const unsigned c = unsigned(icon);  // all in U+E000..U+FFFF: three UTF-8 bytes
    const char s[4] = {char(0xE0 | (c >> 12)), char(0x80 | ((c >> 6) & 0x3F)), char(0x80 | (c & 0x3F)), 0};
    const ImVec2 sz = text_size(f, s);
    dl->AddText(f, f->FontSize, {std::floor(center.x - sz.x * 0.5f), std::floor(center.y - sz.y * 0.5f)}, col, s);
}

std::uint64_t g_logo = 0;

// The Nexus logo picture; before it's loaded (or if it can't be), an N drawn as four connected nodes.
void mark(ImDrawList* dl, ImVec2 p, float size, unsigned hole) {
    if (g_logo) {
        dl->AddImage(ImTextureID(g_logo), p, {p.x + size, p.y + size});
        return;
    }
    const ImVec2 pts[4] = {{p.x + size * 0.20f, p.y + size * 0.82f},
                           {p.x + size * 0.20f, p.y + size * 0.18f},
                           {p.x + size * 0.80f, p.y + size * 0.82f},
                           {p.x + size * 0.80f, p.y + size * 0.18f}};
    dl->AddPolyline(pts, 4, rgb(tok::accent), ImDrawFlags_None, size * 0.13f);
    for (const auto& q : pts) {
        dl->AddCircleFilled(q, size * 0.14f, rgb(tok::accent));
        dl->AddCircleFilled(q, size * 0.055f, rgb(hole));
    }
}

std::string monogram(const std::string& name) {
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (std::isalnum(c)) return std::string(1, char(std::toupper(c)));
        if (c >= 0xC0) return name.substr(i, c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2);  // first non-ASCII letter, whole
    }
    return "?";
}

bool close_button(ImVec2 center, float size) {
    ImGui::SetCursorScreenPos({center.x - size * 0.5f, center.y - size * 0.5f});
    const bool pressed = ImGui::InvisibleButton("remove", {size, size});
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hov) dl->AddCircleFilled(center, size * 0.5f, rgb(tok::hover));
    const float k = size * 0.18f;
    const ImU32 col = rgb(hov ? tok::text : tok::dim);
    dl->AddLine({center.x - k, center.y - k}, {center.x + k, center.y + k}, col, px(1.5f));
    dl->AddLine({center.x - k, center.y + k}, {center.x + k, center.y - k}, col, px(1.5f));
    if (hov) ImGui::SetTooltip("Remove from the list");
    return pressed;
}

float pill_width(const char* word) { return px(34) + text_size(f_strong, word).x; }

void draw_pill(ImDrawList* dl, ImVec2 left_mid, const char* word, Tone tone) {
    const float h = ImGui::GetFrameHeight() * 0.8f, dot = px(3.5f);
    const ImVec2 a{left_mid.x, left_mid.y - h * 0.5f}, b{a.x + pill_width(word), a.y + h};
    const unsigned c = tone_hex(tone);
    dl->AddRectFilled(a, b, rgb(c, 0.12f), h * 0.5f);
    dl->AddRect(a, b, rgb(c, 0.35f), h * 0.5f);
    dl->AddCircleFilled({a.x + px(10) + dot, left_mid.y}, dot, rgb(c));
    dl->AddText(f_strong, f_strong->FontSize, {a.x + px(24), left_mid.y - f_strong->FontSize * 0.5f}, rgb(c), word);
}

struct Card {
    ImVec2 min, max;
    float control_x;  // left edge of the control on the right
};

// A settings card: a hairline box with a title and a wrapped description, leaving control_w on the right.
Card card(const char* title, const std::string& body, float control_w) {
    const float w = ImGui::GetContentRegionAvail().x, pad = px(18), between = px(4);
    const float text_w = std::max(px(120), w - pad * 3 - control_w);
    const ImVec2 ts = text_size(f_strong, title);
    const float bh = body.empty() ? 0.0f : between + text_size(f_small, body.c_str(), text_w).y;
    const float h = std::max(px(64), pad * 2 + ts.y + bh);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgb(tok::panel), px(8));
    dl->AddRect(p, q, rgb(tok::line), px(8));
    const float ty = p.y + (h - ts.y - bh) * 0.5f;
    dl->AddText(f_strong, f_strong->FontSize, {p.x + pad, ty}, rgb(tok::text), title);
    if (!body.empty())
        dl->AddText(f_small, f_small->FontSize, {p.x + pad, ty + ts.y + between}, rgb(tok::dim), body.c_str(), nullptr, text_w);
    return {p, q, q.x - pad - control_w};
}

void card_end(const Card& c) {
    ImGui::SetCursorScreenPos({c.min.x, c.max.y});
    ImGui::Dummy({c.max.x - c.min.x, 0.0f});
}

int grow_string(ImGuiInputTextCallbackData* d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* s = static_cast<std::string*>(d->UserData);
        s->resize(std::size_t(d->BufTextLen));
        d->Buf = s->data();
    }
    return 0;
}

// A round avatar picture; until it arrives, a person icon (or, without the icon font, the name's first letter).
void draw_avatar(ImDrawList* dl, std::uint64_t tex, ImVec2 c, float r, const std::string& name) {
    if (tex) {
        dl->AddImageRounded(ImTextureID(tex), {c.x - r, c.y - r}, {c.x + r, c.y + r}, {0, 0}, {1, 1}, IM_COL32_WHITE, r);
    } else if (f_icon) {
        dl->AddCircleFilled(c, r, rgb(tok::hover));
        draw_icon(dl, r > px(24) ? f_icon_lg : f_icon, Icon::Person, c, rgb(tok::dim));
    } else {
        dl->AddCircleFilled(c, r, rgb(tok::hover));
        ImFont* f = r > px(24) ? f_hero : f_strong;
        const std::string letter = monogram(name);
        const ImVec2 sz = text_size(f, letter.c_str());
        dl->AddText(f, f->FontSize, {std::floor(c.x - sz.x * 0.5f), std::floor(c.y - sz.y * 0.5f)}, rgb(tok::dim), letter.c_str());
    }
    dl->AddCircle(c, r, rgb(tok::line_strong), 0, px(1));
}

void push_primary() {
    ImGui::PushStyleColor(ImGuiCol_Button, vec(tok::accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(tok::accent_hi));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, vec(tok::accent_lo));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(tok::on_accent));
    ImGui::PushStyleColor(ImGuiCol_Border, vec(tok::accent));
}

float button_width(const char* label) { return std::max(px(72), ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2); }

// The on/off switch drawn in toggle_card and row_card.
void draw_switch(ImDrawList* dl, ImVec2 t0, bool on, bool hov, float a) {
    const float sw = px(40), sh = px(20);
    const ImVec2 t1{t0.x + sw, t0.y + sh};
    if (on) {
        dl->AddRectFilled(t0, t1, rgb(hov ? tok::accent_hi : tok::accent, a), sh * 0.5f);
    } else {
        dl->AddRectFilled(t0, t1, rgb(tok::bg), sh * 0.5f);
        dl->AddRect(t0, t1, rgb(hov ? tok::dim : tok::line_strong, a), sh * 0.5f, 0, px(1.2f));
    }
    dl->AddCircleFilled({on ? t1.x - sh * 0.5f : t0.x + sh * 0.5f, t0.y + sh * 0.5f}, sh * 0.5f - px(4), rgb(on ? tok::on_accent : tok::dim, a));
}

}  // namespace

void setup(float scale, const FontFiles& files) {
    S = scale;
    ImGuiIO& io = ImGui::GetIO();
    // Latin, Greek, Cyrillic, punctuation and arrows: what game names and our labels use.
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x0370, 0x03FF, 0x0400, 0x04FF, 0x2000, 0x206F, 0x2190, 0x21FF, 0};
    static ImVector<ImWchar> icon_ranges;  // must outlive the font atlas build
    if (icon_ranges.empty()) {
        ImFontGlyphRangesBuilder builder;
        for (Icon i : all_icons) builder.AddChar(ImWchar(i));
        builder.BuildRanges(&icon_ranges);
    }
    std::error_code ec;
    auto load = [&](const std::filesystem::path& path, float size, const ImWchar* glyphs) -> ImFont* {
        if (path.empty() || !std::filesystem::exists(path, ec)) return nullptr;
        ImFontConfig cfg;
        cfg.RasterizerDensity = files.density;
        const auto u8 = path.u8string();
        return io.Fonts->AddFontFromFileTTF(std::string(u8.begin(), u8.end()).c_str(), px(size), &cfg, glyphs);
    };
    // shortcut: the OS's own fonts (Segoe UI and Cascadia Mono, Arial and Menlo) stand in for the brief's Inter and JetBrains Mono.
    f_body = load(files.regular, 15.0f, ranges);
    if (!f_body) f_body = io.Fonts->AddFontDefault();
    f_strong = load(files.strong, 15.0f, ranges);
    f_title = load(files.strong, 19.0f, ranges);
    f_hero = load(files.strong, 24.0f, ranges);
    f_small = load(files.regular, 12.5f, ranges);
    f_mono = load(files.mono, 13.0f, ranges);
    for (ImFont** f : {&f_strong, &f_title, &f_hero, &f_small, &f_mono})
        if (!*f) *f = f_body;
    f_icon = load(files.icons, 16.0f, icon_ranges.Data);
    f_icon_lg = load(files.icons, 20.0f, icon_ranges.Data);

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowPadding = {0, 0};
    st.FramePadding = {12, 7};
    st.ItemSpacing = {8, 8};
    st.ItemInnerSpacing = {6, 6};
    st.ScrollbarSize = 8;
    st.WindowRounding = st.ChildRounding = 0;
    st.FrameRounding = st.PopupRounding = st.ScrollbarRounding = st.GrabRounding = 8;
    st.WindowBorderSize = st.ChildBorderSize = 0;
    st.FrameBorderSize = st.PopupBorderSize = 1;  // hairlines
    st.DisabledAlpha = 0.45f;
    st.ScaleAllSizes(S);
    set_theme(current_theme);
}

void set_theme(Theme t) {
    current_theme = t;
    set_tokens(t);
    ImVec4* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_Text] = vec(tok::text);
    c[ImGuiCol_TextDisabled] = vec(tok::faint);
    c[ImGuiCol_WindowBg] = vec(tok::bg);
    c[ImGuiCol_ChildBg] = vec(tok::bg, 0);
    c[ImGuiCol_PopupBg] = vec(tok::raised);
    c[ImGuiCol_Border] = vec(tok::line);
    c[ImGuiCol_BorderShadow] = vec(0, 0);
    c[ImGuiCol_FrameBg] = vec(tok::panel);
    c[ImGuiCol_FrameBgHovered] = vec(tok::raised);
    c[ImGuiCol_FrameBgActive] = vec(tok::raised);
    c[ImGuiCol_Button] = vec(tok::raised);
    c[ImGuiCol_ButtonHovered] = vec(tok::hover);
    c[ImGuiCol_ButtonActive] = vec(tok::line_strong);
    c[ImGuiCol_Header] = vec(tok::raised);
    c[ImGuiCol_HeaderHovered] = vec(tok::hover);
    c[ImGuiCol_HeaderActive] = vec(tok::hover);
    c[ImGuiCol_ScrollbarBg] = vec(0, 0);
    c[ImGuiCol_ScrollbarGrab] = vec(tok::line);
    c[ImGuiCol_ScrollbarGrabHovered] = vec(tok::line_strong);
    c[ImGuiCol_ScrollbarGrabActive] = vec(tok::dim);
    c[ImGuiCol_Separator] = vec(tok::line);
    c[ImGuiCol_CheckMark] = vec(tok::accent);
    c[ImGuiCol_TextSelectedBg] = vec(tok::accent, 0.30f);
    c[ImGuiCol_NavCursor] = vec(tok::accent);
}

Theme theme() { return current_theme; }
unsigned caption_rgb() { return tok::panel; }

void background_rgb(float out[3]) {
    const ImVec4 v = vec(tok::bg);
    out[0] = v.x, out[1] = v.y, out[2] = v.z;
}

// ---------- layout ----------

void root_begin(float padding) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(padding), px(padding)});
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
}

void root_end() { ImGui::End(); }

void space(float v) { ImGui::Dummy({0, px(v)}); }

void set_logo(std::uint64_t texture) { g_logo = texture; }
float scale() { return S; }

void scope_begin(int id) { ImGui::PushID(id); }
void scope_end() { ImGui::PopID(); }

void vcenter(float content_height) {
    const float off = std::max(0.0f, (ImGui::GetContentRegionAvail().y - px(content_height)) * 0.5f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + off);
}

// ---------- text ----------

void note(const std::string& s, bool error) {
    ImGui::PushFont(f_small);
    ImGui::PushStyleColor(ImGuiCol_Text, vec(error ? tok::scrub : tok::dim));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(s.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void empty_state(const char* title, const char* body) {
    space(6);
    ImGui::PushFont(f_title);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, vec(tok::dim));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(body);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void centered_text(const std::string& s, bool title) {
    ImFont* f = title ? f_title : f_body;
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const char* t = s.c_str();
    const char* end = t + s.size();
    float y = p.y;
    while (t < end) {  // wrap, centring each line
        const char* eol = f->CalcWordWrapPositionA(1.0f, t, end, w);
        if (eol <= t) eol = end;
        const float lw = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, t, eol).x;
        dl->AddText(f, f->FontSize, {std::floor(p.x + (w - lw) * 0.5f), y}, rgb(title ? tok::text : tok::dim), t, eol);
        y += f->FontSize + px(2);
        for (t = eol; t < end && (*t == ' ' || *t == '\n'); ++t) {}
    }
    ImGui::Dummy({w, y - p.y});
}

// ---------- home ----------

bool brand_header() {
    const float w = ImGui::GetContentRegionAvail().x, h = px(48), m = px(40), b = px(38);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    mark(dl, {p.x, p.y + (h - m) * 0.5f}, m, tok::bg);
    dl->AddText(f_hero, f_hero->FontSize, {p.x + m + px(14), p.y + (h - f_hero->FontSize) * 0.5f}, rgb(tok::text), "Nexus");

    const ImVec2 g0{p.x + w - b, p.y + (h - b) * 0.5f}, g1{g0.x + b, g0.y + b}, gc{g0.x + b * 0.5f, g0.y + b * 0.5f};
    ImGui::SetCursorScreenPos(g0);
    const bool clicked = ImGui::InvisibleButton("##settings", {b, b});
    const bool hov = ImGui::IsItemHovered();
    if (hov) {
        dl->AddRectFilled(g0, g1, rgb(tok::hover), px(8));
        ImGui::SetTooltip("Settings");
    }
    if (f_icon) {
        draw_icon(dl, f_icon_lg, Icon::Settings, gc, rgb(hov ? tok::text : tok::dim));
    } else {  // no icon font: three dots
        for (int k = -1; k <= 1; ++k) dl->AddCircleFilled({gc.x + float(k) * px(6), gc.y}, px(2), rgb(tok::dim));
    }
    ImGui::SetCursorScreenPos({p.x, p.y + h});
    ImGui::Dummy({w, 0});
    return clicked;
}

bool big_button(Icon icon, const char* label, bool primary, bool enabled) {
    const float w = ImGui::GetContentRegionAvail().x, h = px(56);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    ImGui::PushID(label);
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton("##big", {w, h});
    const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    ImGui::PopID();
    unsigned fill, ink;
    if (primary) {
        fill = !enabled ? tok::raised : held ? tok::accent_lo : hov ? tok::accent_hi : tok::accent;
        ink = enabled ? tok::on_accent : tok::faint;
    } else {
        fill = held ? tok::line : hov ? tok::hover : tok::raised;
        ink = enabled ? tok::text : tok::faint;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgb(fill), px(8));
    if (!primary || !enabled) dl->AddRect(p, q, rgb(hov && enabled ? tok::line_strong : tok::line), px(8));
    const float tx = f_icon ? p.x + px(58) : p.x + px(22);
    draw_icon(dl, f_icon_lg, icon, {p.x + px(32), p.y + h * 0.5f}, rgb(ink));
    dl->AddText(f_strong, f_strong->FontSize, {tx, p.y + (h - f_strong->FontSize) * 0.5f}, rgb(ink), label);
    return pressed && enabled;
}

// ---------- settings ----------

void sidebar_begin(float width) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {px(8), px(2)});  // popped in sidebar_end
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(10), px(14)});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, vec(tok::panel));
    ImGui::BeginChild("##sidebar", {px(width), 0}, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

bool nav_item(Icon icon, const char* label, bool selected) {
    const float w = ImGui::GetContentRegionAvail().x, h = px(38);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##nav", {w, h});
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled(p, q, rgb(tok::raised), px(6));
    else if (hov) dl->AddRectFilled(p, q, rgb(tok::hover, 0.6f), px(6));
    if (selected) dl->AddRectFilled({p.x, p.y + px(10)}, {p.x + px(3), q.y - px(10)}, rgb(tok::accent), px(2));
    const ImU32 ink = rgb(selected || hov ? tok::text : tok::dim);
    draw_icon(dl, f_icon, icon, {p.x + px(22), p.y + h * 0.5f}, ink);
    dl->AddText(f_body, f_body->FontSize, {p.x + (f_icon ? px(46) : px(16)), p.y + (h - f_body->FontSize) * 0.5f}, ink, label);
    return clicked;
}

void sidebar_bottom() {
    const float bottom = ImGui::GetWindowHeight() - px(14) - px(38);  // where the last item sits, in window space
    const float y = std::max(ImGui::GetCursorPosY() + px(12), bottom);
    const ImVec2 wp = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine({wp.x + px(12), wp.y + y - px(7)}, {wp.x + ImGui::GetWindowWidth() - px(12), wp.y + y - px(7)},
                                        rgb(tok::line));
    ImGui::SetCursorPosY(y);
}

void sidebar_end() {
    const ImVec2 p = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
    ImGui::EndChild();
    ImGui::PopStyleVar();  // ItemSpacing
    ImGui::GetWindowDrawList()->AddLine({p.x + s.x - 0.5f, p.y}, {p.x + s.x - 0.5f, p.y + s.y}, rgb(tok::line));
}

void content_begin(float footer_height) {
    ImGui::SameLine(0, 0);
    content_min = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(28), px(22)});
    ImGui::BeginChild("##content", {0, ImGui::GetContentRegionAvail().y - px(footer_height)}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
}

void content_end() { ImGui::EndChild(); }

bool footer(float height, const char* button_label, const std::string& notice, bool notice_is_error) {
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    const float h = px(height);
    const ImVec2 p{content_min.x, wp.y + ws.y - h}, q{wp.x + ws.x, wp.y + ws.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgb(tok::panel));
    dl->AddLine({p.x, p.y + 0.5f}, {q.x, p.y + 0.5f}, rgb(tok::line));
    const float bw = std::max(px(96), ImGui::CalcTextSize(button_label).x + ImGui::GetStyle().FramePadding.x * 2);
    const float bx = q.x - px(20) - bw;
    if (!notice.empty()) {
        const ImVec4 clip{p.x, p.y, bx - px(16), q.y};
        dl->AddText(f_body, f_body->FontSize, {p.x + px(24), p.y + (h - f_body->FontSize) * 0.5f},
                    rgb(notice_is_error ? tok::scrub : tok::dim), notice.c_str(), nullptr, 0.0f, &clip);
    }
    ImGui::SetCursorScreenPos({bx, p.y + (h - ImGui::GetFrameHeight()) * 0.5f});
    return ImGui::Button(button_label, {bw, 0});
}

void page_title(const char* title, const char* subtitle) {
    ImGui::PushFont(f_hero);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (subtitle && *subtitle) {
        ImGui::PushStyleColor(ImGuiCol_Text, vec(tok::dim));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(subtitle);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    space(10);
}

void section(const char* title) {
    space(10);
    ImGui::PushFont(f_title);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}

bool toggle_card(const char* title, const std::string& body, bool on, bool enabled) {
    ImGui::PushID(title);
    const float sw = px(40), sh = px(20), label_w = text_size(f_body, "Off").x + px(4);
    const Card c = card(title, body, sw + px(10) + label_w);
    ImGui::SetCursorScreenPos(c.min);
    const bool clicked = ImGui::InvisibleButton("##toggle", {c.max.x - c.min.x, c.max.y - c.min.y}) && enabled;
    const bool hov = enabled && ImGui::IsItemHovered();
    const float a = enabled ? 1.0f : 0.4f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hov) dl->AddRect(c.min, c.max, rgb(tok::line_strong), px(8));
    const ImVec2 t0{c.control_x, (c.min.y + c.max.y - sh) * 0.5f}, t1{t0.x + sw, t0.y + sh};
    if (on) {
        dl->AddRectFilled(t0, t1, rgb(hov ? tok::accent_hi : tok::accent, a), sh * 0.5f);
    } else {
        dl->AddRectFilled(t0, t1, rgb(tok::bg), sh * 0.5f);
        dl->AddRect(t0, t1, rgb(hov ? tok::dim : tok::line_strong, a), sh * 0.5f, 0, px(1.2f));
    }
    dl->AddCircleFilled({on ? t1.x - sh * 0.5f : t0.x + sh * 0.5f, t0.y + sh * 0.5f}, sh * 0.5f - px(4), rgb(on ? tok::on_accent : tok::dim, a));
    dl->AddText(f_body, f_body->FontSize, {t1.x + px(10), t0.y + (sh - f_body->FontSize) * 0.5f}, rgb(tok::dim, a), on ? "On" : "Off");
    card_end(c);
    ImGui::PopID();
    return clicked;
}

std::string pressed_key(bool mouse) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) return "Escape";
    for (int k = ImGuiKey_A; k <= ImGuiKey_Z; ++k)
        if (ImGui::IsKeyPressed(ImGuiKey(k), false)) return std::string(1, char('a' + (k - ImGuiKey_A)));
    for (int k = ImGuiKey_0; k <= ImGuiKey_9; ++k)
        if (ImGui::IsKeyPressed(ImGuiKey(k), false)) return std::string(1, char('0' + (k - ImGuiKey_0)));
    for (int k = ImGuiKey_F1; k <= ImGuiKey_F24; ++k)
        if (ImGui::IsKeyPressed(ImGuiKey(k), false)) return "F" + std::to_string(k - ImGuiKey_F1 + 1);
    if (mouse && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) return "MButton";
    if (mouse && ImGui::IsMouseClicked(3)) return "XButton1";
    if (mouse && ImGui::IsMouseClicked(4)) return "XButton2";
    return {};
}

int choice_card(const char* title, const std::string& body, const std::vector<const char*>& options, int selected, bool enabled) {
    ImGui::PushID(title);
    const float cw = px(180);
    const Card c = card(title, body, cw);
    ImGui::SetCursorScreenPos({c.control_x, (c.min.y + c.max.y - ImGui::GetFrameHeight()) * 0.5f});
    ImGui::SetNextItemWidth(cw);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(tok::raised));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, vec(tok::hover));
    ImGui::PushStyleColor(ImGuiCol_Header, vec(tok::hover));  // the option in use, in the open list
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, vec(tok::line_strong));
    int picked = -1;
    ImGui::BeginDisabled(!enabled);
    const bool known = selected >= 0 && selected < int(options.size());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(8), px(6)});  // the global 0 would clip the first and last option
    const bool open = ImGui::BeginCombo("##choice", known ? options[std::size_t(selected)] : "Custom", ImGuiComboFlags_HeightLarge);
    ImGui::PopStyleVar();
    if (open) {
        for (int i = 0; i < int(options.size()); ++i)
            if (ImGui::Selectable(options[std::size_t(i)], i == selected) && i != selected) picked = i;
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(4);
    card_end(c);
    ImGui::PopID();
    return picked;
}

bool action_card(const char* title, const std::string& body, const char* button_label, bool enabled) {
    ImGui::PushID(title);
    const float bw = std::max(px(96), ImGui::CalcTextSize(button_label).x + ImGui::GetStyle().FramePadding.x * 2);
    const Card c = card(title, body, bw);
    ImGui::SetCursorScreenPos({c.control_x, (c.min.y + c.max.y - ImGui::GetFrameHeight()) * 0.5f});
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::Button(button_label, {bw, 0});
    ImGui::EndDisabled();
    card_end(c);
    ImGui::PopID();
    return clicked;
}

void info_card(const char* title, const std::string& body, const char* word, Tone tone) {
    const Card c = card(title, body, word ? pill_width(word) : 0.0f);
    if (word) draw_pill(ImGui::GetWindowDrawList(), {c.control_x, (c.min.y + c.max.y) * 0.5f}, word, tone);
    card_end(c);
}

bool text_editor(const char* id, std::string& text, float height) {
    const float h = px(height);
    ImGui::PushFont(f_mono);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {px(12), px(10)});
    const bool changed = ImGui::InputTextMultiline(id, text.data(), text.capacity() + 1, {-FLT_MIN, h},
                                                   ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_AllowTabInput,
                                                   grow_string, &text);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    return changed;
}

// ---------- game list ----------

bool input_with_button(const char* id, const char* hint, char* buf, std::size_t size, const char* button_label) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float bw = ImGui::CalcTextSize(button_label).x + st.FramePadding.x * 2;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - bw - st.ItemSpacing.x);
    const bool entered = ImGui::InputTextWithHint(id, hint, buf, size, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool clicked = ImGui::Button(button_label);
    return entered || clicked;
}

void list_begin(const char* id, float reserve_below) {
    ImGui::BeginChild(id, {0, std::max(ImGui::GetContentRegionAvail().y - px(reserve_below), px(60))}, ImGuiChildFlags_None);
}

void list_end() { ImGui::EndChild(); }

RowClick experience_row(int index, const std::string& name, const std::string& detail, bool selected, unsigned seed, bool removable,
                        std::uint64_t icon) {
    RowClick r;
    ImGui::PushID(index);
    const float w = ImGui::GetContentRegionAvail().x, h = px(56);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    ImGui::SetNextItemAllowOverlap();  // the remove button sits on top of the row
    r.clicked = ImGui::InvisibleButton("row", {w, h});
    const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, q);
    r.launched = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected || hovered) dl->AddRectFilled(p, q, rgb(selected ? tok::raised : tok::panel), px(8));
    if (selected) dl->AddRectFilled({p.x, p.y + px(14)}, {p.x + px(3), q.y - px(14)}, rgb(tok::accent), px(2));

    const float tile = px(34);
    const ImVec2 t0{p.x + px(12), p.y + (h - tile) * 0.5f}, t1{t0.x + tile, t0.y + tile};
    if (icon) {
        dl->AddImageRounded(ImTextureID(icon), t0, t1, {0, 0}, {1, 1}, IM_COL32_WHITE, px(8));
    } else {
        const unsigned shades[] = {tok::raised, tok::hover, tok::line_strong};  // grey tiles: the app is black and white
        dl->AddRectFilled(t0, t1, rgb(shades[seed % 3]), px(8));
        const std::string letter = monogram(name);
        const ImVec2 ls = text_size(f_strong, letter.c_str());
        dl->AddText(f_strong, f_strong->FontSize, {t0.x + (tile - ls.x) * 0.5f, t0.y + (tile - ls.y) * 0.5f}, rgb(tok::text), letter.c_str());
    }

    const float tx = t1.x + px(12);
    const ImVec4 clip{tx, p.y, q.x - px(40), q.y};
    const float block = f_strong->FontSize + px(3) + f_small->FontSize;
    const float ty = p.y + (h - block) * 0.5f;
    dl->AddText(f_strong, f_strong->FontSize, {tx, ty}, rgb(tok::text), name.c_str(), nullptr, 0, &clip);
    dl->AddText(f_small, f_small->FontSize, {tx, ty + f_strong->FontSize + px(3)}, rgb(tok::faint), detail.c_str(), nullptr, 0, &clip);

    if (hovered && removable) r.removed = close_button({q.x - px(22), p.y + h * 0.5f}, px(24));
    ImGui::SetCursorScreenPos({p.x, q.y});
    ImGui::Dummy({0, 0});
    ImGui::PopID();
    if (r.removed) r.clicked = r.launched = false;
    return r;
}

// ---------- starting screen ----------

void centered_mark(float size) {
    const float w = ImGui::GetContentRegionAvail().x, m = px(size);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    mark(ImGui::GetWindowDrawList(), {p.x + (w - m) * 0.5f, p.y}, m, tok::bg);
    ImGui::Dummy({w, m});
}

void lotus(float reserve_below) {
    static Lotus flower;
    static double start = 0;
    static int last_frame = -2;
    const int now = ImGui::GetFrameCount();
    if (now > last_frame + 1) start = ImGui::GetTime();  // shown again: start over from "loading..."
    last_frame = now;
    const float t = float(std::fmod(ImGui::GetTime() - start, double(Lotus::loop_seconds)));

    const ImVec2 avail = ImGui::GetContentRegionAvail(), p = ImGui::GetCursorScreenPos();
    const float w = avail.x, h = std::max(px(120), avail.y - px(reserve_below));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + w, p.y + h}, IM_COL32_BLACK, px(8));  // the terminal black it was made for, in both themes
    // Small glyphs give more cells and so more detail (lotus.py says the same of terminal fonts): about 40 rows.
    const float size = std::clamp(h / 46.0f, px(6), px(11)), ch = size * 1.15f;
    const float cw = f_mono->CalcTextSizeA(size, FLT_MAX, 0.0f, "M").x;
    const int cols = int(w / cw), rows = int(h / ch);
    const ImVec2 o{p.x + (w - float(cols) * cw) * 0.5f, p.y + (h - float(rows) * ch) * 0.5f};
    const auto& cells = flower.frame(t, cols, rows, ch / cw);
    for (int i = 0; i < int(cells.size()); ++i)
        if (const char g = cells[i].glyph) dl->AddText(f_mono, size, {o.x + float(i % cols) * cw, o.y + float(i / cols) * ch}, rgb(cells[i].rgb), &g, &g + 1);
    if (const std::string typed = Lotus::typed(t); !typed.empty()) {  // in readable type, starting where the whole word will start
        const ImVec2 whole = text_size(f_mono, (std::string(Lotus::word) + "_").c_str());
        dl->AddText(f_mono, f_mono->FontSize, {std::floor(p.x + (w - whole.x) * 0.5f), std::floor(p.y + (h - whole.y) * 0.5f)}, IM_COL32_WHITE,
                    typed.c_str());
    }
    ImGui::Dummy({w, h});
}

void progress_bar(float fraction) {
    const float w = ImGui::GetContentRegionAvail().x, h = px(6);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    float* shown = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("##progress"), 0.0f);
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    if (fraction < *shown) *shown = fraction;  // a new launch starts from the left
    else *shown += (fraction - *shown) * std::min(1.0f, ImGui::GetIO().DeltaTime * 6.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgb(tok::raised), h * 0.5f);
    if (*shown > 0.002f) dl->AddRectFilled(p, {p.x + w * *shown, q.y}, rgb(tok::accent), h * 0.5f);
    ImGui::Dummy({w, h});
}

void hazard_card(const std::string& message) {
    const float w = ImGui::GetContentRegionAvail().x, edge = px(6), pad = px(16);
    const float wrap = w - edge - pad * 2;
    const float h = pad * 2 + text_size(f_body, message.c_str(), wrap).y;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgb(tok::raised), px(8));
    dl->AddRect(p, q, rgb(tok::scrub, 0.45f), px(8));
    // Hazard stripes on the left edge: failed states only.
    dl->PushClipRect({p.x, p.y + px(8)}, {p.x + edge, q.y - px(8)}, true);
    dl->AddRectFilled(p, {p.x + edge, q.y}, rgb(tok::bg));
    for (float y = p.y - edge; y < q.y + edge; y += px(10))
        dl->AddQuadFilled({p.x, y + edge}, {p.x + edge, y}, {p.x + edge, y + px(5)}, {p.x, y + edge + px(5)}, rgb(tok::text));
    dl->PopClipRect();
    dl->AddText(f_body, f_body->FontSize, {p.x + edge + pad, p.y + pad}, rgb(tok::text), message.c_str(), nullptr, wrap);
    ImGui::Dummy({w, h});
}

int button_row(std::initializer_list<const char*> labels, int primary, int disabled) {
    const ImGuiStyle& st = ImGui::GetStyle();
    float bw = px(112);
    for (const char* l : labels) bw = std::max(bw, ImGui::CalcTextSize(l).x + st.FramePadding.x * 2 + px(16));
    const float n = float(labels.size());
    const float total = bw * n + st.ItemSpacing.x * (n - 1);
    const float x0 = ImGui::GetCursorPosX() + std::max(0.0f, (ImGui::GetContentRegionAvail().x - total) * 0.5f);
    int clicked = -1, i = 0;
    for (const char* l : labels) {
        if (i > 0) ImGui::SameLine();
        else ImGui::SetCursorPosX(x0);
        const bool prim = i == primary;
        if (prim) {
            ImGui::PushStyleColor(ImGuiCol_Button, vec(tok::accent));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(tok::accent_hi));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, vec(tok::accent_lo));
            ImGui::PushStyleColor(ImGuiCol_Text, vec(tok::on_accent));
            ImGui::PushStyleColor(ImGuiCol_Border, vec(tok::accent));
        }
        ImGui::BeginDisabled(i == disabled);
        if (ImGui::Button(l, {bw, px(36)})) clicked = i;
        ImGui::EndDisabled();
        if (prim) ImGui::PopStyleColor(5);
        ++i;
    }
    return clicked;
}

// ---------- added for the account, lists and sliders ----------

bool account_chip(std::uint64_t avatar, const std::string& title, const std::string& subtitle, bool selected) {
    const float w = ImGui::GetContentRegionAvail().x, h = px(52), r = px(16);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q{p.x + w, p.y + h};
    const bool clicked = ImGui::InvisibleButton("##account", {w, h});
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (selected) dl->AddRectFilled(p, q, rgb(tok::raised), px(6));
    else if (hov) dl->AddRectFilled(p, q, rgb(tok::hover, 0.6f), px(6));
    draw_avatar(dl, avatar, {p.x + px(10) + r, p.y + h * 0.5f}, r, title);
    const float tx = p.x + px(20) + r * 2;
    const ImVec4 clip{tx, p.y, q.x - px(6), q.y};
    const float ty = p.y + (h - f_strong->FontSize - px(2) - f_small->FontSize) * 0.5f;
    dl->AddText(f_strong, f_strong->FontSize, {tx, ty}, rgb(tok::text), title.c_str(), nullptr, 0, &clip);
    dl->AddText(f_small, f_small->FontSize, {tx, ty + f_strong->FontSize + px(2)}, rgb(tok::faint), subtitle.c_str(), nullptr, 0, &clip);
    ImGui::Dummy({w, px(6)});
    const ImVec2 lp = ImGui::GetCursorScreenPos();
    dl->AddLine({lp.x + px(2), lp.y - px(3)}, {lp.x + w - px(2), lp.y - px(3)}, rgb(tok::line));
    ImGui::Dummy({w, px(4)});
    return clicked;
}

void profile_header(std::uint64_t avatar, const std::string& title, const std::string& subtitle) {
    const float w = ImGui::GetContentRegionAvail().x, r = px(36);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_avatar(dl, avatar, {p.x + r, p.y + r}, r, title);
    const float tx = p.x + r * 2 + px(18), ty = p.y + r - (f_hero->FontSize + px(2) + f_body->FontSize) * 0.5f;
    dl->AddText(f_hero, f_hero->FontSize, {tx, ty}, rgb(tok::text), title.c_str());
    dl->AddText(f_body, f_body->FontSize, {tx, ty + f_hero->FontSize + px(2)}, rgb(tok::dim), subtitle.c_str());
    ImGui::Dummy({w, r * 2 + px(8)});
}

bool slider_card(const char* title, const std::string& body, float& value, float min, float max, bool percent, bool enabled) {
    ImGui::PushID(title);
    const float cw = px(220);
    const Card c = card(title, body, cw);
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID id = ImGui::GetID("##slider");
    float* live = store->GetFloatRef(id, value);
    if (!store->GetBool(id + 1)) *live = value;  // not being dragged: follow the saved value
    const float k = percent ? 100.0f : 1.0f;
    float shown = *live * k;
    ImGui::SetCursorScreenPos({c.control_x, (c.min.y + c.max.y - ImGui::GetFrameHeight()) * 0.5f});
    ImGui::SetNextItemWidth(cw);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, vec(tok::raised));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, vec(tok::hover));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, vec(tok::hover));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, vec(tok::accent));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, vec(tok::accent_hi));
    ImGui::BeginDisabled(!enabled);
    if (ImGui::SliderFloat("##slider", &shown, min * k, max * k, percent ? "%.0f%%" : "%.2f", ImGuiSliderFlags_AlwaysClamp)) *live = shown / k;
    const bool released = ImGui::IsItemDeactivatedAfterEdit();
    store->SetBool(id + 1, ImGui::IsItemActive());
    ImGui::EndDisabled();
    ImGui::PopStyleColor(5);
    card_end(c);
    ImGui::PopID();
    if (released) value = *live;
    return released && enabled;
}

RowCardClick row_card(const std::string& title, const std::string& body, const std::vector<const char*>& buttons, int toggle, bool error) {
    RowCardClick out;
    ImGui::PushID(title.c_str());
    const float gap = px(8), sw = px(40), sh = px(20);
    float control_w = toggle >= 0 ? sw + (buttons.empty() ? 0.0f : px(16)) : 0.0f;
    for (std::size_t i = 0; i < buttons.size(); ++i) control_w += button_width(buttons[i]) + (i ? gap : 0.0f);
    Card c = card(title.c_str(), error ? std::string{} : body, control_w);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (error && !body.empty()) {  // the same layout as card(), with the description in red
        const float pad = px(18), text_w = std::max(px(120), (c.max.x - c.min.x) - pad * 3 - control_w);
        const float bh = text_size(f_small, body.c_str(), text_w).y;
        const float h = std::max(c.max.y - c.min.y, pad * 2 + f_strong->FontSize + px(4) + bh);
        c.max.y = c.min.y + h;
        dl->AddRectFilled(c.min, c.max, rgb(tok::panel), px(8));
        dl->AddRect(c.min, c.max, rgb(tok::scrub, 0.45f), px(8));
        const float ty = c.min.y + (h - f_strong->FontSize - px(4) - bh) * 0.5f;
        dl->AddText(f_strong, f_strong->FontSize, {c.min.x + pad, ty}, rgb(tok::text), title.c_str());
        dl->AddText(f_small, f_small->FontSize, {c.min.x + pad, ty + f_strong->FontSize + px(4)}, rgb(tok::scrub), body.c_str(), nullptr, text_w);
    }
    float x = c.control_x;
    const float mid = (c.min.y + c.max.y) * 0.5f;
    if (toggle >= 0) {
        const ImVec2 t0{x, mid - sh * 0.5f};
        ImGui::SetCursorScreenPos({t0.x - px(4), t0.y - px(6)});
        out.toggled = ImGui::InvisibleButton("##switch", {sw + px(8), sh + px(12)});
        draw_switch(dl, t0, toggle == 1, ImGui::IsItemHovered(), 1.0f);
        x += sw + (buttons.empty() ? 0.0f : px(16));
    }
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        ImGui::SetCursorScreenPos({x, mid - ImGui::GetFrameHeight() * 0.5f});
        if (ImGui::Button(buttons[i], {button_width(buttons[i]), 0})) out.button = int(i);
        x += button_width(buttons[i]) + gap;
    }
    card_end(c);
    ImGui::PopID();
    return out;
}

int group_header(const std::string& title, const std::string& detail, const std::vector<const char*>& buttons) {
    space(8);
    const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight() + px(4);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float bw = 0;
    for (std::size_t i = 0; i < buttons.size(); ++i) bw += button_width(buttons[i]) + (i ? px(8) : 0.0f);
    const ImVec4 clip{p.x, p.y, p.x + w - bw - px(16), p.y + h};
    const float ty = p.y + (h - f_title->FontSize) * 0.5f;
    dl->AddText(f_title, f_title->FontSize, {p.x, ty}, rgb(tok::text), title.c_str(), nullptr, 0, &clip);
    const float tw = std::min(text_size(f_title, title.c_str()).x, clip.z - p.x);
    if (!detail.empty())
        dl->AddText(f_small, f_small->FontSize, {p.x + tw + px(10), ty + f_title->FontSize - f_small->FontSize - px(2)}, rgb(tok::faint),
                    detail.c_str(), nullptr, 0, &clip);
    int clicked = -1;
    float x = p.x + w - bw;
    ImGui::PushID(title.c_str());
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        ImGui::SetCursorScreenPos({x, p.y + (h - ImGui::GetFrameHeight()) * 0.5f});
        if (ImGui::Button(buttons[i], {button_width(buttons[i]), 0})) clicked = int(i);
        x += button_width(buttons[i]) + px(8);
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos({p.x, p.y + h + px(4)});
    ImGui::Dummy({w, 0});
    return clicked;
}

int button_bar(std::initializer_list<const char*> labels, int primary, unsigned disabled_mask) {
    int clicked = -1, i = 0;
    for (const char* l : labels) {
        if (i > 0) ImGui::SameLine();
        if (i == primary) push_primary();
        ImGui::BeginDisabled((disabled_mask >> i) & 1u);
        if (ImGui::Button(l, {std::max(px(96), button_width(l)), 0})) clicked = i;
        ImGui::EndDisabled();
        if (i == primary) ImGui::PopStyleColor(5);
        ++i;
    }
    return clicked;
}

}  // namespace nexus::ui
