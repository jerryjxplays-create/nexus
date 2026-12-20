#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "platform/client_host.hpp"

namespace nexus::platform {

// The Roblox client Roblox's installer put in place, else the newest one installed by Roblox or another launcher.
class Win32ClientHost final : public ClientHost {
public:
    Win32ClientHost();
    ~Win32ClientHost() override;

    core::Result<std::string> installed_version() override;
    core::Result<std::string> latest_version() override;
    core::Result<void> install(const std::string& version) override;
    core::Result<std::optional<std::string>> read_settings() override;
    core::Result<void> write_settings(const std::optional<std::string>& contents) override;
    core::Result<int> start(const std::string& link, bool high_priority) override;
    core::Result<void> follow(int pid, const std::function<void(const std::string&)>& on_log_line) override;

    // The Versions\version-* folder Roblox runs from; empty when none.
    std::filesystem::path client_dir() const;

private:
    std::filesystem::path local_roblox_;
    std::filesystem::path settings_dir_;  // where read_settings found the FastFlags file
    void* process_ = nullptr;  // HANDLE of the started client
    std::filesystem::file_time_type started_at_{};
};

}  // namespace nexus::platform
