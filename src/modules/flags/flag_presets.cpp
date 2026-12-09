#include "modules/flags/flag_presets.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace nexus::flags {

namespace {

using Flags = std::vector<std::pair<const char*, const char*>>;

// Both pages build from these, so a switch on one page shows up on the other.
Flags no_grass() { return {{"FIntFRMMinGrassDistance", "0"}, {"FIntFRMMaxGrassDistance", "0"}, {"FIntGrassMovementReducedMotionFactor", "0"}}; }
Flags textures(const char* level) { return {{"DFFlagTextureQualityOverrideEnabled", "True"}, {"DFIntTextureQualityOverride", level}}; }
Flags graphics_level(const char* level) { return {{"DFIntDebugFRMQualityLevelOverride", level}}; }
Flags msaa(const char* samples) { return {{"FIntDebugForceMSAASamples", samples}}; }
Flags no_baked_shadows() { return {{"DFFlagDebugPauseVoxelizer", "True"}}; }

Preset toggle(const char* title, const char* body, Flags on) { return {title, body, {{"Off", {}}, {"On", std::move(on)}}}; }

std::vector<std::string_view> keys_of(const Preset& p) {
    std::vector<std::string_view> keys;
    for (const auto& o : p.options)
        for (const auto& kv : o.flags)
            if (std::ranges::find(keys, std::string_view(kv.first)) == keys.end()) keys.push_back(kv.first);
    return keys;
}

// However it was typed: true, "True" and "true" are the same, and so are 0 and "0".
bool same_value(const contracts::FlagValue& have, std::string_view want) {
    const std::string text = std::visit(
        [](const auto& v) -> std::string {
            using V = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<V, bool>) return v ? "true" : "false";
            else if constexpr (std::is_same_v<V, std::int64_t>) return std::to_string(v);
            else return v;
        },
        have);
    return std::ranges::equal(text, want, [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
}

}  // namespace

const std::vector<Preset>& graphics_presets() {
    static const std::vector<Preset> presets = {
        {"Anti-aliasing (MSAA)", "Smooths jagged edges. Higher costs more frame rate.",
         {{"Roblox decides", {}}, {"Off", msaa("0")}, {"1x", msaa("1")}, {"2x", msaa("2")}, {"4x", msaa("4")}}},
        toggle("Pause voxelizer", "Stops baked shadows for more frame rate. Lighting can look wrong in some games.", no_baked_shadows()),
        toggle("Gray sky", "Makes the sky plain gray. Games with their own skybox keep theirs.", {{"FFlagDebugSkyGray", "True"}}),
        toggle("Disable grass", "Removes Roblox's default grass. Grass a game adds itself stays.", no_grass()),
        toggle("Low mesh detail", "Draws meshes in their simplest form at every distance, for more frame rate.",
               {{"DFIntCSGLevelOfDetailSwitchingDistance", "0"}, {"DFIntCSGLevelOfDetailSwitchingDistanceL12", "0"},
                {"DFIntCSGLevelOfDetailSwitchingDistanceL23", "0"}, {"DFIntCSGLevelOfDetailSwitchingDistanceL34", "0"}}),
        toggle("Keep quality with display scaling", "Windows scaling above 100% makes Roblox draw at a lower resolution. This stops that.",
               {{"DFFlagDisableDPIScale", "True"}}),
        toggle("Exclusive fullscreen", "Alt+Enter switches Roblox to exclusive fullscreen, which can lower input lag.",
               {{"FFlagHandleAltEnterFullscreenManually", "False"}}),
        {"Graphics level", "Locks Roblox's graphics quality. The in-game slider then only changes how far you can see.",
         {{"Roblox decides", {}}, {"Level 1", graphics_level("1")}, {"Level 2", graphics_level("2")}, {"Level 3", graphics_level("3")},
          {"Level 4", graphics_level("4")}, {"Level 5", graphics_level("5")}, {"Level 6", graphics_level("6")},
          {"Level 7", graphics_level("7")}, {"Level 8", graphics_level("8")}, {"Level 9", graphics_level("9")},
          {"Level 10", graphics_level("10")}}},
        {"Texture quality", "Locks how sharp textures are. Menus and buttons change too.",
         {{"Roblox decides", {}}, {"Lowest", textures("0")}, {"Low", textures("1")}, {"Medium", textures("2")}, {"High", textures("3")}}},
    };
    return presets;
}

const std::vector<Preset>& performance_presets() {
    static const std::vector<Preset> presets = {
        toggle("Low render quality", "Locks graphics at level 1, the lowest.", graphics_level("1")),
        toggle("Lower texture quality", "Uses the lowest textures. Menus and buttons get blurrier too.", textures("0")),
        toggle("Reduce grass", "Removes Roblox's default grass.", no_grass()),
        toggle("Fewer shadows", "Turns off baked shadows. Lighting can look wrong in some games.", no_baked_shadows()),
        toggle("Reduce anti-aliasing", "Turns MSAA off: edges look more jagged, frames come faster.", msaa("0")),
    };
    return presets;
}

int matching_option(const Preset& preset, const std::vector<contracts::FlagAssignment>& flags) {
    const auto keys = keys_of(preset);
    for (std::size_t i = 0; i < preset.options.size(); ++i) {
        const auto& want = preset.options[i].flags;
        const bool match = std::ranges::all_of(keys, [&](std::string_view key) {
            // The last assignment of a key wins, as in the file Roblox reads.
            const auto have = std::find_if(flags.rbegin(), flags.rend(), [&](const auto& a) { return a.key == key; });
            const auto w = std::ranges::find_if(want, [&](const auto& kv) { return kv.first == key; });
            if (w == want.end()) return have == flags.rend();
            return have != flags.rend() && same_value(have->value, w->second);
        });
        if (match) return int(i);
    }
    return -1;
}

void apply_option(const Preset& preset, int option, std::vector<contracts::FlagAssignment>& flags) {
    if (option < 0 || option >= int(preset.options.size())) return;
    const auto keys = keys_of(preset);
    std::erase_if(flags, [&](const auto& a) { return std::ranges::find(keys, std::string_view(a.key)) != keys.end(); });
    for (const auto& [key, value] : preset.options[std::size_t(option)].flags)
        flags.push_back({key, contracts::FlagValue{std::in_place_index<2>, std::string(value)}, contracts::Layer::Session, "FastFlag Settings"});
}

}  // namespace nexus::flags
