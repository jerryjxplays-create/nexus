// Macro input on a Mac: Quartz events (what games read), only while Roblox is the app in front.
#include "platform/os.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>  // the kVK_ key codes

#include <algorithm>
#include <chrono>
#include <thread>

#include "modules/macros/macro.hpp"

namespace nexus::platform {

using macros::Key;

namespace {

constexpr CGKeyCode no_key = 0xFFFF;

CGKeyCode code_of(Key k) {
    static const CGKeyCode letters[26] = {kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F, kVK_ANSI_G,
                                          kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L, kVK_ANSI_M, kVK_ANSI_N,
                                          kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R, kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U,
                                          kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X, kVK_ANSI_Y, kVK_ANSI_Z};
    static const CGKeyCode digits[10] = {kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
                                         kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9};
    static const CGKeyCode fkeys[20] = {kVK_F1,  kVK_F2,  kVK_F3,  kVK_F4,  kVK_F5,  kVK_F6,  kVK_F7,  kVK_F8,  kVK_F9,  kVK_F10,
                                        kVK_F11, kVK_F12, kVK_F13, kVK_F14, kVK_F15, kVK_F16, kVK_F17, kVK_F18, kVK_F19, kVK_F20};
    const int v = int(k);
    if (v >= int(Key::A) && v <= int(Key::Z)) return letters[v - int(Key::A)];
    if (v >= int(Key::D0) && v <= int(Key::D9)) return digits[v - int(Key::D0)];
    if (v >= int(Key::F1) && v <= int(Key::F20)) return fkeys[v - int(Key::F1)];  // a Mac has no F21-F24
    switch (k) {
        case Key::Space: return kVK_Space;
        case Key::Enter: return kVK_Return;
        case Key::Tab: return kVK_Tab;
        case Key::Escape: return kVK_Escape;
        case Key::Backspace: return kVK_Delete;
        case Key::Delete: return kVK_ForwardDelete;
        case Key::Insert: return kVK_Help;  // where a PC keyboard's Insert sits
        case Key::Home: return kVK_Home;
        case Key::End: return kVK_End;
        case Key::PageUp: return kVK_PageUp;
        case Key::PageDown: return kVK_PageDown;
        case Key::Up: return kVK_UpArrow;
        case Key::Down: return kVK_DownArrow;
        case Key::Left: return kVK_LeftArrow;
        case Key::Right: return kVK_RightArrow;
        case Key::Shift: return kVK_Shift;
        case Key::Ctrl: return kVK_Control;
        case Key::Alt: return kVK_Option;
        case Key::CapsLock: return kVK_CapsLock;
        case Key::Minus: return kVK_ANSI_Minus;
        case Key::Equals: return kVK_ANSI_Equal;
        case Key::Comma: return kVK_ANSI_Comma;
        case Key::Period: return kVK_ANSI_Period;
        case Key::Slash: return kVK_ANSI_Slash;
        case Key::Semicolon: return kVK_ANSI_Semicolon;
        case Key::Quote: return kVK_ANSI_Quote;
        case Key::Backslash: return kVK_ANSI_Backslash;
        case Key::LeftBracket: return kVK_ANSI_LeftBracket;
        case Key::RightBracket: return kVK_ANSI_RightBracket;
        case Key::Backtick: return kVK_ANSI_Grave;
        default: return no_key;
    }
}

CGEventFlags flag_of(Key k) {
    if (k == Key::Shift) return kCGEventFlagMaskShift;
    if (k == Key::Ctrl) return kCGEventFlagMaskControl;
    if (k == Key::Alt) return kCGEventFlagMaskAlternate;
    return 0;
}

bool is_roblox(NSRunningApplication* app) {
    return app && ([app.bundleIdentifier isEqualToString:@"com.roblox.RobloxPlayer"] ||
                   [app.executableURL.lastPathComponent isEqualToString:@"RobloxPlayer"]);
}

class MacInput final : public macros::Input {
public:
    MacInput() : source_(CGEventSourceCreate(kCGEventSourceStateHIDSystemState)) {}
    ~MacInput() override {
        if (source_) CFRelease(source_);
    }
    MacInput(const MacInput&) = delete;
    MacInput& operator=(const MacInput&) = delete;

    bool in_front() override {
        @autoreleasepool {
            NSRunningApplication* app = NSWorkspace.sharedWorkspace.frontmostApplication;
            pid_ = is_roblox(app) ? app.processIdentifier : 0;
            return pid_ != 0;
        }
    }
    bool held(Key k) override {
        if (const CGEventFlags f = flag_of(k)) return (CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState) & f) != 0;
        const CGKeyCode c = code_of(k);
        return c != no_key && CGEventSourceKeyState(kCGEventSourceStateHIDSystemState, c);
    }
    void key(Key k, bool down) override {
        const CGKeyCode c = code_of(k);
        if (c == no_key) return;
        CGEventRef e = CGEventCreateKeyboardEvent(source_, c, down);
        if (!e) return;
        if (const CGEventFlags f = flag_of(k)) {  // Shift, Control and Option are flag changes, kept for the keys after them
            flags_ = down ? (flags_ | f) : (flags_ & ~f);
            CGEventSetType(e, kCGEventFlagsChanged);
        }
        CGEventSetFlags(e, flags_);
        CGEventPost(kCGHIDEventTap, e);
        CFRelease(e);
    }
    void mouse(int button, bool down) override {
        static constexpr CGEventType types[3][2] = {{kCGEventLeftMouseUp, kCGEventLeftMouseDown},
                                                    {kCGEventRightMouseUp, kCGEventRightMouseDown},
                                                    {kCGEventOtherMouseUp, kCGEventOtherMouseDown}};
        const int b = std::clamp(button, 0, 2);
        buttons_[b] = down;
        post_mouse(types[b][down ? 1 : 0], cursor(), CGMouseButton(b));
    }
    // x, y count points from the top-left corner of Roblox's window (its title bar included).
    void move(int x, int y) override {
        CGPoint p = window_origin();
        p.x += x;
        p.y += y;
        const CGEventType type = buttons_[0] ? kCGEventLeftMouseDragged
                                 : buttons_[1] ? kCGEventRightMouseDragged
                                 : buttons_[2] ? kCGEventOtherMouseDragged
                                               : kCGEventMouseMoved;
        post_mouse(type, p, buttons_[1] ? kCGMouseButtonRight : buttons_[2] ? kCGMouseButtonCenter : kCGMouseButtonLeft);
    }
    void scroll(int notches) override {
        CGEventRef e = CGEventCreateScrollWheelEvent(source_, kCGScrollEventUnitLine, 1, notches);
        if (!e) return;
        CGEventPost(kCGHIDEventTap, e);
        CFRelease(e);
    }
    void text(const std::string& utf8) override {
        @autoreleasepool {
            NSString* s = [NSString stringWithUTF8String:utf8.c_str()];
            for (NSUInteger i = 0; i < s.length;) {
                const NSRange r = [s rangeOfComposedCharacterSequenceAtIndex:i];
                UniChar chars[8];
                const NSUInteger n = std::min<NSUInteger>(r.length, 8);
                [s getCharacters:chars range:NSMakeRange(r.location, n)];
                for (const bool down : {true, false}) {
                    CGEventRef e = CGEventCreateKeyboardEvent(source_, 0, down);
                    if (!e) continue;
                    CGEventKeyboardSetUnicodeString(e, n, chars);
                    CGEventPost(kCGHIDEventTap, e);
                    CFRelease(e);
                }
                i = NSMaxRange(r);
            }
        }
    }
    void sleep(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

private:
    static CGPoint cursor() {
        CGEventRef e = CGEventCreate(nullptr);
        const CGPoint p = e ? CGEventGetLocation(e) : CGPointZero;
        if (e) CFRelease(e);
        return p;
    }

    // Roblox's frontmost window, from the window list (front to back); bounds need no screen-recording permission.
    CGPoint window_origin() const {
        CGPoint origin = CGPointZero;
        if (!pid_) return origin;
        @autoreleasepool {
            NSArray* windows = (__bridge_transfer NSArray*)CGWindowListCopyWindowInfo(
                kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
            for (NSDictionary* w in windows) {
                if ([w[(__bridge NSString*)kCGWindowOwnerPID] intValue] != pid_ || [w[(__bridge NSString*)kCGWindowLayer] intValue] != 0) continue;
                CGRect r;
                if (CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString*)kCGWindowBounds], &r)) origin = r.origin;
                break;
            }
        }
        return origin;
    }

    void post_mouse(CGEventType type, CGPoint at, CGMouseButton button) {
        CGEventRef e = CGEventCreateMouseEvent(source_, type, at, button);
        if (!e) return;
        CGEventSetFlags(e, flags_);
        CGEventPost(kCGHIDEventTap, e);
        CFRelease(e);
    }

    CGEventSourceRef source_;
    CGEventFlags flags_ = 0;
    pid_t pid_ = 0;
    bool buttons_[3] = {false, false, false};
};

}  // namespace

std::unique_ptr<macros::Input> roblox_input() { return std::make_unique<MacInput>(); }

bool autohotkey_installed(bool) { return false; }

core::Result<std::shared_ptr<void>> run_autohotkey(const std::filesystem::path&, bool) {
    return core::Error{"no_autohotkey", "AutoHotkey scripts run on Windows only"};
}

}  // namespace nexus::platform
