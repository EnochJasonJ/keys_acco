#pragma once

#include "CompositionPreview.h"
#include "DeviceRender.h"
#include "ProjectQuit.h"
#include "project/MidiEditService.h"
#include "project/ProjectFile.h"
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
    juce::Result loadInstrument(const juce::String& format, const juce::String& identifier, bool restore);
    juce::Result captureInstrumentState();
    juce::Result showInstrumentEditor();
    void retireInstrument();
    void restoreSelectedInstrument();
    juce::var instrumentState() const;
    PluginLookup pluginLookup;
    std::unique_ptr<plugins::HostedInstrument> hosted;
    std::unique_ptr<juce::DocumentWindow> pluginEditor;
    project::TrackId hostedTrack {};
    std::uint64_t loadGeneration = 0;
    bool instrumentLoading = false, previewUsesHosted = false;
    bool instrumentMissing = false, instrumentRestoring = false;
    juce::String instrumentError;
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
