#pragma once

#include <optional>
#include <string>
#include <vector>

// Roblox's own saved settings (GlobalBasicSettings_13.xml): graphics quality, volume, sensitivity...
// Values are edited in place, so everything Nexus doesn't know about stays exactly as Roblox wrote it.
namespace nexus::tweaks {

// The text between <type name="Name"> and </type>, e.g. "240" for FramerateCap.
std::optional<std::string> basic_setting(const std::string& xml, const std::string& name);
bool set_basic_setting(std::string& xml, const std::string& name, const std::string& value);  // false when it isn't there

enum class SettingKind { Toggle, Choice, Slider };

struct BasicSettingInfo {
    const char* name;  // as Roblox writes it
    const char* section;
    const char* title;
    const char* body;
    SettingKind kind;
    std::vector<const char*> labels;  // Choice: what people see...
    std::vector<const char*> values;  // ...and what the file says
    float min = 0, max = 1;           // Slider
    bool percent = false;             // Slider: show 0..1 as 0..100%
};

const std::vector<BasicSettingInfo>& basic_settings();

}  // namespace nexus::tweaks
