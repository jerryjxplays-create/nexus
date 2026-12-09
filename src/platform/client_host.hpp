#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/result.hpp"

namespace nexus::platform {

// The Roblox client, seen from outside its process. One implementation per OS, plus a fake for tests.
class ClientHost {
public:
    virtual ~ClientHost() = default;

    virtual core::Result<std::string> installed_version() = 0;  // "" when not installed
    virtual core::Result<std::string> latest_version() = 0;
    virtual core::Result<void> install(const std::string& version) = 0;  // download and hash-check

    virtual core::Result<std::optional<std::string>> read_settings() = 0;  // nullopt when there is no file
    virtual core::Result<void> write_settings(const std::optional<std::string>& contents) = 0;  // atomic; nullopt deletes

    // Returns the process id. Empty link: the Roblox app. high_priority: above-normal CPU priority.
    virtual core::Result<int> start(const std::string& link, bool high_priority) = 0;
    // Blocks until the client exits, passing each new client log line.
    virtual core::Result<void> follow(int pid, const std::function<void(const std::string&)>& on_log_line) = 0;
};

}  // namespace nexus::platform
