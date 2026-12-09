# JellyStrap tour (2026-12-08)

What JellyStrap (Jellystrap_v4.exe, "Jellystrp" 3.21) has on each screen, looked at without changing anything.
It is an Avalonia app. The About window says "Built on Froststrap", and inside it is a Merostrap fork; the family goes back to Bloxstrap and Fishstrap.
Reference only. Nexus keeps its own name, logo and look.

## Home window (about 440x316)
- Logo and name, gear button at top right (opens Settings).
- **Play**: big red button with a gamepad icon. **Studio**: dark button with a wrench icon.

## Settings window chrome
- Translucent "Acrylic" window, about 1440x790.
- Left sidebar:
  - Menu button (collapses the sidebar).
  - Search button: a popup that says "Search across all settings...".
  - 13 pages, plus **About** pinned at the bottom.
  - Account chip at the bottom: avatar, display name, @username.
- Footer:
  - **Save and Launch Player** split button. Its menu picks Player or Studio.
  - **Restart**, **Save**, **Close**.
- Changes only apply on Save. **Close quits the whole app**, not just the window.
- Pages are stacks of cards: a title, a grey one-line description, and a control on the right (toggle with an On/Off word, dropdown, text box or slider).
- Section headings sit between groups of cards. Some cards are expanders that hold sub-cards.

## Pages
1. **Profiles**: title, a "+ Create profile" button and an empty list. Profiles are saved setups.
2. **NVIDIA**: driver settings, with a bar at the bottom: refresh / Discard / Restore / Apply.
   - Frame rate: frame rate limit (number), background frame rate limit (30), vertical sync.
   - Latency & power: low latency mode, power management.
   - Image quality: texture filtering, FXAA, MFAA.
   - Advanced: texture LOD bias, automatic LOD adjustment, Resizable BAR.
   - Every dropdown shows "Driver default".
3. **Performance** ("Background activity", all toggles):
   - Performance mode, Prioritize Roblox CPU time (on), Prefer nearby public servers.
   - Network mode, Low render quality, Lower texture quality, Reduce grass.
   - No shadows, Reduce anti-aliasing, Avoid background downloads, Reduce launcher animations.
4. **Macros** ("Game macros"):
   - One card per game, with art, a preset name and a Disabled/Enabled badge.
   - Each card has an **Enable** button and a gear. Enabled macros start with Roblox.
5. **Integrations**:
   - Activity Tracking. This reads Roblox logs, so the app stays in the tray.
     - Enable tracking, query server location, server uptime.
     - Auto rejoin (after a 20-minute disconnect), playtime counter.
     - Tray double-click action (Server Information).
     - Game history, with a **View Game History** button.
   - Disable Roblox Features: close to desktop, disable recording, disable screenshots.
   - Discord Rich Presence:
     - Player: show game activity, custom status, allow joining, show Roblox account.
     - Studio: show Studio activity. Five sub-options stay greyed out until it is on.
   - Custom Integrations: other programs to launch with Roblox. A list with New and Delete.
6. **Bootstrapper**:
   - Multi-instance launching, with a ban-risk warning. Instance launch confirmation (on). Close crash handler.
   - Background updates. Account permissions (uses the login cookie). Soft Key (SOCD). Better matchmaking.
   - App Storage Settings: Roblox app theme, let Roblox run in the background.
   - Cleaner: deletion schedule (Never), cache, logs, the app's own logs.
7. **Games**:
   - Search box for a place ID or game name.
   - Tabs: **Recent / Discover / Favorites**.
   - Grid of game cards: thumbnail, name, creator, active players and visits.
   - Each card has a badge: "Tracked" (seen by activity tracking, with a count) or "Roblox API".
8. **Deployment**:
   - Import / Reset to default / Export settings.
   - Auto-update the app, disable animations, test mode (hide settings while Roblox runs).
   - Roblox:
     - Force reinstall, Roblox upgrades (on), override player version.
     - Multi-thread download, static directory. Both are Linux-only.
     - Player channel (production), which expands to show version, version GUID and timestamp.
     - Channel change action (Always prompt).
   - Studio: override Studio version, Studio channel with the same version details.
9. **Preset Mods**:
   - Tiles: Community Mods / My Mods / Mod Generator.
   - Open Preset Mods Folder. Compatibility settings (DPI scaling, fullscreen optimizations).
   - Presets: old avatar editor background, mouse cursor, emoji type.
   - Files from your PC: custom font, death sound, cursor, shift-lock icon, cursor sets.
10. **Appearance**:
    - App theme (Dark), window backdrop (Acrylic), language.
    - Roblox window manipulation.
    - Launch screen: style (Glass) with a **Preview** button, icon, title text.
11. **FastFlag Settings**:
    - **Ask before using FastFlags** (on).
      - Shows the Yes/No question only when a game opens from the Roblox website.
      - "No" skips the saved flags and Performance mode's graphics flags for that launch.
    - FastFlag Editor:
      - A Name | Value table with search and a "Total Flags" count.
      - Buttons: Add New, Delete selected, Delete All, Copy All, Export JSON, Profiles, Filter List, Show Preset Flags.
      - A note says only Roblox's allow-listed flags still work.
    - Let the app manage FastFlags (on). Reset everything to default.
    - Friendly controls that write flags:
      - MSAA, pause voxelizer, gray sky, disable grass.
      - Mesh detail slider (Performance to Quality).
      - Keep render quality with display scaling, rendering API (D3D11).
      - Lock graphics level (Level 1), texture quality (Lowest).
12. **Global Settings**. These edit Roblox's own settings file.
    - Import / Open Roblox Folder / Export. Global Settings Editor. Set read-only.
    - Graphics: FPS cap, start quality, fullscreen, max quality, vignette.
    - Audio: master, Studio, party and voice chat volume.
    - Input: sensitivity, shift lock, 1st- and 3rd-person X/Y sensitivity, invert Y, haptics.
    - Accessibility: UI transparency, player list layout, text size, reduced motion, performance stats, VR mode.
13. **Shortcuts**:
    - Desktop and Start menu icons, which open the launcher.
    - Desktop shortcuts for Launch Roblox, Launch Studio and Settings.
    - Game shortcut maker: search a game, then optional server JobID and private access code, then Create Shortcut.
14. **About** opens its own window:
    - The name, version, "built on" and a GitHub link.
    - A Licenses tab.
    - A rocket tab that reruns first-time setup (starts with "Choose your preferred language", then Back/Continue).

## Launch screen ("Glass" style, seen with Preview)
- Small dark borderless box: logo, a status line, a thin progress bar and a **Cancel** button.
