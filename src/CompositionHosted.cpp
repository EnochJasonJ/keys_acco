#include "Composition.h"
#include "plugins/PluginIdentity.h"
#include <limits>

namespace keys
{
namespace
{
using namespace project;
using juce::Result;
using juce::String;
using juce::var;
constexpr size_t stateLimit = 4 * 1024 * 1024;

Track* trackFor(ProjectDocument& document, TrackId id)
{
    const auto found = std::find_if(document.tracks.begin(), document.tracks.end(),
        [id](const Track& track) { return track.id == id; });
    return found != document.tracks.end() ? &*found : nullptr;
}

template <typename Visit>
void visitSlots(const ProjectDocument& document, Visit visit)
{
    for (const auto& track : document.tracks)
    {
        if (track.instrumentSlot) visit(*track.instrumentSlot);
        for (const auto& slot : track.inserts) visit(slot);
    }
    for (const auto& bus : document.buses)
        for (const auto& slot : bus.inserts) visit(slot);
}

bool referencesState(const ProjectDocument& document, PluginStateId id)
{
    bool found = false;
    visitSlots(document, [&](const PluginSlot& slot) { found |= slot.state == id; });
    return found;
}

Result setState(ProjectDocument& document, PluginSlot& slot, juce::MemoryBlock bytes)
{
    const auto previous = slot.state;
    std::uint32_t highest = 0;
    for (const auto& state : document.pluginStates)
        highest = std::max(highest, static_cast<std::uint32_t>(state.id));
    if (highest == std::numeric_limits<std::uint32_t>::max())
        return Result::fail("Instrument state identity space exhausted");
    if (bytes.isEmpty())
        slot.state = {};
    else
    {
        const auto id = static_cast<PluginStateId>(highest + 1);
        document.pluginStates.push_back({id, std::move(bytes)});
        slot.state = id;
    }
    if (previous != PluginStateId{} && !referencesState(document, previous))
        std::erase_if(document.pluginStates, [previous](const PluginState& state) { return state.id == previous; });
    return Result::ok();
}

Result readState(juce::AudioPluginInstance& processor, juce::MemoryBlock& bytes)
{
    try { processor.getStateInformation(bytes); }
    catch (...) { return Result::fail("The instrument could not provide its state"); }
    return bytes.getSize() <= stateLimit ? Result::ok() : Result::fail("Instrument state exceeds 4 MiB");
}

class InstrumentWindow final : public juce::DocumentWindow
{
public:
    explicit InstrumentWindow(const String& title)
        : DocumentWindow(title, juce::Colours::darkgrey, closeButton)
    {
        setUsingNativeTitleBar(true);
    }
    void closeButtonPressed() override { setVisible(false); }
};
}

void Composition::retireInstrument()
{
    jassert(!previewUsesHosted);
    ++loadGeneration;
    instrumentLoading = instrumentMissing = instrumentRestoring = false;
    instrumentError.clear();
    pluginEditor.reset();
    hosted.reset();
    hostedTrack = {};
}

Result Composition::captureInstrumentState()
{
    if (!hosted)
        return Result::ok();
    if (previewUsesHosted)
        stop();
    auto* track = trackFor(document, hostedTrack);
    if (!track || !track->instrumentSlot)
        return Result::fail("The loaded instrument has no project slot");
    juce::MemoryBlock bytes;
    if (const auto captured = readState(hosted->processor(), bytes); captured.failed())
        return captured;
    const auto* previous = findById(document.pluginStates, track->instrumentSlot->state);
    if (previous ? previous->bytes == bytes : bytes.isEmpty())
        return Result::ok();
    if (const auto result = setState(document, *track->instrumentSlot, std::move(bytes)); result.failed())
        return result;
    quitRequest.modified();
    changed();
    return Result::ok();
}

void Composition::restoreSelectedInstrument()
{
    const auto* track = findById(document.tracks, selectedTrack);
    if (!track || !track->instrumentSlot || track->instrumentSlot->bypass)
        return;
    const auto result = loadInstrument(track->instrumentSlot->format, track->instrumentSlot->identifier, true);
    if (result.failed())
    {
        instrumentError = result.getErrorMessage();
        changed();
    }
}

Result Composition::loadInstrument(const String& format, const String& identifier, bool restore)
{
    if (preview || instrumentLoading || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
        return Result::fail("Stop playback and wait for the current instrument");
    auto* track = trackFor(document, selectedTrack);
    if (!track || track->kind != TrackKind::midi || !pluginLookup)
        return Result::fail("Select a MIDI track");
    // Restoration and reprepare are valid only for the currently persisted identity.
    if (restore && (!track->instrumentSlot || track->instrumentSlot->format != format
                    || track->instrumentSlot->identifier != identifier))
        return Result::fail("The instrument slot changed");

    instrumentMissing = false;
    juce::PluginDescription description;
    const auto xml = juce::parseXML(pluginLookup(format, identifier));
    if (!xml || !description.loadFromXml(*xml) || !description.isInstrument
        || description.pluginFormatName != (format == "AU" ? "AudioUnit" : "VST3")
        || plugins::stableIdentifier(description) != identifier)
    {
        instrumentMissing = restore;
        return Result::fail("Instrument missing or unavailable. Built-in preview is available.");
    }

    juce::MemoryBlock savedState;
    if (restore)
        if (const auto* stored = findById(document.pluginStates, track->instrumentSlot->state))
        {
            if (stored->bytes.getSize() > stateLimit)
                return Result::fail("Saved instrument state exceeds 4 MiB");
            savedState = stored->bytes;
        }

    if (!ensureAudio())
        return Result::fail("Audio output is unavailable");
    const auto config = audio.configuration();
    const auto target = selectedTrack;
    const auto generation = ++loadGeneration;
    instrumentLoading = true;
    instrumentRestoring = restore;
    instrumentError.clear();
    changed();
    plugins::loadPlugin({{format, identifier}, description, static_cast<double>(config.rate),
                         static_cast<int>(config.frames), true, std::move(savedState)},
        [this, lifetime = std::weak_ptr<bool>(alive), target, generation, config, restore,
         format, identifier, description](plugins::PluginLoadResult result)
        {
            if (lifetime.expired() || loadGeneration != generation || selectedTrack != target)
                return;
            instrumentLoading = instrumentRestoring = false;
            const auto fail = [&](const String& error)
            {
                instrumentError = error;
                changed();
            };
            if (!result.lease)
            {
                instrumentMissing = restore && result.status == plugins::PluginLoadStatus::missing;
                fail(result.error.isNotEmpty() ? result.error : "Could not load instrument");
                return;
            }

            const auto latest = audio.configuration();
            if (preview || choosing || quitRequest.pending()
                || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire)
                || config.rate != latest.rate || config.frames != latest.frames)
            {
                fail("Playback or the audio device changed while loading. Try again while stopped.");
                return;
            }

            const auto& processor = result.lease->processor();
            const auto channels = processor.getTotalNumOutputChannels();
            if (processor.getTotalNumInputChannels() != 0 || (channels != 1 && channels != 2))
            {
                fail("The prepared instrument changed to an unsupported layout");
                return;
            }
            auto* current = trackFor(document, target);
            if (!current)
                return;
            std::unique_ptr<plugins::HostedInstrument> prepared;
            try
            {
                prepared = std::make_unique<plugins::HostedInstrument>(
                    std::move(result.lease), config.rate, config.frames);
            }
            catch (...)
            {
                fail("Could not allocate the prepared instrument buffers");
                return;
            }
            auto& slot = current->instrumentSlot;
            if (!restore)
            {
                juce::MemoryBlock bytes;
                if (const auto captured = readState(prepared->processor(), bytes); captured.failed())
                {
                    fail(captured.getErrorMessage());
                    return;
                }
                auto highest = document.pluginIdHighWater;
                visitSlots(document, [&](const PluginSlot& item)
                {
                    highest = std::max(highest, static_cast<std::uint32_t>(item.id));
                });
                if (!slot && highest == std::numeric_limits<std::uint32_t>::max())
                {
                    fail("Instrument slot identity space exhausted");
                    return;
                }

                const bool drums = current->instrument == Instrument::drums || (slot && slot->previewDrums);
                auto previous = slot;
                slot = PluginSlot{slot ? slot->id : static_cast<PluginId>(highest + 1), format, identifier,
                    description.version, slot ? slot->state : PluginStateId{}, false, description.name,
                    description.manufacturerName, drums};
                if (const auto stored = setState(document, *slot, std::move(bytes)); stored.failed())
                {
                    slot = std::move(previous);
                    fail(stored.getErrorMessage());
                    return;
                }
                current->instrument = Instrument::plugin;
                current->chord = ChordMode::fixed;
                document.pluginIdHighWater = std::max(highest, static_cast<std::uint32_t>(slot->id));
                quitRequest.modified();
            }
            pluginEditor.reset();
            hosted = std::move(prepared);
            hostedTrack = target;
            changed();
        });
    return Result::ok();
}

Result Composition::showInstrumentEditor()
{
    if (!hosted || hostedTrack != selectedTrack || instrumentLoading)
        return Result::fail("Wait for the instrument to load");
    if (!pluginEditor)
    {
        if (preview)
            return Result::fail("Stop preview before opening the instrument editor");
        auto& processor = hosted->processor();
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        try
        {
            if (processor.hasEditor())
                editor.reset(processor.createEditorIfNeeded());
            if (!editor)
                editor = std::make_unique<juce::GenericAudioProcessorEditor>(processor);
        }
        catch (...) { return Result::fail("Could not create the instrument editor"); }
        auto window = std::make_unique<InstrumentWindow>(processor.getName());
        window->setContentOwned(editor.release(), true);
        window->centreWithSize(window->getWidth(), window->getHeight());
        pluginEditor = std::move(window);
    }
    pluginEditor->setVisible(true);
    pluginEditor->toFront(true);
    return Result::ok();
}

var Composition::instrumentState() const
{
    var state(new juce::DynamicObject);
    auto* fields = state.getDynamicObject();
    const auto* track = findById(document.tracks, selectedTrack);
    const auto* slot = track && track->instrumentSlot ? &*track->instrumentSlot : nullptr;
    fields->setProperty("loading", instrumentLoading);
    const bool ready = hosted && hostedTrack == selectedTrack && !hosted->playbackFailed();
    fields->setProperty("ready", ready);
    fields->setProperty("status", instrumentLoading ? (instrumentRestoring ? "restoring" : "loading")
        : instrumentMissing ? "missing" : instrumentError.isNotEmpty() ? "failed"
        : ready ? "ready" : slot && slot->bypass ? "bypassed" : slot ? "pending" : "none");
    fields->setProperty("error", instrumentError);
    fields->setProperty("name", slot ? (slot->name.isNotEmpty() ? slot->name : slot->identifier) : String{});
    fields->setProperty("vendor", slot ? slot->vendor : String{});
    fields->setProperty("format", slot ? slot->format : String{});
    fields->setProperty("bypass", slot && slot->bypass);
    fields->setProperty("fallback", slot && slot->previewDrums ? "Drums" : "Bass");
    return state;
}
}
