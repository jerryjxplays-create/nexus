// What Nexus needs from macOS (os.hpp), apart from the Roblox client (client_host_mac.mm) and macro input (input_mac.mm).
#include "platform/os.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreServices/CoreServices.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <CommonCrypto/CommonHMAC.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <uuid/uuid.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>

extern char** environ;

namespace nexus::platform {

namespace fs = std::filesystem;

namespace {

NSString* const roblox_id = @"com.roblox.RobloxPlayer";
NSString* const link_schemes[] = {@"roblox-player", @"roblox"};

NSString* ns(const std::string& s) {
    NSString* out = [NSString stringWithUTF8String:s.c_str()];
    return out ? out : @"";
}

std::string str(NSString* s) {
    const char* c = s.UTF8String;
    return c ? std::string(c) : std::string();
}

NSURL* file_url(const fs::path& p) { return [NSURL fileURLWithPath:ns(utf8(p))]; }

fs::path home() {
    if (const char* h = std::getenv("HOME"); h && *h) return h;
    return NSHomeDirectory().fileSystemRepresentation;
}

core::Result<std::string> request(const std::string& host, const std::string& path, const std::string* body) {
    @autoreleasepool {
        NSURL* url = [NSURL URLWithString:ns("https://" + host + path)];
        if (!url) return core::Error{"http_failed", "Couldn't reach " + host};
        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:5];
        [req setValue:@"Nexus/0.2" forHTTPHeaderField:@"User-Agent"];
        if (body) {
            req.HTTPMethod = @"POST";
            [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
            req.HTTPBody = [NSData dataWithBytes:body->data() length:body->size()];
        }
        __block NSData* got = nil;
        __block NSInteger status = 0;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [[NSURLSession.sharedSession dataTaskWithRequest:req
                                       completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                                           if (!error) got = data;
                                           if ([response isKindOfClass:NSHTTPURLResponse.class]) status = ((NSHTTPURLResponse*)response).statusCode;
                                           dispatch_semaphore_signal(done);
                                       }] resume];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);  // workers only; the 5 s timeout ends it
        if (status == 0) return core::Error{"http_failed", "Couldn't reach " + host};
        if (status != 200) return core::Error{status == 404 ? "not_found" : "http_failed", host + " answered HTTP " + std::to_string(status)};
        if (!got) return std::string();
        if (got.length > (4u << 20)) return core::Error{"http_failed", host + " sent more than Nexus expected"};
        return std::string(static_cast<const char*>(got.bytes), got.length);
    }
}

// The app's name, for "Play buttons open X".
std::string app_name(NSString* bundle_id) {
    if (!bundle_id.length) return "nothing";
    if ([bundle_id caseInsensitiveCompare:roblox_id] == NSOrderedSame) return "Roblox";
    NSURL* url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bundle_id];
    NSString* name = url ? [NSFileManager.defaultManager displayNameAtPath:url.path] : bundle_id;
    if ([name hasSuffix:@".app"]) name = name.stringByDeletingPathExtension;
    return str(name);
}

NSString* own_id() { return NSBundle.mainBundle.bundleIdentifier; }

fs::path saved_handlers() { return data_dir() / "link_handlers.txt"; }

}  // namespace

fs::path data_dir() { return home() / "Library" / "Application Support" / "Nexus"; }

std::string utf8(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

int own_pid() { return int(getpid()); }

std::string machine_id() {
    uuid_t id{};
    const timespec wait{5, 0};
    if (gethostuuid(id, &wait) != 0) return {};
    uuid_string_t text{};
    uuid_unparse_upper(id, text);
    return text;
}

std::string hmac_sha256(const std::string& key, const std::string& message) {
    unsigned char mac[CC_SHA256_DIGEST_LENGTH];
    CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), message.data(), message.size(), mac);
    static const char digits[] = "0123456789abcdef";
    std::string hex;
    for (const unsigned char b : mac) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return hex;
}

core::Result<std::string> https_get(const std::string& host, const std::string& path) { return request(host, path, nullptr); }

core::Result<std::string> https_post_json(const std::string& host, const std::string& path, const std::string& json) {
    const std::string body = json.empty() ? "{}" : json;
    return request(host, path, &body);
}

std::optional<Image> decode_image(const std::string& bytes) {
    if (bytes.empty() || bytes.size() > (8u << 20)) return std::nullopt;
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
        CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr);
        CGImageRef picture = source ? CGImageSourceCreateImageAtIndex(source, 0, nullptr) : nullptr;
        std::optional<Image> out;
        const std::size_t w = picture ? CGImageGetWidth(picture) : 0, h = picture ? CGImageGetHeight(picture) : 0;
        if (w > 0 && h > 0 && w <= 1024 && h <= 1024) {
            Image img{int(w), int(h), std::vector<unsigned char>(w * h * 4)};
            CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            CGContextRef ctx = CGBitmapContextCreate(img.rgba.data(), w, h, 8, w * 4, rgb,
                                                     CGBitmapInfo(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
            if (ctx) {
                CGContextSetBlendMode(ctx, kCGBlendModeCopy);
                CGContextDrawImage(ctx, CGRectMake(0, 0, CGFloat(w), CGFloat(h)), picture);
                CGContextRelease(ctx);
                // Core Graphics only draws premultiplied; the rest of Nexus wants straight alpha.
                for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
                    const unsigned a = img.rgba[i + 3];
                    if (a == 0 || a == 255) continue;
                    for (std::size_t c = 0; c < 3; ++c) img.rgba[i + c] = (unsigned char)std::min(255u, (img.rgba[i + c] * 255u + a / 2) / a);
                }
                out = std::move(img);
            }
            CGColorSpaceRelease(rgb);
        }
        if (picture) CGImageRelease(picture);
        if (source) CFRelease(source);
        return out;
    }
}

void open_in_shell(const fs::path& p) {
    @autoreleasepool {
        [NSWorkspace.sharedWorkspace openURL:file_url(p)];
    }
}

void open_url(const std::string& url) {
    @autoreleasepool {
        if (NSURL* u = [NSURL URLWithString:ns(url)]) [NSWorkspace.sharedWorkspace openURL:u];
    }
}

// shortcut: parties are Windows only; a Mac needs a WebSocket (NSURLSessionWebSocketTask), Vision text recognition and a panel.
core::Result<std::unique_ptr<WebSocket>> connect_websocket(const std::string&, int, const std::string&, const std::string&) {
    return core::Error{"unsupported", "Parties work on Windows for now."};
}
std::optional<std::string> read_roblox_hud() { return std::nullopt; }
struct Overlay::Impl {};
Overlay::Overlay(Where) {}
Overlay::~Overlay() = default;
void Overlay::show(std::vector<OverlayRow>, int) {}

void edit_text(const fs::path& p) {
    @autoreleasepool {
        NSWorkspace* ws = NSWorkspace.sharedWorkspace;
        NSURL* editor = [ws URLForApplicationWithBundleIdentifier:@"com.apple.TextEdit"];
        if (editor) [ws openURLs:@[file_url(p)] withApplicationAtURL:editor configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
    }
}

std::optional<fs::path> pick_file(const char* title, const std::vector<std::string>& extensions) {
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.message = ns(title);  // macOS shows the message, not the title
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        NSMutableArray<UTType*>* types = [NSMutableArray array];
        for (const auto& e : extensions)
            if (UTType* t = [UTType typeWithFilenameExtension:ns(e)]) [types addObject:t];
        if (types.count) panel.allowedContentTypes = types;
        if ([panel runModal] != NSModalResponseOK || !panel.URL) return std::nullopt;
        return fs::path(panel.URL.fileSystemRepresentation);
    }
}

core::Result<void> move_to_trash(const fs::path& p) {
    @autoreleasepool {
        if (![NSFileManager.defaultManager trashItemAtURL:file_url(p) resultingItemURL:nil error:nil])
            return core::Error{"trash_failed", "Couldn't move " + utf8(p.filename()) + " to the Trash"};
        return {};
    }
}

std::optional<fs::path> program_to_update() { return std::nullopt; }  // the app in Applications is updated by downloading it again

LinkStatus link_status() {
    @autoreleasepool {
        NSString* owner = (__bridge_transfer NSString*)LSCopyDefaultHandlerForURLScheme(CFSTR("roblox-player"));
        NSString* self_id = own_id();
        return {owner && self_id && [owner caseInsensitiveCompare:self_id] == NSOrderedSame, app_name(owner)};
    }
}

core::Result<void> take_links() {
    @autoreleasepool {
        NSString* self_id = own_id();
        if (!self_id) return core::Error{"register_failed", "Open Nexus from Nexus.app to give it Play buttons"};
        // Remember what had them only the first time, so taking them again keeps the original.
        std::error_code ec;
        if (!fs::exists(saved_handlers(), ec)) {
            std::string before;
            for (NSString* scheme : link_schemes) {
                NSString* owner = (__bridge_transfer NSString*)LSCopyDefaultHandlerForURLScheme((__bridge CFStringRef)scheme);
                before += str(scheme) + "\t" + str(owner) + "\n";
            }
            fs::create_directories(data_dir(), ec);
            std::ofstream out(saved_handlers(), std::ios::trunc);
            out << before;
            if (!out.flush()) return core::Error{"register_failed", "Couldn't save the previous link handler"};
        }
        for (NSString* scheme : link_schemes)
            if (LSSetDefaultHandlerForURLScheme((__bridge CFStringRef)scheme, (__bridge CFStringRef)self_id) != noErr)
                return core::Error{"register_failed", "Couldn't register Nexus for Play buttons"};
        return {};
    }
}

core::Result<void> give_back_links() {
    std::ifstream in(saved_handlers());
    if (!in) return {};  // we never took them
    @autoreleasepool {
        for (std::string line; std::getline(in, line);) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            std::string owner = line.substr(tab + 1);
            if (owner.empty() || owner == str(own_id())) owner = str(roblox_id);  // nothing had them: Roblox gets them
            if (LSSetDefaultHandlerForURLScheme((__bridge CFStringRef)ns(line.substr(0, tab)), (__bridge CFStringRef)ns(owner)) != noErr)
                return core::Error{"unregister_failed", "Couldn't give Play buttons back"};
        }
    }
    in.close();
    std::error_code ec;
    fs::remove(saved_handlers(), ec);
    return {};
}

core::Result<void> start_studio() {
    @autoreleasepool {
        NSURL* url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:@"com.roblox.RobloxStudio"];
        if (!url) return core::Error{"not_installed", "Roblox Studio isn't installed. Get it from create.roblox.com, then try again."};
        [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
        return {};
    }
}

bool roblox_running() {
    @autoreleasepool {
        return [NSRunningApplication runningApplicationsWithBundleIdentifier:roblox_id].count > 0;
    }
}

fs::path roblox_settings_file() { return home() / "Library" / "Roblox" / "GlobalBasicSettings_13.xml"; }

bool shortcuts_supported() { return false; }  // a Mac keeps apps in Applications and the Dock instead
bool shortcut_exists(ShortcutPlace) { return false; }
core::Result<void> add_shortcut(ShortcutPlace) {
    return core::Error{"not_supported", "On a Mac, drag Nexus from Applications to the Dock instead"};
}

core::Result<int> start_program(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return core::Error{"missing", utf8(p.filename()) + " isn't there any more"};
    if (p.extension() == ".app") {
        @autoreleasepool {
            __block pid_t pid = 0;
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            [NSWorkspace.sharedWorkspace openApplicationAtURL:file_url(p)
                                                configuration:[NSWorkspaceOpenConfiguration configuration]
                                            completionHandler:^(NSRunningApplication* running, NSError* error) {
                                                (void)error;
                                                if (running) pid = running.processIdentifier;
                                                dispatch_semaphore_signal(done);
                                            }];
            dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, std::int64_t(10) * std::int64_t(NSEC_PER_SEC)));
            if (!pid) return core::Error{"start_failed", "Couldn't start " + utf8(p.filename())};
            return int(pid);
        }
    }
    const std::string path = utf8(p);
    char* argv[] = {const_cast<char*>(path.c_str()), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, path.c_str(), nullptr, nullptr, argv, environ) != 0) return core::Error{"start_failed", "Couldn't start " + utf8(p.filename())};
    return int(pid);
}

void close_program(int pid) {
    @autoreleasepool {
        if (NSRunningApplication* app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid]) [app terminate];
        else if (pid > 0) kill(pid, SIGTERM);
    }
}

core::Result<std::vector<std::optional<std::uint32_t>>> nvidia_read(const std::vector<std::uint32_t>&) {
    return core::Error{"not_supported", "NVIDIA settings are for Windows PCs with an NVIDIA card"};
}

core::Result<void> nvidia_write(const std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>>&) {
    return core::Error{"not_supported", "NVIDIA settings are for Windows PCs with an NVIDIA card"};
}

// Pressing keys in Roblox needs Accessibility; reading the keys you hold (start/stop keys) needs Input Monitoring.
bool macros_allowed() {
    static std::atomic<bool> asked{false};
    if (!asked.exchange(true)) {
        NSDictionary* prompt = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt : @YES};
        const bool control = AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)prompt);
        const bool listen = CGPreflightListenEventAccess() || CGRequestListenEventAccess();
        return control && listen;
    }
    return AXIsProcessTrusted() && CGPreflightListenEventAccess();
}

// ---------- Discord: a Unix socket in the temp folder, with the same frames as on Windows ----------

DiscordPipe::DiscordPipe() : handle_(-1) {}
DiscordPipe::~DiscordPipe() { close(); }

void DiscordPipe::close() {
    if (handle_ >= 0) ::close(int(handle_));
    handle_ = -1;
}

bool DiscordPipe::send(int opcode, const std::string& json) {
    if (handle_ < 0) return false;
    std::string frame(8, '\0');
    const auto put = [&](int at, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) frame[std::size_t(at + i)] = char((v >> (8 * i)) & 0xFF);
    };
    put(0, std::uint32_t(opcode));
    put(4, std::uint32_t(json.size()));
    frame += json;
    for (std::size_t sent = 0; sent < frame.size();) {
        const ssize_t n = ::send(int(handle_), frame.data() + sent, frame.size() - sent, 0);
        if (n <= 0) {
            close();
            return false;
        }
        sent += std::size_t(n);
    }
    // Discord answers every frame; read the answers so its side never fills up.
    char sink[1 << 14];
    while (::recv(int(handle_), sink, sizeof sink, MSG_DONTWAIT) > 0) {
    }
    return true;
}

bool DiscordPipe::open(const std::string& handshake) {
    if (handle_ >= 0) return true;
    std::string dir = std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp/";
    if (!dir.ends_with('/')) dir += '/';
    for (int i = 0; i < 10 && handle_ < 0; ++i) {
        const std::string path = dir + "discord-ipc-" + std::to_string(i);
        sockaddr_un addr{};
        if (path.size() >= sizeof addr.sun_path) break;
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return false;
        const int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);  // a closed Discord is an error, not a crash
        if (connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) == 0) handle_ = fd;
        else ::close(fd);
    }
    return send(0, handshake);
}

}  // namespace nexus::platform
