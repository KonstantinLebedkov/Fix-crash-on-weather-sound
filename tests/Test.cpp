#include "AddressLibrary.h"
#include "Patch.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{
    using ThunderPatch::Byte;

    void Require(bool passed, const char* description)
    {
        if (!passed) {
            std::fprintf(stderr, "FAIL: %s\n", description);
            std::exit(1);
        }
    }

    void TestAddressLibrary(const std::filesystem::path& directory)
    {
        const auto current = AddressLibrary::PathFor(directory, 0x01070680);
        const auto prior = AddressLibrary::PathFor(directory, 0x01064920);
        const auto priorGog = AddressLibrary::PathFor(directory, 0x01064921);
        const auto se = AddressLibrary::PathFor(directory, 0x01050610);
        const auto nextLayout = AddressLibrary::PathFor(directory, 0x01070630);
        Require(current.filename() == L"versionlib-1-7-104-0.bin", "v5 database filename");
        Require(priorGog.filename() == L"versionlib-1-6-1170-0-1.bin", "GOG-specific database selected");
        Require(se.filename() == L"version-1-5-97-0.bin", "legacy database filename");
        Require(AddressLibrary::WeatherSoundFunction(current, 0x01070680) == 0x414180u, "v5 AE ID and RVA");
        Require(AddressLibrary::WeatherSoundFunction(prior, 0x01064920) == 0x40CE00u, "v2 AE ID and RVA");
        Require(AddressLibrary::WeatherSoundFunction(priorGog, 0x01064921).has_value(), "v2 GOG AE ID");
        Require(AddressLibrary::WeatherSoundFunction(se, 0x01050610).has_value(), "v1 SE ID");
        const auto rva = AddressLibrary::WeatherSoundFunction(nextLayout, 0x01070630);
        Require(rva == 0x414180u, "1.7.99 v5 database resolves independently");
        Require(!AddressLibrary::WeatherSoundFunction(current, 0x01064920), "wrong-runtime database ignored");
        Require(!AddressLibrary::WeatherSoundFunction(directory / L"missing.bin", 0x01070680),
                "missing database leaves protection inactive");
        std::printf("Address Library: v1, v2 and v5 resolved; 1.7.99 function +%X, 1.7.104 function +414180.\n", *rva);
    }

    void TestEngineImage(const wchar_t* path, const std::filesystem::path& directory)
    {
        auto file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Require(file != INVALID_HANDLE_VALUE, "open installed Skyrim executable read-only");
        auto mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
        Require(mapping != nullptr, "create read-only PE image mapping");
        auto* image = static_cast<Byte*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
        Require(image != nullptr, "map Skyrim executable");

        const auto library = AddressLibrary::PathFor(directory, 0x01070680);
        const auto function = AddressLibrary::WeatherSoundFunction(library, 0x01070680);
        Require(function.has_value(), "resolve the runtime function by Address Library ID");
        const auto code = ThunderPatch::FunctionCode(image, *function);
        Require(!code.empty() && code.size() < 4096, "search bounds come from the PE function table");
        Require(ThunderPatch::FunctionCode(image, *function + 1).empty(), "interior address rejected as a function ID");
        const auto site = ThunderPatch::FindSite(code);
        Require(site.divide == image + 0x4144EF, "unique patch starts at xor edx, edx");
        Require(site.divide + 2 == image + 0x4144F1, "displaced divide is the logged fault");
        Require(site.skip == image + 0x414725, "zero path uses the native next-sound branch");
        std::printf("Installed PE: one matching site at +%llX, next sound at +%llX.\n",
                    static_cast<unsigned long long>(site.divide - image),
                    static_cast<unsigned long long>(site.skip - image));

        auto* begin = image + 0x4144D8;
        auto* end = image + 0x414750;
        std::vector<Byte> fixture(begin, end);
        Require(ThunderPatch::FindSite(fixture).divide != nullptr, "relocated instructions still match");
        auto duplicate = fixture;
        duplicate.insert(duplicate.end(), fixture.begin(), fixture.end());
        Require(ThunderPatch::FindSite(duplicate).divide == nullptr, "ambiguous match is rejected");
        fixture[static_cast<std::size_t>(site.divide - begin)] = 0xE9;
        Require(ThunderPatch::FindSite(fixture).divide == nullptr, "already patched instruction is rejected");
        fixture[static_cast<std::size_t>(site.divide - begin)] = *site.divide;
        fixture[static_cast<std::size_t>(site.skip - begin)] = 0xCC;
        Require(ThunderPatch::FindSite(fixture).divide == nullptr, "unexpected skip continuation is rejected");

        UnmapViewOfFile(image);
        CloseHandle(mapping);
        CloseHandle(file);
    }

    void TestNativeBranches()
    {
        // Windows x64 makes ECX the dividend input, EDX a deliberately nonzero value and R8D the divisor.
        constexpr std::array<Byte, 18> unpatched{
            0x8B, 0xC1,                           // mov eax, ecx
            0x33, 0xD2, 0x41, 0xF7, 0xF0,         // xor edx, edx / div r8d
            0x85, 0xD2, 0x75, 0x01,               // test edx, edx / jnz skip
            0xC3,                                 // ret (quotient proves successful divide)
            0xB8, 0xFE, 0xFF, 0xFF, 0xFF, 0xC3    // skip: return 0xFFFFFFFE
        };
        constexpr auto skipResult = UINT32_C(0xFFFFFFFE);
        auto* code = static_cast<Byte*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        Require(code != nullptr, "allocate test code");
        std::memcpy(code, unpatched.data(), unpatched.size());
        DWORD originalProtection{};
        Require(VirtualProtect(code, 4096, PAGE_EXECUTE_READWRITE, &originalProtection) != 0,
                "allow execution of test code");
        Require(FlushInstructionCache(GetCurrentProcess(), code, unpatched.size()) != 0, "flush native fixture");

        using Evaluate = std::uint32_t (*)(std::uint32_t, std::uint32_t, std::uint32_t);
        const auto evaluate = reinterpret_cast<Evaluate>(code);
        Require(evaluate(30, 123, 5) == 6, "original nonzero divisor returns quotient");
        Require(evaluate(31, 123, 5) == skipResult, "original nonzero remainder skips sound");
        const ThunderPatch::Site site{code + 2, code + 12};
        Require(ThunderPatch::Install(site, code + 64) == nullptr, "install production trampoline");
        Require(evaluate(30, 123, 5) == 6, "guard preserves nonzero division and clears EDX as before");
        Require(evaluate(31, 123, 5) == skipResult, "guard preserves original nonzero remainder branch");
        Require(evaluate(31, 123, 0) == skipResult, "zero divisor skips sound");
        Require(evaluate(0, 123, 0) == skipResult, "zero divided by zero skips sound");
        Require(evaluate(0, 123, 17) == 0, "zero dividend with valid divisor follows normal branch");
        for (std::uint32_t divisor = 1; divisor <= 255u * 255u; ++divisor) {
            Require(evaluate(divisor * 17, UINT32_MAX, divisor) == 17, "nonzero product preserves exact division");
            Require(evaluate(divisor * 17 + 1, UINT32_MAX, divisor) == (divisor == 1 ? 18 : skipResult),
                    "nonzero product preserves remainder decision");
        }

        const Byte firstByte = *site.divide;
        Require(ThunderPatch::Install(site, code + 128) != nullptr, "repeat patch rejects changed instruction");
        Require(*site.divide == firstByte && evaluate(22, 123, 0) == skipResult, "first patch remains active");
        VirtualFree(code, 0, MEM_RELEASE);
        std::puts("Native branches: zero skips, nonzero preserves quotient and remainder, duplicate write rejected.");
    }
}

int wmain(int argc, wchar_t** argv)
{
    Require(argc == 3, "provide the SkyrimSE.exe path and Address Library directory");
    TestAddressLibrary(argv[2]);
    TestEngineImage(argv[1], argv[2]);
    TestNativeBranches();
}
