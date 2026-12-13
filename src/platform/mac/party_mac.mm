// Parties on a Mac, as party_win32.cpp does them on Windows: a WebSocket to the party server (NSURLSession), health read
// off Roblox's screen (a picture of its window, read by Vision), and the party's health in a small panel over Roblox (a
// click-through NSPanel). Reading the screen needs the Screen Recording permission.
#include "platform/os.hpp"

#include "modules/party/party.hpp"

#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <Vision/Vision.h>

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>

namespace nexus::platform {

namespace {

NSColor* rgb(int r, int g, int b) { return [NSColor colorWithSRGBRed:r / 255.0 green:g / 255.0 blue:b / 255.0 alpha:1]; }

NSDictionary* text_style(NSTextAlignment alignment) {
    NSMutableParagraphStyle* p = [[NSMutableParagraphStyle alloc] init];
    p.alignment = alignment;
    p.lineBreakMode = NSLineBreakByTruncatingTail;
    return @{
        NSFontAttributeName : [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold],
        NSForegroundColorAttributeName : rgb(235, 235, 240),
        NSParagraphStyleAttributeName : p
    };
}

// A dark box with each row's name, health bar and number, laid out as on Windows (in points). The view is flipped, so
// rows go down from the top.
void draw_panel(const std::vector<OverlayRow>& rows, NSRect bounds) {
    const auto fill = [](NSRect r, NSColor* c) {
        [c setFill];
        NSRectFill(r);
    };
    fill(bounds, rgb(20, 20, 24));
    const CGFloat w = bounds.size.width, pad = 8, row = 28, name_w = 105, pct_w = 40;
    NSDictionary* left = text_style(NSTextAlignmentLeft);
    NSDictionary* right = text_style(NSTextAlignmentRight);
    const CGFloat line = std::ceil([@"Ag" sizeWithAttributes:left].height);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        const CGFloat top = pad + row * CGFloat(i), mid = top + row / 2, text_top = mid - line / 2;
        [@(r.name.c_str()) drawInRect:NSMakeRect(pad, text_top, r.bar ? name_w : w - 2 * pad, line) withAttributes:left];
        if (!r.bar) continue;
        const NSRect bar = NSMakeRect(pad + name_w + 6, mid - 5, w - pct_w - name_w - 2 * pad - 6, 10);
        fill(bar, rgb(55, 55, 62));
        if (r.health >= 0)
            fill(NSMakeRect(bar.origin.x, bar.origin.y, bar.size.width * r.health / 100, bar.size.height),
                 r.health > 60 ? rgb(76, 175, 80) : r.health > 30 ? rgb(255, 179, 0) : rgb(229, 57, 53));
        NSString* pct = r.health >= 0 ? [NSString stringWithFormat:@"%d%%", r.health] : @"?";
        [pct drawInRect:NSMakeRect(w - pad - pct_w, text_top, pct_w, line) withAttributes:right];
    }
}

}  // namespace

}  // namespace nexus::platform

// The connection's first news: it's up, or it failed before it was.
@interface NexusSocketDelegate : NSObject <NSURLSessionWebSocketDelegate>
@property(nonatomic, readonly) dispatch_semaphore_t settled;
@property(atomic) BOOL open;
@end

@implementation NexusSocketDelegate
- (instancetype)init {
    if ((self = [super init])) _settled = dispatch_semaphore_create(0);
    return self;
}
- (void)URLSession:(NSURLSession*)session webSocketTask:(NSURLSessionWebSocketTask*)task didOpenWithProtocol:(NSString*)protocol {
    (void)session;
    (void)task;
    (void)protocol;
    self.open = YES;
    dispatch_semaphore_signal(_settled);
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    (void)session;
    (void)task;
    (void)error;
    dispatch_semaphore_signal(_settled);
}
@end

@interface NexusPanelView : NSView
@property(nonatomic) std::vector<nexus::platform::OverlayRow> rows;
@end

@implementation NexusPanelView
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    nexus::platform::draw_panel(self.rows, self.bounds);
}
@end

namespace nexus::platform {

namespace {

dispatch_time_t after(int seconds) { return dispatch_time(DISPATCH_TIME_NOW, std::int64_t(seconds) * std::int64_t(NSEC_PER_SEC)); }

struct CFFree {
    void operator()(const void* p) const { CFRelease(p); }
};
template <class T>
using CF = std::unique_ptr<std::remove_pointer_t<T>, CFFree>;

// ---------- the connection ----------

class MacWebSocket final : public WebSocket {
public:
    MacWebSocket(NSURLSession* session, NSURLSessionWebSocketTask* task) : session_(session), task_(task) {}
    ~MacWebSocket() override { close(); }

    bool send(const std::string& bytes) override {
        @autoreleasepool {
            if (closed_) return false;
            NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
            dispatch_semaphore_t sent = dispatch_semaphore_create(0);
            __block BOOL ok = NO;
            [task_ sendMessage:[[NSURLSessionWebSocketMessage alloc] initWithData:data]
             completionHandler:^(NSError* error) {
                 ok = error == nil;
                 dispatch_semaphore_signal(sent);
             }];
            if (dispatch_semaphore_wait(sent, after(10)) != 0) {
                close();
                return false;
            }
            return ok;
        }
    }

    std::optional<std::string> receive() override {
        @autoreleasepool {
            if (closed_) return std::nullopt;
            dispatch_semaphore_t got = dispatch_semaphore_create(0);
            __block NSData* data = nil;
            [task_ receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage* m, NSError* error) {
                if (m && !error) data = m.type == NSURLSessionWebSocketMessageTypeData ? m.data : [m.string dataUsingEncoding:NSUTF8StringEncoding];
                dispatch_semaphore_signal(got);
            }];
            // 30 s with nothing heard means the connection is gone: the party's own messages come at least every 5 s.
            if (dispatch_semaphore_wait(got, after(30)) != 0 || !data) {
                close();
                return std::nullopt;
            }
            return data.length ? std::string(static_cast<const char*>(data.bytes), data.length) : std::string();
        }
    }

    void close() override {
        if (closed_.exchange(true)) return;
        [task_ cancelWithCloseCode:NSURLSessionWebSocketCloseCodeNormalClosure reason:nil];  // a waiting receive() returns
        [session_ invalidateAndCancel];                                                      // and the session lets go of its delegate
    }

private:
    NSURLSession* session_;
    NSURLSessionWebSocketTask* task_;
    std::atomic<bool> closed_ = false;
};

// ---------- reading the screen ----------

bool is_roblox(NSRunningApplication* app) {
    return app && ([app.bundleIdentifier isEqualToString:@"com.roblox.RobloxPlayer"] ||
                   [app.executableURL.lastPathComponent isEqualToString:@"RobloxPlayer"]);
}

struct RobloxWindow {
    CGWindowID number;
    CGRect bounds;  // in points, y down from the top of the main screen
};

// Roblox's window, while Roblox is the app in front and not minimized. Its bounds need no Screen Recording permission.
std::optional<RobloxWindow> roblox_window() {
    NSRunningApplication* app = NSWorkspace.sharedWorkspace.frontmostApplication;
    if (!is_roblox(app)) return std::nullopt;
    NSArray* windows = (__bridge_transfer NSArray*)CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    for (NSDictionary* w in windows) {  // front to back
        CGRect r;
        if ([w[(__bridge NSString*)kCGWindowOwnerPID] intValue] == app.processIdentifier &&
            [w[(__bridge NSString*)kCGWindowLayer] intValue] == 0 &&
            CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString*)kCGWindowBounds], &r))
            return RobloxWindow{CGWindowID([w[(__bridge NSString*)kCGWindowNumber] unsignedIntValue]), r};
    }
    return std::nullopt;
}

API_AVAILABLE(macos(14.0)) CGImageRef capture_sck(CGWindowID number) {
    __block SCShareableContent* content = nil;
    dispatch_semaphore_t listed = dispatch_semaphore_create(0);
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent* c, NSError* error) {
                                                     (void)error;
                                                     content = c;
                                                     dispatch_semaphore_signal(listed);
                                                 }];
    if (dispatch_semaphore_wait(listed, after(3)) != 0) return nullptr;
    SCWindow* window = nil;
    for (SCWindow* w in content.windows)
        if (w.windowID == number) window = w;
    if (!window) return nullptr;
    SCContentFilter* filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
    SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
    config.width = std::size_t(filter.contentRect.size.width * filter.pointPixelScale);
    config.height = std::size_t(filter.contentRect.size.height * filter.pointPixelScale);
    config.showsCursor = NO;
    const auto shot = std::make_shared<CF<CGImageRef>>();  // a picture that comes too late lands here, held by the handler alone
    dispatch_semaphore_t taken = dispatch_semaphore_create(0);
    [SCScreenshotManager captureImageWithFilter:filter
                                  configuration:config
                              completionHandler:^(CGImageRef image, NSError* error) {
                                  (void)error;
                                  if (image) shot->reset(CGImageRetain(image));
                                  dispatch_semaphore_signal(taken);
                              }];
    if (dispatch_semaphore_wait(taken, after(3)) != 0) return nullptr;
    return shot->release();
}

// A picture of window `number` as it is on screen, in the screen's own pixels. ScreenCaptureKit from macOS 14; before that,
// the window list's picture, which Apple's newer SDKs leave out, so it's looked up while running.
CGImageRef capture(CGWindowID number) {
    if (@available(macOS 14.0, *)) return capture_sck(number);
    using Create = CGImageRef (*)(CGRect, std::uint32_t, std::uint32_t, std::uint32_t);
    static const auto create = reinterpret_cast<Create>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImage"));
    // kCGWindowListOptionIncludingWindow; kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution
    return create ? create(CGRectNull, 1u << 3, number, 1u << 0 | 1u << 3) : nullptr;
}

// `image` drawn into w x h BGRA pixels, top row first: the layout Windows' bitmaps have, which party::health_from_bar reads.
CF<CGContextRef> bgra(CGImageRef image, int w, int h) {
    const CF<CGColorSpaceRef> srgb(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    CF<CGContextRef> ctx(CGBitmapContextCreate(nullptr, std::size_t(w), std::size_t(h), 8, 0, srgb.get(),
                                               CGBitmapInfo(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little));
    if (ctx) {
        CGContextSetInterpolationQuality(ctx.get(), kCGInterpolationHigh);
        CGContextDrawImage(ctx.get(), CGRectMake(0, 0, w, h), image);
    }
    return ctx;
}

// Where `word` stands on its own in `s` (not inside a longer word), in any case.
std::optional<NSRange> word_in(NSString* s, NSString* word) {
    NSCharacterSet* letters = NSCharacterSet.letterCharacterSet;
    for (NSRange from = NSMakeRange(0, s.length);;) {
        const NSRange r = [s rangeOfString:word options:NSCaseInsensitiveSearch range:from];
        if (r.location == NSNotFound) return std::nullopt;
        const NSUInteger end = NSMaxRange(r);
        if ((r.location == 0 || ![letters characterIsMember:[s characterAtIndex:r.location - 1]]) &&
            (end == s.length || ![letters characterIsMember:[s characterAtIndex:end]]))
            return r;
        from = NSMakeRange(end, s.length - end);
    }
}

struct Seen {
    std::string text;              // each line, then "\n"
    std::optional<CGRect> health;  // the first word HEALTH, in the picture's pixels
};

// What Vision reads in part of the picture, made `scale` times its size and grey. Black on white suits the HUD band: white
// words over bars of any colour. A close-up keeps the soft edges, dark on light: its big blocky letters read better that way.
std::optional<Seen> recognize(CGImageRef picture, CGRect area, double scale, bool black_on_white) {
    area = CGRectIntersection(CGRectIntegral(area), CGRectMake(0, 0, CGImageGetWidth(picture), CGImageGetHeight(picture)));
    if (CGRectIsEmpty(area)) return std::nullopt;
    const int sw = int(area.size.width * scale), sh = int(area.size.height * scale);
    const CF<CGImageRef> part(sw > 0 && sh > 0 ? CGImageCreateWithImageInRect(picture, area) : nullptr);
    const auto ctx = part ? bgra(part.get(), sw, sh) : CF<CGContextRef>();
    if (!ctx) return std::nullopt;
    auto* px = static_cast<unsigned char*>(CGBitmapContextGetData(ctx.get()));
    const std::size_t stride = CGBitmapContextGetBytesPerRow(ctx.get());
    for (int y = 0; y < sh; ++y)
        for (unsigned char *p = px + std::size_t(y) * stride, *end = p + std::size_t(sw) * 4; p != end; p += 4) {
            const int lum = (p[0] * 29 + p[1] * 150 + p[2] * 77) >> 8;
            p[0] = p[1] = p[2] = std::uint8_t(black_on_white ? (lum > 170 ? 0 : 255) : 255 - lum);
            p[3] = 255;
        }
    const CF<CGImageRef> grey(CGBitmapContextCreateImage(ctx.get()));
    VNRecognizeTextRequest* request = [[VNRecognizeTextRequest alloc] init];
    request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    request.recognitionLanguages = @[ @"en-US" ];  // games write their HUDs in English
    request.usesLanguageCorrection = NO;            // a HUD's numbers and short words aren't sentences
    VNImageRequestHandler* handler = grey ? [[VNImageRequestHandler alloc] initWithCGImage:grey.get() options:@{}] : nil;
    if (![handler performRequests:@[ request ] error:nil]) return std::nullopt;
    Seen seen;
    for (VNRecognizedTextObservation* line in request.results) {
        VNRecognizedText* best = [line topCandidates:1].firstObject;
        if (!best) continue;
        seen.text += std::string(best.string.UTF8String) + "\n";
        if (seen.health) continue;
        const auto at = word_in(best.string, @"HEALTH");
        VNRectangleObservation* box = at ? [best boundingBoxForRange:*at error:nil] : nil;
        if (!box) continue;
        const CGRect b = box.boundingBox;  // 0 to 1 across the part read, from its bottom left
        seen.health = CGRectMake(area.origin.x + b.origin.x * area.size.width, area.origin.y + (1 - b.origin.y - b.size.height) * area.size.height,
                                 b.size.width * area.size.width, b.size.height * area.size.height);
    }
    return seen;
}

// How full the health bar is, from its pixels on the rows just under the word HEALTH (x, y, ww, wh in the picture), which
// neither the words nor the marks between the bar's parts reach. The rows' middle answer.
std::optional<int> bar_health(CGImageRef picture, double x, double y, double ww, double wh) {
    const int w = int(CGImageGetWidth(picture)), top = int(std::ceil(y + wh * 1.1));
    const int rows = std::min(int(y + wh * 1.35), int(CGImageGetHeight(picture)) - 1) - top + 1;
    if (top < 0 || rows <= 0) return std::nullopt;
    const CF<CGImageRef> strip(CGImageCreateWithImageInRect(picture, CGRectMake(0, top, w, rows)));
    const auto ctx = strip ? bgra(strip.get(), w, rows) : CF<CGContextRef>();
    if (!ctx) return std::nullopt;
    const auto* px = static_cast<const unsigned char*>(CGBitmapContextGetData(ctx.get()));
    const std::size_t stride = CGBitmapContextGetBytesPerRow(ctx.get());
    std::vector<int> found;
    for (int r = 0; r < rows; ++r)
        if (const auto health = party::health_from_bar(px + std::size_t(r) * stride, w, int(x), int(ww))) found.push_back(*health);
    if (found.empty()) return std::nullopt;
    std::nth_element(found.begin(), found.begin() + std::ptrdiff_t(found.size() / 2), found.end());
    return found[found.size() / 2];
}

// The words on Roblox's HUD, from a picture of its window at `pp` pixels a point. As on Windows: games like Deepwoken draw
// their bars in the middle of the lower screen. If the word HEALTH is there, its line is read again close up (at the HUD's
// size the number in front of it often goes missing), and how full the bar under it is comes last.
std::optional<std::string> read_hud(CGImageRef picture, double pp) {
    const double w = double(CGImageGetWidth(picture)), h = double(CGImageGetHeight(picture));
    const auto band = recognize(picture, CGRectMake(w * 0.3, h * 0.75, w * 0.4, h * 0.17), 2 / pp, true);  // at twice the points
    if (!band) return std::nullopt;
    std::string text = band->text;
    if (!band->health) return text;
    const CGRect r = *band->health;
    const double x = r.origin.x, y = r.origin.y, ww = r.size.width, wh = std::clamp(double(r.size.height), 6 * pp, 40 * pp);
    // Two sizes, as each misses a few numbers the other reads; the letters come out about 50 pixels tall.
    if (const auto a = recognize(picture, CGRectMake(x - ww * 1.7, y - wh * 0.6, ww * 2.9, wh * 2.2), 50 / wh, false)) text += a->text;
    if (const auto b = recognize(picture, CGRectMake(x - ww * 2, y - wh, ww * 3.2, wh * 3), 54 / wh, false)) text += b->text;
    // Last, as the first "N% HEALTH" counts: a number the reader got wins, and the bar fills in for one it missed.
    if (const auto bar = bar_health(picture, x, y, ww, wh)) text += std::to_string(*bar) + "% HEALTH\n";
    return text;
}

// ---------- the panel over Roblox ----------

// On the main thread only, as AppKit wants: Overlay hands it rows from any thread. Its timer follows Roblox (in front or
// not, and where its window is) and stops while there's nothing to show.
class OverlayPanel {
public:
    explicit OverlayPanel(Overlay::Where where) : where_(where) {}

    void show(std::vector<OverlayRow> rows, int seconds) {
        rows_ = std::move(rows);
        seconds_ = seconds;
        until_ = {};
        if (!timer_ && !rows_.empty())
            timer_ = [NSTimer scheduledTimerWithTimeInterval:0.25
                                                     repeats:YES
                                                       block:^(NSTimer* t) {
                                                           (void)t;
                                                           place();
                                                       }];
        place();
    }

    void stop() {
        [timer_ invalidate];
        timer_ = nil;
        [panel_ orderOut:nil];
        panel_ = nil;
    }

private:
    using Clock = std::chrono::steady_clock;

    void place() {
        @autoreleasepool {
            const auto roblox = roblox_window();
            const auto now = Clock::now();
            if (roblox && seconds_ > 0 && !rows_.empty() && until_ == Clock::time_point{})
                until_ = now + std::chrono::seconds(seconds_);  // from when it's first on screen
            if (until_ != Clock::time_point{} && now >= until_) rows_.clear();
            if (rows_.empty()) {
                [timer_ invalidate];
                timer_ = nil;
            }
            if (rows_.empty() || !roblox) {
                [panel_ orderOut:nil];
                return;
            }
            const CGFloat margin = 12, w = width(), h = 8 * 2 + 28 * CGFloat(rows_.size());
            const CGRect b = roblox->bounds;
            // Left: a third of the way down, clear of Roblox's buttons, the quest list and the bars at the bottom.
            const CGFloat top = where_ == Overlay::Where::Left ? b.origin.y + b.size.height * 0.35 : b.origin.y + b.size.height - margin - h;
            if (!panel_) make_panel();
            view_.rows = rows_;
            // The window list's y goes down from the main screen's top; Cocoa's goes up from its bottom.
            [panel_ setFrame:NSMakeRect(b.origin.x + margin, NSScreen.screens.firstObject.frame.size.height - top - h, w, h) display:NO];
            view_.needsDisplay = YES;
            if (!panel_.visible) [panel_ orderFrontRegardless];
        }
    }

    void make_panel() {
        panel_ = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 1, 1)
                                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
        panel_.level = NSStatusWindowLevel;
        // On every Space, Roblox's full screen one too, and never in the window cycle.
        panel_.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
                                    NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
        panel_.ignoresMouseEvents = YES;  // clicks go through to the game
        panel_.hidesOnDeactivate = NO;    // Roblox is the app in front, not Nexus
        panel_.canHide = NO;
        panel_.hasShadow = NO;
        panel_.alphaValue = 230 / 255.0;
        panel_.releasedWhenClosed = NO;
        view_ = [[NexusPanelView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)];
        panel_.contentView = view_;
    }

    // Health bars take a set width; lines of text only, as wide as the longest.
    CGFloat width() const {
        if (std::ranges::any_of(rows_, [](const OverlayRow& r) { return r.bar; })) return 250;
        NSDictionary* style = text_style(NSTextAlignmentLeft);
        CGFloat widest = 0;
        for (const auto& r : rows_) widest = std::max(widest, [@(r.name.c_str()) sizeWithAttributes:style].width);
        return std::ceil(widest) + 2 * 8;  // draw_panel's padding on both sides
    }

    const Overlay::Where where_;
    std::vector<OverlayRow> rows_;
    int seconds_ = 0;
    Clock::time_point until_{};
    NSPanel* panel_ = nil;
    NexusPanelView* view_ = nil;
    NSTimer* timer_ = nil;
};

}  // namespace

core::Result<std::unique_ptr<WebSocket>> connect_websocket(const std::string& host, int port, const std::string& path,
                                                           const std::string& protocol) {
    @autoreleasepool {
        NSURL* url = [NSURL URLWithString:@(("wss://" + host + ":" + std::to_string(port) + path).c_str())];
        NexusSocketDelegate* delegate = [[NexusSocketDelegate alloc] init];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
                                                              delegate:delegate
                                                         delegateQueue:nil];
        NSURLSessionWebSocketTask* task = url ? [session webSocketTaskWithURL:url protocols:@[ @(protocol.c_str()) ]] : nil;
        [task resume];
        if (!task || dispatch_semaphore_wait(delegate.settled, after(10)) != 0 || !delegate.open) {
            [task cancel];
            [session invalidateAndCancel];
            return core::Error{"party_failed", "Couldn't reach " + host};
        }
        return std::unique_ptr<WebSocket>(std::make_unique<MacWebSocket>(session, task));
    }
}

// Parties read your health off the screen, which needs Screen Recording.
bool screen_allowed() {
    static std::atomic<bool> asked{false};
    if (!asked.exchange(true)) return CGPreflightScreenCaptureAccess() || CGRequestScreenCaptureAccess();
    return CGPreflightScreenCaptureAccess();
}

std::optional<std::string> read_roblox_hud() {
    @autoreleasepool {
        const auto roblox = roblox_window();
        if (!roblox || roblox->bounds.size.width < 320 || roblox->bounds.size.height < 240 || !CGPreflightScreenCaptureAccess())
            return std::nullopt;
        const CF<CGImageRef> picture(capture(roblox->number));
        if (!picture) return std::nullopt;
        return read_hud(picture.get(), double(CGImageGetWidth(picture.get())) / roblox->bounds.size.width);
    }
}

struct Overlay::Impl {
    std::shared_ptr<OverlayPanel> panel;
};

Overlay::Overlay(Where where) : impl_(std::make_unique<Impl>(Impl{std::make_shared<OverlayPanel>(where)})) {}

Overlay::~Overlay() {
    const auto panel = impl_->panel;  // let go of on the main thread
    dispatch_async(dispatch_get_main_queue(), ^{
        panel->stop();
    });
}

void Overlay::show(std::vector<OverlayRow> rows, int seconds) {
    const auto panel = impl_->panel;
    dispatch_async(dispatch_get_main_queue(), ^{
        panel->show(rows, seconds);
    });
}

}  // namespace nexus::platform
