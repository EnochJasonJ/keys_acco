#pragma once

#include "editing/ProjectTimeline.h"
#include "plugins/HostedInstrument.h"
#include "plugins/HostedEffect.h"
#include <juce_audio_devices/juce_audio_devices.h>

namespace keys
{
// The owner retains all bindings until this detached delegate is destroyed.
// Start, stop, seek and loop edits are control operations after detach. Rendering
// and device notifications are serialized by the device owner. No vendor calls
// are made in device start/stop notifications.
class ProjectPlayback final : public juce::AudioIODeviceCallback
{
public:
    struct Binding { project::TrackId track; plugins::HostedInstrument* instrument; };
    struct InsertBinding { project::TrackId track; plugins::EffectChain chain; };
    struct Preparation
    {
        std::unique_ptr<ProjectPlayback> playback;
        juce::String error;
        std::size_t unsupportedPlacements = 0, unsupportedControllers = 0;
    };

    static Preparation prepare(const project::ProjectDocument&, unsigned rate, unsigned bpm, unsigned capacity,
                               std::span<const Binding>, std::span<const InsertBinding> = {});
    ~ProjectPlayback() override;
    bool start() noexcept;
    void stop() noexcept;
    bool seek(std::uint32_t tick) noexcept;
    bool setLoop(std::uint32_t begin, std::uint32_t end) noexcept;
    bool clearLoop() noexcept;
    enum class Status : unsigned { stopped, playing, ended, interrupted, fault };
    struct Transport
    {
        std::uint32_t tick = 0;
        Status status = Status::stopped;
        std::uint32_t failedRoutes = 0, overflowRoutes = 0;
    };
    Transport transport() const noexcept;
    bool playing() const noexcept { return transport().status == Status::playing; }
    std::uint32_t endTick() const noexcept { return timeline->endTick(); }
    bool hasAudibleNotes() const noexcept;

    struct RenderReport
    {
        std::uint32_t failedRoutes = 0, overflowRoutes = 0; // Dense plan indices.
        bool builtInOverflow = false, engineRejected = false, clockLimit = false;
    };
    RenderReport render(float* left, float* right, unsigned frames) noexcept;
    std::span<const project::TrackId> trackIds() const noexcept { return std::span(ids).first(trackCount); }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const juce::AudioIODeviceCallbackContext&) override;

private:
    class Playhead final : public juce::AudioPlayHead
    {
    public:
        Playhead(unsigned rate, unsigned tempo) : sampleRate(rate), bpm(tempo) {}
        juce::Optional<PositionInfo> getPosition() const override;
        void update(std::uint64_t sample, bool playing) noexcept;
        void setLoop(std::uint32_t begin, std::uint32_t end) noexcept;
    private:
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
        std::atomic<std::uint64_t> transport {0}, loop {0};
        const unsigned sampleRate, bpm;
    };
    struct Route
    {
        plugins::HostedInstrument* instrument = nullptr;
        bool builtIn = false, audible = false, hasProcessed = false, quarantined = false;
        std::size_t dense = 0;
    };

    ProjectPlayback(std::unique_ptr<editing::ProjectTimeline>, unsigned rate, unsigned bpm, unsigned capacity);
    std::size_t mergeBuiltIn(RenderReport&) noexcept;
    void silence(float*, float*, unsigned) noexcept;
    void publishTransport(Status, std::uint64_t sample) noexcept;

    Playhead playhead;
    std::unique_ptr<editing::ProjectTimeline> timeline;
    engine::AudioEngine engine;
    const unsigned rate, capacity;
    std::size_t trackCount = 0;
    std::array<project::TrackId, engine::maxTracks> ids {};
    std::array<plugins::HostedInstrument*, engine::maxTracks> instruments {};
    std::array<engine::HostedSourceBlock, engine::maxTracks> sources {};
    std::array<engine::TimedEvent, engine::AudioEngine::timedCapacity> merged {}, mergeScratch {};
    std::vector<editing::ProjectTimeline::TrackBlock> blocks;
    std::vector<Route> routes;
    std::vector<InsertBinding> inserts;
    unsigned drainCapacity = 0, drainRemaining = 0;
    bool effectsStarted = false;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> readback {0}, routeFailures {0};
    bool deviceReady = false, interrupted = false, builtInQuarantined = false;
};
}
