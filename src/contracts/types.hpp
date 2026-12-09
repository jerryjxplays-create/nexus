#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace nexus::contracts {

// Alternative order (bool, int, string) matches flags::FlagType.
using FlagValue = std::variant<bool, std::int64_t, std::string>;

// Later layers win. The root loadout (no parent) is Base; loadouts that extend it are Loadout.
enum class Layer { Base, Loadout, Experience, Plugin, Session };

struct FlagAssignment {
    std::string key;
    FlagValue value;
    Layer layer;
    std::string source;  // e.g. "loadout Competitive"
};

struct ResolvedFlag {
    std::string key;
    FlagValue value;
    std::vector<FlagAssignment> chain;  // lowest layer first; back() is the winner
};

// Parsed from a launch link. Deliberately holds no part of the link itself: it carries an auth ticket.
struct LaunchRequest {
    std::int64_t place_id = 0;  // 0 when the link names no place (e.g. follow-a-user links)
    std::string server_id;
};

enum class Stage { Resolve, Verify, Configure, Ignite, Attach, StandDown };
inline constexpr std::size_t stage_count = 6;

enum class StageStatus { Pending, Running, Done, Skipped, Scrubbed };

inline const char* stage_name(Stage s) {
    constexpr const char* names[stage_count] = {"Resolve", "Verify", "Configure", "Ignite", "Attach", "Stand down"};
    return names[static_cast<std::size_t>(s)];
}

}  // namespace nexus::contracts
