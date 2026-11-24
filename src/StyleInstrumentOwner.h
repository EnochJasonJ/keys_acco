#pragma once

#include "DeviceRender.h"
#include "engine/ArrangerPartRenderer.h"
#include <map>

namespace keys
{
// Message-thread owner. Detaches before releasing borrowed instances.
class StyleInstrumentOwner
{
public:
    using Lookup = std::function<juce::String(const juce::String&, const juce::String&)>;
    StyleInstrumentOwner(DeviceRender&, Arranger&, LiveControls&, const StyleTimeline&, Lookup);
    ~StyleInstrumentOwner();
    void refresh(const StyleTimeline* previous = nullptr, PartId replaced = {});
    juce::Result retry(PartId);
    void detach();
    void service();
    void setEnabled(bool);
    bool enabled() const noexcept { return optedIn; }
    int pending() const;
    juce::var status() const;
    juce::Result editor(PartId);
    juce::Result capture(StyleTimeline&);
    bool edited() const noexcept;
    void markSaved() noexcept;
    void setMix(unsigned section, PartId id, const StylePartMixer& mix) noexcept
    { if (renderer) renderer->setMix(section, id, mix); }
    juce::AudioIODeviceCallback* endpoint() const noexcept { return renderer ? static_cast<juce::AudioIODeviceCallback*>(renderer.get()) : &arranger; }

private:
    struct Slot : juce::AudioProcessorListener
    {
        ~Slot() override { retire(); }
        void retire()
        {
            editor.reset();
            if (instrument)
                instrument->processor().removeListener(this);
            instrument.reset();
        }
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override
        {
            revision.fetch_add(1, std::memory_order_relaxed);
        }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (details.programChanged || details.nonParameterStateChanged)
                revision.fetch_add(1, std::memory_order_relaxed);
        }
        std::atomic<unsigned> revision {0};
        unsigned savedRevision = 0, snapshotRevision = 0;
        std::unique_ptr<plugins::HostedInstrument> instrument;
        std::unique_ptr<juce::DocumentWindow> editor; // Retires before the processor.
        juce::String state = "pending";
        juce::String error;
        std::optional<juce::MemoryBlock> reprepareState;
        DeviceRender::Configuration device;
    };
    DeviceRender& device;
    Arranger& arranger;
    LiveControls& live;
    const StyleTimeline& style;
    Lookup lookup;
    std::map<PartId, Slot> slots;
    std::unique_ptr<engine::ArrangerPartRenderer> renderer;
    DeviceRender::Configuration config;
    std::uint64_t generation = 0;
    bool optedIn = false, loading = false, planRejected = false;
    std::shared_ptr<bool> lifetime = std::make_shared<bool>(true);
};
}
