#include "modules/macros/library.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <utility>

#include "contracts/keys.hpp"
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

fs::path free_name(const fs::path& dir, const std::string& stem, const std::string& ext) {
    std::error_code ec;
    auto p = dir / utf8_path(stem + ext);
    for (int n = 2; fs::exists(p, ec) && n < 1000; ++n) p = dir / utf8_path(stem + " " + std::to_string(n) + ext);
    return p;
}

// Where an AutoHotkey script's Bind := "..." line keeps its key: the offset and length of the text in the quotes.
std::optional<std::pair<std::size_t, std::size_t>> find_bind(const std::string& text) {
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::size_t i = at;
        const auto blanks = [&] {
            while (i < end && (text[i] == ' ' || text[i] == '\t')) ++i;
        };
        blanks();
        if (text.compare(i, 4, "Bind") == 0) {
            i += 4;
            blanks();
            if (text.compare(i, 2, ":=") == 0) {
                i += 2;
                blanks();
                const std::size_t close = i < end && text[i] == '"' ? text.find('"', i + 1) : std::string::npos;
                if (close < end) return std::pair{i + 1, close - i - 1};
            }
        }
        at = end + 1;
    }
    return std::nullopt;
}

// A Nexus macro with its toggle key set: its toggle line changed, or one added before its first step.
std::string with_toggle(const std::string& text, const std::string& key) {
    std::size_t first_step = std::string::npos;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::size_t stop = end;
        if (stop > at && text[stop - 1] == '\r') --stop;
        const std::size_t i = text.find_first_not_of(" \t", at);
        if (i < stop && text[i] != '#' && text[i] != ';') {
            const std::size_t word_end = std::min(text.find_first_of(" \t", i), stop);
            if (lower(text.substr(i, word_end - i)) == "toggle") return text.substr(0, i) + "toggle " + key + text.substr(stop);
            if (first_step == std::string::npos) first_step = at;
        }
        at = end + 1;
    }
    const std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    if (first_step != std::string::npos) return text.substr(0, first_step) + "toggle " + key + nl + text.substr(first_step);
    return text + (text.empty() || text.back() == '\n' ? "" : nl) + "toggle " + key + nl;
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
    const auto add = [&](const fs::directory_entry& e, const std::string& category) {
        std::error_code ec;
        const auto ext = lower(e.path().extension().string());
        if ((ext != ".txt" && ext != ".ahk") || !e.is_regular_file(ec)) return;
        Entry m;
        m.file = e.path();
        const auto stem = e.path().stem().u8string();
        m.name.assign(stem.begin(), stem.end());
        m.category = category;
        m.ahk = ext == ".ahk";
        m.enabled = !off.contains(key(e.path()));
        if (m.ahk) {
            const auto head = read_start(e.path(), 4096);
            m.v2 = lower(head).find("#requires autohotkey v2") != std::string::npos;
            m.about = first_note(head);
            if (m.about.empty()) m.about = m.v2 ? "AutoHotkey v2 script" : "AutoHotkey v1 script";
            if (const auto at = find_bind(head)) {
                m.takes_key = true;
                m.key = head.substr(at->first, at->second);
            }
        } else if (fs::file_size(e.path(), ec) > 256 * 1024) {
            m.broken = true;
            m.about = "This file is too big to be a macro.";
        } else {
            const auto parsed = parse(read_start(e.path(), 256 * 1024));
            m.broken = !parsed.ok();
            m.about = parsed ? describe(parsed.value()) : parsed.error().message;
            m.takes_key = parsed.ok();
            if (parsed && parsed.value().toggle) m.key = contracts::key_label(*parsed.value().toggle);
        }
        out.push_back(std::move(m));
    };
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder(place_id), ec)) {
        std::error_code sub;
        if (!e.is_directory(sub)) {
            add(e, "");
            continue;
        }
        const auto name = e.path().filename().u8string();  // a kind of macro, like Silentheart
        if (name.empty() || name[0] == u8'.') continue;
        for (const auto& f : fs::directory_iterator(e.path(), sub)) add(f, std::string(name.begin(), name.end()));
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

// A game's folder, or one of its subfolders: category is a folder's name, never a path.
std::optional<fs::path> Library::kind_folder(std::int64_t place_id, const std::string& category) const {
    if (category.empty()) return folder(place_id);
    if (category == "." || category == ".." || category.find_first_of("/\\:") != std::string::npos) return std::nullopt;
    return folder(place_id) / utf8_path(category);
}

core::Result<fs::path> Library::add_copy(std::int64_t place_id, const fs::path& from, const std::string& category) {
    const auto ext = lower(from.extension().string());
    if (ext != ".txt" && ext != ".ahk") return core::Error{"wrong_type", "Macros are .txt (Nexus) or .ahk (AutoHotkey) files."};
    const auto dir = kind_folder(place_id, category);
    if (!dir) return core::Error{"bad_kind", "That isn't a kind of macro."};
    std::error_code ec;
    fs::create_directories(*dir, ec);
    const auto stem = from.stem().u8string();
    const auto to = free_name(*dir, std::string(stem.begin(), stem.end()), ext);
    if (!fs::copy_file(from, to, ec)) return core::Error{"copy_failed", "Couldn't copy that file into the macro folder."};
    return to;
}

core::Result<fs::path> Library::add_new(std::int64_t place_id, const std::string& category) {
    const auto dir = kind_folder(place_id, category);
    if (!dir) return core::Error{"bad_kind", "That isn't a kind of macro."};
    std::error_code ec;
    fs::create_directories(*dir, ec);
    const auto to = free_name(*dir, "New macro", ".txt");
    if (!write_all(to, new_macro_text)) return core::Error{"write_failed", "Couldn't make a new macro file."};
    return to;
}

core::Result<void> Library::set_key(const Entry& e, const std::string& key) {
    // The key is written into the file, so letters and digits only: "z", "F6", "XButton1".
    if (key.empty() || key.size() > 16 || !std::ranges::all_of(key, [](unsigned char c) { return std::isalnum(c) != 0; }))
        return core::Error{"bad_key", "Nexus can't use that key."};
    if (!e.ahk && !contracts::key_from_name(key)) return core::Error{"bad_key", "Nexus macros (.txt) take keyboard keys, not mouse buttons."};
    std::error_code ec;
    const auto size = fs::file_size(e.file, ec);
    if (ec || size > 256 * 1024) return core::Error{"read_failed", "Couldn't read " + e.name + "."};
    std::string text = read_start(e.file, std::size_t(size));
    if (e.ahk) {
        const auto at = find_bind(text);
        if (!at) return core::Error{"no_key", e.name + " sets its own keys: click Edit to change them."};
        text.replace(at->first, at->second, key);
    } else {
        text = with_toggle(text, key);
    }
    if (!write_all(e.file, text)) return core::Error{"write_failed", "Couldn't save the key for " + e.name + "."};
    return {};
}

}  // namespace nexus::macros
