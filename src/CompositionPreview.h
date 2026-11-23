#pragma once

#include "Arranger.h"
#include "editing/MidiRevisionPlayer.h"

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

    bool prepare(const project::ProjectDocument& document, project::InstanceId instance,
                 project::Instrument instrument, juce::String& error)
    {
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
        auto plan = engine::RenderPlan::prepare(render, options);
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
        const bool started = device && std::lround(device->getCurrentSampleRate()) == sampleRate
            && player.start() && engine.post({engine::EventKind::resume}) == engine::PostResult::accepted;
        running.store(started, std::memory_order_release);
    }

    void audioDeviceStopped() override
    {
        running.store(false, std::memory_order_release);
        player.stop();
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
            const auto size = std::min(frames - at, static_cast<int>(engine::maxFrames));
            const auto output = [&](int channel) -> float*
            {
                return channels > channel && outputs[channel] ? outputs[channel] + at : nullptr;
            };
            player.render(static_cast<unsigned>(size), block);
            engine.process({output(0), output(1), static_cast<unsigned>(size)}, block.events());
            at += size;
        }
        elapsed += static_cast<unsigned>(frames);
        const auto position = elapsed * ticksPerMinute / (60ull * sampleRate);
        tick.store(static_cast<unsigned>(looping ? position % length : std::min(position, std::uint64_t{length})),
                   std::memory_order_relaxed);
        if (!player.playing())
            running.store(false, std::memory_order_release);
    }

    bool playing() const noexcept { return running.load(std::memory_order_acquire); }
    unsigned position() const noexcept { return tick.load(std::memory_order_relaxed); }

private:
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
