#pragma once

#include "CompositionPreview.h"
#include "DeviceRender.h"
#include "ProjectQuit.h"
#include "application/AdjustSelectedMidiNotes.h"
#include "application/EditMidiNotes.h"
#include "application/MidiWorkspace.h"
#include "application/ArrangementWorkspace.h"
#if KEYS_BUILD_KEYSUI
#include "ProjectPlayback.h"
#endif
#include "project/ArrangerPartEdits.h"
#include "project/MidiEditService.h"
#include "project/ProjectFile.h"
#if KEYS_PLUGIN_HOSTING
#include "plugins/HostedEffect.h"
#endif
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

    juce::var request(const juce::var& value, bool includeState = true);
#if KEYS_BUILD_KEYSUI
    application::ArrangementWorkspaceVersion arrangementVersion() const noexcept;
    application::ArrangementWorkspaceSnapshot arrangementSnapshot() const;
    juce::Result execute(const application::PlayArrangement& command,
                         application::ArrangementStartTimings* timings = nullptr);
    juce::Result seekArrangement(application::ProjectEpoch epoch, std::uint32_t tick);
    application::ArrangementPlaybackState arrangementPlayback() const;
    enum class ProjectChange { create, open };
    juce::Result requestProjectChange(application::ProjectEpoch, ProjectChange);
#endif
    application::MidiWorkspaceVersion workspaceVersion() const noexcept;
    application::MidiWorkspaceSnapshot workspaceSnapshot() const;
    application::MidiWorkspacePlayback workspacePlayback() const noexcept;
    void setBridgeStatePublishing(bool enabled) noexcept { publishBridgeState = enabled; }
    using InstrumentCatalogue = std::function<juce::var(bool scan)>;
    void setInstrumentCatalogue(InstrumentCatalogue catalogue) { instrumentCatalogue = std::move(catalogue); }
    juce::var instrumentCatalogueStatus(bool scan = false) const
    {
        return instrumentCatalogue ? instrumentCatalogue(scan) : juce::var{};
    }
    // Execute on the same control thread that owns the open project.
    project::MidiEditResult execute(application::QuantizeSelectedMidiNotes command);
    project::MidiEditResult execute(application::AdjustSelectedMidiNotes command);
    project::MidiEditResult execute(application::EditMidiNotes command);
    juce::Result execute(const application::CreateArrangementClip& command);
    juce::Result execute(const application::EditArrangementClip& command);
    juce::Result selectArrangementPlacement(application::ProjectEpoch, project::PlacementId);
    std::optional<application::ArrangementTarget> arrangementTarget(project::PlacementId id) const;
    juce::Result execute(const application::CreateMidiTrack& command);
    juce::Result execute(const application::SelectMidiTrackClip& command);
    juce::Result execute(const application::CreateMidiClip& command);
    juce::Result execute(const application::EditMidiTrack& command);
    juce::Result execute(const application::AssignMidiInstrument& command);
    juce::var state() const;
    void tick();
    void stop();
    void stopArrangement();
    void requestQuit(juce::Component& parent, std::function<void(bool)> completion);
    using StyleAssignment = std::function<juce::var(const juce::var&, const project::PartSnapshot*)>;
    void setStyleAssignment(StyleAssignment callback) { assignStyle = std::move(callback); }
#if KEYS_PLUGIN_HOSTING
    using PluginLookup = std::function<juce::String(const juce::String&, const juce::String&)>;
    using PluginLoader = std::function<void(plugins::PluginLoadRequest, std::function<void(plugins::PluginLoadResult)>)>;
    void setPluginLoader(PluginLoader loader) { pluginLoader = std::move(loader); }
    void setPluginLookup(PluginLookup lookup) { pluginLookup = std::move(lookup); }
    void setEffectLookup(PluginLookup lookup) { effectLookup = std::move(lookup); }
#endif
    juce::Result openFrom(const juce::File& file);
    juce::Result saveTo(const juce::File& file);

private:
    void timerCallback() override { tick(); }
    void newProject();
    void replace(project::ProjectDocument next, juce::File path);
    using FileCompletion = std::function<void(bool)>;
    void requestSaveOrDiscard(juce::Component* parent, FileCompletion);
    juce::Result chooseFile(bool saving, FileCompletion completion = {});
    bool arrangementActive() const noexcept;
    void stopPreview();
#if KEYS_BUILD_KEYSUI
    void pollArrangement();
    std::unique_ptr<ProjectPlayback> projectPlayback;
    DeviceRender::Configuration arrangementDevice;
    application::PlayArrangement arrangementRun;
    application::ArrangementPlaybackState arrangementTransport;
#endif
    void focusClip(project::TrackId, project::InstanceId, project::PlacementId);
    void focusPlacement(project::PlacementId, project::TrackId fallbackTrack);
    struct PlacementChange;
    juce::Result commitPlacement(PlacementChange change);
    juce::Result createArrangementClip(const application::CreateArrangementClip&);
    juce::Result editArrangementClip(const application::EditArrangementClip&);
    juce::Result createClip(std::uint32_t bars, const juce::String& name, bool linked);
    juce::Result play();
    juce::var edit(const juce::var& value, const juce::String& action, bool includeState);
    std::optional<project::MidiEditResult> requestError(application::ProjectEpoch expected) const;
    void publishEdit(const project::MidiEditResult& result);
    juce::var editReply(const project::MidiEditResult& result, bool includeState = true) const;
    void changed(bool refreshPreview = false);
    bool instrumentEditBlocked() const;
    juce::var reply(const juce::String& error = {}, bool conflict = false, bool includeState = true) const;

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
        juce::String error, requested;
    };

    std::optional<juce::PluginDescription> lookupInstrument(const juce::String&, const juce::String&) const;
    juce::Result enqueueInstrument(project::TrackId, const juce::String& format, const juce::String& identifier, bool restore);
    juce::Result captureInstrumentState();
    juce::Result captureInstrumentState(project::ProjectDocument& candidate, bool& modified, project::TrackId only = {});
    juce::Result showInstrumentEditor(project::TrackId);
    juce::Result captureTrackForRemoval(project::ProjectDocument&, project::TrackId);
    juce::Result commitInstrumentAssignment(project::TrackId, project::Track, juce::MemoryBlock);
    void restoreInstruments();
    void scheduleInstrumentLoads(unsigned delay = 0);
    void pumpInstrumentLoads();
    juce::var instrumentState(project::TrackId) const;
    unsigned pendingInstrumentCount() const;
    struct EffectSlot
    {
        project::TrackId track;
        std::unique_ptr<plugins::HostedEffect> processor;
        std::unique_ptr<juce::DocumentWindow> editor;
        DeviceRender::Configuration device;
        std::uint64_t generation = 0;
        juce::String status;
    };
    juce::var effectState(project::TrackId) const;
    juce::Result editEffect(const juce::String& action, const juce::var&);
    juce::Result applyEffectSlot(project::TrackId, project::PluginSlot, const juce::MemoryBlock&, std::size_t index, bool insert);
    void restoreEffects(project::TrackId only = {});
    void loadEffect(project::TrackId, project::PluginSlot, bool existing);
    void clearTrackEffects(project::TrackId);
    plugins::EffectChain preparedEffects(const project::Track&, DeviceRender::Configuration, juce::StringArray& dry);
    PluginLookup pluginLookup;
    PluginLookup effectLookup;
    std::map<project::PluginId, EffectSlot> effects;
    std::map<project::TrackId, std::uint64_t> effectAdds;
    std::uint64_t effectGeneration = 0;
    unsigned effectJobs = 0;
    juce::String effectError;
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
    InstrumentCatalogue instrumentCatalogue;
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
    std::uint64_t arrangementRevision = 0;
    project::PlacementId selectedPlacement {};
    unsigned lastPosition = 0;
    bool choosing = false, publishBridgeState = true;
};
}
