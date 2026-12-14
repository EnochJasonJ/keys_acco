#pragma once

#include "project/ProjectDocument.h"
#include <span>

namespace keys::engine
{
constexpr std::size_t maxTracks = 32, maxBuses = 16, maxFrames = 1024;

using MidiPort = std::uint32_t;

struct PortBinding
{
    juce::String name;
    MidiPort id; // A stable nonzero routing ID supplied by the control side.
};

struct TrackDelay { project::TrackId track; std::uint32_t samples; };
struct BusDelay { project::BusId bus; std::uint32_t samples; };

struct HostedSourceLayout
{
    project::TrackId track;
    unsigned channels;
    float trim = 1.0f;
};

class TrackInsertProcessor
{
public:
    virtual ~TrackInsertProcessor() = default;
    virtual bool process(float* left, float* right, unsigned frames) noexcept = 0;
};

struct PreparedTrackInserts
{
    project::TrackId track;
    // Borrowed until the plan has been retired and collected.
    TrackInsertProcessor* processor;
    std::uint32_t intrinsicLatency;
};

struct PrepareOptions
{
    std::uint32_t sampleRate = 48000;
    std::uint32_t blockCapacity = maxFrames;
    std::uint32_t inputChannels = 0;
    std::span<const PortBinding> midiPorts {};
    std::span<const TrackDelay> testTrackLatency {};
    std::span<const BusDelay> testBusLatency {};
    std::span<const HostedSourceLayout> hostedSources {};
    std::span<const PreparedTrackInserts> trackInserts {};
};

struct Stereo { float left = 0, right = 0; };

struct LatencyPath
{
    std::uint32_t intrinsic = 0;
    std::uint32_t compensation = 0;
};

struct LatencyPlan
{
    // Indices match the prepared track and bus lists. The master is the last bus.
    std::array<LatencyPath, maxTracks> tracks {};
    std::array<LatencyPath, maxBuses> buses {};
    std::uint32_t outputSamples = 0;
};

class AudioEngine;
struct PlanPreparation;

class RenderPlan
{
public:
    static PlanPreparation prepare(const project::ProjectDocument& document, const PrepareOptions& options = {});
    const LatencyPlan& latency() const noexcept { return latencyPlan; }
    std::optional<std::size_t> trackIndex(project::TrackId id) const noexcept;
    bool trackAudible(std::size_t index) const noexcept { return index < tracks.size() && tracks[index].audible; }
    std::span<const project::TrackId> trackIds() const noexcept { return std::span(ids).first(tracks.size()); }

private:
    friend class AudioEngine;
    struct Delay
    {
        Stereo exchange(Stereo input) noexcept
        {
            if (samples.empty())
                return input;
            const auto output = filled == samples.size() ? samples[cursor] : Stereo{};
            if (filled < samples.size())
                ++filled;
            samples[cursor] = input;
            if (++cursor == samples.size())
                cursor = 0;
            return output;
        }
        std::vector<Stereo> samples;
        void reset() noexcept { cursor = filled = 0; }
        std::size_t cursor = 0, filled = 0;
    };

    struct TrackPath
    {
        project::TrackId id;
        project::Instrument instrument;
        project::ChordMode chord;
        MidiPort midiInput, midiOutput;
        int midiChannel, inputChannel, inputChannels;
        std::size_t bus;
        bool monitor, audible;
        unsigned hostedChannels;
        Stereo gain;
        Delay delay;
        TrackInsertProcessor* inserts = nullptr;
        std::vector<float> insertScratch;
    };

    struct BusPath
    {
        project::BusId id;
        std::size_t output;
        int channels;
        bool mute;
        Stereo gain;
        Delay delay;
        std::vector<Stereo> buffer;
    };

    std::uint32_t sampleRate = 0;
    std::uint32_t capacity = 0;
    std::uint32_t rampFrames = 0;
    bool hasTrackInserts = false;
    std::array<float, 128> pitchSteps {};
    float kickStep = 0, kickDecay = 0, snareDecay = 0, hatDecay = 0;
    LatencyPlan latencyPlan;
    std::array<project::TrackId, maxTracks> ids {};
    std::vector<TrackPath> tracks;
    std::vector<BusPath> buses;
};

struct PlanPreparation
{
    std::unique_ptr<RenderPlan> plan;
    juce::String error;
};
}
