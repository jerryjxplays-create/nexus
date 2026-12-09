#pragma once

// The ClientHost for the OS being built, so the app names one type on both.
#ifdef _WIN32
#include "platform/win32/client_host_win32.hpp"
namespace nexus::platform {
using NativeClientHost = Win32ClientHost;
}
#else
#include "platform/mac/client_host_mac.hpp"
namespace nexus::platform {
using NativeClientHost = MacClientHost;
}
#endif
