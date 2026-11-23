#pragma once

#include "StyleTimeline.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace keys::style
{
inline constexpr std::size_t maxStateBytes = 4 * 1024 * 1024;
inline constexpr std::size_t maxStyleBytes = 32 * 1024 * 1024;
inline constexpr std::size_t maxLegacyStyleBytes = 2 * 1024 * 1024;
inline constexpr std::size_t maxPartEvents = 16000, maxStyleEvents = 64000, maxHostedParts = 32;
inline constexpr std::size_t maxSectionParts = 8;
using Parts = StyleParts<sectionCount, trackCount>;

inline bool validMixer(const StylePartMixer& mixer)
{
    return std::isfinite(mixer.gain) && mixer.gain >= 0 && mixer.gain <= 16
        && std::isfinite(mixer.pan) && mixer.pan >= -1 && mixer.pan <= 1;
}

inline juce::Result validateParts(const Parts& parts)
{
    using juce::Result;
    if (parts.highWater < Parts::reserved || parts.states.size() > maxHostedParts)
        return Result::fail("Invalid part identity watermark or state count");
    std::set<PartId> ids, states;
    std::size_t eventCount = 0, hostedCount = 0, stateBytes = 0;
    for (const auto& state : parts.states)
    {
        if (state.id == PartId{} || state.bytes.empty() || state.bytes.size() > maxStateBytes
            || !states.insert(state.id).second)
            return Result::fail("Invalid part state");
        stateBytes += state.bytes.size();
        if (stateBytes > maxStyleBytes * 3 / 4)
            return Result::fail("Part states exceed the encoded style budget");
    }
    for (unsigned section = 0; section < sectionCount; ++section)
    {
        const auto& entries = parts.sections[section];
        if (entries.size() > maxSectionParts)
            return Result::fail("Too many parts in this section");
        auto total = entries.size() + trackCount;
        for (const auto& mix : parts.legacyMix[section])
            if (mix && !validMixer(*mix))
                return Result::fail("Invalid legacy part mixer");
        for (const auto& part : entries)
        {
            const auto id = static_cast<std::uint32_t>(part.id);
            if (id == 0 || id > parts.highWater || !ids.insert(part.id).second)
                return Result::fail("Invalid or duplicate part ID");
            if (id <= Parts::reserved)
            {
                if ((id - 1) / trackCount != section)
                    return Result::fail("Legacy override belongs to another section");
                --total;
            }
            if (part.name.empty() || part.name.size() > 256 || part.length == 0
                || !validMixer(part.mixer) || part.sourceRoot < 0 || part.sourceRoot > 11
                || part.notes.size() > maxPartEvents || part.events.size() > maxPartEvents - part.notes.size())
                return Result::fail("Invalid part data or part event limit exceeded");
            eventCount += part.notes.size() + part.events.size();
            if (eventCount > maxStyleEvents)
                return Result::fail("Style event limit exceeded");
            if (part.instrument == PartInstrument::hosted)
            {
                if (++hostedCount > maxHostedParts || (part.format != "VST3" && part.format != "AU")
                    || part.identifier.empty() || part.identifier.size() > 8192 || part.vendor.size() > 256
                    || part.version.size() > 256 || part.pluginName.size() > 256
                    || (part.state != PartId{} && (part.state != part.id || !states.erase(part.state))))
                    return Result::fail("Invalid hosted instrument or state reference");
            }
            else if ((part.instrument != PartInstrument::bass && part.instrument != PartInstrument::drums)
                     || !part.format.empty() || !part.identifier.empty() || !part.vendor.empty() || !part.version.empty()
                     || !part.pluginName.empty() || part.state != PartId{} || part.bypass)
                return Result::fail("Invalid built-in instrument");
            std::set<std::uint32_t> midiIds;
            std::uint32_t tick = 0;
            for (const auto& note : part.notes)
            {
                if (!note.id || !midiIds.insert(note.id).second || note.tick < tick || note.tick >= part.length
                    || !note.length || note.length > part.length - note.tick || note.channel < 1 || note.channel > 16
                    || note.pitch < 0 || note.pitch > 127 || note.velocity < 1 || note.velocity > 127)
                    return Result::fail("Invalid MIDI note in part");
                tick = note.tick;
            }
            tick = 0;
            for (const auto& event : part.events)
            {
                if (!event.id || !midiIds.insert(event.id).second || event.tick < tick || event.tick >= part.length
                    || event.status < 0xa0 || event.status > 0xef || event.data1 < 0 || event.data1 > 127
                    || event.data2 < 0 || event.data2 > 127
                    || ((event.status & 0xe0) == 0xc0 && event.data2 != 0))
                    return Result::fail("Invalid MIDI channel event in part");
                tick = event.tick;
            }
        }
        if (total > maxSectionParts)
            return Result::fail("Too many parts including the built-in lanes");
    }
    return states.empty() ? Result::ok() : Result::fail("Unreferenced part state");
}

inline juce::var encodeMixer(const StylePartMixer& mixer)
{
    return juce::Array<juce::var>{mixer.gain, mixer.pan, mixer.mute, mixer.solo};
}

inline juce::var encodeParts(const Parts& parts)
{
    using juce::var;
    const auto number = [](auto value) { return static_cast<juce::int64>(value); };
    juce::Array<var> sections, mixes, states;
    for (unsigned section = 0; section < sectionCount; ++section)
    {
        juce::Array<var> entries, mix;
        for (const auto& part : parts.sections[section])
        {
            juce::Array<var> notes, events;
            for (const auto& n : part.notes)
                notes.add(juce::Array<var>{number(n.id), number(n.tick), number(n.length), n.channel, n.pitch, n.velocity});
            for (const auto& e : part.events)
                events.add(juce::Array<var>{number(e.id), number(e.tick), e.status, e.data1, e.data2});
            entries.add(juce::Array<var>{number(part.id), juce::String(part.name), static_cast<int>(part.instrument),
                juce::String(part.format), juce::String(part.identifier), juce::String(part.vendor),
                juce::String(part.version), juce::String(part.pluginName), number(part.state),
                part.bypass, part.repeat, part.chordFollow, part.sourceRoot, number(part.length),
                encodeMixer(part.mixer), notes, events});
        }
        for (const auto& mixer : parts.legacyMix[section])
            mix.add(mixer ? encodeMixer(*mixer) : var{});
        sections.add(entries);
        mixes.add(mix);
    }
    for (const auto& state : parts.states)
        states.add(juce::Array<var>{number(state.id), juce::Base64::toBase64(state.bytes.data(), state.bytes.size())});
    return juce::Array<var>{number(parts.highWater), sections, mixes, states};
}

inline std::optional<std::uint32_t> unsignedField(const juce::var& value)
{
    if (!value.isInt() && !value.isInt64())
        return {};
    const auto number = static_cast<juce::int64>(value);
    if (number < 0 || number > std::numeric_limits<std::uint32_t>::max())
        return {};
    return static_cast<std::uint32_t>(number);
}

inline std::optional<StylePartMixer> decodeMixer(const juce::var& value)
{
    const auto* fields = value.getArray();
    const auto numeric = [](const auto& field) { return field.isInt() || field.isInt64() || field.isDouble(); };
    if (!fields || fields->size() != 4 || !numeric((*fields)[0]) || !numeric((*fields)[1])
        || !(*fields)[2].isBool() || !(*fields)[3].isBool())
        return {};
    return StylePartMixer{double((*fields)[0]), double((*fields)[1]), bool((*fields)[2]), bool((*fields)[3])};
}

inline std::optional<StylePart> decodePart(const juce::var& value)
{
    const auto* f = value.getArray();
    if (!f || f->size() != 17)
        return {};
    for (int i : {1, 3, 4, 5, 6, 7})
        if (!(*f)[i].isString())
            return {};
    for (int i : {9, 10, 11})
        if (!(*f)[i].isBool())
            return {};
    const auto id = unsignedField((*f)[0]), state = unsignedField((*f)[8]), length = unsignedField((*f)[13]);
    const auto mixer = decodeMixer((*f)[14]);
    const auto* notes = (*f)[15].getArray();
    const auto* events = (*f)[16].getArray();
    if (!id || !state || !length || !mixer || !(*f)[2].isInt() || !(*f)[12].isInt() || !notes || !events
        || std::size_t(notes->size()) + std::size_t(events->size()) > maxPartEvents)
        return {};

    StylePart part;
    part.id = PartId{*id};
    part.name = (*f)[1].toString().toStdString();
    part.instrument = static_cast<PartInstrument>(int((*f)[2]));
    part.format = (*f)[3].toString().toStdString();
    part.identifier = (*f)[4].toString().toStdString();
    part.vendor = (*f)[5].toString().toStdString();
    part.version = (*f)[6].toString().toStdString();
    part.pluginName = (*f)[7].toString().toStdString();
    part.state = PartId{*state};
    part.bypass = bool((*f)[9]);
    part.repeat = bool((*f)[10]);
    part.chordFollow = bool((*f)[11]);
    part.sourceRoot = int((*f)[12]);
    part.length = *length;
    part.mixer = *mixer;
    const auto integers = [](const juce::Array<juce::var>& row, int first)
    {
        return std::all_of(row.begin() + first, row.end(), [](const auto& item) { return item.isInt(); });
    };
    for (const auto& note : *notes)
    {
        const auto* row = note.getArray();
        if (!row || row->size() != 6 || !integers(*row, 3))
            return {};
        const auto noteId = unsignedField((*row)[0]), tick = unsignedField((*row)[1]), span = unsignedField((*row)[2]);
        if (!noteId || !tick || !span)
            return {};
        part.notes.push_back({*noteId, *tick, *span, int((*row)[3]), int((*row)[4]), int((*row)[5])});
    }
    for (const auto& event : *events)
    {
        const auto* row = event.getArray();
        if (!row || row->size() != 5 || !integers(*row, 2))
            return {};
        const auto eventId = unsignedField((*row)[0]), tick = unsignedField((*row)[1]);
        if (!eventId || !tick)
            return {};
        part.events.push_back({*eventId, *tick, int((*row)[2]), int((*row)[3]), int((*row)[4])});
    }
    return part;
}

inline std::optional<Parts> decodeParts(const juce::var& value)
{
    const auto* f = value.getArray();
    if (!f || f->size() != 4)
        return {};
    const auto highWater = unsignedField((*f)[0]);
    const auto* sections = (*f)[1].getArray();
    const auto* mixes = (*f)[2].getArray();
    const auto* states = (*f)[3].getArray();
    if (!highWater || !sections || sections->size() != sectionCount || !mixes || mixes->size() != sectionCount
        || !states || std::size_t(states->size()) > maxHostedParts)
        return {};
    Parts parts;
    parts.highWater = *highWater;
    std::size_t count = 0, stateBytes = 0;
    for (int i = 0; i < sectionCount; ++i)
    {
        const auto* entries = (*sections)[i].getArray();
        const auto* mix = (*mixes)[i].getArray();
        if (!entries || std::size_t(entries->size()) > maxSectionParts || !mix || mix->size() != trackCount)
            return {};
        for (const auto& entry : *entries)
        {
            auto part = decodePart(entry);
            if (!part)
                return {};
            count += part->notes.size() + part->events.size();
            if (count > maxStyleEvents)
                return {};
            parts.sections[i].push_back(std::move(*part));
        }
        for (int lane = 0; lane < trackCount; ++lane)
            if (!(*mix)[lane].isVoid())
            {
                auto mixer = decodeMixer((*mix)[lane]);
                if (!mixer)
                    return {};
                parts.legacyMix[i][lane] = *mixer;
            }
    }
    for (const auto& entry : *states)
    {
        const auto* row = entry.getArray();
        if (!row || row->size() != 2 || !(*row)[1].isString())
            return {};
        const auto id = unsignedField((*row)[0]);
        const auto base64 = (*row)[1].toString();
        juce::MemoryOutputStream bytes;
        if (!id || base64.getNumBytesAsUTF8() > 4 * ((maxStateBytes + 2) / 3)
            || !juce::Base64::convertFromBase64(bytes, base64) || bytes.getDataSize() > maxStateBytes
            || juce::Base64::toBase64(bytes.getData(), bytes.getDataSize()) != base64)
            return {};
        stateBytes += bytes.getDataSize();
        if (stateBytes > maxStyleBytes * 3 / 4 || bytes.getDataSize() == 0)
            return {};
        const auto* first = static_cast<const std::uint8_t*>(bytes.getData());
        parts.states.push_back({PartId{*id}, {first, first + bytes.getDataSize()}});
    }
    return validateParts(parts).wasOk() ? std::optional<Parts>(std::move(parts)) : std::nullopt;
}
}
