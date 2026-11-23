#pragma once

#include "CompositionPreview.h"
#include "DeviceRender.h"
#include "ProjectQuit.h"
#include "project/MidiEditService.h"
#include "project/ProjectFile.h"
#include <map>
#include <juce_gui_basics/juce_gui_basics.h>

namespace keys
{
inline constexpr auto compositionEvent = "keys.composition.v1";
inline constexpr auto compositionPlayEvent = "keys.composition.play.v1";

class Composition : private juce::Timer
{
public:
    using Publish = std::function<void(const char*, juce::var)>;

    Composition(DeviceRender& audio, LiveControls& legacy,
                std::function<bool()> ensureAudio, Publish publish);
    ~Composition();

    juce::var request(const juce::var& value);
    juce::var state() const;
    void tick();
    void stop();
    void requestQuit(juce::Component& parent, std::function<void(bool)> completion);
    using StyleAssignment = std::function<juce::var(const juce::var&, const project::ClipInstance*,
                                                   const project::ClipRevision*)>;
    void setStyleAssignment(StyleAssignment callback) { assignStyle = std::move(callback); }
#if KEYS_PLUGIN_HOSTING
    using PluginLookup = std::function<juce::String(const juce::String&, const juce::String&)>;
    using PluginLoader = std::function<void(plugins::PluginLoadRequest, std::function<void(plugins::PluginLoadResult)>)>;
    void setPluginLoader(PluginLoader loader) { pluginLoader = std::move(loader); }
    void setPluginLookup(PluginLookup lookup) { pluginLookup = std::move(lookup); }
#endif
    juce::Result openFrom(const juce::File& file);
    juce::Result saveTo(const juce::File& file);

private:
    void timerCallback() override { tick(); }
    void newProject();
    void replace(project::ProjectDocument next, juce::File path);
    using FileCompletion = std::function<void(bool)>;
    juce::Result chooseFile(bool saving, FileCompletion completion = {});
    juce::Result createTrack(const juce::var& value);
    juce::Result createClip(const juce::var& value, bool linked);
    juce::Result play();
    juce::var edit(const juce::var& value, const juce::String& action);
    void changed(bool refreshPreview = false);
    juce::var reply(const juce::String& error = {}, bool conflict = false) const;

#if KEYS_PLUGIN_HOSTING
    struct InstrumentRequest { plugins::PluginIdentity identity; bool restore; };
    struct InstrumentSlot
    {
        std::unique_ptr<plugins::HostedInstrument> processor;
        std::unique_ptr<juce::DocumentWindow> editor; // Destroyed before the processor.
        std::optional<InstrumentRequest> pending;
        DeviceRender::Configuration device;
        std::uint32_t generation = 0;
        bool loading = false, restoring = false, missing = false;
        juce::String error;
    };

    juce::Result enqueueInstrument(project::TrackId, const juce::String& format, const juce::String& identifier, bool restore);
    juce::Result captureInstrumentState();
    juce::Result captureInstrumentState(project::ProjectDocument& candidate, bool& modified);
    juce::Result showInstrumentEditor(project::TrackId);
    juce::Result deleteHostedTrack(project::TrackId);
    void restoreInstruments();
    void scheduleInstrumentLoads(unsigned delay = 0);
    void pumpInstrumentLoads();
    juce::var instrumentState(project::TrackId) const;
    unsigned pendingInstrumentCount() const;
    PluginLookup pluginLookup;
    PluginLoader pluginLoader = plugins::loadPlugin;
    // Message-thread ownership. Keep in-flight state across project replacement
    // until the old vendor creation returns, even after its slot is erased.
    std::map<project::TrackId, InstrumentSlot> instruments;
    plugins::HostedInstrument* previewInstrument = nullptr; // Borrowed only until detach.
    std::uint32_t instrumentGeneration = 0;
    bool instrumentInFlight = false, instrumentPumpScheduled = false;
    mutable unsigned cachedDeviceEpoch = 0;
#endif

    DeviceRender& audio;
    ProjectQuit quitRequest;
    LiveControls& legacy;
    std::function<bool()> ensureAudio;
    Publish publish;
    StyleAssignment assignStyle;
    project::ProjectDocument document;
    std::unique_ptr<project::MidiEditService> service;
    std::optional<project::MidiClipboard> clipboard;
    std::unique_ptr<CompositionPreview> preview;
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    juce::File path;
    juce::String fileError;
    mutable juce::var cachedState;
    project::TrackId selectedTrack {};
    project::InstanceId selectedClip {};
    int epoch = 0, revision = 0;
    unsigned lastPosition = 0;
    bool choosing = false;
};
}
