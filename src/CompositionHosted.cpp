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

struct InstrumentData
{
    Instrument kind;
    ChordMode chord;
    std::optional<PluginSlot> slot;
    juce::MemoryBlock bytes;
};

InstrumentData instrumentData(const ProjectDocument& document, const Track& track)
{
    const auto* state = track.instrumentSlot ? findById(document.pluginStates, track.instrumentSlot->state) : nullptr;
    return {track.instrument, track.chord, track.instrumentSlot, state ? state->bytes : juce::MemoryBlock{}};
}

Result applyInstrumentData(ProjectDocument& document, TrackId id, const InstrumentData& sound)
{
    auto* track = trackFor(document, id);
    if (!track)
        return Result::fail("The track changed");
    const auto previous = track->instrumentSlot ? track->instrumentSlot->state : PluginStateId{};
    track->instrument = sound.kind;
    track->chord = sound.chord;
    track->instrumentSlot = sound.slot;
    if (track->instrumentSlot)
    {
        auto& slot = *track->instrumentSlot;
        slot.state = previous;
        if (const auto result = setState(document, slot, sound.bytes); result.failed())
            return result;
        document.pluginIdHighWater = std::max(document.pluginIdHighWater, static_cast<std::uint32_t>(slot.id));
    }
    else if (previous != PluginStateId{} && !referencesState(document, previous))
        std::erase_if(document.pluginStates, [previous](const auto& state) { return state.id == previous; });
    return document.validate();
}

bool effectTrack(const Track& track)
{
    return track.kind == TrackKind::midi && (track.instrument == Instrument::bass
        || track.instrument == Instrument::drums || track.instrument == Instrument::plugin);
}

bool roomForEffect(const ProjectDocument& document)
{
    std::size_t count = 0;
    for (const auto& track : document.tracks)
        count += track.inserts.size();
    return count < plugins::maxProjectEffects;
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
    stopArrangement();
    if (previewInstrument || (preview && !effects.empty()))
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
    for (auto& [id, entry] : effects)
    {
        if (!entry.processor || (only != TrackId{} && entry.track != only))
            continue;
        auto* track = trackFor(candidate, entry.track);
        if (!track)
            continue;
        const auto slot = std::ranges::find(track->inserts, id, &PluginSlot::id);
        if (slot == track->inserts.end())
            continue;
        juce::MemoryBlock bytes;
        if (const auto result = readState(entry.processor->processor(), bytes); result.failed())
            return Result::fail(slot->name + ": " + result.getErrorMessage());
        const auto* previous = findById(candidate.pluginStates, slot->state);
        if (previous ? previous->bytes == bytes : bytes.isEmpty())
            continue;
        if (const auto result = setState(candidate, *slot, std::move(bytes)); result.failed())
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

Result Composition::captureTrackForRemoval(ProjectDocument& candidate, TrackId id)
{
    const auto entry = instruments.find(id);
    if (entry == instruments.end() || !entry->second.processor)
        return Result::ok();
    bool modified = false;
    return captureInstrumentState(candidate, modified, id);
}

Result Composition::execute(const application::AssignMidiInstrument& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    const auto* track = findById(document.tracks, command.track);
    const auto entry = instruments.find(command.track);
    if (!track || track->kind != TrackKind::midi
        || (entry == instruments.end() ? 0 : entry->second.generation) != command.generation)
        return Result::fail("The instrument slot changed. Select the track again.");
    if (command.cancel)
    {
        if (entry == instruments.end() || !entry->second.loading || entry->second.restoring)
            return Result::fail("There is no pending replacement");
        auto& runtime = entry->second;
        runtime.generation = ++instrumentGeneration;
        runtime.pending.reset();
        runtime.loading = false;
        runtime.requested.clear();
        runtime.error.clear();
        changed();
        return Result::ok();
    }
    if (instrumentEditBlocked())
        return Result::fail("Stop playback before changing an instrument");
    const bool loading = entry != instruments.end() && entry->second.loading;
    if (command.instrument == Instrument::plugin)
    {
        if (track->instrumentSlot && track->instrumentSlot->format == command.format
            && track->instrumentSlot->identifier == command.identifier)
        {
            if (loading && !entry->second.restoring)
            {
                auto cancellation = command;
                cancellation.cancel = true;
                return execute(cancellation);
            }
            return Result::ok();
        }
        const auto choice = lookupInstrument(command.format, command.identifier);
        if (!choice)
            return Result::fail("The selected instrument is unavailable");
        const auto queued = enqueueInstrument(command.track, command.format, command.identifier, false);
        if (queued.wasOk())
        {
            instruments.at(command.track).requested = choice->name;
            changed();
        }
        return queued;
    }
    if (command.instrument != Instrument::bass && command.instrument != Instrument::drums)
        return Result::fail("Choose an instrument");
    if (track->instrument == command.instrument)
    {
        if (loading && !entry->second.restoring)
        {
            auto cancellation = command;
            cancellation.cancel = true;
            return execute(cancellation);
        }
        return Result::ok();
    }
    auto replacement = *track;
    replacement.instrument = command.instrument;
    if (command.instrument == Instrument::drums)
        replacement.chord = ChordMode::fixed;
    replacement.instrumentSlot.reset();
    if (const auto result = commitInstrumentAssignment(command.track, std::move(replacement), {}); result.failed())
        return result;
    auto& runtime = instruments[command.track];
    runtime.editor.reset();
    runtime.processor.reset();
    runtime = {};
    runtime.generation = ++instrumentGeneration;
    changed();
    return Result::ok();
}

Result Composition::commitInstrumentAssignment(TrackId id, Track replacement, juce::MemoryBlock bytes)
{
    if (instrumentEditBlocked())
        return Result::fail("Stop playback before changing an instrument");
    const auto* current = findById(document.tracks, id);
    if (!current)
        return Result::fail("The track changed");
    auto before = instrumentData(document, *current);
    if (const auto it = instruments.find(id); it != instruments.end() && it->second.processor && before.slot)
        if (const auto result = readState(it->second.processor->processor(), before.bytes); result.failed())
            return result;
    InstrumentData after{replacement.instrument, replacement.chord, replacement.instrumentSlot, std::move(bytes)};
    auto candidate = document;
    if (const auto result = applyInstrumentData(candidate, id, after); result.failed())
        return result;
    document = std::move(candidate);
    service->rememberStructuralEdit([this, id, before = std::move(before), after = std::move(after)](bool forward) mutable {
        if (instrumentEditBlocked())
            return Result::fail("Stop playback before changing an instrument");
        auto& leaving = forward ? before : after;
        const auto& entering = forward ? after : before;
        const auto* track = findById(document.tracks, id);
        if (!track)
            return Result::fail("The track changed");
        auto saved = instrumentData(document, *track);
        // Bypass and state saves may update the live assignment outside history.
        if (saved.kind != leaving.kind || bool(saved.slot) != bool(leaving.slot)
            || (saved.slot && (saved.slot->id != leaving.slot->id || saved.slot->format != leaving.slot->format
                || saved.slot->identifier != leaving.slot->identifier)))
            return Result::fail("The instrument assignment changed");
        if (const auto it = instruments.find(id); it != instruments.end() && it->second.processor && saved.slot)
            if (const auto result = readState(it->second.processor->processor(), saved.bytes); result.failed())
                return result;
        auto next = document;
        if (const auto result = applyInstrumentData(next, id, entering); result.failed())
            return result;
        document = std::move(next);
        leaving = std::move(saved);
        auto& runtime = instruments[id];
        runtime.editor.reset();
        runtime.processor.reset();
        runtime = {};
        runtime.generation = ++instrumentGeneration;
        if (entering.slot && !entering.slot->bypass)
        {
            const auto queued = enqueueInstrument(id, entering.slot->format, entering.slot->identifier, true);
            if (queued.failed())
                runtime.error = queued.getErrorMessage();
        }
        return Result::ok();
    });
    quitRequest.modified();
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
    entry.requested.clear();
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

std::optional<juce::PluginDescription> Composition::lookupInstrument(const String& format, const String& identifier) const
{
    if (!pluginLookup || (format != "VST3" && format != "AU") || identifier.isEmpty())
        return {};
    juce::PluginDescription description;
    const auto xml = juce::parseXML(pluginLookup(format, identifier));
    if (!xml || !description.loadFromXml(*xml) || !description.isInstrument
        || description.pluginFormatName != (format == "AU" ? "AudioUnit" : "VST3")
        || plugins::stableIdentifier(description) != identifier)
        return {};
    return description;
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
        const auto resolved = lookupInstrument(format, identifier);
        if (!resolved)
        {
            entry.loading = false;
            entry.requested.clear();
            entry.missing = true;
            entry.error = "Instrument missing or unavailable. Built-in preview is available.";
            changed();
            continue;
        }
        const auto* stored = intent.restore && slot ? findById(document.pluginStates, slot->state) : nullptr;
        if ((stored && stored->bytes.getSize() > stateLimit) || !ensureAudio())
        {
            entry.loading = false;
            entry.requested.clear();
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
        const auto& description = *resolved;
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
                    target.requested.clear();
                    changed();
                    scheduleInstrumentLoads();
                };
                const auto& previous = current->instrumentSlot;
                if ((previous ? previous->id : PluginId{}) != expected
                    || (previous && (previous->format != expectedFormat || previous->identifier != expectedIdentifier))
                    || (intent.restore && (!previous || previous->bypass || previous->state != expectedState)))
                    return finish("The instrument slot changed while loading");
                if (config != audio.configuration() || (target.processor && (arrangementActive() || previewInstrument == target.processor.get()))
                    || (!intent.restore && (preview || arrangementActive() || choosing || quitRequest.pending()
                        || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))))
                    return finish("Playback or the audio device changed while loading. Retry while stopped.");
                if (!result.lease)
                {
                    target.missing = result.status == plugins::PluginLoadStatus::missing;
                    return finish(result.error.isNotEmpty() ? result.error : "Could not load instrument");
                }

                const auto& processor = result.lease->processor();
                if (!plugins::supportedInstrumentLayout(processor))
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
                    auto replacement = *current;
                    auto& slot = replacement.instrumentSlot;
                    auto highest = document.pluginIdHighWater;
                    visitSlots(document, [&](const PluginSlot& item)
                    {
                        highest = std::max(highest, static_cast<std::uint32_t>(item.id));
                    });
                    if (!slot && highest == std::numeric_limits<std::uint32_t>::max())
                        return finish("Instrument slot identity space exhausted");
                    const bool drums = replacement.instrument == Instrument::drums || (slot && slot->previewDrums);
                    slot = PluginSlot{slot ? slot->id : static_cast<PluginId>(highest + 1), intent.identity.format,
                        intent.identity.identifier, description.version, slot ? slot->state : PluginStateId{}, false,
                        description.name, description.manufacturerName, drums};
                    replacement.instrument = Instrument::plugin;
                    replacement.chord = ChordMode::fixed;
                    if (const auto result = commitInstrumentAssignment(id, std::move(replacement), std::move(bytes)); result.failed())
                        return finish(result.getErrorMessage());
                    target.generation = ++instrumentGeneration;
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
    fields->setProperty("requested", entry ? entry->requested : String{});
    fields->setProperty("name", slot ? (slot->name.isNotEmpty() ? slot->name : slot->identifier) : String{});
    fields->setProperty("vendor", slot ? slot->vendor : String{});
    fields->setProperty("format", slot ? slot->format : String{});
    fields->setProperty("bypass", slot && slot->bypass);
    fields->setProperty("fallback", slot && slot->previewDrums ? "Drums" : "Bass");
    return state;
}

juce::var Composition::effectState(TrackId id) const
{
    juce::Array<var> rows;
    if (const auto* track = findById(document.tracks, id))
        for (const auto& slot : track->inserts)
        {
            const auto runtime = effects.find(slot.id);
            const auto* entry = runtime == effects.end() ? nullptr : &runtime->second;
            var row(new juce::DynamicObject);
            auto* fields = row.getDynamicObject();
            fields->setProperty("id", static_cast<juce::int64>(slot.id));
            fields->setProperty("name", slot.name.isNotEmpty() ? slot.name : slot.identifier);
            fields->setProperty("bypass", slot.bypass);
            fields->setProperty("status", slot.bypass ? String("Bypassed") : !entry
                ? String("Not prepared") : entry->processor && entry->device != audio.configuration()
                ? String("Device changed. Retry the effect.") : entry->processor && entry->processor->playbackFailed()
                ? String("Processing failed. Retry the effect.") : entry->status);
            rows.add(row);
        }
    return rows;
}

Result Composition::applyEffectSlot(TrackId id, PluginSlot descriptor, const juce::MemoryBlock& bytes,
                                    std::size_t index, bool insert)
{
    auto candidate = document;
    auto* track = trackFor(candidate, id);
    if (!track)
        return Result::fail("The track changed");
    auto found = std::ranges::find(track->inserts, descriptor.id, &PluginSlot::id);
    if (insert)
    {
        if (found != track->inserts.end() || index > track->inserts.size())
            return Result::fail("The effect chain changed");
        descriptor.state = {};
        if (const auto result = setState(candidate, descriptor, bytes); result.failed())
            return result;
        candidate.pluginIdHighWater = std::max(candidate.pluginIdHighWater, static_cast<std::uint32_t>(descriptor.id));
        track->inserts.insert(track->inserts.begin() + static_cast<std::ptrdiff_t>(index), descriptor);
    }
    else
    {
        if (found == track->inserts.end())
            return Result::fail("The effect chain changed");
        const auto old = found->state;
        track->inserts.erase(found);
        if (old != PluginStateId{} && !referencesState(candidate, old))
            std::erase_if(candidate.pluginStates, [old](const auto& state) { return state.id == old; });
    }
    if (const auto valid = candidate.validate(); valid.failed())
        return valid;
    stop();
    document = std::move(candidate);
    if (!insert)
        effects.erase(descriptor.id);
    return Result::ok();
}

void Composition::clearTrackEffects(TrackId id)
{
    effectAdds.erase(id);
    std::erase_if(effects, [id](const auto& item) { return item.second.track == id; });
}

void Composition::restoreEffects(TrackId only)
{
    // Saved files may contain more slots than the currently qualified render budget.
    // Keep every descriptor but limit automatic preparation.
    std::vector<std::pair<TrackId, PluginSlot>> pending;
    for (const auto& track : document.tracks)
    {
        if (!effectTrack(track) || (only != TrackId{} && track.id != only))
            continue;
        for (const auto& slot : std::span(track.inserts).first(std::min(track.inserts.size(), plugins::maxTrackEffects)))
            if (!slot.bypass && pending.size() + effects.size() < plugins::maxProjectEffects)
                pending.emplace_back(track.id, slot);
    }
    for (auto& [track, slot] : pending)
        loadEffect(track, std::move(slot), true);
}

void Composition::loadEffect(TrackId track, PluginSlot descriptor, bool existing)
{
    const auto format = descriptor.format;
    const auto identifier = descriptor.identifier;
    const auto generation = ++effectGeneration;
    const auto projectEpoch = epoch;
    std::optional<juce::PluginDescription> description;
    if (effectLookup)
        if (const auto xml = juce::parseXML(effectLookup(format, identifier)))
        {
            juce::PluginDescription candidate;
            if (candidate.loadFromXml(*xml) && !candidate.isInstrument && plugins::stableIdentifier(candidate) == identifier
                && candidate.pluginFormatName == (format == "AU" ? "AudioUnit" : "VST3"))
                description = candidate;
        }
    if (!existing && description)
    {
        descriptor.name = description->name;
        descriptor.vendor = description->manufacturerName;
        descriptor.version = description->version;
    }
    if (existing)
    {
        if (effects.size() >= plugins::maxProjectEffects && !effects.contains(descriptor.id))
            return;
        auto& entry = effects[descriptor.id];
        entry.track = track;
        entry.generation = generation;
        entry.status = "Preparing effect";
    }
    else
        effectAdds[track] = generation;

    auto completion = [this, life = std::weak_ptr<bool>(alive), track, descriptor, existing,
                       generation, projectEpoch](plugins::PluginLoadResult loaded) mutable
    {
        if (life.expired() || epoch != projectEpoch)
            return;
        if (existing)
        {
            const auto entry = effects.find(descriptor.id);
            if (entry == effects.end() || entry->second.generation != generation)
                return;
        }
        else
        {
            const auto pending = effectAdds.find(track);
            if (pending == effectAdds.end() || pending->second != generation)
                return;
            effectAdds.erase(pending);
        }
        const auto fail = [&](String error)
        {
            if (existing)
                effects[descriptor.id].status = std::move(error);
            else
                effectError = std::move(error);
            changed();
        };
        const auto* current = findById(document.tracks, track);
        if (!current || !effectTrack(*current))
            return fail("The destination track changed");
        if (!loaded.lease || loaded.status != plugins::PluginLoadStatus::prepared)
            return fail(loaded.error.isNotEmpty() ? loaded.error : String("Effect could not be prepared"));
        const auto config = audio.configuration();
        auto processor = std::make_unique<plugins::HostedEffect>(std::move(loaded.lease), config.rate, config.frames);
        unsigned latency = 0, tail = 0;
        if (!processor->readTiming(latency, tail))
            return fail("Effect layout, fixed latency or tail exceeds the playback limits");
        if (existing)
        {
            const auto saved = std::ranges::find(current->inserts, descriptor.id, &PluginSlot::id);
            if (saved == current->inserts.end() || saved->bypass || saved->format != descriptor.format
                || saved->identifier != descriptor.identifier || saved->state != descriptor.state)
                return fail("The saved effect slot changed");
            auto& entry = effects[descriptor.id];
            if (entry.processor)
                stop();
            entry.editor.reset();
            entry.processor = std::move(processor);
            entry.device = config;
            entry.status = "Ready";
            changed();
            return;
        }

        if (choosing || quitRequest.pending() || current->inserts.size() >= plugins::maxTrackEffects || !roomForEffect(document))
            return fail("The effect could not be added after the project or chain changed");
        juce::MemoryBlock bytes;
        if (const auto result = readState(processor->processor(), bytes); result.failed())
            return fail(result.getErrorMessage());
        auto highest = document.pluginIdHighWater;
        visitSlots(document, [&](const PluginSlot& slot) { highest = std::max(highest, static_cast<std::uint32_t>(slot.id)); });
        if (highest == std::numeric_limits<std::uint32_t>::max())
            return fail("Effect identity space exhausted");
        descriptor.id = PluginId{highest + 1};
        const auto index = current->inserts.size();
        if (const auto result = applyEffectSlot(track, descriptor, bytes, index, true); result.failed())
            return fail(result.getErrorMessage());
        effects.emplace(descriptor.id, EffectSlot{track, std::move(processor), {}, config, generation, "Ready"});
        service->rememberStructuralEdit([this, track, descriptor, bytes = std::move(bytes), index](bool forward)
        {
            const auto result = applyEffectSlot(track, descriptor, bytes, index, forward);
            if (result.wasOk() && forward && !descriptor.bypass)
            {
                const auto* currentTrack = findById(document.tracks, track);
                loadEffect(track, *std::ranges::find(currentTrack->inserts, descriptor.id, &PluginSlot::id), true);
            }
            return result;
        });
        quitRequest.modified();
        effectError.clear();
        changed();
    };

    const auto* state = existing ? findById(document.pluginStates, descriptor.state) : nullptr;
    if (!description || (state && state->bytes.getSize() > stateLimit) || !ensureAudio())
    {
        const auto error = !description ? "Effect is missing. Track will play dry at this slot."
            : state && state->bytes.getSize() > stateLimit ? "Saved effect state exceeds 4 MiB" : "Audio output is unavailable";
        completion({plugins::PluginLoadStatus::missing, error, {}});
        return;
    }
    const auto device = audio.configuration();
    if (device.frames == 0 || device.frames > engine::maxFrames)
    {
        completion({plugins::PluginLoadStatus::preparationFailed, "Unsupported effect device block size", {}});
        return;
    }
    if (effectJobs >= plugins::maxProjectEffects)
    {
        completion({plugins::PluginLoadStatus::preparationFailed, "Effect loader busy. Retry when preparation finishes.", {}});
        return;
    }
    const auto bytes = state ? state->bytes : juce::MemoryBlock{};
    ++effectJobs;
    changed();
    pluginLoader({{format, identifier}, description, static_cast<double>(device.rate), static_cast<int>(device.frames),
                  false, bytes, true},
        [this, life = std::weak_ptr<bool>(alive), device, done = std::move(completion)](plugins::PluginLoadResult result) mutable
        {
            if (life.expired())
                return;
            --effectJobs;
            if (device != audio.configuration())
                done({plugins::PluginLoadStatus::preparationFailed, "Device changed while preparing effect", {}});
            else
                done(std::move(result));
        });
}

Result Composition::editEffect(const String& action, const var& value)
{
    using IdInt = juce::int64;
    const auto trackNumber = static_cast<IdInt>(value["track"]);
    const auto slotNumber = static_cast<IdInt>(value["slot"]);
    if (trackNumber <= 0 || trackNumber > UINT32_MAX || slotNumber < 0 || slotNumber > UINT32_MAX)
        return Result::fail("Invalid effect target ID");
    const auto trackID = TrackId{static_cast<std::uint32_t>(trackNumber)};
    const auto slotID = PluginId{static_cast<std::uint32_t>(slotNumber)};
    auto* track = trackFor(document, trackID);
    if (!track || !effectTrack(*track))
        return Result::fail("Choose a MIDI instrument track");
    if (action == "addEffect")
    {
        if (effectAdds.contains(trackID) || track->inserts.size() >= plugins::maxTrackEffects || !roomForEffect(document))
            return Result::fail("An effect is pending or the insert limit was reached");
        const auto format = value["format"].toString(), identifier = value["identifier"].toString();
        if ((format != "AU" && format != "VST3") || identifier.isEmpty())
            return Result::fail("Choose a discovered AU or VST3 effect");
        effectError.clear();
        loadEffect(trackID, PluginSlot{{}, format, identifier}, false);
        return effectError.isEmpty() ? Result::ok() : Result::fail(effectError);
    }
    const auto found = std::ranges::find(track->inserts, slotID, &PluginSlot::id);
    if (found == track->inserts.end())
        return Result::fail("The effect slot changed");
    if (action == "retryEffect")
    {
        if (found->bypass)
            return Result::fail("Enable the effect before retrying");
        if (const auto entry = effects.find(slotID); entry != effects.end() && entry->second.status == "Preparing effect")
            return Result::fail("The effect is still preparing");
        loadEffect(trackID, *found, true);
        return Result::ok();
    }
    if (action == "effectEditor")
    {
        if (preview || arrangementActive())
            return Result::fail("Stop project playback before opening an effect editor");
        const auto entry = effects.find(slotID);
        if (entry == effects.end() || !entry->second.processor)
            return Result::fail("The effect is unavailable");
        auto& slot = entry->second;
        if (!slot.editor)
        {
            auto& processor = slot.processor->processor();
            auto editor = plugins::HostedInstrument::Editor(processor.hasEditor() ? processor.createEditorIfNeeded() : nullptr);
            if (!editor)
                editor.reset(new juce::GenericAudioProcessorEditor(processor));
            slot.editor = std::make_unique<InstrumentWindow>(found->name, std::move(editor));
        }
        slot.editor->setVisible(true);
        slot.editor->toFront(true);
        return Result::ok();
    }

    project::MidiEditService::StructuralEdit change;
    if (action == "removeEffect")
    {
        const auto descriptor = *found;
        const auto index = static_cast<std::size_t>(found - track->inserts.begin());
        const auto* saved = findById(document.pluginStates, found->state);
        juce::MemoryBlock bytes = saved ? saved->bytes : juce::MemoryBlock{};
        if (const auto entry = effects.find(slotID); entry != effects.end() && entry->second.processor)
        {
            stop();
            if (const auto result = readState(entry->second.processor->processor(), bytes); result.failed())
                return result;
        }
        change = [this, trackID, descriptor, bytes = std::move(bytes), index](bool forward)
        {
            const auto result = applyEffectSlot(trackID, descriptor, bytes, index, !forward);
            if (result.wasOk() && !forward && !descriptor.bypass)
            {
                const auto* restored = findById(document.tracks, trackID);
                loadEffect(trackID, *std::ranges::find(restored->inserts, descriptor.id, &PluginSlot::id), true);
            }
            return result;
        };
    }
    else if (action == "moveEffect")
    {
        const auto offset = static_cast<int>(value["direction"]);
        const auto from = found - track->inserts.begin();
        const auto to = from + offset;
        if ((offset != -1 && offset != 1) || to < 0 || to >= static_cast<std::ptrdiff_t>(track->inserts.size()))
            return Result::fail("Choose an adjacent effect slot");
        const auto neighbour = track->inserts[static_cast<std::size_t>(to)].id;
        change = [this, trackID, slotID, neighbour](bool)
        {
            auto* target = trackFor(document, trackID);
            if (!target)
                return Result::fail("The destination track changed");
            const auto a = std::ranges::find(target->inserts, slotID, &PluginSlot::id);
            const auto b = std::ranges::find(target->inserts, neighbour, &PluginSlot::id);
            if (a == target->inserts.end() || b == target->inserts.end() || std::abs(a - b) != 1)
                return Result::fail("The effect chain changed");
            stop();
            std::iter_swap(a, b);
            return Result::ok();
        };
    }
    else if (action == "bypassEffect")
    {
        if (!value["bypass"].isBool())
            return Result::fail("Invalid bypass state");
        const bool bypass = static_cast<bool>(value["bypass"]);
        if (found->bypass == bypass)
            return Result::ok();
        change = [this, trackID, slotID, bypass](bool forward)
        {
            auto* target = trackFor(document, trackID);
            if (!target)
                return Result::fail("The destination track changed");
            const auto slot = std::ranges::find(target->inserts, slotID, &PluginSlot::id);
            if (slot == target->inserts.end() || slot->bypass == (forward == bypass))
                return Result::fail("The effect chain changed");
            stop();
            slot->bypass = forward == bypass;
            const auto entry = effects.find(slotID);
            if (slot->bypass)
            {
                if (entry != effects.end() && !entry->second.processor)
                    effects.erase(entry);
            }
            else if (entry == effects.end() || !entry->second.processor)
                loadEffect(trackID, *slot, true);
            return Result::ok();
        };
    }
    if (!change)
        return Result::fail("Unknown effect operation");
    effectAdds.erase(trackID);
    if (const auto result = change(true); result.failed())
        return result;
    service->rememberStructuralEdit(std::move(change));
    quitRequest.modified();
    changed();
    return Result::ok();
}

plugins::EffectChain Composition::preparedEffects(const Track& track, DeviceRender::Configuration device, juce::StringArray& dry)
{
    plugins::EffectChain chain;
    if (!effectTrack(track))
        return chain;
    for (const auto& slot : track.inserts)
    {
        if (slot.bypass)
            continue;
        const auto entry = effects.find(slot.id);
        if (entry != effects.end())
            if (entry->second.editor)
                entry->second.editor->setVisible(false);
        if (entry == effects.end() || !entry->second.processor || entry->second.device != device
            || entry->second.processor->playbackFailed()
            || !chain.append(*entry->second.processor))
            dry.add(slot.name.isNotEmpty() ? slot.name : slot.identifier);
    }
    return chain;
}
}
