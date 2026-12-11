#include "AddressLibrary.h"

#include <array>
#include <fstream>
#include <limits>
#include <string>

namespace AddressLibrary
{
    namespace
    {
        constexpr std::uint32_t idSpecialEdition = 25688;
        constexpr std::uint32_t idAnniversaryEdition = 26235;
        constexpr std::uint32_t denseHeaderSize = 96;

        std::array<std::uint32_t, 4> Version(std::uint32_t packed)
        {
            // SKSE's low nibble is a platform discriminator, not a version component in the database.
            return {packed >> 24, (packed >> 16) & 0xFF, (packed >> 4) & 0xFFF, 0};
        }

        template <class T>
        T Read(std::ifstream& input)
        {
            T value{};
            input.read(reinterpret_cast<char*>(&value), sizeof(value));
            return value;
        }

        std::optional<std::uint64_t> Decode(std::ifstream& input, std::uint8_t type, std::uint64_t previous)
        {
            if (type == 0) {
                return Read<std::uint64_t>(input);
            }
            if (type == 6) {
                return Read<std::uint16_t>(input);
            }
            if (type == 7) {
                return Read<std::uint32_t>(input);
            }
            if (type > 7) {
                return std::nullopt;
            }

            std::uint64_t delta = 1;
            if (type != 1) {
                delta = type <= 3 ? Read<std::uint8_t>(input) : Read<std::uint16_t>(input);
            }
            if (type == 3 || type == 5) {
                return previous >= delta ? std::optional{previous - delta} : std::nullopt;
            }
            return previous <= std::numeric_limits<std::uint64_t>::max() - delta ?
                std::optional{previous + delta} : std::nullopt;
        }

        std::optional<std::uint32_t> LookupCompact(std::ifstream& input, std::uint32_t wanted)
        {
            const auto nameLength = Read<std::uint32_t>(input);
            input.seekg(nameLength, std::ios::cur);
            const auto pointerSize = Read<std::uint32_t>(input);
            const auto entries = Read<std::uint32_t>(input);
            if (pointerSize != sizeof(void*)) {
                return std::nullopt;
            }

            std::uint64_t previousID = 0;
            std::uint64_t previousRVA = 0;
            for (std::uint32_t i = 0; i < entries; ++i) {
                const auto type = Read<std::uint8_t>(input);
                const auto id = Decode(input, type & 0xF, previousID);
                const bool scaled = (type & 0x80) != 0;
                const auto units = scaled ? pointerSize : 1u;
                const auto rva = Decode(input, (type >> 4) & 7, previousRVA / units);
                if (!id || !rva || *rva > std::numeric_limits<std::uint32_t>::max() / units) {
                    return std::nullopt;
                }
                previousID = *id;
                previousRVA = *rva * units;
                if (*id == wanted) {
                    return previousRVA ? std::optional{static_cast<std::uint32_t>(previousRVA)} : std::nullopt;
                }
            }
            return std::nullopt;
        }

        std::optional<std::uint32_t> LookupDense(std::ifstream& input, std::uint32_t wanted)
        {
            input.seekg(64, std::ios::cur); // Fixed executable-name field.
            const auto pointerSize = Read<std::uint32_t>(input);
            const auto encoding = Read<std::uint32_t>(input);
            const auto entries = Read<std::uint32_t>(input);
            if (pointerSize != sizeof(void*) || encoding != 0 || wanted >= entries) {
                return std::nullopt;
            }
            input.seekg(0, std::ios::end);
            if (input.tellg() < std::streamoff(denseHeaderSize) + std::streamoff(entries) * 4) {
                return std::nullopt;
            }
            input.seekg(std::streamoff(denseHeaderSize) + std::streamoff(wanted) * 4);
            const auto rva = Read<std::uint32_t>(input);
            return rva ? std::optional{rva} : std::nullopt;
        }
    }

    std::filesystem::path PathFor(const std::filesystem::path& pluginDirectory, std::uint32_t runtime)
    {
        const auto version = Version(runtime);
        const auto prefix = version[1] >= 6 ? L"versionlib-" : L"version-";
        const auto stem = prefix + std::to_wstring(version[0]) + L"-" + std::to_wstring(version[1]) +
            L"-" + std::to_wstring(version[2]) + L"-0";
        if (const auto platform = runtime & 0xF) {
            const auto path = pluginDirectory / (stem + L"-" + std::to_wstring(platform) + L".bin");
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error)) {
                return path;
            }
        }
        return pluginDirectory / (stem + L".bin");
    }

    std::optional<std::uint32_t> WeatherSoundFunction(const std::filesystem::path& path, std::uint32_t runtime)
    {
        try {
            std::ifstream input(path, std::ios::binary);
            input.exceptions(std::ios::failbit | std::ios::badbit);
            const auto format = Read<std::uint32_t>(input);
            const auto expectedVersion = Version(runtime);
            if (Read<decltype(Version(runtime))>(input) != expectedVersion) {
                return std::nullopt;
            }

            const auto id = expectedVersion[1] >= 6 ? idAnniversaryEdition : idSpecialEdition;
            switch (format) {
            case 1:
            case 2:
                return LookupCompact(input, id);
            case 5:
                return LookupDense(input, id);
            default:
                return std::nullopt;
            }
        } catch (const std::ios_base::failure&) {
            return std::nullopt;
        }
    }
}
