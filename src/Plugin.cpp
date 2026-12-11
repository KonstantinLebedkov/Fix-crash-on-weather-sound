#include "AddressLibrary.h"
#include "Patch.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <ShlObj.h>

#include <cstdio>
#include <exception>
#include <iterator>

using UInt32 = std::uint32_t;
using UInt64 = std::uint64_t;
#include <PluginAPI.h>

namespace
{
    constexpr auto pluginName = "ThunderDivideByZero";
    constexpr UInt32 pluginVersion = 0x010100;
    // The exported SKSE ABI defines this flag for plugins that understand format 5.
    constexpr UInt32 addressLibraryV5 = 1 << 1;
    constexpr wchar_t logSuffix[] = L"\\My Games\\Skyrim Special Edition\\SKSE\\ThunderDivideByZero.log";

    void Log(const char* message)
    {
        OutputDebugStringA(message);
        PWSTR documents{};
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents))) {
            CoTaskMemFree(documents);
            return;
        }
        wchar_t path[32768];
        const auto pathLength = swprintf_s(path, std::size(path), L"%ls%ls", documents, logSuffix);
        CoTaskMemFree(documents);
        FILE* file{};
        if (pathLength > 0 && _wfopen_s(&file, path, L"w") == 0) {
            std::fprintf(file, "Thunder Divide by Zero 1.1.0\n%s\n", message);
            std::fclose(file);
        }
    }

    bool Install(const SKSEInterface& skse)
    {
        const auto* pool = static_cast<const SKSETrampolineInterface*>(skse.QueryInterface(kInterface_Trampoline));
        if (!pool || pool->interfaceVersion < SKSETrampolineInterface::kInterfaceVersion ||
            !pool->AllocateFromBranchPool) {
            Log("SKSE trampoline interface unavailable. Patch inactive.");
            return false;
        }

        auto* image = GetModuleHandleW(nullptr);
        wchar_t executable[32768];
        const auto length = GetModuleFileNameW(image, executable, static_cast<DWORD>(std::size(executable)));
        if (length == 0 || length == std::size(executable)) {
            Log("Could not locate the Skyrim executable. Patch inactive.");
            return false;
        }
        const auto directory = std::filesystem::path(executable).parent_path() / L"Data/SKSE/Plugins";
        const auto library = AddressLibrary::PathFor(directory, skse.runtimeVersion);
        const auto functionRVA = AddressLibrary::WeatherSoundFunction(library, skse.runtimeVersion);
        if (!functionRVA) {
            Log("Address Library could not resolve the Sky weather-sound function. Patch inactive.");
            return false;
        }

        const auto site = ThunderPatch::FindSite(ThunderPatch::FunctionCode(image, *functionRVA));
        if (!site.divide) {
            Log("Could not verify the thunder calculation in the Address Library function. Patch inactive.");
            return false;
        }
        auto* trampoline = static_cast<ThunderPatch::Byte*>(
            pool->AllocateFromBranchPool(skse.GetPluginHandle(), ThunderPatch::trampolineSize));
        if (const auto* error = ThunderPatch::Install(site, trampoline)) {
            Log(error);
            return false;
        }

        char message[200];
        const auto patchRVA = static_cast<unsigned>(site.divide - reinterpret_cast<ThunderPatch::Byte*>(image));
        std::snprintf(message, sizeof(message),
                      "Installed zero-divisor guard for Sky weather sounds. Address Library function +%X, patch +%X.",
                      *functionRVA, patchRVA);
        Log(message);
        return true;
    }
}

extern "C" __declspec(dllexport) SKSEPluginVersionData SKSEPlugin_Version{
    .dataVersion = SKSEPluginVersionData::kVersion,
    .pluginVersion = pluginVersion,
    .name = "ThunderDivideByZero",
    .versionIndependenceEx = SKSEPluginVersionData::kVersionIndependentEx_NoStructUse | addressLibraryV5,
    .versionIndependence = SKSEPluginVersionData::kVersionIndependent_AddressLibraryPostAE
};

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info)
{
    if (!skse || skse->isEditor || !info) {
        return false;
    }
    *info = {PluginInfo::kInfoVersion, pluginName, pluginVersion};
    return true;
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface* skse)
{
    if (!skse || skse->isEditor || !skse->QueryInterface || !skse->GetPluginHandle) {
        return false;
    }
    try {
        return Install(*skse);
    } catch (const std::exception&) {
        Log("Could not initialize the thunder patch. Patch inactive.");
        return false;
    }
}
