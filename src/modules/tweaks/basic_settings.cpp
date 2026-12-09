#include "modules/tweaks/basic_settings.hpp"

namespace nexus::tweaks {

namespace {

// Where the value of `name` starts and ends in the file, if it's there.
bool locate(const std::string& xml, const std::string& name, std::size_t& start, std::size_t& end) {
    const auto at = xml.find(" name=\"" + name + "\">");
    if (at == std::string::npos) return false;
    start = at + name.size() + 9;
    end = xml.find('<', start);
    return end != std::string::npos;
}

}  // namespace

std::optional<std::string> basic_setting(const std::string& xml, const std::string& name) {
    std::size_t start = 0, end = 0;
    if (!locate(xml, name, start, end)) return std::nullopt;
    return xml.substr(start, end - start);
}

bool set_basic_setting(std::string& xml, const std::string& name, const std::string& value) {
    std::size_t start = 0, end = 0;
    if (!locate(xml, name, start, end) || value.find_first_of("<>&") != std::string::npos) return false;
    xml.replace(start, end - start, value);
    return true;
}

const std::vector<BasicSettingInfo>& basic_settings() {
    using K = SettingKind;
    static const std::vector<BasicSettingInfo> all = {
        {"FramerateCap", "Graphics", "Frame rate limit", "The most frames a second Roblox draws.", K::Choice,
         {"30", "60", "75", "120", "144", "165", "240", "360"}, {"30", "60", "75", "120", "144", "165", "240", "360"}},
        {"SavedQualityLevel", "Graphics", "Graphics quality", "Automatic lets Roblox pick, from 1 (fastest) to 10 (best looking).", K::Choice,
         {"Automatic", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"}, {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"}},
        {"Fullscreen", "Graphics", "Full screen", "Start Roblox filling the whole screen.", K::Toggle, {}, {}},
        {"VignetteEnabled", "Graphics", "Vignette", "Darkened edges around the picture.", K::Toggle, {}, {}},
        {"MasterVolume", "Audio", "Volume", "Roblox's own volume.", K::Slider, {}, {}, 0.0f, 1.0f, true},
        {"VoiceChatVolume", "Audio", "Voice chat volume", "How loud other players' voices are.", K::Slider, {}, {}, 0.0f, 1.0f, true},
        {"MouseSensitivity", "Input", "Camera sensitivity", "How far the camera turns when you move the mouse.", K::Slider, {}, {}, 0.2f, 4.0f},
        {"CameraYInverted", "Input", "Invert camera", "Moving the mouse up looks down.", K::Toggle, {}, {}},
        {"PreferredTransparency", "Accessibility", "Menu background", "How see-through Roblox's menus are, from solid to the most see-through.",
         K::Slider, {}, {}, 0.0f, 1.0f, true},
        {"ReducedMotion", "Accessibility", "Reduce motion", "Fewer moving effects in Roblox's menus.", K::Toggle, {}, {}},
        {"PerformanceStatsVisible", "Accessibility", "Performance stats", "Show frame rate and other numbers while you play.", K::Toggle, {}, {}},
    };
    return all;
}

}  // namespace nexus::tweaks
