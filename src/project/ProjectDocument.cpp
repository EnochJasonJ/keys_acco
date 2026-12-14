#include "ProjectDocument.h"
#include "diagnostics/MidiEditTiming.h"
#include <cmath>
#include <set>

namespace keys::project
{
namespace
{
template <typename T>
bool validIds(const std::vector<T>& entries)
{
    std::set<decltype(T::id)> ids;
    for (const auto& entry : entries)
        if (entry.id == decltype(T::id){} || !ids.insert(entry.id).second)
            return false;
    return true;
}

bool fits(const ClipInstance& instance, const ClipRevision& revision) noexcept
{
    return instance.length > 0 && instance.offset <= revision.length
        && instance.length <= revision.length - instance.offset;
}

std::optional<std::uint32_t> validatedMidiWatermark(const MidiSource& midi, std::uint32_t length)
{
    const editing::EditTimer timing(editing::EditStage::validation);
    std::uint32_t previous = 0, highest = 0;
    bool increasing = true;
    const auto visitId = [&](std::uint32_t id)
    {
        if (id == 0 || id == previous)
            return false;
        increasing &= previous < id;
        previous = id;
        highest = std::max(highest, id);
        return true;
    };
    for (const auto& note : midi.notes)
        if (!visitId(note.id) || note.tick >= length || note.length == 0
            || note.length > length - note.tick || note.channel < 1 || note.channel > 16
            || note.pitch < 0 || note.pitch > 127 || note.velocity < 1 || note.velocity > 127)
            return {};
    for (const auto& event : midi.events)
    {
        const auto type = event.status & 0xf0;
        if (!visitId(event.id) || event.tick >= length
            || event.status < 0xa0 || event.status > 0xef || event.data1 < 0 || event.data1 > 127
            || event.data2 < 0 || event.data2 > 127
            || ((type == 0xc0 || type == 0xd0) && event.data2 != 0))
            return {};
    }
    if (!increasing)
    {
        // Older files and mixed notes/channel events can have arbitrary ID
        // order. Check exact uniqueness without changing either event stream.
        std::vector<std::uint32_t> ids;
        ids.reserve(midi.notes.size() + midi.events.size());
        for (const auto& note : midi.notes)
            ids.push_back(note.id);
        for (const auto& event : midi.events)
            ids.push_back(event.id);
        std::sort(ids.begin(), ids.end());
        if (std::adjacent_find(ids.begin(), ids.end()) != ids.end())
            return {};
    }
    return highest;
}

template <typename Enum>
bool validChoice(Enum value, Enum last) noexcept
{
    return static_cast<unsigned>(value) <= static_cast<unsigned>(last);
}

std::uint32_t maxMidiId(const MidiSource& midi) noexcept
{
    std::uint32_t highest = 0;
    for (const auto& note : midi.notes)
        highest = std::max(highest, note.id);
    for (const auto& event : midi.events)
        highest = std::max(highest, event.id);
    return highest;
}

bool validMixer(const Mixer& mixer)
{
    return std::isfinite(mixer.gain) && mixer.gain >= 0.0
        && std::isfinite(mixer.pan) && mixer.pan >= -1.0 && mixer.pan <= 1.0;
}

bool validLegacy(const LegacyPattern& pattern)
{
    if (pattern.bars.empty() || pattern.bars.size() > StyleTimeline::maxBars
        || pattern.notes.size() > StyleTimeline::maxNotes)
        return false;
    for (const auto& bar : pattern.bars)
        if ((bar.kick | bar.snare | bar.hat | bar.bass | bar.cutTails) > 255
            || bar.recordedTracks >= (1u << trackCount))
            return false;
    const auto limit = static_cast<int>(pattern.bars.size()) * StyleTimeline::ticksPerBar;
    for (const auto& note : pattern.notes)
        if (note.track < 0 || note.track >= trackCount || note.tick < 0 || note.tick >= limit
            || note.length <= 0 || note.length > limit - note.tick
            || note.pitch < 0 || note.pitch > 127 || note.velocity < 1 || note.velocity > 127)
            return false;
    return true;
}
}

ClipRevision::ClipRevision(RevisionId revision, std::uint32_t sourceLength, ClipData payload)
    : id(revision), length(sourceLength), data(std::make_shared<const ClipData>(std::move(payload)))
{
}

ClipRevision::ClipRevision(RevisionId revision, const ClipRevision& sharedSource)
    : id(revision), length(sharedSource.length), data(sharedSource.data)
{
}

const ClipContent* ClipLibrary::find(ContentId id) const noexcept { return findById(contents, id); }
const ClipInstance* ClipLibrary::find(InstanceId id) const noexcept { return findById(instances, id); }

std::shared_ptr<const ClipRevision> ClipLibrary::current(ContentId id) const noexcept
{
    if (const auto* content = find(id))
        for (const auto& revision : content->revisions)
            if (revision && revision->id == content->current)
                return revision;
    return {};
}

std::uint32_t ClipLibrary::midiIdHighWater(ContentId id) const noexcept
{
    const auto* content = find(id);
    if (!content)
        return 0;
    if (content->midiIdHighWater != 0)
        return content->midiIdHighWater;

    // Schema-1 files written before Stage 4 have no stored high-water mark.
    std::uint32_t highest = 0;
    for (const auto& revision : content->revisions)
        if (revision)
            if (const auto* midi = std::get_if<MidiSource>(revision->data.get()))
                highest = std::max(highest, maxMidiId(*midi));
    return highest;
}

juce::Result ClipLibrary::appendRevision(ContentId id, std::shared_ptr<const ClipRevision> revision)
{
    const auto content = std::find_if(contents.begin(), contents.end(), [id](const auto& entry) { return entry.id == id; });
    const auto previous = current(id);
    if (content == contents.end() || !revision || revision->id == RevisionId{} || !previous
        || revision->length == 0 || revision->data->index() != previous->data->index())
        return juce::Result::fail("Invalid clip revision or source kind");
    for (const auto& existing : content->revisions)
        if (existing && existing->id == revision->id)
            return juce::Result::fail("Duplicate clip revision ID");
    for (const auto& instance : instances)
        if (instance.content == id && !fits(instance, *revision))
            return juce::Result::fail("Clip revision would invalidate a linked instance");
    auto watermark = content->midiIdHighWater;
    if (const auto* midi = std::get_if<MidiSource>(revision->data.get()))
    {
        const auto highest = validatedMidiWatermark(*midi, revision->length);
        if (!highest)
            return juce::Result::fail("Invalid MIDI event in clip revision");
        watermark = std::max(midiIdHighWater(id), *highest);
    }
    content->revisions.push_back(revision);
    content->current = revision->id;
    content->midiIdHighWater = watermark;
    return juce::Result::ok();
}

juce::Result ClipLibrary::duplicateContent(ContentId source, ContentId destination)
{
    const auto revision = current(source);
    if (!revision || destination == ContentId{} || find(destination))
        return juce::Result::fail("Invalid source or duplicate destination content ID");
    constexpr RevisionId first{1};
    ClipContent duplicate { destination, find(source)->name, first,
                            { std::make_shared<const ClipRevision>(first, *revision) }, midiIdHighWater(source) };
    contents.push_back(std::move(duplicate));
    return juce::Result::ok();
}

juce::Result ProjectDocument::validate() const
{
    using juce::Result;
    if (!validIds(tracks) || !validIds(buses) || !validIds(pluginStates) || !validIds(assets)
        || !validIds(clips.contents) || !validIds(clips.instances) || !validIds(arrangement) || !validIds(scenes))
        return Result::fail("Zero or duplicate project ID");

    const auto* masterBus = findById(buses, master);
    if (masterBus == nullptr || masterBus->output != BusId{})
        return Result::fail("Missing master bus or master routes to another bus");
    std::set<PluginId> pluginIds;
    const auto validPlugin = [&](const PluginSlot& slot)
    {
        return slot.id != PluginId{} && pluginIds.insert(slot.id).second && slot.format.isNotEmpty()
            && slot.identifier.isNotEmpty() && (slot.state == PluginStateId{} || findById(pluginStates, slot.state));
    };
    for (const auto& bus : buses)
    {
        if ((bus.channels != 1 && bus.channels != 2) || !validMixer(bus.mixer)
            || !std::all_of(bus.inserts.begin(), bus.inserts.end(), validPlugin))
            return Result::fail("Invalid bus mixer, layout or plugin state reference");
        const auto* output = &bus;
        for (std::size_t hops = 0; output != nullptr && output != masterBus && hops < buses.size(); ++hops)
            output = findById(buses, output->output);
        if (output != masterBus)
            return Result::fail("Missing bus route or routing cycle");
    }
    for (const auto& track : tracks)
    {
        if (!validChoice(track.kind, TrackKind::audio) || !validChoice(track.instrument, Instrument::externalMidi)
            || !validChoice(track.chord, ChordMode::legacyBass) || !validChoice(track.monitoring, MonitorMode::on)
            || !findById(buses, track.output) || !validMixer(track.mixer) || track.midiChannel < 0
            || track.midiChannel > 16 || track.audioInput < 0 || track.audioChannels < 0 || track.audioChannels > 2
            || ((track.audioInput == 0) != (track.audioChannels == 0)))
            return Result::fail("Invalid track routing, input or mixer");
        if ((track.instrument == Instrument::plugin) != track.instrumentSlot.has_value()
            || (track.kind == TrackKind::audio && (track.instrument != Instrument::none || track.chord != ChordMode::fixed))
            || (track.chord == ChordMode::legacyBass && track.instrument != Instrument::bass && track.instrument != Instrument::externalMidi)
            || (track.instrumentSlot && !validPlugin(*track.instrumentSlot))
            || !std::all_of(track.inserts.begin(), track.inserts.end(), validPlugin))
            return Result::fail("Invalid track instrument, chord mode or plugin state reference");
    }

    for (const auto& asset : assets)
        if (asset.mediaReference.isEmpty() || asset.frames == 0 || asset.sampleRate == 0
            || (asset.channels != 1 && asset.channels != 2))
            return Result::fail("Invalid audio asset metadata");
    if (legacy && !validLegacy(*legacy))
        return Result::fail("Invalid legacy bar or MIDI payload");

    for (const auto& content : clips.contents)
    {
        const auto current = clips.current(content.id);
        if (!current)
            return Result::fail("Missing current clip revision");
        std::set<RevisionId> revisions;
        for (const auto& revision : content.revisions)
        {
            if (!revision || revision->id == RevisionId{} || !revisions.insert(revision->id).second
                || revision->length == 0 || revision->data->index() != current->data->index())
                return Result::fail("Invalid clip revision ID, length or source kind");
            if (const auto* midi = std::get_if<MidiSource>(revision->data.get()))
            {
                const auto highest = validatedMidiWatermark(*midi, revision->length);
                if (!highest || (content.midiIdHighWater != 0 && *highest > content.midiIdHighWater))
                    return Result::fail("Invalid MIDI event in clip revision");
            }
            else if (const auto* audio = std::get_if<AudioSource>(revision->data.get()))
            {
                const auto* asset = findById(assets, audio->asset);
                if (!asset || asset->frames != revision->length)
                    return Result::fail("Missing audio asset or mismatching source length");
            }
            else if (!validChoice(std::get<LegacySource>(*revision->data).lane, LegacyLane::bass)
                     || !legacy || revision->length != legacy->bars.size() * StyleTimeline::ticksPerBar)
                return Result::fail("Missing legacy pattern or mismatching source length");
        }
    }
    for (const auto& instance : clips.instances)
    {
        const auto revision = clips.current(instance.content);
        if (!revision || !fits(instance, *revision))
            return Result::fail("Missing clip content or invalid instance range");
    }

    const auto compatible = [&](const Track& track, InstanceId id)
    {
        const auto* instance = clips.find(id);
        if (!instance)
            return false;
        const auto revision = clips.current(instance->content);
        if (const auto* source = std::get_if<LegacySource>(revision->data.get()))
            return track.kind == TrackKind::midi
                && track.instrument == (source->lane == LegacyLane::drums ? Instrument::drums : Instrument::bass);
        return (track.kind == TrackKind::audio) == std::holds_alternative<AudioSource>(*revision->data);
    };
    for (const auto& placement : arrangement)
    {
        const auto* track = findById(tracks, placement.track);
        if (!validChoice(placement.timebase, Timebase::samples) || !track || !compatible(*track, placement.instance)
            || (track->kind == TrackKind::midi && placement.timebase != Timebase::ticks))
            return Result::fail("Missing arrangement reference or incompatible placement");
    }

    std::set<Section> legacySections;
    for (const auto& scene : scenes)
    {
        if (!validChoice(scene.role, SceneRole::ending) || !validChoice(scene.quantization, Quantization::sceneEnd)
            || scene.lengthTicks == 0 || (scene.legacySection
            && (!legacy || *scene.legacySection < 0 || *scene.legacySection >= sectionCount
                || !legacySections.insert(*scene.legacySection).second)))
            return Result::fail("Invalid scene length or legacy section");
        auto parent = scene.parent;
        for (std::size_t hops = 0; parent != SceneId{}; ++hops)
        {
            const auto* definition = findById(scenes, parent);
            if (!definition || hops >= scenes.size())
                return Result::fail("Missing scene parent or inheritance cycle");
            parent = definition->parent;
        }
        std::set<TrackId> slotTracks;
        for (const auto& slot : scene.slots)
        {
            const auto* track = findById(tracks, slot.track);
            if (!track || !slotTracks.insert(slot.track).second)
                return Result::fail("Missing or duplicate scene slot track");
            if (const auto* play = std::get_if<PlayClip>(&slot.action))
                if (!compatible(*track, play->instance))
                    return Result::fail("Missing or incompatible scene clip");
            if (!std::holds_alternative<Inherit>(slot.action) || scene.role == SceneRole::fill
                || scene.role == SceneRole::breakSection)
                continue;

            // The document can contain unassigned slots, but an explicit inherit needs a source.
            const Scene* owner = &scene;
            const SceneSlot* source = &slot;
            while (source && std::holds_alternative<Inherit>(source->action))
            {
                owner = findById(scenes, owner->parent);
                source = nullptr;
                if (owner)
                    for (const auto& candidate : owner->slots)
                        if (candidate.track == slot.track)
                        {
                            source = &candidate;
                            break;
                        }
            }
            if (!source)
                return Result::fail("Unresolved scene slot inheritance");
        }
    }
    return Result::ok();
}

std::shared_ptr<const ProjectDocument> ProjectDocument::snapshot() const
{
    return validate().wasOk() ? std::make_shared<const ProjectDocument>(*this) : nullptr;
}
}
