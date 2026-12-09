#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "platform/client_host.hpp"

namespace nexus::platform {

// Roblox.app, wherever macOS knows it is. Roblox updates itself on a Mac, so install() only checks that it's there.
class MacClientHost final : public ClientHost {
public:
    core::Result<std::string> installed_version() override;
    core::Result<std::string> latest_version() override;
    core::Result<void> install(const std::string& version) override;
    core::Result<std::optional<std::string>> read_settings() override;
    core::Result<void> write_settings(const std::optional<std::string>& contents) override;
    core::Result<int> start(const std::string& link, bool high_priority) override;
    core::Result<void> follow(int pid, const std::function<void(const std::string&)>& on_log_line) override;

    // Roblox.app; empty when it isn't installed.
    std::filesystem::path client_dir() const;

private:
    std::filesystem::file_time_type started_at_{};
};

}  // namespace nexus::platform
