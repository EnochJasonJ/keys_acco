#pragma once

#include "PluginLifecycle.h"
#include "engine/RenderPlan.h"
#include <atomic>
#include <cmath>

namespace keys::plugins
{
inline constexpr std::size_t maxTrackEffects = 4, maxProjectEffects = 16;
inline constexpr unsigned maxEffectLatency = 8192, maxEffectTailSeconds = 2;

class HostedEffect
{
public:
    HostedEffect(std::unique_ptr<PreparedPlugin> prepared, unsigned rate, unsigned frames)
        : lease(std::move(prepared)), sampleRate(rate), capacity(frames)
    {
        midi.ensureSize(4096);
    }

    juce::AudioPluginInstance& processor() const noexcept { return lease->processor(); }
    bool matches(unsigned rate, unsigned frames) const noexcept { return rate == sampleRate && frames == capacity; }

    // Called only while detached. JUCE's latency attribute is not atomic.
    bool readTiming(unsigned& latency, unsigned& tail)
    {
        const auto layout = processor().getBusesLayout();
        const auto stereo = juce::AudioChannelSet::stereo();
        if (layout.getMainInputChannelSet() != stereo || layout.getMainOutputChannelSet() != stereo
            || processor().getTotalNumInputChannels() != 2 || processor().getTotalNumOutputChannels() != 2
            || processor().acceptsMidi() || processor().producesMidi())
            return false;
        const auto samples = processor().getLatencySamples();
        const auto seconds = processor().getTailLengthSeconds();
        if (samples < 0 || static_cast<unsigned>(samples) > maxEffectLatency || !std::isfinite(seconds)
            || seconds < 0.0 || seconds > maxEffectTailSeconds)
            return false;
        latency = static_cast<unsigned>(samples);
        tail = static_cast<unsigned>(std::ceil(seconds * sampleRate));
        return true;
    }

    bool process(float* left, float* right, unsigned frames) noexcept
    {
        if (frames == 0 || frames > capacity || playbackFailed())
            return false;
        float* buffer[] {left, right};
        juce::AudioBuffer<float> view(buffer, 2, static_cast<int>(frames));
        midi.clear();
        try
        {
            processor().processBlock(view, midi);
            const auto finite = [frames](const float* channel) {
                return std::all_of(channel, channel + frames, [](float sample) { return std::isfinite(sample); });
            };
            failed.store(!midi.isEmpty() || !finite(left) || !finite(right), std::memory_order_relaxed);
        }
        catch (...) { failed.store(true, std::memory_order_relaxed); }
        return !playbackFailed();
    }

    void resetAfterDetach() noexcept
    {
        try { processor().reset(); }
        catch (...) { failed.store(true, std::memory_order_relaxed); }
    }

    bool playbackFailed() const noexcept { return failed.load(std::memory_order_relaxed); }

private:
    std::unique_ptr<PreparedPlugin> lease;
    const unsigned sampleRate, capacity;
    juce::MidiBuffer midi;
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::atomic<bool> failed {false};
};

class EffectChain final : public engine::TrackInsertProcessor
{
public:
    bool append(HostedEffect& effect)
    {
        unsigned slotLatency = 0, slotTail = 0;
        if (count == slots.size() || std::ranges::find(effects(), &effect) != effects().end()
            || !effect.readTiming(slotLatency, slotTail)
            || latency > maxEffectLatency - slotLatency)
            return false;
        latency += slotLatency;
        tail += slotTail;
        slots[count++] = &effect;
        return true;
    }

    bool empty() const noexcept { return count == 0; }
    unsigned latencySamples() const noexcept { return latency; }
    unsigned tailSamples() const noexcept { return tail; }
    std::span<HostedEffect* const> effects() const noexcept { return std::span(slots).first(count); }

    bool process(float* left, float* right, unsigned frames) noexcept override
    {
        for (std::size_t i = 0; i < count; ++i)
            if (!slots[i]->process(left, right, frames))
                return false;
        return true;
    }

    void resetAfterDetach() noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
            slots[i]->resetAfterDetach();
    }

private:
    std::array<HostedEffect*, maxTrackEffects> slots{};
    std::size_t count = 0;
    unsigned latency = 0, tail = 0;
};
}
