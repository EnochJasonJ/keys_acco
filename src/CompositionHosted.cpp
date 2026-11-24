#include "Composition.h"
#include "engine/TrackEdits.h"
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
    InstrumentWindow(const String& title, plugins::HostedInstrument::Editor content)
        : DocumentWindow(title, juce::Colours::darkgrey, closeButton), editor(std::move(content))
    {
        setUsingNativeTitleBar(true);
        setContentNonOwned(editor.get(), true);
    }

    ~InstrumentWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible(false); }

private:
    plugins::HostedInstrument::Editor editor;
};
}

Result Composition::captureInstrumentState(ProjectDocument& candidate, bool& modified, TrackId only)
{
    if (previewInstrument)
        stop();
    for (auto& [id, entry] : instruments)
    {
        if (!entry.processor || (only != TrackId{} && id != only))
            continue;
        auto* track = trackFor(candidate, id);
        if (!track || !track->instrumentSlot)
            return Result::fail("The loaded instrument has no project slot");
        juce::MemoryBlock bytes;
        if (const auto result = readState(entry.processor->processor(), bytes); result.failed())
            return Result::fail(track->name + ": " + result.getErrorMessage());
        const auto* previous = findById(candidate.pluginStates, track->instrumentSlot->state);
        if (previous ? previous->bytes == bytes : bytes.isEmpty())
            continue;
        if (const auto result = setState(candidate, *track->instrumentSlot, std::move(bytes)); result.failed())
            return result;
        modified = true;
    }
    return candidate.validate();
}

Result Composition::captureInstrumentState()
{
    auto candidate = document;
    bool modified = false;
    const auto result = captureInstrumentState(candidate, modified);
    if (result.wasOk() && modified)
    {
        document = std::move(candidate);
        quitRequest.modified();
        changed();
    }
    return result;
}

Result Composition::deleteHostedTrack(TrackId id)
{
    if (preview || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
        return Result::fail("Stop playback before deleting a track");
    const auto* track = findById(document.tracks, id);
    if (!track || track->kind != TrackKind::midi)
        return Result::fail("Unknown MIDI track");
    const auto state = track->instrumentSlot ? track->instrumentSlot->state : PluginStateId{};
    const auto result = engine::TrackEdits::erase(document, id);
    if (result.failed())
        return result;
    instruments.erase(id);
    if (state != PluginStateId{} && !referencesState(document, state))
        std::erase_if(document.pluginStates, [state](const auto& item) { return item.id == state; });
    if (selectedTrack == id)
    {
        selectedTrack = {};
        selectedClip = {};
        for (const auto& other : document.tracks)
            if (other.kind == TrackKind::midi)
            {
                selectedTrack = other.id;
                break;
            }
    }
    quitRequest.modified();
    changed();
    return Result::ok();
}

void Composition::restoreInstruments()
{
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi && track.instrumentSlot && !track.instrumentSlot->bypass)
            enqueueInstrument(track.id, track.instrumentSlot->format, track.instrumentSlot->identifier, true);
}

Result Composition::enqueueInstrument(TrackId id, const String& format, const String& identifier, bool restore)
{
    const auto* track = findById(document.tracks, id);
    if (!track || track->kind != TrackKind::midi || !pluginLookup
        || (!restore && format != "VST3" && format != "AU") || identifier.isEmpty())
        return Result::fail("Select a MIDI track and a supported instrument");
    if (restore && (!track->instrumentSlot || track->instrumentSlot->format != format
        || track->instrumentSlot->identifier != identifier || track->instrumentSlot->bypass))
        return Result::fail("The instrument slot changed");
    auto& entry = instruments[id];
    entry.generation = ++instrumentGeneration;
    entry.pending = InstrumentRequest{{format, identifier}, restore};
    entry.loading = true;
    entry.restoring = restore;
    entry.missing = false;
    entry.error.clear();
    scheduleInstrumentLoads();
    return Result::ok();
}

void Composition::scheduleInstrumentLoads(unsigned delay)
{
    if (instrumentPumpScheduled || instrumentInFlight || pendingInstrumentCount() == 0)
        return;
    instrumentPumpScheduled = true;
    juce::Timer::callAfterDelay(static_cast<int>(delay == 0 ? 1 : delay),
        [this, lifetime = std::weak_ptr<bool>(alive)]
        {
            if (lifetime.expired())
                return;
            instrumentPumpScheduled = false;
            pumpInstrumentLoads();
        });
}

void Composition::pumpInstrumentLoads()
{
    if (instrumentInFlight || pendingInstrumentCount() == 0)
        return;
    if (preview || choosing || quitRequest.pending() || legacy.isPlaying()
        || legacy.recording.load(std::memory_order_acquire))
    {
        scheduleInstrumentLoads(100);
        return;
    }

    for (auto& [id, entry] : instruments)
    {
        if (!entry.pending)
            continue;
        auto intent = std::move(*entry.pending);
        entry.pending.reset();
        const auto& [format, identifier] = intent.identity;
        const auto* track = findById(document.tracks, id);
        const auto& slot = track->instrumentSlot;
        juce::PluginDescription description;
        const auto xml = juce::parseXML(pluginLookup(format, identifier));
        if ((format != "VST3" && format != "AU") || !xml || !description.loadFromXml(*xml) || !description.isInstrument
            || description.pluginFormatName != (format == "AU" ? "AudioUnit" : "VST3")
            || plugins::stableIdentifier(description) != identifier)
        {
            entry.loading = false;
            entry.missing = true;
            entry.error = "Instrument missing or unavailable. Built-in preview is available.";
            changed();
            continue;
        }
        const auto* stored = intent.restore && slot ? findById(document.pluginStates, slot->state) : nullptr;
        if ((stored && stored->bytes.getSize() > stateLimit) || !ensureAudio())
        {
            entry.loading = false;
            entry.error = stored && stored->bytes.getSize() > stateLimit ? "Saved instrument state exceeds 4 MiB"
                                                                         : "Audio output is unavailable";
            changed();
            continue;
        }

        const auto config = audio.configuration();
        const auto generation = entry.generation;
        const auto expected = slot ? slot->id : PluginId{};
        const auto expectedState = slot ? slot->state : PluginStateId{};
        const auto expectedFormat = slot ? slot->format : String{};
        const auto expectedIdentifier = slot ? slot->identifier : String{};
        instrumentInFlight = true;
        pluginLoader({intent.identity, description, static_cast<double>(config.rate),
                     static_cast<int>(config.frames), true, stored ? stored->bytes : juce::MemoryBlock{}},
            [this, lifetime = std::weak_ptr<bool>(alive), projectEpoch = epoch, id, generation, config,
             expected, expectedState, expectedFormat, expectedIdentifier, intent, description](plugins::PluginLoadResult result)
            {
                if (lifetime.expired())
                    return;
                instrumentInFlight = false;
                const auto found = instruments.find(id);
                auto* current = projectEpoch == epoch ? trackFor(document, id) : nullptr;
                if (!current || found == instruments.end() || found->second.generation != generation)
                {
                    scheduleInstrumentLoads();
                    return;
                }
                auto& target = found->second;
                target.loading = false;
                const auto finish = [&](const String& error)
                {
                    target.error = error;
                    changed();
                    scheduleInstrumentLoads();
                };
                const auto& previous = current->instrumentSlot;
                if ((previous ? previous->id : PluginId{}) != expected
                    || (previous && (previous->format != expectedFormat || previous->identifier != expectedIdentifier))
                    || (intent.restore && (!previous || previous->bypass || previous->state != expectedState)))
                    return finish("The instrument slot changed while loading");
                if (config != audio.configuration() || (target.processor && previewInstrument == target.processor.get())
                    || (!intent.restore && (preview || choosing || quitRequest.pending()
                        || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))))
                    return finish("Playback or the audio device changed while loading. Retry while stopped.");
                if (!result.lease)
                {
                    target.missing = result.status == plugins::PluginLoadStatus::missing;
                    return finish(result.error.isNotEmpty() ? result.error : "Could not load instrument");
                }

                const auto& processor = result.lease->processor();
                const auto channels = processor.getTotalNumOutputChannels();
                if (processor.getTotalNumInputChannels() != 0 || (channels != 1 && channels != 2))
                    return finish("The prepared instrument changed to an unsupported layout");
                std::unique_ptr<plugins::HostedInstrument> prepared;
                try
                {
                    prepared = std::make_unique<plugins::HostedInstrument>(std::move(result.lease), config.rate, config.frames);
                }
                catch (...)
                {
                    return finish("Could not allocate the prepared instrument buffers");
                }
                if (!intent.restore)
                {
                    juce::MemoryBlock bytes;
                    if (const auto captured = readState(prepared->processor(), bytes); captured.failed())
                        return finish(captured.getErrorMessage());
                    auto candidate = document;
                    auto* replacement = trackFor(candidate, id);
                    auto& slot = replacement->instrumentSlot;
                    auto highest = candidate.pluginIdHighWater;
                    visitSlots(candidate, [&](const PluginSlot& item)
                    {
                        highest = std::max(highest, static_cast<std::uint32_t>(item.id));
                    });
                    if (!slot && highest == std::numeric_limits<std::uint32_t>::max())
                        return finish("Instrument slot identity space exhausted");
                    const bool drums = replacement->instrument == Instrument::drums || (slot && slot->previewDrums);
                    slot = PluginSlot{slot ? slot->id : static_cast<PluginId>(highest + 1), intent.identity.format,
                        intent.identity.identifier, description.version, slot ? slot->state : PluginStateId{}, false,
                        description.name, description.manufacturerName, drums};
                    if (const auto saved = setState(candidate, *slot, std::move(bytes)); saved.failed())
                        return finish(saved.getErrorMessage());
                    replacement->instrument = Instrument::plugin;
                    replacement->chord = ChordMode::fixed;
                    candidate.pluginIdHighWater = std::max(highest, static_cast<std::uint32_t>(slot->id));
                    if (const auto valid = candidate.validate(); valid.failed())
                        return finish(valid.getErrorMessage());
                    document = std::move(candidate);
                    quitRequest.modified();
                }
                target.editor.reset();
                target.processor = std::move(prepared);
                target.device = config;
                finish({});
            });
        return;
    }
}

Result Composition::showInstrumentEditor(TrackId id)
{
    const auto found = instruments.find(id);
    if (found == instruments.end() || !found->second.processor || found->second.loading)
        return Result::fail("Wait for the instrument to load");
    auto& entry = found->second;
    if (!entry.editor)
    {
        try
        {
            const auto* track = findById(document.tracks, id);
            auto window = std::make_unique<InstrumentWindow>(track->name + " — " + entry.processor->processor().getName(),
                                                              entry.processor->createEditor());
            window->centreWithSize(window->getWidth(), window->getHeight());
            entry.editor = std::move(window);
        }
        catch (...) { return Result::fail("Could not create the instrument editor"); }
    }
    entry.editor->setVisible(true);
    entry.editor->toFront(true);
    return Result::ok();
}

unsigned Composition::pendingInstrumentCount() const
{
    return static_cast<unsigned>(std::count_if(instruments.begin(), instruments.end(),
        [](const auto& item) { return item.second.loading; }));
}

var Composition::instrumentState(TrackId id) const
{
    var state(new juce::DynamicObject);
    auto* fields = state.getDynamicObject();
    const auto* track = findById(document.tracks, id);
    const auto* slot = track && track->instrumentSlot ? &*track->instrumentSlot : nullptr;
    const auto found = instruments.find(id);
    const auto* entry = found == instruments.end() ? nullptr : &found->second;
    const bool loading = entry && entry->loading;
    const bool outdated = entry && entry->processor && entry->device != audio.configuration();
    const bool ready = entry && entry->processor && !outdated && !entry->processor->playbackFailed();
    const auto error = outdated && !loading && slot && !slot->bypass
        ? String("Audio device changed. Retry the instrument or start preview to prepare it again.")
        : entry ? entry->error : String{};
    fields->setProperty("loading", loading);
    fields->setProperty("ready", ready);
    fields->setProperty("generation", static_cast<juce::int64>(entry ? entry->generation : 0));
    fields->setProperty("status", slot && slot->bypass ? "bypassed"
        : loading ? (entry->restoring ? "restoring" : "loading")
        : entry && entry->missing ? "missing" : error.isNotEmpty() ? "failed"
        : ready ? "ready" : slot ? "pending" : "none");
    fields->setProperty("error", error);
    fields->setProperty("name", slot ? (slot->name.isNotEmpty() ? slot->name : slot->identifier) : String{});
    fields->setProperty("vendor", slot ? slot->vendor : String{});
    fields->setProperty("format", slot ? slot->format : String{});
    fields->setProperty("bypass", slot && slot->bypass);
    fields->setProperty("fallback", slot && slot->previewDrums ? "Drums" : "Bass");
    return state;
}
}
