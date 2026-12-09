// NVIDIA driver settings through NVAPI's DRS calls, loaded from the driver's own nvapi64.dll at run time
// (nothing to link, and PCs without an NVIDIA card just get a message). nvapi.h gives the types only.
#include "platform/os.hpp"

#include "platform/win32/win32_util.hpp"

#include "nvapi.h"

#include <cwchar>

namespace nexus::platform {

namespace {

constexpr wchar_t roblox_exe[] = L"robloxplayerbeta.exe";
constexpr wchar_t nexus_profile[] = L"Roblox (Nexus)";

struct Nvapi {
    HMODULE dll = nullptr;
    decltype(&NvAPI_Initialize) initialize = nullptr;
    decltype(&NvAPI_Unload) unload = nullptr;
    decltype(&NvAPI_DRS_CreateSession) create_session = nullptr;
    decltype(&NvAPI_DRS_DestroySession) destroy_session = nullptr;
    decltype(&NvAPI_DRS_LoadSettings) load = nullptr;
    decltype(&NvAPI_DRS_SaveSettings) save = nullptr;
    decltype(&NvAPI_DRS_FindApplicationByName) find_app = nullptr;
    decltype(&NvAPI_DRS_CreateProfile) create_profile = nullptr;
    decltype(&NvAPI_DRS_CreateApplication) create_app = nullptr;
    decltype(&NvAPI_DRS_GetSetting) get = nullptr;
    decltype(&NvAPI_DRS_SetSetting) set = nullptr;
    decltype(&NvAPI_DRS_DeleteProfileSetting) remove = nullptr;
    NvDRSSessionHandle session = nullptr;

    ~Nvapi() {
        if (session) destroy_session(session);
        if (unload) unload();
        if (dll) FreeLibrary(dll);
    }
};

core::Error nv_error(NvAPI_Status s, const char* doing) {
    if (s == NVAPI_INVALID_USER_PRIVILEGE)
        return {"nvidia_admin", "Windows needs administrator rights to change driver settings. Close Nexus, right-click it and choose Run as administrator."};
    if (s == NVAPI_NVIDIA_DEVICE_NOT_FOUND) return {"nvidia_missing", "No NVIDIA graphics card was found."};
    return {"nvidia_failed", std::string("The NVIDIA driver couldn't ") + doing + " (NVAPI error " + std::to_string(int(s)) + ")."};
}

// Loads the driver's settings. The ids in the lookups below are NVAPI's published interface ids (nvapi_interface.h).
core::Result<void> open(Nvapi& nv) {
    nv.dll = LoadLibraryW(L"nvapi64.dll");
    if (!nv.dll) return core::Error{"nvidia_missing", "No NVIDIA driver on this PC, so there are no NVIDIA settings to change."};
    using Query = void*(__cdecl*)(unsigned int);
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(nv.dll, "nvapi_QueryInterface")));
    if (!query) return core::Error{"nvidia_missing", "This NVIDIA driver doesn't offer its settings to other apps."};
    const auto find = [&](auto& fn, unsigned id) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(query(id)); };
    find(nv.initialize, 0x0150e828);
    find(nv.unload, 0xd22bdd7e);
    find(nv.create_session, 0x0694d52e);
    find(nv.destroy_session, 0xdad9cff8);
    find(nv.load, 0x375dbd6b);
    find(nv.save, 0xfcbc7e14);
    find(nv.find_app, 0xeee566b2);
    find(nv.create_profile, 0xcc176068);
    find(nv.create_app, 0x4347a9de);
    find(nv.get, 0x73bf8338);
    find(nv.set, 0x577dd202);
    find(nv.remove, 0xe4a26362);
    if (!nv.initialize || !nv.unload || !nv.create_session || !nv.destroy_session || !nv.load || !nv.save || !nv.find_app ||
        !nv.create_profile || !nv.create_app || !nv.get || !nv.set || !nv.remove)
        return core::Error{"nvidia_missing", "This NVIDIA driver is missing parts Nexus needs. Updating it may help."};
    if (const auto s = nv.initialize(); s != NVAPI_OK) {
        nv.unload = nullptr;  // never initialised: nothing to unload
        return nv_error(s, "start");
    }
    if (const auto s = nv.create_session(&nv.session); s != NVAPI_OK) return nv_error(s, "open its settings");
    if (const auto s = nv.load(nv.session); s != NVAPI_OK) return nv_error(s, "read its settings");
    return {};
}

NvDRSProfileHandle roblox_profile(Nvapi& nv) {
    NVDRS_APPLICATION app{};
    app.version = NVDRS_APPLICATION_VER;
    NvU16 name[NVAPI_UNICODE_STRING_MAX] = {};
    std::wmemcpy(reinterpret_cast<wchar_t*>(name), roblox_exe, std::size(roblox_exe));
    NvDRSProfileHandle profile = nullptr;
    return nv.find_app(nv.session, name, &profile, &app) == NVAPI_OK ? profile : nullptr;
}

}  // namespace

core::Result<std::vector<std::optional<std::uint32_t>>> nvidia_read(const std::vector<std::uint32_t>& ids) {
    Nvapi nv;
    if (auto r = open(nv); !r) return r.error();
    std::vector<std::optional<std::uint32_t>> out(ids.size());
    const auto profile = roblox_profile(nv);
    for (std::size_t i = 0; profile && i < ids.size(); ++i) {
        NVDRS_SETTING s{};
        s.version = NVDRS_SETTING_VER;
        // Only values someone chose for Roblox count; the rest come from NVIDIA or the global profile.
        if (nv.get(nv.session, profile, ids[i], &s) == NVAPI_OK && s.settingLocation == NVDRS_CURRENT_PROFILE_LOCATION && !s.isCurrentPredefined &&
            s.settingType == NVDRS_DWORD_TYPE)
            out[i] = s.u32CurrentValue;
    }
    return out;
}

core::Result<void> nvidia_write(const std::vector<std::pair<std::uint32_t, std::optional<std::uint32_t>>>& changes) {
    Nvapi nv;
    if (auto r = open(nv); !r) return r.error();
    auto profile = roblox_profile(nv);
    if (!profile) {  // no Roblox profile in this driver yet: make one for RobloxPlayerBeta.exe
        NVDRS_PROFILE p{};
        p.version = NVDRS_PROFILE_VER;
        std::wmemcpy(reinterpret_cast<wchar_t*>(p.profileName), nexus_profile, std::size(nexus_profile));
        if (const auto s = nv.create_profile(nv.session, &p, &profile); s != NVAPI_OK) return nv_error(s, "make a profile for Roblox");
        NVDRS_APPLICATION app{};
        app.version = NVDRS_APPLICATION_VER;
        std::wmemcpy(reinterpret_cast<wchar_t*>(app.appName), roblox_exe, std::size(roblox_exe));
        if (const auto s = nv.create_app(nv.session, profile, &app); s != NVAPI_OK) return nv_error(s, "add Roblox to its profile");
    }
    for (const auto& [id, value] : changes) {
        NvAPI_Status s = NVAPI_OK;
        if (value) {
            NVDRS_SETTING setting{};
            setting.version = NVDRS_SETTING_VER;
            setting.settingId = id;
            setting.settingType = NVDRS_DWORD_TYPE;
            setting.u32CurrentValue = *value;
            s = nv.set(nv.session, profile, &setting);
        } else if (s = nv.remove(nv.session, profile, id); s == NVAPI_SETTING_NOT_FOUND) {
            s = NVAPI_OK;  // already the driver's default
        }
        if (s != NVAPI_OK) return nv_error(s, "change a setting");
    }
    if (const auto s = nv.save(nv.session); s != NVAPI_OK) return nv_error(s, "save its settings");
    return {};
}

}  // namespace nexus::platform
