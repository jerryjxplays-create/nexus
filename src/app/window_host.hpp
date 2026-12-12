#pragma once

#include <cstdint>

namespace nexus::app {

// Sent to the app through WindowHost::post, from any thread; it arrives on the UI thread as App::on_message.
enum class Msg {
    Wake = 1,  // something changed: draw a frame
    Hide,      // Roblox is up: get out of the way
    Done,      // the launch ended; arg: 0 stopped with an error, 1 Roblox closed, 2 cancelled
    Joined,    // arg: the place id of the game joined
    Server,    // Roblox connected to a game server (App keeps its address)
};

// The window the app draws in. main.cpp implements it with Win32, main_mac.mm with Cocoa.
class WindowHost {
public:
    virtual ~WindowHost() = default;
    virtual void post(Msg m, std::int64_t arg = 0) = 0;  // safe from any thread
    virtual void set_title(const char* utf8) = 0;
    virtual void resize_client(int width, int height) = 0;  // in 96-DPI points, kept centred where it was
    virtual void hide() = 0;
    virtual void show_front() = 0;
    virtual void quit() = 0;
    virtual void set_dark(bool dark) = 0;  // the title bar follows the theme
    // An RGBA picture the kit can draw (an ImTextureID), or 0. free_texture lets it go.
    virtual std::uint64_t make_texture(const unsigned char* rgba, int width, int height) = 0;
    virtual void free_texture(std::uint64_t texture) = 0;
};

}  // namespace nexus::app
