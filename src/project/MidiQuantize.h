#pragma once

#include <cstdint>
#include <limits>

namespace keys::project
{
// grid is positive and the percentages have been validated by the edit service.
// The caller clamps the result to the editable start range after snapping.
constexpr std::int64_t quantizeMidiTick(std::uint32_t value, std::uint32_t grid,
                                       unsigned strength, unsigned swing) noexcept
{
    const auto tick = static_cast<std::int64_t>(value);
    const auto step = static_cast<std::int64_t>(grid);
    auto nearest = ((tick + step / 2) / step) * step;
    if (swing != 0)
    {
        // SoundCraft 0.21.0, bebeea7bf9a167f884734209b27eb93403320be3,
        // crates/midi/src/ops.rs is the reference for delaying odd grid lines.
        const auto delay = (step * swing + 150) / 300;
        const auto origin = tick / step;
        auto bestDistance = std::numeric_limits<std::int64_t>::max();
        for (auto index = origin - 1; index <= origin + 1; ++index)
        {
            const auto line = index * step + (index % 2 != 0 ? delay : 0);
            const auto distance = line < tick ? tick - line : line - tick;
            if (distance <= bestDistance)
            {
                // Visit in ascending order so equal distances choose the later line.
                bestDistance = distance;
                nearest = line;
            }
        }
    }

    const auto delta = (nearest - tick) * strength;
    return tick + (delta + (delta < 0 ? -50 : 50)) / 100;
}
}
