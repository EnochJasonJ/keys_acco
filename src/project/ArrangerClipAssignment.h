#pragma once

#include "ProjectDocument.h"
#include "StyleTimeline.h"
#include <algorithm>

namespace keys::project
{
inline juce::Result assignDrumClip(StyleTimeline& style, Section section, const ClipInstance& clip,
                                   const ClipRevision& revision)
{
    const auto* source = std::get_if<MidiSource>(revision.data.get());
    if (!source || !source->events.empty())
        return juce::Result::fail("Only MIDI notes are supported in arranger drum patterns");
    if (section < 0 || section >= sectionCount)
        return juce::Result::fail("Unknown arranger section");
    const auto range = style.assignments[section];
    if (range.first < 0 || range.last < range.first || range.last >= static_cast<int>(style.bars.size()))
        return juce::Result::fail("The destination range is invalid");
    for (int i = 0; i < sectionCount; ++i)
        if (i != section && style.assignments[i].first <= range.last && style.assignments[i].last >= range.first)
            return juce::Result::fail("The destination shares bars with another section");

    const auto length = static_cast<unsigned>((range.last - range.first + 1) * StyleTimeline::ticksPerBar);
    if (!clip.loop)
        return juce::Result::fail("Select a looping MIDI clip");
    if (clip.length != length || clip.offset > revision.length || clip.length > revision.length - clip.offset)
        return juce::Result::fail("The clip window must match the section length in whole bars");

    const auto first = range.first * StyleTimeline::ticksPerBar;
    const auto end = first + static_cast<int>(length);
    std::vector<StyleNote> notes;
    for (const auto& note : style.notes)
    {
        const auto release = static_cast<std::int64_t>(note.tick) + note.length;
        if (note.track != drumsTrack || note.tick >= end || release <= first)
            notes.push_back(note);
        else if (note.tick < first || release > end)
            return juce::Result::fail("A drum note crosses the destination boundary");
    }

    const auto sourceEnd = clip.offset + length;
    bool copied = false;
    for (const auto& note : source->notes)
    {
        if (note.tick >= revision.length || note.length == 0 || note.length > revision.length - note.tick
            || note.pitch < 0 || note.pitch > 127 || note.velocity < 1 || note.velocity > 127
            || note.channel < 1 || note.channel > 16)
            return juce::Result::fail("The clip contains an invalid note");
        const auto start = std::max(clip.offset, note.tick);
        const auto release = std::min(sourceEnd, note.tick + note.length);
        if (start >= release)
            continue;
        if (notes.size() >= StyleTimeline::maxNotes)
            return juce::Result::fail("The assignment exceeds the style note limit");
        notes.push_back({drumsTrack, first + static_cast<int>(start - clip.offset),
                         static_cast<int>(release - start), note.pitch, note.velocity});
        copied = true;
    }
    if (!copied)
        return juce::Result::fail("Draw at least one note inside the clip window");
    style.notes = std::move(notes);
    for (int bar = range.first; bar <= range.last; ++bar)
        style.bars[bar].recordedTracks |= 1u << drumsTrack;
    return juce::Result::ok();
}
}
