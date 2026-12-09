# Nexus

A launcher for Roblox, for Windows and Mac. Nexus isn't made by Roblox Corporation.

- **Play** asks whether to use your FastFlags, shows a starting screen, then opens Roblox. Nexus gets out of the way while you play.
- **Macros, per game:** drop a `.txt` Nexus macro or an `.ahk` AutoHotkey script into a game's folder, or use *Add file* in Settings, and switch each one on or off. They run only while Roblox is the window in front.
- **Your Roblox account:** connect with just your username (never a password) to see your avatar and favorite games.
- **Settings pages:** Profiles, NVIDIA driver settings, Performance, Macros, Integrations (Discord status, apps that start with Roblox), Games, Preset Mods, Appearance (Black or White theme), FastFlags, Roblox's own Global Settings and Shortcuts.

## Getting the app

Every push builds Nexus on GitHub: open the **Actions** tab, pick the latest run, and download **Nexus-Windows** or **Nexus-Mac** under *Artifacts*.

On a Mac (macOS 11 or newer, Apple silicon or Intel):

1. Unzip the download, then unzip `Nexus-Mac.zip` inside it, and drag **Nexus** into Applications.
2. Nexus isn't signed by an Apple developer account, so the first time macOS won't open it: try once, then go to System Settings, Privacy & Security, and click **Open Anyway**.
3. Macros need two permissions, which Nexus asks for the first time it needs them: Accessibility and Input Monitoring (System Settings, Privacy & Security). AutoHotkey scripts run on Windows only; Nexus `.txt` macros work on both.

On a Mac, NVIDIA settings, Preset Mods and Shortcuts are Windows-only, and Roblox updates itself.

## Building it yourself

Windows, with Visual Studio 2022 or newer (C++ workload) and CMake 3.24 or newer:

```
cmake -S . -B build -A x64
cmake --build build --config Release
build\Release\nexus_tests.exe
```

Mac, with Xcode's command line tools and CMake:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
build/nexus_tests
```

`packaging/make_icons.ps1` remakes every icon from `packaging/logo.webp`.

## Made with

[Dear ImGui](https://github.com/ocornut/imgui) (MIT) and NVIDIA's NVAPI headers (MIT), both in `third_party/` with their licences.
