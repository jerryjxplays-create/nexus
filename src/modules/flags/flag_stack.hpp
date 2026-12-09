#pragma once

#include <map>
#include <string>
#include <vector>

#include "contracts/types.hpp"
#include "core/result.hpp"

namespace nexus::flags {

enum class FlagType { Bool, Int, String };  // same order as contracts::FlagValue

struct CatalogEntry {
    std::string key;
    FlagType type;
    bool allowed;  // on Roblox's client flag allowlist
    std::string category = {};
    std::string description = {};
};

class FlagCatalog {
public:
    void add(CatalogEntry entry) {
        auto key = entry.key;
        entries_.insert_or_assign(std::move(key), std::move(entry));
    }
    const CatalogEntry* find(const std::string& key) const {
        auto it = entries_.find(key);
        return it == entries_.end() ? nullptr : &it->second;
    }

private:
    std::map<std::string, CatalogEntry> entries_;
};

class FlagStack {
public:
    void set(contracts::FlagAssignment a) { assignments_.push_back(std::move(a)); }
    // Sorted by key. Within a layer, later assignments win (a child loadout over its parent).
    std::vector<contracts::ResolvedFlag> resolve_all() const;

private:
    std::vector<contracts::FlagAssignment> assignments_;
};

enum class IssueKind { UnknownKey, WrongType, NotAllowed };

struct FlagIssue {
    std::string key;
    IssueKind kind;
    std::string message;
};

std::vector<FlagIssue> validate(const std::vector<contracts::ResolvedFlag>& flags, const FlagCatalog& catalog);

// The client settings file: a JSON object of key to value.
std::string to_settings_json(const std::vector<contracts::ResolvedFlag>& flags);

// FastFlags as players paste them: a JSON object of key to true/false, a whole number or text. Empty input is no flags.
// Errors point at the line, e.g. "line 3: expected , or } after the value".
core::Result<std::vector<contracts::FlagAssignment>> parse_fastflags(const std::string& json, contracts::Layer layer,
                                                                      const std::string& source);

}  // namespace nexus::flags
