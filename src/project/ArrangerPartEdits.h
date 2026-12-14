#pragma once

#include "ProjectDocument.h"
#include "StylePartsFile.h"
#include <span>

namespace keys::project
{
struct PartSnapshot
{
    StylePart part;
    std::vector<std::uint8_t> state;
};

// A caller may supply a fresh, detached processor capture. When unavailable,
// use the saved opaque preset bytes from the project without resolving the plugin.
inline juce::Result snapshotArrangerPart(PartSnapshot& output, const ProjectDocument& document,
    TrackId trackId, InstanceId instanceId, RevisionId revisionId,
    std::optional<PartInstrument> localSound = {},
    std::optional<std::span<const std::uint8_t>> captured = {})
{
    using juce::Result;
    if (const auto valid = document.validate(); valid.failed())
        return valid;
    const auto* track = findById(document.tracks, trackId);
    const auto* clip = document.clips.find(instanceId);
    if (!track || track->kind != TrackKind::midi || !clip
        || std::none_of(document.arrangement.begin(), document.arrangement.end(), [&](const auto& placement)
            { return placement.track == trackId && placement.instance == instanceId; }))
        return Result::fail("Select a MIDI clip on the source track");
    const auto revision = document.clips.current(clip->content);
    const auto* midi = revision && revision->data ? std::get_if<MidiSource>(revision->data.get()) : nullptr;
    if (!midi || revision->id != revisionId || !clip->length || clip->offset > revision->length
        || clip->length > revision->length - clip->offset)
        return Result::fail("The clip revision or trim changed");

    PartSnapshot next;
    auto& part = next.part;
    part.name = track->name.substring(0, 64).toStdString();
    if (part.name.empty())
        part.name = "MIDI Part";
    part.length = clip->length;
    part.mixer = {track->mixer.gain, track->mixer.pan, track->mixer.mute, track->mixer.solo};
    if (localSound && (*localSound == PartInstrument::drums || *localSound == PartInstrument::bass))
        part.instrument = *localSound;
    else if (track->instrumentSlot)
    {
        const auto& plugin = *track->instrumentSlot;
        part.instrument = PartInstrument::hosted;
        part.format = plugin.format.toStdString();
        part.identifier = plugin.identifier.toStdString();
        part.pluginName = plugin.name.toStdString();
        part.version = plugin.version.toStdString();
        part.vendor = plugin.vendor.toStdString();
        part.bypass = plugin.bypass;
        if (!captured && plugin.state != PluginStateId{})
        {
            const auto* state = findById(document.pluginStates, plugin.state);
            if (!state)
                return Result::fail("The source instrument state is missing");
            captured = std::span(static_cast<const std::uint8_t*>(state->bytes.getData()), state->bytes.getSize());
        }
        if (captured && !captured->empty())
        {
            if (captured->size() > style::maxStateBytes)
                return Result::fail("Instrument state exceeds 4 MiB");
            next.state.assign(captured->begin(), captured->end());
        }
    }
    else if (track->instrument == Instrument::bass || track->instrument == Instrument::drums)
        part.instrument = track->instrument == Instrument::bass ? PartInstrument::bass : PartInstrument::drums;
    else
        return Result::fail("Choose a local sound for this MIDI clip");

    const auto end = clip->offset + clip->length;
    for (const auto& note : midi->notes)
    {
        const auto release = std::uint64_t{note.tick} + note.length;
        if (note.tick >= end || release <= clip->offset)
            continue;
        if (part.notes.size() >= style::maxPartEvents)
            return Result::fail("Part event limit exceeded");
        const auto attack = std::max(note.tick, clip->offset);
        part.notes.push_back({note.id, attack - clip->offset, static_cast<std::uint32_t>(std::min<std::uint64_t>(release, end) - attack),
                              note.channel, note.pitch, note.velocity});
    }
    for (const auto& event : midi->events)
        if (event.tick >= clip->offset && event.tick < end)
        {
            if (part.notes.size() + part.events.size() >= style::maxPartEvents)
                return Result::fail("Part event limit exceeded");
            part.events.push_back({event.id, event.tick - clip->offset, event.status, event.data1, event.data2});
        }
    const auto byTick = [](const auto& a, const auto& b) { return a.tick < b.tick; };
    std::stable_sort(part.notes.begin(), part.notes.end(), byTick);
    std::stable_sort(part.events.begin(), part.events.end(), byTick);
    // Validate the detached snapshot with a temporary identity.
    style::Parts validation;
    part.id = PartId{++validation.highWater};
    if (!next.state.empty())
    {
        part.state = part.id;
        validation.states.push_back({part.id, next.state});
    }
    validation.sections[0].push_back(part);
    if (const auto result = style::validateParts(validation); result.failed())
        return result;
    part.id = part.state = {};
    output = std::move(next);
    return Result::ok();
}

class ArrangerPartEdits
{
public:
    explicit ArrangerPartEdits(StyleTimeline& document) : style(document) {}

    // Omit the target to add a new part. Only an explicitly named ID is replaced.
    juce::Result assign(Section section, PartSnapshot snapshot, PartId target = {})
    {
        using juce::Result;
        if (!validSection(section))
            return Result::fail("Invalid destination section");
        auto next = style.parts;
        auto& entries = next.sections[section];
        auto found = std::find_if(entries.begin(), entries.end(), [target](const auto& part) { return part.id == target; });
        if (target == PartId{})
        {
            if (next.highWater == std::numeric_limits<std::uint32_t>::max())
                return Result::fail("Part ID space exhausted");
            target = PartId{++next.highWater};
        }
        else if (found != entries.end())
            snapshot.part.mixer = found->mixer;
        else
        {
            const auto lane = legacyLane(section, target);
            if (!lane)
                return Result::fail("The replacement part is no longer in this section");
            snapshot.part.mixer = next.legacyMix[section][*lane].value_or(StylePartMixer{});
        }
        snapshot.part.id = target;
        snapshot.part.state = snapshot.state.empty() ? PartId{} : target;
        eraseState(next, target);
        if (!snapshot.state.empty())
            next.states.push_back({target, std::move(snapshot.state)});
        if (found == entries.end())
            entries.push_back(std::move(snapshot.part));
        else
            *found = std::move(snapshot.part);
        return commit(std::move(next));
    }

    enum class Removal { addedPart, legacyOverride };

    juce::Result remove(Section section, PartId target, Removal action)
    {
        if (!validSection(section) || target == PartId{})
            return juce::Result::fail("Invalid destination part");
        if (legacyLane(section, target).has_value() != (action == Removal::legacyOverride))
            return juce::Result::fail("The part no longer matches the requested action");
        auto next = style.parts;
        if (!std::erase_if(next.sections[section], [target](const auto& part) { return part.id == target; }))
            return juce::Result::fail("Choose an added part or a legacy override");
        eraseState(next, target);
        return commit(std::move(next));
    }

    bool undo() { return applied && exchange(); }
    bool redo() { return !applied && exchange(); }
    // The owner calls this when replacing the style or mutating its parts externally.
    void invalidate() { history.reset(); applied = false; }

private:
    bool validSection(Section section) const
    {
        if (section < 0 || section >= sectionCount)
            return false;
        const auto range = style.assignments[section];
        return range.first >= 0 && range.last >= range.first && std::size_t(range.last) < style.bars.size();
    }

    static std::optional<unsigned> legacyLane(Section section, PartId id)
    {
        for (unsigned lane = 0; lane < trackCount; ++lane)
            if (style::Parts::legacyId(section, lane) == id)
                return lane;
        return {};
    }

    static void eraseState(style::Parts& parts, PartId id)
    {
        std::erase_if(parts.states, [id](const auto& state) { return state.id == id; });
    }

    juce::Result commit(style::Parts next)
    {
        if (const auto result = style::validateParts(next); result.failed())
            return result;
        history = std::move(style.parts);
        style.parts = std::move(next);
        applied = true;
        return juce::Result::ok();
    }

    bool exchange()
    {
        if (!history)
            return false;
        const auto highWater = std::max(history->highWater, style.parts.highWater);
        std::swap(*history, style.parts);
        style.parts.highWater = history->highWater = highWater;
        applied = !applied;
        return true;
    }

    StyleTimeline& style;
    std::optional<style::Parts> history; // One bounded assignment transaction.
    bool applied = false;
};
}
