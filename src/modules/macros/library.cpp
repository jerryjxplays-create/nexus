#include "modules/macros/library.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#include "modules/macros/macro.hpp"

namespace nexus::macros {

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string read_start(const fs::path& p, std::size_t limit) {
    std::ifstream in(p, std::ios::binary);
    std::string s(limit, '\0');
    in.read(s.data(), std::streamsize(limit));
    s.resize(std::size_t(in.gcount()));
    return s;
}

fs::path utf8_path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

// What an AutoHotkey script says it does: the text of its first ; comment line.
std::string first_note(const std::string& head) {
    for (std::size_t at = 0; at < head.size();) {
        auto end = head.find('\n', at);
        if (end == std::string::npos) end = head.size();
        std::string line = head.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line[start] != ';') continue;
        const auto text = line.find_first_not_of("; \t", start);
        if (text == std::string::npos) continue;  // an empty note
        line.erase(0, text);
        std::size_t cut = std::min<std::size_t>(line.size(), 200);
        while (cut > 0 && cut < line.size() && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) --cut;  // whole UTF-8 letters
        line.resize(cut);
        return line;
    }
    return {};
}

bool write_all(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
    return bool(out.flush());
}

constexpr const char* new_macro_text =
    "# A Nexus macro. Lines that start with # are notes; Nexus skips them.\n"
    "#\n"
    "# toggle F6       F6 starts and stops the macro while you play\n"
    "# press e         taps a key           hold w 2      holds a key for 2 seconds\n"
    "# down shift      holds a key down     up shift      lets it go\n"
    "# click           left click           click right 400 300   right click at a spot in the window\n"
    "# move 400 300    moves the mouse      scroll up 3   scrolls the wheel\n"
    "# type hello      types text           wait 0.5      waits half a second\n"
    "# repeat 10 ... end   does the lines between 10 times (repeat on its own: until you stop it)\n"
    "\n"
    "toggle F6\n"
    "repeat\n"
    "  click\n"
    "  wait 0.5\n"
    "end\n";

}  // namespace

fs::path Library::folder(std::int64_t place_id) const { return root_ / (place_id ? std::to_string(place_id) : std::string("all")); }

std::string Library::key(const fs::path& file) const {
    std::error_code ec;
    return fs::relative(file, root_, ec).generic_string();
}

std::set<std::string> Library::disabled() const {
    std::set<std::string> out;
    std::ifstream in(root_ / "disabled.txt", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) out.insert(line);
    }
    return out;
}

std::vector<Entry> Library::list(std::int64_t place_id) const {
    std::vector<Entry> out;
    const auto off = disabled();
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder(place_id), ec)) {
        const auto ext = lower(e.path().extension().string());
        if ((ext != ".txt" && ext != ".ahk") || !e.is_regular_file(ec)) continue;
        Entry m;
        m.file = e.path();
        const auto stem = e.path().stem().u8string();
        m.name.assign(stem.begin(), stem.end());
        m.ahk = ext == ".ahk";
        m.enabled = !off.contains(key(e.path()));
        if (m.ahk) {
            const auto head = read_start(e.path(), 4096);
            m.v2 = lower(head).find("#requires autohotkey v2") != std::string::npos;
            m.about = first_note(head);
            if (m.about.empty()) m.about = m.v2 ? "AutoHotkey v2 script" : "AutoHotkey v1 script";
        } else if (fs::file_size(e.path(), ec) > 256 * 1024) {
            m.broken = true;
            m.about = "This file is too big to be a macro.";
        } else {
            const auto parsed = parse(read_start(e.path(), 256 * 1024));
            m.broken = !parsed.ok();
            m.about = parsed ? describe(parsed.value()) : parsed.error().message;
        }
        out.push_back(std::move(m));
    }
    std::ranges::sort(out, [](const Entry& a, const Entry& b) { return lower(a.name) < lower(b.name); });
    return out;
}

std::vector<std::int64_t> Library::places() const {
    std::vector<std::int64_t> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root_, ec)) {
        const auto name = e.path().filename().string();
        if (!e.is_directory(ec) || name.empty() || name.size() > 18 || !std::ranges::all_of(name, [](unsigned char c) { return std::isdigit(c); }))
            continue;
        out.push_back(std::stoll(name));
    }
    std::ranges::sort(out);
    return out;
}

core::Result<void> Library::set_enabled(const fs::path& file, bool on) {
    auto off = disabled();
    if (on) off.erase(key(file));
    else off.insert(key(file));
    std::string text;
    for (const auto& k : off) text += k + "\n";
    std::error_code ec;
    fs::create_directories(root_, ec);
    if (!write_all(root_ / "disabled.txt", text)) return core::Error{"write_failed", "Couldn't save which macros are on"};
    return {};
}

fs::path Library::free_name(std::int64_t place_id, const std::string& stem, const std::string& ext) const {
    std::error_code ec;
    auto p = folder(place_id) / utf8_path(stem + ext);
    for (int n = 2; fs::exists(p, ec) && n < 1000; ++n) p = folder(place_id) / utf8_path(stem + " " + std::to_string(n) + ext);
    return p;
}

core::Result<fs::path> Library::add_copy(std::int64_t place_id, const fs::path& from) {
    const auto ext = lower(from.extension().string());
    if (ext != ".txt" && ext != ".ahk") return core::Error{"wrong_type", "Macros are .txt (Nexus) or .ahk (AutoHotkey) files."};
    std::error_code ec;
    fs::create_directories(folder(place_id), ec);
    const auto stem = from.stem().u8string();
    const auto to = free_name(place_id, std::string(stem.begin(), stem.end()), ext);
    if (!fs::copy_file(from, to, ec)) return core::Error{"copy_failed", "Couldn't copy that file into the macro folder."};
    return to;
}

core::Result<fs::path> Library::add_new(std::int64_t place_id) {
    std::error_code ec;
    fs::create_directories(folder(place_id), ec);
    const auto to = free_name(place_id, "New macro", ".txt");
    if (!write_all(to, new_macro_text)) return core::Error{"write_failed", "Couldn't make a new macro file."};
    return to;
}

}  // namespace nexus::macros
