#pragma once

#include "diagnostics/MidiEditTiming.h"

#include "Arranger.h"
#include "editing/MidiRevisionPlayer.h"
#if KEYS_PLUGIN_HOSTING
#include "plugins/HostedEffect.h"
#include "plugins/HostedInstrument.h"
#endif

namespace keys
{
class CompositionPreview final : public juce::AudioIODeviceCallback
{
public:
    CompositionPreview(LiveControls& arranger, project::TrackId track, project::InstanceId instance,
                       unsigned rate, unsigned bpm, std::uint32_t ticks, bool loop)
        : legacy(arranger), engine(rate), player(track, instance, rate, bpm), trackId(track), sampleRate(rate),
          ticksPerMinute(bpm * 960ull), length(ticks), looping(loop)
    {
    }

#if KEYS_PLUGIN_HOSTING
    void useHostedInstrument(plugins::HostedInstrument& instrument, float gain) noexcept
    {
        hosted = &instrument;
        hostedGain = gain;
    }
    void useEffects(plugins::EffectChain chain, unsigned maximumFrames)
    {
        if (chain.empty())
            return;
        effects = std::move(chain);
        effectCapacity = maximumFrames;
        effectScratch.resize(2 * engine::maxFrames);
        drainRemaining = effects.latencySamples() + effects.tailSamples();
    }

    ~CompositionPreview() override { effects.resetAfterDetach(); }
    bool effectFailed() const noexcept { return failedEffect.load(std::memory_order_relaxed); }
#endif

    bool prepare(const project::ProjectDocument& document, project::InstanceId instance,
                 project::Instrument instrument, juce::String& error)
    {
#if KEYS_PLUGIN_HOSTING
        if (hosted)
        {
            auto notes = editing::PreparedMidiClip::prepare(document, instance);
            return player.publish(notes);
        }
#endif
        project::ProjectDocument render;
        render.master = project::BusId{1};
        project::Bus bus;
        bus.id = render.master;
        bus.name = "Preview";
        render.buses.push_back(bus);
        const auto* clip = document.clips.find(instance);
        if (!clip)
            return false;
        project::Track track;
        track.id = trackId;
        track.instrument = instrument == project::Instrument::drums ? instrument : project::Instrument::bass;
        track.output = render.master;
        render.tracks.push_back(track);
        engine::PrepareOptions options;
        options.sampleRate = sampleRate;
        auto plan = [&]
        {
            const editing::EditTimer timing(editing::EditStage::plan);
            return engine::RenderPlan::prepare(render, options);
        }();
        auto notes = editing::PreparedMidiClip::prepare(document, instance);
        if (!plan.plan || !notes)
        {
            error = plan.error.isNotEmpty() ? plan.error : "Could not prepare clip preview";
            return false;
        }
        return engine.publish(plan.plan) == engine::PublishResult::accepted && player.publish(notes);
    }

    bool update(const project::ProjectDocument& document, project::InstanceId instance)
    {
        reclaim();
        auto notes = editing::PreparedMidiClip::prepare(document, instance);
        return player.publish(notes);
    }

    void reclaim()
    {
        while (player.collectRetired()) {}
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        elapsed = 0;
        tick.store(0, std::memory_order_relaxed);
#if KEYS_PLUGIN_HOSTING
        if (!effects.empty())
        {
            const auto valid = !effectsStarted && device
                && static_cast<unsigned>(std::lround(device->getCurrentSampleRate())) == sampleRate
                && static_cast<unsigned>(device->getCurrentBufferSizeSamples()) == effectCapacity;
            effectsStarted = true;
            if (!valid)
            {
                running.store(false, std::memory_order_release);
                return;
            }
        }
        if (hosted)
        {
            const auto deviceRate = device ? static_cast<unsigned>(std::lround(device->getCurrentSampleRate())) : 0;
            const bool valid = !hostedStarted && device && deviceRate == sampleRate
                && hosted->matches(deviceRate, static_cast<unsigned>(device->getCurrentBufferSizeSamples()));
            hostedStarted = true;
            running.store(valid && player.start(), std::memory_order_release);
            return;
        }
#endif
        const bool started = device && std::lround(device->getCurrentSampleRate()) == sampleRate
            && player.start() && engine.post({engine::EventKind::resume}) == engine::PostResult::accepted;
        running.store(started, std::memory_order_release);
    }

    void audioDeviceStopped() override
    {
        running.store(false, std::memory_order_release);
        player.stop();
#if KEYS_PLUGIN_HOSTING
        if (hosted)
            return;
#endif
        engine.requestStop();
        engine.process({nullptr, nullptr, 0}, {});
    }

    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs,
                                          int channels, int frames, const juce::AudioIODeviceCallbackContext&) override
    {
        if (legacy.isPlaying() || legacy.recording.load(std::memory_order_relaxed) != 0)
            audioDeviceStopped();
        if (!running.load(std::memory_order_relaxed))
        {
            for (int i = 0; i < channels; ++i)
                if (outputs[i])
                    std::fill_n(outputs[i], frames, 0.0f);
            return;
        }

        for (int i = 2; i < channels; ++i)
            if (outputs[i])
                std::fill_n(outputs[i], frames, 0.0f);
        // The plan owns fixed-capacity bus buffers. Split larger device blocks
        // without reallocating; the player advances across the same frame sequence.
        for (int at = 0; at < frames;)
        {
            auto capacity = static_cast<int>(engine::maxFrames);
#if KEYS_PLUGIN_HOSTING
            if (hosted)
                capacity = static_cast<int>(hosted->maximumFrames());
            if (!effects.empty())
                capacity = std::min(capacity, static_cast<int>(effectCapacity));
#endif
            auto size = std::min(frames - at, capacity);
            const auto output = [&](int channel) -> float*
            {
                return channels > channel && outputs[channel] ? outputs[channel] + at : nullptr;
            };
#if KEYS_PLUGIN_HOSTING
            if (!effects.empty())
            {
                auto* left = effectScratch.data();
                auto* right = left + engine::maxFrames;
                const bool tailOnly = !player.playing();
                if (tailOnly)
                {
                    size = std::min(size, static_cast<int>(drainRemaining));
                    if (size == 0)
                    {
                        for (int channel = 0; channel < std::min(channels, 2); ++channel)
                            if (auto* out = output(channel))
                                std::fill_n(out, frames - at, 0.0f);
                        break;
                    }
                    std::fill_n(left, size, 0.0f);
                    std::fill_n(right, size, 0.0f);
                    drainRemaining -= static_cast<unsigned>(size);
                }
                else
                {
                    player.render(static_cast<unsigned>(size), block);
                    if (hosted)
                    {
                        if (!hosted->render(left, right, size, block, 1.0f))
                        {
                            for (int channel = 0; channel < std::min(channels, 2); ++channel)
                                if (auto* out = output(channel))
                                    std::fill_n(out, frames - at, 0.0f);
                            running.store(false, std::memory_order_release);
                            return;
                        }
                    }
                    else
                        engine.process({left, right, static_cast<unsigned>(size)}, block.events());
                }
                if (!effects.process(left, right, static_cast<unsigned>(size)))
                {
                    failedEffect.store(true, std::memory_order_relaxed);
                    for (int channel = 0; channel < std::min(channels, 2); ++channel)
                        if (auto* out = output(channel))
                            std::fill_n(out, frames - at, 0.0f);
                    running.store(false, std::memory_order_release);
                    return;
                }
                const auto gain = hosted ? hostedGain : 1.0f;
                for (int channel = 0; channel < std::min(channels, 2); ++channel)
                    if (auto* out = output(channel))
                    {
                        const auto* in = channel == 0 ? left : right;
                        for (int frame = 0; frame < size; ++frame)
                            out[frame] = gain * in[frame];
                    }
                at += size;
                continue;
            }
#endif
            player.render(static_cast<unsigned>(size), block);
#if KEYS_PLUGIN_HOSTING
            if (hosted)
            {
                if (!hosted->render(output(0), output(1), size, block, hostedGain))
                {
                    for (int channel = 0; channel < std::min(channels, 2); ++channel)
                        if (auto* out = output(channel))
                            std::fill_n(out, frames - at, 0.0f);
                    running.store(false, std::memory_order_release);
                    return;
                }
            }
            else
#endif
                engine.process({output(0), output(1), static_cast<unsigned>(size)}, block.events());
            at += size;
        }
        elapsed += static_cast<unsigned>(frames);
        const auto position = elapsed * ticksPerMinute / (60ull * sampleRate);
        tick.store(static_cast<unsigned>(looping ? position % length : std::min(position, std::uint64_t{length})),
                   std::memory_order_relaxed);
        if (!player.playing()
#if KEYS_PLUGIN_HOSTING
            && drainRemaining == 0
#endif
        )
            running.store(false, std::memory_order_release);
    }

    bool playing() const noexcept { return running.load(std::memory_order_acquire); }
    unsigned position() const noexcept { return tick.load(std::memory_order_relaxed); }

private:
#if KEYS_PLUGIN_HOSTING
    plugins::HostedInstrument* hosted = nullptr;
    plugins::EffectChain effects;
    std::vector<float> effectScratch;
    unsigned drainRemaining = 0, effectCapacity = 0;
    std::atomic<bool> failedEffect {false};
    bool effectsStarted = false;
    float hostedGain = 1.0f;
    bool hostedStarted = false;
#endif
    LiveControls& legacy;
    engine::AudioEngine engine;
    editing::MidiRevisionPlayer player;
    const project::TrackId trackId;
    const unsigned sampleRate;
    const std::uint64_t ticksPerMinute;
    const std::uint32_t length;
    const bool looping;
    editing::MidiBlock block;
    std::uint64_t elapsed = 0;
    std::atomic<unsigned> tick {0};
    std::atomic<bool> running {false};
};
}
