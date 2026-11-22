#pragma once

#include <cstdint>
#include <stdexcept>

namespace keys::session
{
class MusicalClock
{
public:
    static constexpr std::uint64_t ticksPerBeat = 960;
    static constexpr std::uint64_t ticksPerBar = 4 * ticksPerBeat;

    struct Position
    {
        std::uint64_t sample;
        std::uint64_t tick;
        std::uint64_t bar() const noexcept { return tick / ticksPerBar; }
    };

    MusicalClock(std::uint32_t sampleRate, std::uint32_t bpm)
        : samplesPerMinute(60ull * sampleRate), tempo(bpm)
    {
        if (sampleRate < 8000 || sampleRate > 384000 || bpm < 40 || bpm > 240)
            throw std::invalid_argument("Unsupported scheduler sample rate or tempo");
    }

    Position position() const noexcept
    {
        const auto ticksPerMinute = tempo * ticksPerBeat;
        const auto tick = sample / samplesPerMinute * ticksPerMinute
                        + sample % samplesPerMinute * ticksPerMinute / samplesPerMinute;
        return { sample, tick };
    }

    // Round up to the first sample at or after the exact musical boundary.
    std::uint64_t sampleAtBar(std::uint64_t bar) const noexcept
    {
        const auto barNumerator = samplesPerMinute * 4;
        return bar / tempo * barNumerator + (bar % tempo * barNumerator + tempo - 1) / tempo;
    }

    std::uint64_t nextLaunchBar() const noexcept
    {
        const auto bar = position().bar();
        return sample == sampleAtBar(bar) ? bar : bar + 1;
    }

    void reset() noexcept { sample = 0; }
    void advance(std::uint32_t frames) noexcept { sample += frames; }

private:
    std::uint64_t samplesPerMinute;
    std::uint32_t tempo;
    std::uint64_t sample = 0;
};
}
