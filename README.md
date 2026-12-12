# Nexus

A launcher for Roblox, for Windows and Mac. Nexus isn't made by Roblox Corporation.

- **Play** asks whether to use your FastFlags, shows a blooming lotus while it starts Roblox, then gets out of the way while you play. On Windows, each server you join shows where it is (like *Server: Ashburn, Virginia, US*) for 10 seconds at the bottom left of Roblox; Nexus asks ipinfo.io where the server's address is.
- **Macros, per game:** drop a `.txt` Nexus macro or an `.ahk` AutoHotkey script into a game's folder, or use *Add file* in Settings. Subfolders sort them into categories, picked from a dropdown. A macro works once you give it a key with *Set key*, and only while Roblox is the window in front.
- **Party (Windows):** start a party on the Party page and give friends its 4-letter code. While Roblox is the window in front, each Nexus reads its own player's health off the screen, and everyone's health shows in a small panel on the left of the game. Parties go through a free public server (HiveMQ), so anyone who guesses a code can see that party's names and health.
- **Your Roblox account:** connect with just your username (never a password) to see your avatar and favorite games.
- **Settings pages:** Profiles, NVIDIA driver settings, Performance, Macros, Party, Integrations (Discord status, apps that start with Roblox), Games, Preset Mods, Appearance (Black or White theme), FastFlags, Roblox's own Global Settings and Shortcuts.

## Getting the app

Download it straight from GitHub, from the repo's **Releases** page (on the right of its front page):

- **Mac:** [Nexus-Mac.zip](../../releases/latest/download/Nexus-Mac.zip)
- **Windows:** [nexus.exe](../../releases/latest/download/nexus.exe)

Each push to `main` replaces them with the newest build, once both apps have built and passed their tests.

On a Mac (macOS 11 or newer, Apple silicon or Intel):

1. Open the downloaded `Nexus-Mac.zip` (Safari may already have opened it into **Nexus**), then drag **Nexus** into Applications.
2. Nexus isn't signed by an Apple developer account, so the first time macOS won't open it: try once, then go to System Settings, Privacy & Security, and click **Open Anyway**. If macOS says Nexus is damaged instead, open Terminal, paste `xattr -dr com.apple.quarantine /Applications/Nexus.app`, press Return, and open Nexus again.
3. Macros need two permissions, which Nexus asks for the first time it needs them: Accessibility and Input Monitoring (System Settings, Privacy & Security). AutoHotkey scripts run on Windows only; Nexus `.txt` macros work on both.

On a Mac, NVIDIA settings, Preset Mods and Shortcuts are Windows-only, and Roblox updates itself.

On Windows, open `nexus.exe` (if Windows says it protected your PC: **More info**, then **Run anyway**). Nexus keeps itself up to date wherever you keep it: when there's a newer build, it downloads it while you use Nexus and switches to it the next time you open Nexus. Shortcuts and Play buttons open a copy Nexus keeps in `%LOCALAPPDATA%\Nexus`, which updates itself the same way.

If your antivirus (Avast, for example) sandboxes or warns about Nexus: Nexus is new and isn't signed (signing costs money every year), so antivirus apps don't know it yet. Telling yours to trust `%LOCALAPPDATA%\Nexus\nexus.exe` stops that, updates included.

## Building it yourself

Only for changing Nexus's code: you don't need this to use Nexus. The commands run in a copy of this repo, with these tools installed.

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

Set `NEXUS_KEY_PRODUCT` (a Gumroad product id) before the first `cmake` to build a copy that asks for a Gumroad license key; `NEXUS_KEY_SHOP` is the link its *Get a key* button opens. Without them, nothing is locked.

`packaging/make_icons.ps1` remakes every icon from `packaging/logo.webp`.

## Made with

[Dear ImGui](https://github.com/ocornut/imgui) (MIT) and NVIDIA's NVAPI headers (MIT), both in `third_party/` with their licences.
