cmake_minimum_required(VERSION 3.24)
project(nexus LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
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

# Features the app drives directly (no kernel module): macros, the Roblox account, mods, profiles, Roblox's settings.
add_library(nexus_features
  src/modules/macros/macro.cpp src/modules/macros/library.cpp src/modules/account/roblox_api.cpp
  src/modules/tweaks/basic_settings.cpp src/modules/tweaks/tweaks.cpp)
target_link_libraries(nexus_features PUBLIC nexus_core)

foreach(t nexus_core nexus_flags nexus_loadouts nexus_launch nexus_features)
  nexus_warnings(${t})
endforeach()

if(WIN32)
  enable_language(RC)

  add_library(nexus_platform_win32
    src/platform/win32/client_host_win32.cpp src/platform/win32/os_win32.cpp
    src/platform/win32/input_win32.cpp src/platform/win32/nvidia_win32.cpp)
  # NVIDIA's NVAPI headers (MIT); the driver's nvapi64.dll is loaded at run time, so nothing is linked.
  target_include_directories(nexus_platform_win32 PRIVATE third_party/nvapi)
  target_link_libraries(nexus_platform_win32 PUBLIC nexus_core winhttp advapi32 ole32 shell32 uuid windowscodecs winmm)
  nexus_warnings(nexus_platform_win32)

  # Dear ImGui 1.91.9 (MIT), vendored as upstream intends: just its source files.
  set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
  add_library(imgui
    ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)
  target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
  target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
  target_link_libraries(imgui PUBLIC d3d11 dxgi d3dcompiler dwmapi)

  # The shell: component kit and screens. Only the kit includes ImGui.
  add_library(nexus_shell src/shell/ui/kit.cpp src/shell/screens/home.cpp src/shell/screens/settings.cpp src/shell/screens/launch.cpp)
  target_link_libraries(nexus_shell PUBLIC nexus_core imgui)
  nexus_warnings(nexus_shell)

  add_executable(nexus WIN32 src/app/main.cpp src/app/app.cpp src/app/features.cpp packaging/windows/nexus.rc)
  target_include_directories(nexus PRIVATE packaging/windows ${CMAKE_CURRENT_BINARY_DIR}/generated)
  target_link_libraries(nexus PRIVATE nexus_shell nexus_platform_win32 nexus_flags nexus_loadouts nexus_launch nexus_features)
  nexus_warnings(nexus)
endif()

enable_testing()
add_executable(nexus_tests tests/tests.cpp)
target_link_libraries(nexus_tests PRIVATE nexus_flags nexus_loadouts nexus_launch nexus_features)
nexus_warnings(nexus_tests)
add_test(NAME nexus_tests COMMAND nexus_tests)
