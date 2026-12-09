#pragma once

#include <string>

namespace nexus::shell {

enum class LaunchPhase { Ask, Running, Failed };

struct LaunchView {
    LaunchPhase phase = LaunchPhase::Ask;
    std::string title;   // Ask: the question. Running: what's happening now.
    std::string detail;  // Ask: what the FastFlags are. Failed: why it stopped.
    float progress = 0;
    bool can_say_yes = true;  // false when the FastFlags have a mistake in them
    bool cancelling = false;
    bool offer_retry = true;
    bool offer_anyway = false;  // "Launch anyway" after an update check or FastFlags failure
    bool compact = false;       // the smaller style: no mark
};

struct LaunchActions {
    bool yes = false, no = false, cancel = false, retry = false, anyway = false, close = false;
};

// The starting screen: the FastFlags question, then progress, or what went wrong.
LaunchActions draw_launch(const LaunchView& view);

}  // namespace nexus::shell
