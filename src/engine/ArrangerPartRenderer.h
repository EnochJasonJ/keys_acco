#pragma once
#include "Arranger.h"
#include "plugins/HostedInstrument.h"

namespace keys::engine
{
// The caller owns each binding until the renderer is detached and destroyed.
// Only the device callback accesses the render state while attached.
class ArrangerPartRenderer final : public juce::AudioIODeviceCallback
{
public:
    struct Binding { PartId id; plugins::HostedInstrument* instrument; };
    static std::unique_ptr<ArrangerPartRenderer> prepare(Arranger&, LiveControls&, const StyleTimeline&,
        unsigned rate, unsigned hardwareFrames, std::span<const Binding>);
    ~ArrangerPartRenderer() override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const juce::AudioIODeviceCallbackContext&) override;
    bool failed(PartId) const noexcept;
    void setMix(unsigned section, PartId, const StylePartMixer&) noexcept;
    void retireAfterDetach() noexcept;

private:
    struct Route;
    struct SectionPlan;
    class Playhead;
    struct OrderedEvent { TimedEvent event; unsigned ordinal; };
    ArrangerPartRenderer(Arranger&, LiveControls&, unsigned rate, unsigned capacity);
    void leaveSection() noexcept;
    void mixChunk(float* const*, int, unsigned, unsigned, const Arranger::ClockPoint&) noexcept;

    Arranger& arranger;
    LiveControls& live;
    const unsigned deviceRate, mixCapacity;
    std::unique_ptr<Playhead> playhead;
    std::array<std::unique_ptr<SectionPlan>, sectionCount> sections;
    std::unique_ptr<SectionPlan> legacy;
    std::array<Arranger::ClockPoint, 128> marks;
    std::array<OrderedEvent, AudioEngine::timedCapacity> ordered;
    std::array<TimedEvent, AudioEngine::timedCapacity> merged;
    std::vector<float> drums, bass, cue, left, right;
    std::vector<double> ticks;
    std::vector<int> chords;
    std::uint64_t nextSample = 0;
    double lastTick = 0, lastBpm = 120;
    int active = -1;
    std::uint64_t pass = 0;
    bool deviceMatches = false, deviceStarted = false, interrupted = false;
};
}
