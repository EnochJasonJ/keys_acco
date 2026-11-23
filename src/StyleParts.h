#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

enum class PartId : std::uint32_t {};
enum class PartInstrument { drums, bass, hosted };

struct StylePartMixer
{
    double gain = 1, pan = 0;
    bool mute = false, solo = false;
    bool operator==(const StylePartMixer&) const = default;
};

struct StylePartNote
{
    std::uint32_t id, tick, length;
    int channel, pitch, velocity;
    bool operator==(const StylePartNote&) const = default;
};

struct StylePartEvent
{
    std::uint32_t id, tick;
    int status, data1, data2;
    bool operator==(const StylePartEvent&) const = default;
};

struct StylePart
{
    PartId id {};
    std::string name;
    PartInstrument instrument = PartInstrument::bass;
    std::string format, identifier, vendor, version, pluginName;
    PartId state {};
    bool bypass = false, repeat = false, chordFollow = false;
    int sourceRoot = 0;
    std::uint32_t length = 0;
    StylePartMixer mixer;
    std::vector<StylePartNote> notes;
    std::vector<StylePartEvent> events;
    bool operator==(const StylePart&) const = default;
};

struct StylePartState
{
    PartId id; // State belongs to exactly one part with the same ID.
    std::vector<std::uint8_t> bytes;
    bool operator==(const StylePartState&) const = default;
};

template <std::size_t Sections, std::size_t Lanes>
struct StyleParts
{
    static constexpr std::uint32_t reserved = Sections * Lanes;
    std::uint32_t highWater = reserved;
    std::array<std::vector<StylePart>, Sections> sections;
    std::array<std::array<std::optional<StylePartMixer>, Lanes>, Sections> legacyMix;
    std::vector<StylePartState> states;

    static constexpr PartId legacyId(unsigned section, unsigned lane) noexcept
    {
        return PartId{static_cast<std::uint32_t>(section * Lanes + lane + 1)};
    }

    bool enhanced() const
    {
        if (highWater != reserved || !states.empty())
            return true;
        for (std::size_t section = 0; section < Sections; ++section)
        {
            if (!sections[section].empty())
                return true;
            for (const auto& mixer : legacyMix[section])
                if (mixer)
                    return true;
        }
        return false;
    }

    bool operator==(const StyleParts&) const = default;
};
