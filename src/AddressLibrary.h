#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

namespace AddressLibrary
{
    std::filesystem::path PathFor(const std::filesystem::path& pluginDirectory, std::uint32_t runtime);
    std::optional<std::uint32_t> WeatherSoundFunction(const std::filesystem::path& path, std::uint32_t runtime);
}
