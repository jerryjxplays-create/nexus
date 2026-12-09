#pragma once

#include <vector>

#include "platform/client_host.hpp"

namespace nexus::platform {

// Scriptable stand-in for the Roblox client, so the whole sequence runs in CI on any OS.
class FakeClientHost final : public ClientHost {
public:
    std::string installed = "version-a";
    std::string latest = "version-a";
    bool fail_install = false;
    bool fail_start = false;
    std::optional<std::string> settings;
    std::vector<std::string> log_lines;

    // Recorded for assertions.
    std::vector<std::string> installs;
    std::vector<std::optional<std::string>> writes;
    std::optional<std::string> settings_while_running;
    std::vector<std::string> started_links;
    bool started_high_priority = false;

    core::Result<std::string> installed_version() override { return installed; }
    core::Result<std::string> latest_version() override { return latest; }

    core::Result<void> install(const std::string& version) override {
        if (fail_install) return core::Error{"download_failed", "download failed"};
        installs.push_back(version);
        installed = version;
        return {};
    }

    core::Result<std::optional<std::string>> read_settings() override { return settings; }

    core::Result<void> write_settings(const std::optional<std::string>& contents) override {
        writes.push_back(contents);
        settings = contents;
        return {};
    }

    core::Result<int> start(const std::string& link, bool high_priority) override {
        if (fail_start) return core::Error{"start_failed", "client did not start"};
        started_links.push_back(link);
        started_high_priority = high_priority;
        return 4242;
    }

    core::Result<void> follow(int, const std::function<void(const std::string&)>& on_log_line) override {
        settings_while_running = settings;
        for (const auto& line : log_lines) on_log_line(line);
        return {};
    }
};

}  // namespace nexus::platform
