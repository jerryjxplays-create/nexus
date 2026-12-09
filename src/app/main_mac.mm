// Nexus.app: the window, Metal and the run loop. Opened plain it shows Play, Studio and Settings. A Play button
// (once Nexus has them) comes from macOS as a link, before the window is up or while Nexus is open.
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>

#include "app/app.hpp"
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "imgui_impl_osx.h"
#include "shell/ui/kit.hpp"

namespace {

std::unique_ptr<nexus::app::App> g_app;
std::string g_first_link;  // a Play link that came before the app was made
bool g_rendering = false;
bool g_quitting = false;
int g_frames_left = 2;

NSColor* srgb(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0 green:((rgb >> 8) & 0xFF) / 255.0 blue:(rgb & 0xFF) / 255.0 alpha:1];
}

std::filesystem::path first_font(std::initializer_list<const char*> paths) {
    std::error_code ec;
    for (const char* p : paths)
        if (std::filesystem::exists(p, ec)) return p;
    return {};
}

// What the app asks of the window.
class MacWindow final : public nexus::app::WindowHost {
public:
    MacWindow(NSWindow* window, MTKView* view) : window_(window), view_(view) {}

    void post(nexus::app::Msg m, std::int64_t arg) override {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (g_app) g_app->on_message(m, arg);
            wake();
        });
    }
    void set_title(const char* utf8) override {
        NSString* title = [NSString stringWithUTF8String:utf8];
        window_.title = title ? title : @"Nexus";
    }
    // The content area at w x h points, centred where the window was, inside the screen's visible area.
    void resize_client(int w, int h) override {
        const NSRect visible = (window_.screen ? window_.screen : NSScreen.mainScreen).visibleFrame;
        NSRect f = [window_ frameRectForContentRect:NSMakeRect(0, 0, w, h)];
        f.size.width = std::min(f.size.width, visible.size.width);
        f.size.height = std::min(f.size.height, visible.size.height);
        const NSRect cur = window_.frame;
        f.origin.x = std::clamp(NSMidX(cur) - f.size.width / 2, NSMinX(visible), NSMaxX(visible) - f.size.width);
        f.origin.y = std::clamp(NSMidY(cur) - f.size.height / 2, NSMinY(visible), NSMaxY(visible) - f.size.height);
        [window_ setFrame:f display:YES animate:NO];
    }
    void hide() override {
        [window_ orderOut:nil];
        view_.paused = YES;
    }
    void show_front() override {
        if (window_.miniaturized) [window_ deminiaturize:nil];
        [window_ makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        wake();
    }
    // Later, not now: the app asks for this from inside App::frame.
    void quit() override {
        g_quitting = true;
        dispatch_async(dispatch_get_main_queue(), ^{
            [NSApp terminate:nil];
        });
    }
    void set_dark(bool dark) override {
        window_.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        window_.backgroundColor = srgb(nexus::ui::caption_rgb());  // shows through the see-through title bar
        wake();
    }
    // The Metal backend draws an ImTextureID as an id<MTLTexture>; the number holds one reference until free_texture.
    std::uint64_t make_texture(const unsigned char* rgba, int w, int h) override {
        if (!rgba || w <= 0 || h <= 0) return 0;
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                     width:NSUInteger(w)
                                                                                    height:NSUInteger(h)
                                                                                 mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> t = [view_.device newTextureWithDescriptor:d];
        if (!t) return 0;
        [t replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(w), NSUInteger(h)) mipmapLevel:0 withBytes:rgba bytesPerRow:NSUInteger(w) * 4];
        return std::uint64_t(reinterpret_cast<std::uintptr_t>((__bridge_retained void*)t));
    }
    void free_texture(std::uint64_t t) override {
        if (t) CFRelease(reinterpret_cast<CFTypeRef>(std::uintptr_t(t)));
    }

    // Something happened: draw a few frames. Hidden or in the Dock, nothing is drawn.
    void wake(int frames = 3) {
        g_frames_left = std::max(g_frames_left, frames);
        if (window_.visible && !window_.miniaturized) view_.paused = NO;
    }

private:
    NSWindow* window_;
    MTKView* view_;
};

std::unique_ptr<MacWindow> g_host;

}  // namespace

@interface NexusRenderer : NSObject <MTKViewDelegate>
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@end

@implementation NexusRenderer

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
    (void)view;
    (void)size;
    if (g_host) g_host->wake();
}

- (void)drawInMTKView:(MTKView*)view {
    if (!g_app || g_rendering) return;  // the app can resize the window or open a file panel mid-frame
    g_rendering = true;
    @autoreleasepool {
        id<MTLCommandBuffer> commands = [self.queue commandBuffer];
        MTLRenderPassDescriptor* pass = view.currentRenderPassDescriptor;
        if (pass) {
            ImGui_ImplMetal_NewFrame(pass);
            ImGui_ImplOSX_NewFrame(view);
            ImGui::NewFrame();
            g_app->frame();
            ImGui::Render();
            float c[3] = {0, 0, 0};
            nexus::ui::background_rgb(c);
            pass.colorAttachments[0].clearColor = MTLClearColorMake(c[0], c[1], c[2], 1);
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
            ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commands, encoder);
            [encoder endEncoding];
            [commands presentDrawable:view.currentDrawable];
        }
        [commands commit];
    }
    if (g_app) {
        const auto m = g_app->min_size();
        view.window.contentMinSize = NSMakeSize(m.width, m.height);
        if (!g_app->animating() && --g_frames_left <= 0) view.paused = YES;
    }
    g_rendering = false;
}

@end

@interface NexusDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) NexusRenderer* renderer;
@end

@implementation NexusDelegate

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"Nexus needs Metal, which this Mac couldn't start.";
        [alert runModal];
        [NSApp terminate:nil];
        return;
    }
    const NSRect content = NSMakeRect(0, 0, 1000, 640);
    self.window = [[NSWindow alloc] initWithContentRect:content
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                                                        NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"Nexus";
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;
    self.window.titlebarAppearsTransparent = YES;
    self.window.acceptsMouseMovedEvents = YES;

    MTKView* view = [[MTKView alloc] initWithFrame:content device:device];
    view.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    view.enableSetNeedsDisplay = NO;
    view.preferredFramesPerSecond = 60;
    self.renderer = [[NexusRenderer alloc] init];
    self.renderer.queue = [device newCommandQueue];
    view.delegate = self.renderer;
    self.window.contentView = view;
    [self.window center];

    g_host = std::make_unique<MacWindow>(self.window, view);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // nothing written next to the app
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // shortcut: text is rasterised for the main screen's Retina factor at start, not again when the window moves screens.
    const CGFloat density = NSScreen.mainScreen.backingScaleFactor > 0 ? NSScreen.mainScreen.backingScaleFactor : 1;
    nexus::ui::setup(1.0f, {first_font({"/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf"}),
                            first_font({"/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf"}),
                            first_font({"/System/Library/Fonts/Menlo.ttc"}), {}, float(density)});
    ImGui_ImplMetal_Init(device);
    ImGui_ImplOSX_Init(view);

    std::string link = g_first_link;
    if (link.empty() && [NSProcessInfo.processInfo.arguments containsObject:@"--settings"]) link = "--settings";
    g_first_link.clear();
    g_app = std::make_unique<nexus::app::App>(*g_host, link);
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];

    // Draw when something happens (input, a stage change) or while a stage is animating, not 60 times a second.
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskAny
                                          handler:^NSEvent*(NSEvent* e) {
                                              if (g_host) g_host->wake();
                                              return e;
                                          }];
    [NSTimer scheduledTimerWithTimeInterval:0.5
                                    repeats:YES
                                      block:^(NSTimer* timer) {
                                          (void)timer;
                                          if (g_host) g_host->wake(1);  // keeps the text caret blinking
                                      }];
    g_host->wake();
}

// Play buttons: macOS opens Nexus with the link, or hands it to the Nexus that is already open.
- (void)application:(NSApplication*)application openURLs:(NSArray<NSURL*>*)urls {
    (void)application;
    for (NSURL* url in urls) {
        const char* link = url.absoluteString.UTF8String;
        if (!link) continue;
        if (g_app) {
            g_app->open_link(link);
            g_host->wake();
        } else {
            g_first_link = link;
        }
    }
}

- (BOOL)applicationShouldHandleReopen:(NSApplication*)application hasVisibleWindows:(BOOL)visible {
    (void)application;
    (void)visible;
    if (g_host) g_host->show_front();  // clicked in the Dock while hidden
    return NO;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application {
    (void)application;
    return YES;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)application {
    (void)application;
    return g_app && g_app->busy() && !g_quitting ? NSTerminateCancel : NSTerminateNow;  // a launch is mid-sequence; it ends in seconds
}

- (void)applicationWillTerminate:(NSNotification*)note {
    (void)note;
    if (!g_app) return;
    g_app.reset();
    ImGui_ImplMetal_Shutdown();
    ImGui_ImplOSX_Shutdown();
    ImGui::DestroyContext();
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
    (void)sender;
    return !(g_app && g_app->busy());
}

@end

int main() {
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];  // its setter returns BOOL, so no dot syntax
        NexusDelegate* delegate = [[NexusDelegate alloc] init];
        app.delegate = delegate;

        NSMenu* bar = [[NSMenu alloc] init];
        NSMenuItem* item = [[NSMenuItem alloc] init];
        [bar addItem:item];
        NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Nexus"];
        [menu addItemWithTitle:@"Hide Nexus" action:@selector(hide:) keyEquivalent:@"h"];
        [menu addItem:[NSMenuItem separatorItem]];
        [menu addItemWithTitle:@"Quit Nexus" action:@selector(terminate:) keyEquivalent:@"q"];
        item.submenu = menu;
        app.mainMenu = bar;

        [app run];
    }
    return 0;
}
