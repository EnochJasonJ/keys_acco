#pragma once

#include "Arranger.h"
#include "AudioEngine.h"

namespace keys::engine
{
// Optional prepared consumer. The device owner calls it instead of the direct
// arranger callback, never in addition to it. Prepare/retire while detached.
class LegacyArrangerMixer
{
public:
    static std::unique_ptr<LegacyArrangerMixer> prepare(unsigned rate, unsigned hardwareFrames)
    {
        if (rate < 8000 || rate > 384000 || hardwareFrames == 0 || hardwareFrames > 65536)
            return {};
        auto mixer = std::unique_ptr<LegacyArrangerMixer>(new LegacyArrangerMixer(rate, hardwareFrames));
        project::ProjectDocument document;
        document.master = project::BusId{1};
        document.buses.push_back({document.master, "Master", {}, 2, {}, {}});
        for (unsigned lane = 0; lane < 2; ++lane)
        {
            project::Track track;
            track.id = project::TrackId{lane + 1};
            track.name = lane == 0 ? "Drums" : "Bass";
            track.kind = project::TrackKind::audio;
            track.output = document.master;
            // Dual-mono inputs on a stereo route preserve the legacy unity gain.
            track.audioInput = static_cast<int>(lane * 2 + 1);
            track.audioChannels = 2;
            track.monitoring = project::MonitorMode::on;
            document.tracks.push_back(track);
        }
        PrepareOptions options;
        options.sampleRate = rate;
        options.blockCapacity = mixer->mixCapacity;
        options.inputChannels = 4;
        auto plan = RenderPlan::prepare(document, options);
        if (!plan.plan || mixer->engine.publish(plan.plan) != PublishResult::accepted
            || mixer->engine.post({EventKind::resume}) != PostResult::accepted
            || mixer->engine.process({nullptr, nullptr, 0}) != ProcessResult::ok)
            return {};
        return mixer;
    }

    // Keep clock and command sampling on the original hardware block. Chunk
    // only the mixer. False reports a capacity fallback to legacy direct sum.
    bool render(Arranger& arranger, float* const* outputs, int channels, int frames,
                const juce::AudioIODeviceCallbackContext& context,
                Arranger::ClockTrace* trace = nullptr) noexcept
    {
        if (frames <= 0 || std::size_t(frames) > drums.size())
        {
            arranger.renderLegacyBlock(outputs, channels, frames, context, trace);
            return false;
        }
        Arranger::Stems stems{drums, bass, cue};
        arranger.renderLegacyBlock(nullptr, 0, frames, context, trace, &stems);
        for (int at = 0; at < frames;)
        {
            const auto count = std::min(mixCapacity, static_cast<unsigned>(frames - at));
            const float* inputs[] {drums.data() + at, drums.data() + at, bass.data() + at, bass.data() + at};
            engine.process({left.data(), right.data(), count, inputs});
            for (int channel = 0; channel < channels; ++channel)
                if (auto* output = outputs[channel])
                {
                    const auto* signal = channel == 1 ? right.data() : left.data();
                    for (unsigned i = 0; i < count; ++i)
                        output[at + i] = signal[i] + cue[at + i];
                }
            at += static_cast<int>(count);
        }
        return true;
    }

private:
    LegacyArrangerMixer(unsigned rate, unsigned frames)
        : engine(rate), mixCapacity(std::min(frames, static_cast<unsigned>(maxFrames))),
          drums(frames), bass(frames), cue(frames), left(mixCapacity), right(mixCapacity) {}

    AudioEngine engine;
    const unsigned mixCapacity;
    std::vector<float> drums, bass, cue, left, right;
};
}
