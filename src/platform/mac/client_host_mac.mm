#include "platform/mac/client_host_mac.hpp"

#import <AppKit/AppKit.h>
#include <signal.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>

#include "core/json_peek.hpp"
#include "platform/os.hpp"

namespace nexus::platform {

namespace fs = std::filesystem;

namespace {

NSString* ns(const fs::path& p) {
    NSString* out = [NSString stringWithUTF8String:utf8(p).c_str()];
    return out ? out : @"";
}

fs::path home() {
    if (const char* h = std::getenv("HOME"); h && *h) return h;
    return NSHomeDirectory().fileSystemRepresentation;
}

fs::path settings_file(const fs::path& app) { return app / "Contents" / "MacOS" / "ClientSettings" / "ClientAppSettings.json"; }

// The client log Roblox opened for this run: newest *_Player_*_last.log written since we started it.
fs::path find_log(const fs::path& dir, fs::file_time_type since) {
    fs::path best;
    fs::file_time_type best_time = since - std::chrono::seconds(5);
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        const auto name = e.path().filename().string();
        if (name.find("_Player_") == std::string::npos || name.find("CrashHandler") != std::string::npos) continue;
        const auto t = e.last_write_time(ec);
        if (!ec && t >= best_time) {
            best = e.path();
            best_time = t;
        }
    }
    return best;
}

}  // namespace

fs::path MacClientHost::client_dir() const {
    @autoreleasepool {
        std::error_code ec;
        NSURL* url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:@"com.roblox.RobloxPlayer"];
        if (url && fs::exists(fs::path(url.fileSystemRepresentation) / "Contents" / "Info.plist", ec)) return url.fileSystemRepresentation;
        for (const auto& p : {fs::path("/Applications/Roblox.app"), home() / "Applications" / "Roblox.app"})
            if (fs::exists(p / "Contents" / "Info.plist", ec)) return p;
        return {};
    }
}

core::Result<std::string> MacClientHost::installed_version() {
    const auto app = client_dir();
    if (app.empty()) return std::string{};
    @autoreleasepool {
        NSURL* plist = [NSURL fileURLWithPath:ns(app / "Contents" / "Info.plist")];
        NSDictionary* info = [NSDictionary dictionaryWithContentsOfURL:plist error:nil];
        id version = info[@"CFBundleShortVersionString"];
        return [version isKindOfClass:NSString.class] ? std::string([version UTF8String]) : std::string("unknown");
    }
}

core::Result<std::string> MacClientHost::latest_version() {
    auto body = https_get("clientsettingscdn.roblox.com", "/v2/client-version/MacPlayer");
    if (!body) return body.error();
    const auto version = core::json_string_field(body.value(), "version");
    if (!version || version->empty() || version->size() > 40 ||
        !std::ranges::all_of(*version, [](unsigned char c) { return std::isdigit(c) || c == '.'; }))
        return core::Error{"bad_version", "Roblox's version answer looks wrong"};
    return *version;
}

core::Result<void> MacClientHost::install(const std::string&) {
    if (client_dir().empty()) return core::Error{"not_installed", "Roblox isn't installed yet. Get it from roblox.com, then try again"};
    return {};  // Roblox on a Mac updates itself when it starts
}

core::Result<std::optional<std::string>> MacClientHost::read_settings() {
    const auto app = client_dir();
    if (app.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    const auto path = settings_file(app);
    std::error_code ec;
    if (!fs::exists(path, ec)) return std::optional<std::string>{};
    std::ifstream in(path, std::ios::binary);
    if (!in) return core::Error{"read_failed", "could not read " + path.string()};
    return std::optional<std::string>{std::string(std::istreambuf_iterator<char>(in), {})};
}

core::Result<void> MacClientHost::write_settings(const std::optional<std::string>& contents) {
    const auto app = client_dir();
    if (app.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    const auto path = settings_file(app);
    std::error_code ec;
    if (!contents) {
        fs::remove(path, ec);
        return ec ? core::Error{"write_failed", "could not delete " + path.string()} : core::Result<void>{};
    }
    fs::create_directories(path.parent_path(), ec);
    auto tmp = path;
    tmp += ".nexus-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << *contents;
        if (!out.flush()) return core::Error{"write_failed", "could not write " + tmp.string()};
    }
    fs::rename(tmp, path, ec);  // replaces in one step, so Roblox never reads half a file
    if (ec) return core::Error{"write_failed", "could not replace " + path.string()};
    return {};
}

// high_priority is left out: raising another app's priority on a Mac needs administrator rights.
core::Result<int> MacClientHost::start(const std::string& link, bool) {
    const auto app = client_dir();
    if (app.empty()) return core::Error{"not_installed", "Roblox isn't installed"};
    started_at_ = fs::file_time_type::clock::now();
    @autoreleasepool {
        NSWorkspaceOpenConfiguration* config = [NSWorkspaceOpenConfiguration configuration];
        config.activates = YES;
        NSURL* app_url = [NSURL fileURLWithPath:ns(app)];
        __block pid_t pid = 0;
        __block NSString* why = nil;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        void (^finished)(NSRunningApplication*, NSError*) = ^(NSRunningApplication* running, NSError* error) {
            if (running) pid = running.processIdentifier;
            if (error) why = error.localizedDescription;
            dispatch_semaphore_signal(done);
        };
        if (link.empty()) {  // no link: Roblox opens its app home, as other launchers do
            [NSWorkspace.sharedWorkspace openApplicationAtURL:app_url configuration:config completionHandler:finished];
        } else {
            // Straight to Roblox.app, not to whatever has Play buttons (which may be Nexus).
            NSURL* url = [NSURL URLWithString:ns(fs::path(link))];
            if (!url) return core::Error{"bad_link", "That Play link isn't one Roblox can open"};
            [NSWorkspace.sharedWorkspace openURLs:@[url] withApplicationAtURL:app_url configuration:config completionHandler:finished];
        }
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, std::int64_t(20) * std::int64_t(NSEC_PER_SEC))) != 0 || !pid)
            return core::Error{"start_failed", why ? "could not start Roblox: " + std::string(why.UTF8String) : std::string("could not start Roblox")};
        return int(pid);
    }
}

core::Result<void> MacClientHost::follow(int pid, const std::function<void(const std::string&)>& on_log_line) {
    if (pid <= 0) return core::Error{"not_started", "Roblox is not running"};
    const auto logs = home() / "Library" / "Logs" / "Roblox";
    fs::path log;
    std::streamoff offset = 0;
    std::string partial;
    auto pump = [&] {
        if (log.empty()) log = find_log(logs, started_at_);
        if (log.empty()) return;
        std::ifstream in(log, std::ios::binary);
        if (!in) return;
        in.seekg(offset);
        std::string chunk(std::istreambuf_iterator<char>(in), {});
        offset += std::streamoff(chunk.size());
        partial += chunk;
        for (std::size_t nl; (nl = partial.find('\n')) != std::string::npos; partial.erase(0, nl + 1)) {
            auto line = partial.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            on_log_line(line);
        }
    };
    while (kill(pid, 0) == 0) {  // Roblox isn't our child, so it can't be waited for; it's polled
        pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    pump();
    return {};
}

}  // namespace nexus::platform
