#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

// nexus::ui, the component kit. Screens are built only from these calls; only kit.cpp talks to Dear ImGui.
// The look: black and white only (red for mistakes), hairline borders, 8 px corners, hazard stripes only on
// failed states. Two themes: Black (white on black) and White (black on white).
namespace nexus::ui {

enum class Tone { Neutral, Go, Hold, Scrub, Signal };
enum class Theme { Black, White };

// Glyphs from Windows' own icon font (Segoe Fluent Icons, or Segoe MDL2 Assets on Windows 10). Without it
// (on a Mac) the kit leaves icons out.
enum class Icon : unsigned {  // add new ones to all_icons in kit.cpp too, or the font won't have them
    Settings = 0xE713, Game = 0xE7FC, Wrench = 0xE90F, Play = 0xE768, Layers = 0xE81E, Monitor = 0xE7F4,
    Speed = 0xEC4A, Keyboard = 0xE765, Add = 0xE710, Package = 0xE7B8, Book = 0xE82D, Palette = 0xE790,
    Flag = 0xE7C1, Pen = 0xE70F, Link = 0xE71B, Info = 0xE946, Person = 0xE77B, People = 0xE716,
};

struct FontFiles {
    std::filesystem::path regular, strong, mono, icons;  // a missing file falls back to regular (icons: none)
    float density = 1.0f;  // pixels per point: 2 on a Retina screen, so text stays sharp
};
void setup(float scale, const FontFiles& fonts);
void set_theme(Theme t);  // recolours everything from the next frame
void set_logo(std::uint64_t texture);  // the Nexus logo picture; until then a drawn mark stands in
float scale();                         // pixels per point, set by setup()
Theme theme();
unsigned caption_rgb();   // 0xRRGGBB for the window's title bar
void background_rgb(float out[3]);

// ---- layout
void root_begin(float padding);  // the whole window
void root_end();
void space(float px);
void vcenter(float content_height);  // start a block about that tall in the middle of the space left
void scope_begin(int id);            // around rows of a list whose titles can repeat
void scope_end();

// ---- text
void note(const std::string& s, bool error);
void empty_state(const char* title, const char* body);
void centered_text(const std::string& s, bool title);

// ---- home
bool brand_header();  // the mark, the name and a settings button; true when that button is clicked
bool big_button(Icon icon, const char* label, bool primary, bool enabled);

// ---- settings: a sidebar, the page beside it, and a footer bar under the page
void sidebar_begin(float width);
// Your Roblox account at the top of the sidebar: the avatar (an ImTextureID, or 0 for a letter), name and @name.
bool account_chip(std::uint64_t avatar, const std::string& title, const std::string& subtitle, bool selected);
bool nav_item(Icon icon, const char* label, bool selected);
void sidebar_bottom();  // the next nav_item goes at the bottom, under a hairline
void sidebar_end();
void content_begin(float footer_height);
void content_end();
bool footer(float height, const char* button_label, const std::string& notice, bool notice_is_error);
void page_title(const char* title, const char* subtitle);
void section(const char* title);  // a heading between groups of cards
bool toggle_card(const char* title, const std::string& body, bool on, bool enabled = true);  // true when clicked
// A card with a dropdown. Returns the option picked this frame, or -1. selected -1 shows "Custom".
int choice_card(const char* title, const std::string& body, const std::vector<const char*>& options, int selected, bool enabled = true);
bool action_card(const char* title, const std::string& body, const char* button_label, bool enabled);
// The key pressed this frame as AutoHotkey names it: "z", "5", "F6", "Escape", and with mouse also "MButton", "XButton1"
// and "XButton2" (the side buttons). "" when none.
std::string pressed_key(bool mouse);
void info_card(const char* title, const std::string& body, const char* word = nullptr, Tone tone = Tone::Neutral);
bool text_editor(const char* id, std::string& text, float height);  // true when edited
// A slider that reports its value once, when let go. percent shows 0..1 as 0..100%.
bool slider_card(const char* title, const std::string& body, float& value, float min, float max, bool percent, bool enabled = true);
// A list row as a card: buttons on the right, and an on/off switch before them when toggle is 0 or 1.
struct RowCardClick {
    bool toggled = false;
    int button = -1;
};
RowCardClick row_card(const std::string& title, const std::string& body, const std::vector<const char*>& buttons, int toggle = -1,
                      bool error = false);
int group_header(const std::string& title, const std::string& detail, const std::vector<const char*>& buttons);  // button clicked, or -1
int button_bar(std::initializer_list<const char*> labels, int primary, unsigned disabled_mask = 0);             // left-aligned buttons
void profile_header(std::uint64_t avatar, const std::string& title, const std::string& subtitle);

// ---- game list
bool input_with_button(const char* id, const char* hint, char* buf, std::size_t size, const char* button_label);
void list_begin(const char* id, float reserve_below);  // fills the space left, minus reserve_below
void list_end();
struct RowClick {
    bool clicked = false;
    bool launched = false;
    bool removed = false;
};
// icon: the game's picture (a texture), or 0 for a grey tile with its first letter.
RowClick experience_row(int index, const std::string& name, const std::string& detail, bool selected, unsigned seed, bool removable = true,
                        std::uint64_t icon = 0);

// ---- starting screen
void centered_mark(float size);
// The loading animation, in the space left minus reserve_below: a lotus that types "loading...", blooms and blows away.
void lotus(float reserve_below);
void progress_bar(float fraction);  // eases toward fraction
void hazard_card(const std::string& message);
int button_row(std::initializer_list<const char*> labels, int primary, int disabled = -1);  // index clicked, or -1

}  // namespace nexus::ui
