#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace ThunderPatch
{
    static_assert(sizeof(void*) == 8, "Build for x64.");

    using Byte = std::uint8_t;
    constexpr std::size_t trampolineSize = 19;

    struct Site
    {
        Byte* divide;
        Byte* skip;
    };

    std::span<Byte> FunctionCode(void* image, std::uint32_t rva);
    Site FindSite(std::span<Byte> code);
    const char* Install(Site site, Byte* trampoline);
}
