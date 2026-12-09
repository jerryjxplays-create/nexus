#include "modules/flags/flag_stack.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <string_view>

#include "core/json_peek.hpp"

namespace nexus::flags {

using contracts::FlagAssignment;
using contracts::ResolvedFlag;

std::vector<ResolvedFlag> FlagStack::resolve_all() const {
    auto sorted = assignments_;
    std::ranges::stable_sort(sorted, {}, &FlagAssignment::layer);
    std::map<std::string, std::vector<FlagAssignment>> by_key;
    for (auto& a : sorted) by_key[a.key].push_back(a);

    std::vector<ResolvedFlag> out;
    for (auto& [key, chain] : by_key) out.push_back({key, chain.back().value, std::move(chain)});
    return out;
}

std::vector<FlagIssue> validate(const std::vector<ResolvedFlag>& flags, const FlagCatalog& catalog) {
    static constexpr const char* type_names[] = {"bool", "int", "string"};
    std::vector<FlagIssue> issues;
    for (const auto& f : flags) {
        const auto* entry = catalog.find(f.key);
        if (!entry) {
            issues.push_back({f.key, IssueKind::UnknownKey, "not in the flag catalog"});
        } else if (f.value.index() != static_cast<std::size_t>(entry->type)) {
            issues.push_back({f.key, IssueKind::WrongType,
                              std::string("expected ") + type_names[int(entry->type)] + ", got " + type_names[f.value.index()]});
        } else if (!entry->allowed) {
            issues.push_back({f.key, IssueKind::NotAllowed, "Roblox ignores this flag (not on its allowlist)"});
        }
    }
    return issues;
}

namespace {

void append_json_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

}  // namespace

std::string to_settings_json(const std::vector<ResolvedFlag>& flags) {
    std::string out = "{";
    for (std::size_t i = 0; i < flags.size(); ++i) {
        out += i == 0 ? "\n  " : ",\n  ";
        append_json_string(out, flags[i].key);
        out += ": ";
        std::visit(
            [&](const auto& v) {
                using V = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<V, bool>) out += v ? "true" : "false";
                else if constexpr (std::is_same_v<V, std::int64_t>) out += std::to_string(v);
                else append_json_string(out, v);
            },
            flags[i].value);
    }
    out += flags.empty() ? "}\n" : "\n}\n";
    return out;
}

core::Result<std::vector<FlagAssignment>> parse_fastflags(const std::string& s, contracts::Layer layer, const std::string& source) {
    std::size_t i = 0;
    auto fail = [&](const char* what) {
        const auto line = 1 + std::count(s.begin(), s.begin() + std::ptrdiff_t(std::min(i, s.size())), '\n');
        return core::Error{"bad_fastflags", "line " + std::to_string(line) + ": " + what};
    };
    auto skip_space = [&] {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    };
    auto at = [&](char c) { return i < s.size() && s[i] == c; };
    auto digit = [&] { return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])); };

    std::vector<FlagAssignment> out;
    skip_space();
    if (i == s.size()) return out;  // nothing pasted yet
    if (!at('{')) return fail("expected { at the start");
    ++i;
    for (;;) {
        skip_space();
        if (at('}')) break;
        if (!at('"')) return fail("expected a flag name in quotes");
        std::size_t next = i;
        auto key = core::json_detail::read_string(s, i, next);
        if (!key) return fail("a flag name is missing its closing quote");
        if (key->empty()) return fail("a flag name is empty");
        i = next;
        skip_space();
        if (!at(':')) return fail("expected : after the flag name");
        ++i;
        skip_space();

        contracts::FlagValue value;
        if (at('"')) {
            auto text = core::json_detail::read_string(s, i, next);
            if (!text) return fail("a value is missing its closing quote");
            value = std::move(*text);
            i = next;
        } else if (s.compare(i, 4, "true") == 0) {
            value = true;
            i += 4;
        } else if (s.compare(i, 5, "false") == 0) {
            value = false;
            i += 5;
        } else if (at('-') || digit()) {
            const std::size_t start = i++;
            while (digit() || (i < s.size() && std::string_view(".eE+-").find(s[i]) != std::string_view::npos)) ++i;
            const std::string number = s.substr(start, i - start);
            if (number == "-") return fail("expected a number after -");
            std::int64_t n = 0;
            const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), n);
            if (ec == std::errc() && end == number.data() + number.size()) value = n;
            else value = number;  // decimals and huge numbers stay text, which Roblox reads too
        } else {
            return fail("expected a value: true, false, a number or text in quotes");
        }
        out.push_back({std::move(*key), std::move(value), layer, source});

        skip_space();
        if (at(',')) {  // a comma before } is fine too
            ++i;
            continue;
        }
        if (!at('}')) return fail("expected , or } after the value");
        break;
    }
    ++i;  // past }
    skip_space();
    if (i < s.size()) return fail("there's more text after the closing }");
    return out;
}

}  // namespace nexus::flags
