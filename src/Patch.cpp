#include "Patch.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace ThunderPatch
{
    namespace
    {
        // Load the owning TESWeather, its thunder frequency, and the global thunder count.
        constexpr std::array<Byte, 15> frequencyAndCount{
            0x4C, 0x8B, 0x4B, 0x10, 0x45, 0x0F, 0xB6, 0x81, 0x6E, 0x06, 0, 0,
            0x0F, 0xB6, 0x0D
        };
        constexpr std::array<Byte, 4> multiply{0x44, 0x0F, 0xAF, 0xC1};
        constexpr std::array<Byte, 5> originalDivide{0x33, 0xD2, 0x41, 0xF7, 0xF0};
        constexpr std::array<Byte, 4> testAndSkip{0x85, 0xD2, 0x0F, 0x85};
        constexpr std::array<Byte, 7> playEntry{0x48, 0x8B, 0x47, 0x48, 0x4C, 0x3B, 0xC8};
        constexpr std::array<Byte, 12> nextSound{
            0x49, 0x8B, 0x46, 0x08, 0x4C, 0x8B, 0xF0, 0x48, 0x85, 0xC0, 0x0F, 0x85
        };

        constexpr auto multiplyOffset = frequencyAndCount.size() + sizeof(std::int32_t);
        constexpr auto divideOffset = multiplyOffset + multiply.size();
        constexpr auto testOffset = divideOffset + originalDivide.size();
        constexpr auto branchDisplacementOffset = testOffset + testAndSkip.size();
        constexpr auto playOffset = branchDisplacementOffset + sizeof(std::int32_t);

        const IMAGE_NT_HEADERS64* ImageHeaders(void* image)
        {
            if (!image) {
                return nullptr;
            }
            const auto* base = static_cast<const Byte*>(image);
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
                dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER))) {
                return nullptr;
            }
            const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            if (pe->Signature != IMAGE_NT_SIGNATURE ||
                pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
                pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) {
                return nullptr;
            }
            return pe;
        }

        bool PutRelative32(Byte* field, const Byte* instructionEnd, const Byte* destination)
        {
            const auto displacement = reinterpret_cast<std::intptr_t>(destination) -
                                      reinterpret_cast<std::intptr_t>(instructionEnd);
            if (displacement < std::numeric_limits<std::int32_t>::min() ||
                displacement > std::numeric_limits<std::int32_t>::max()) {
                return false;
            }
            const auto value = static_cast<std::int32_t>(displacement);
            std::memcpy(field, &value, sizeof(value));
            return true;
        }
    }

    std::span<Byte> FunctionCode(void* image, std::uint32_t rva)
    {
        const auto* pe = ImageHeaders(image);
        if (!pe || pe->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION) {
            return {};
        }
        auto* base = static_cast<Byte*>(image);
        const auto size = pe->OptionalHeader.SizeOfImage;
        const auto& directory = pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        if (!directory.VirtualAddress || directory.VirtualAddress >= size ||
            directory.Size > size - directory.VirtualAddress ||
            directory.Size % sizeof(RUNTIME_FUNCTION) != 0) {
            return {};
        }

        // The x64 unwind directory bounds the search to the ID's actual function.
        const auto* entries = reinterpret_cast<const RUNTIME_FUNCTION*>(base + directory.VirtualAddress);
        const auto* end = entries + directory.Size / sizeof(RUNTIME_FUNCTION);
        const auto* function = std::lower_bound(entries, end, rva, [](const RUNTIME_FUNCTION& entry, auto start) {
            return entry.BeginAddress < start;
        });
        if (function == end || function->BeginAddress != rva || function->EndAddress <= rva ||
            function->EndAddress > size) {
            return {};
        }

        const auto* sections = IMAGE_FIRST_SECTION(pe);
        for (std::size_t i = 0; i < pe->FileHeader.NumberOfSections; ++i) {
            const auto& section = sections[i];
            if ((section.Characteristics & IMAGE_SCN_MEM_EXECUTE) && rva >= section.VirtualAddress &&
                function->EndAddress - section.VirtualAddress <= section.Misc.VirtualSize) {
                return {base + rva, function->EndAddress - rva};
            }
        }
        return {};
    }

    Site FindSite(std::span<Byte> code)
    {
        Site found{};
        for (auto candidate = code.begin(); candidate != code.end(); ++candidate) {
            candidate = std::search(candidate, code.end(), frequencyAndCount.begin(), frequencyAndCount.end());
            if (static_cast<std::size_t>(code.end() - candidate) < playOffset + playEntry.size()) {
                break;
            }
            const auto start = static_cast<std::size_t>(candidate - code.begin());
            if (!std::ranges::equal(code.subspan(start + multiplyOffset, multiply.size()), multiply) ||
                !std::ranges::equal(code.subspan(start + divideOffset, originalDivide.size()), originalDivide) ||
                !std::ranges::equal(code.subspan(start + testOffset, testAndSkip.size()), testAndSkip) ||
                !std::ranges::equal(code.subspan(start + playOffset, playEntry.size()), playEntry)) {
                continue;
            }

            std::int32_t displacement{};
            std::memcpy(&displacement, code.data() + start + branchDisplacementOffset, sizeof(displacement));
            const auto skip = static_cast<std::int64_t>(start + playOffset) + displacement;
            if (skip < 0 || static_cast<std::uint64_t>(skip) + nextSound.size() > code.size() ||
                !std::ranges::equal(code.subspan(static_cast<std::size_t>(skip), nextSound.size()), nextSound)) {
                continue;
            }
            if (found.divide) {
                return {};
            }
            found = {code.data() + start + divideOffset, code.data() + skip};
        }
        return found;
    }

    const char* Install(Site site, Byte* trampoline)
    {
        if (!site.divide || !site.skip || !trampoline) {
            return "Could not obtain the patch site or SKSE branch pool.";
        }

        constexpr std::size_t skipBranchEnd = 9;
        std::array<Byte, trampolineSize> guard{
            0x45, 0x85, 0xC0,                        // test r8d, r8d
            0x0F, 0x84, 0, 0, 0, 0,                 // jz next sound
            originalDivide[0], originalDivide[1],    // xor edx, edx
            originalDivide[2], originalDivide[3], originalDivide[4], // div r8d
            0xE9, 0, 0, 0, 0                        // jmp original remainder check
        };
        std::array<Byte, originalDivide.size()> jump{0xE9, 0, 0, 0, 0};
        auto* resume = site.divide + originalDivide.size();
        if (!PutRelative32(guard.data() + skipBranchEnd - 4, trampoline + skipBranchEnd, site.skip) ||
            !PutRelative32(guard.data() + guard.size() - 4, trampoline + guard.size(), resume) ||
            !PutRelative32(jump.data() + 1, resume, trampoline)) {
            return "SKSE branch pool is out of rel32 range.";
        }
        std::memcpy(trampoline, guard.data(), guard.size());
        auto* process = GetCurrentProcess();
        if (!FlushInstructionCache(process, trampoline, guard.size())) {
            return "Could not flush the branch pool instruction cache.";
        }

        DWORD previousProtection{};
        if (!VirtualProtect(site.divide, jump.size(), PAGE_EXECUTE_READWRITE, &previousProtection)) {
            return "Could not make the engine instruction writable.";
        }
        const char* error = nullptr;
        // SKSE installs the guard at startup. Compare again before writing in case another plugin patched it.
        if (std::memcmp(site.divide, originalDivide.data(), originalDivide.size()) != 0) {
            error = "Engine instruction changed before installation.";
        } else {
            std::memcpy(site.divide, jump.data(), jump.size());
            if (!FlushInstructionCache(process, site.divide, jump.size())) {
                std::memcpy(site.divide, originalDivide.data(), originalDivide.size());
                FlushInstructionCache(process, site.divide, originalDivide.size());
                error = "Could not flush the engine instruction cache. Original instructions restored.";
            }
        }
        DWORD discarded{};
        if (!VirtualProtect(site.divide, jump.size(), previousProtection, &discarded)) {
            OutputDebugStringA("ThunderDivideByZero: failed to restore engine page protection.\n");
        }
        return error;
    }
}
