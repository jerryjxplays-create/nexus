cmake_minimum_required(VERSION 3.24)
if(CMAKE_HOST_APPLE)
  # One Nexus.app for Apple silicon and Intel Macs, from macOS 11 on.
  set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Oldest macOS Nexus runs on")
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Macs Nexus runs on")
endif()
project(nexus LANGUAGES CXX)
if(APPLE)
  enable_language(OBJCXX)  # the Mac window and OS code (.mm files)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
# Static runtime: nexus.exe runs on a clean PC without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Strict warnings for our code only (not third_party).
function(nexus_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

# The in-app logo (packaging/logo-128.png, made by packaging/make_icons.ps1), compiled in as bytes: logo_png.hpp.
set(NEXUS_LOGO ${CMAKE_CURRENT_SOURCE_DIR}/packaging/logo-128.png)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${NEXUS_LOGO})
file(READ ${NEXUS_LOGO} logo_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," logo_bytes "${logo_hex}")
set(sixteen "")
foreach(i RANGE 15)
  string(APPEND sixteen "0x[0-9a-f][0-9a-f],")
endforeach()
string(REGEX REPLACE "(${sixteen})" "\\1\n" logo_bytes "${logo_bytes}")  # short lines for every compiler
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/logo_png.hpp.new
  "#pragma once\n// packaging/logo-128.png\ninline constexpr unsigned char logo_png[] = {\n${logo_bytes}};\n")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/generated/logo_png.hpp.new ${CMAKE_CURRENT_BINARY_DIR}/generated/logo_png.hpp COPYONLY)

# Kernel. Contracts and platform interfaces are header-only and ride on its include path.
add_library(nexus_core src/core/module_host.cpp)
target_include_directories(nexus_core PUBLIC src)

# One library per module, each linking only the kernel, so a module cannot link against another.
add_library(nexus_flags src/modules/flags/flag_stack.cpp src/modules/flags/flag_presets.cpp src/modules/flags/flags_module.cpp)
target_link_libraries(nexus_flags PUBLIC nexus_core)

add_library(nexus_loadouts src/modules/loadouts/loadout_registry.cpp src/modules/loadouts/loadouts_module.cpp)
target_link_libraries(nexus_loadouts PUBLIC nexus_core)

add_library(nexus_launch src/modules/launch/link_parser.cpp src/modules/launch/launch_module.cpp)
target_link_libraries(nexus_launch PUBLIC nexus_core)

# Features the app drives directly (no kernel module): macros, the Roblox account, mods, profiles, Roblox's settings,
# Nexus's own updates, the key lock and parties.
add_library(nexus_features
  src/modules/macros/macro.cpp src/modules/macros/library.cpp src/modules/account/roblox_api.cpp
  src/modules/tweaks/basic_settings.cpp src/modules/tweaks/tweaks.cpp src/modules/update/update.cpp
  src/modules/license/license.cpp src/modules/party/party.cpp)
target_link_libraries(nexus_features PUBLIC nexus_core)

# The starting screen's lotus animation: plain maths, so the tests can run it without a window.
add_library(nexus_lotus src/shell/ui/lotus.cpp)
target_link_libraries(nexus_lotus PUBLIC nexus_core)

foreach(t nexus_core nexus_flags nexus_loadouts nexus_launch nexus_features nexus_lotus)
  nexus_warnings(${t})
endforeach()

# The window, on Windows and Macs: Dear ImGui 1.91.9 (MIT), vendored as upstream intends (just its source files),
# plus each OS's backend below. The shell (component kit and screens) is the only code that includes ImGui.
if(WIN32 OR APPLE)
  set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
  add_library(imgui ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp)
  target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
  target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

  add_library(nexus_shell src/shell/ui/kit.cpp src/shell/screens/home.cpp src/shell/screens/settings.cpp src/shell/screens/launch.cpp)
  target_link_libraries(nexus_shell PUBLIC nexus_core nexus_lotus imgui)
  nexus_warnings(nexus_shell)
endif()

if(WIN32)
  enable_language(RC)
  target_sources(imgui PRIVATE ${IMGUI_DIR}/backends/imgui_impl_win32.cpp ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)
  target_link_libraries(imgui PUBLIC d3d11 dxgi d3dcompiler dwmapi)

  add_library(nexus_platform_win32
    src/platform/win32/client_host_win32.cpp src/platform/win32/os_win32.cpp
    src/platform/win32/input_win32.cpp src/platform/win32/nvidia_win32.cpp src/platform/win32/party_win32.cpp)
  # NVIDIA's NVAPI headers (MIT); the driver's nvapi64.dll is loaded at run time, so nothing is linked.
  target_include_directories(nexus_platform_win32 PRIVATE third_party/nvapi)
  # windowsapp: Windows' own text recognition (Windows.Media.Ocr), which parties read health with; nexus_features: the
  # party module's plain logic, which reads the health bar's pixels.
  target_link_libraries(nexus_platform_win32 PUBLIC nexus_core nexus_features winhttp advapi32 ole32 shell32 uuid windowscodecs winmm windowsapp bcrypt)
  nexus_warnings(nexus_platform_win32)

  add_executable(nexus WIN32 src/app/main.cpp src/app/app.cpp src/app/features.cpp src/app/party.cpp packaging/windows/nexus.rc)
  target_include_directories(nexus PRIVATE packaging/windows ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(nexus PRIVATE nexus_shell nexus_platform_win32 nexus_flags nexus_loadouts nexus_launch nexus_features)
  nexus_warnings(nexus)
elseif(APPLE)
  # The Objective-C++ (ImGui's Mac backends and ours) counts references with ARC.
  set(objc_arc $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_sources(imgui PRIVATE ${IMGUI_DIR}/backends/imgui_impl_osx.mm ${IMGUI_DIR}/backends/imgui_impl_metal.mm)
  target_compile_options(imgui PRIVATE ${objc_arc})
  target_link_libraries(imgui PUBLIC "-framework Cocoa" "-framework Metal" "-framework MetalKit" "-framework QuartzCore"
    "-framework GameController" "-framework Carbon")

  add_library(nexus_platform_mac src/platform/mac/client_host_mac.mm src/platform/mac/os_mac.mm src/platform/mac/input_mac.mm
    src/platform/mac/party_mac.mm)
  target_compile_options(nexus_platform_mac PRIVATE ${objc_arc})
  # Vision: the Mac's own text recognition, which parties read health with; nexus_features: the party module's plain logic,
  # which reads the health bar's pixels. ScreenCaptureKit takes the screen's picture from macOS 14; macOS 11 has none, so
  # it's linked weak.
  target_link_libraries(nexus_platform_mac PUBLIC nexus_core nexus_features "-framework AppKit" "-framework ApplicationServices"
    "-framework CoreServices" "-framework ImageIO" "-framework UniformTypeIdentifiers" "-framework Carbon" "-framework Vision")
  target_link_options(nexus_platform_mac PUBLIC "SHELL:-weak_framework ScreenCaptureKit")
  nexus_warnings(nexus_platform_mac)

  # Nexus.icns from packaging/mac/nexus-1024.png, made with the build Mac's own sips and iconutil.
  set(NEXUS_ICNS ${CMAKE_CURRENT_BINARY_DIR}/Nexus.icns)
  add_custom_command(OUTPUT ${NEXUS_ICNS}
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac/make_icns.sh ${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac/nexus-1024.png ${NEXUS_ICNS}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac/nexus-1024.png ${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac/make_icns.sh
    VERBATIM)
  set_source_files_properties(${NEXUS_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

  add_executable(nexus MACOSX_BUNDLE src/app/main_mac.mm src/app/app.cpp src/app/features.cpp src/app/party.cpp ${NEXUS_ICNS})
  set_target_properties(nexus PROPERTIES OUTPUT_NAME Nexus MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac/Info.plist.in)
  target_compile_options(nexus PRIVATE ${objc_arc})
  target_include_directories(nexus PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(nexus PRIVATE nexus_shell nexus_platform_mac nexus_flags nexus_loadouts nexus_launch nexus_features)
  nexus_warnings(nexus)
endif()

# Builds made on GitHub know their repo and commit, so the copy of Nexus that shortcuts open can update itself from the
# repo's download page (app/features.cpp). Builds made anywhere else leave these empty and never update.
if(TARGET nexus)
  target_compile_definitions(nexus PRIVATE "NEXUS_REPO=\"$ENV{GITHUB_REPOSITORY}\"" "NEXUS_COMMIT=\"$ENV{GITHUB_SHA}\"")
  # The key lock: the Gumroad product whose license keys unlock Nexus, and the page that sells them (app/app.cpp).
  # Unset, Nexus asks for no key.
  target_compile_definitions(nexus PRIVATE "NEXUS_KEY_PRODUCT=\"$ENV{NEXUS_KEY_PRODUCT}\"" "NEXUS_KEY_SHOP=\"$ENV{NEXUS_KEY_SHOP}\"")
  # A secret made up for each build on GitHub (build.yml), never saved, that seals license.txt.
  target_compile_definitions(nexus PRIVATE "NEXUS_KEY_SEAL=\"$ENV{NEXUS_KEY_SEAL}\"")
endif()

enable_testing()
add_executable(nexus_tests tests/tests.cpp)
target_link_libraries(nexus_tests PRIVATE nexus_flags nexus_loadouts nexus_launch nexus_features nexus_lotus)
nexus_warnings(nexus_tests)
add_test(NAME nexus_tests COMMAND nexus_tests)
