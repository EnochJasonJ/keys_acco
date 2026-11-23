#pragma once

#include "StylePartsFile.h"
#include <filesystem>
#include <functional>
#include <span>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <optional>

inline juce::var encodeLegacyStyle(const StyleTimeline& style)
{
    juce::Array<juce::var> bars;
    for (const auto& bar : style.bars)
    {
        juce::var entry(new juce::DynamicObject());
        auto* object = entry.getDynamicObject();
        object->setProperty("kick", static_cast<int>(bar.kick));
        object->setProperty("snare", static_cast<int>(bar.snare));
        object->setProperty("hat", static_cast<int>(bar.hat));
        object->setProperty("bass", static_cast<int>(bar.bass));
        object->setProperty("cutTails", static_cast<int>(bar.cutTails));
        object->setProperty("bassFifthOnBeatThree", bar.bassFifthOnBeatThree);
        object->setProperty("recordedTracks", static_cast<int>(bar.recordedTracks));
        bars.add(std::move(entry));
    }

    juce::var sections(new juce::DynamicObject());
    for (std::size_t i = 0; i < style.assignments.size(); ++i)
    {
        const auto range = style.assignments[i];
        sections.getDynamicObject()->setProperty(juce::Identifier(sectionNames[i]),
                                                 juce::Array<juce::var> { range.first + 1, range.last + 1 });
    }

    juce::var result(new juce::DynamicObject());
    auto* object = result.getDynamicObject();
    juce::Array<juce::var> notes;
    for (const auto& note : style.notes)
        notes.add(juce::Array<juce::var> { note.track, note.tick, note.length, note.pitch, note.velocity });
    object->setProperty("version", 2);
    object->setProperty("notes", std::move(notes));
    object->setProperty("bars", std::move(bars));
    object->setProperty("sections", std::move(sections));
    return result;
}

inline juce::var encodeStyle(const StyleTimeline& style)
{
    auto result = encodeLegacyStyle(style);
    if (style.parts.enhanced())
    {
        result.getDynamicObject()->setProperty("version", 3);
        result.getDynamicObject()->setProperty("parts", keys::style::encodeParts(style.parts));
    }
    return result;
}

inline std::optional<StyleTimeline> decodeStyle(const juce::var& json)
{
    const auto version = json.getProperty("version", {});
    const auto barValue = json.getProperty("bars", {});
    const auto* values = barValue.getArray();
    const int schema = static_cast<int>(version);
    if (!version.isInt() || (schema < 1 || schema > 3) || values == nullptr
        || values->isEmpty() || values->size() > StyleTimeline::maxBars || (schema < 3 && json.hasProperty("parts")))
        return {};

    StyleTimeline style;
    for (const auto& value : *values)
    {
        constexpr std::array fields { "kick", "snare", "hat", "bass", "cutTails" };
        std::array<unsigned, fields.size()> masks {};
        for (std::size_t i = 0; i < fields.size(); ++i)
        {
            const auto mask = value.getProperty(fields[i], {});
            if (!mask.isInt() || static_cast<int>(mask) < 0 || static_cast<int>(mask) > 255)
                return {};
            masks[i] = static_cast<unsigned>(static_cast<int>(mask));
        }
        const auto fifth = value.getProperty("bassFifthOnBeatThree", {});
        const auto recorded = value.getProperty("recordedTracks", 0);
        if (!fifth.isBool() || !recorded.isInt() || static_cast<int>(recorded) < 0 || static_cast<int>(recorded) >= (1 << trackCount))
            return {};
        style.bars.push_back({ masks[0], masks[1], masks[2], masks[3], masks[4], static_cast<bool>(fifth),
                               static_cast<unsigned>(static_cast<int>(recorded)) });
    }

    const auto sections = json.getProperty("sections", {});
    for (std::size_t i = 0; i < style.assignments.size(); ++i)
    {
        const auto rangeValue = sections.getProperty(juce::Identifier(sectionNames[i]), {});
        const auto* range = rangeValue.getArray();
        if (range == nullptr || range->size() != 2 || !(*range)[0].isInt() || !(*range)[1].isInt())
            return {};
        const int first = static_cast<int>((*range)[0]);
        const int last = static_cast<int>((*range)[1]);
        if (first < 1 || last < first || last > values->size())
            return {};
        style.assignments[i] = { first - 1, last - 1 };
    }
    if (schema >= 2)
    {
        const auto noteValue = json.getProperty("notes", {});
        const auto* notes = noteValue.getArray();
        if (notes == nullptr || notes->size() > StyleTimeline::maxNotes)
            return {};
        const int limit = values->size() * StyleTimeline::ticksPerBar;
        for (const auto& entry : *notes)
        {
            const auto* fields = entry.getArray();
            if (fields == nullptr || fields->size() != 5
                || !std::all_of(fields->begin(), fields->end(), [](const auto& field) { return field.isInt(); }))
                return {};
            StyleNote note { static_cast<int>((*fields)[0]), static_cast<int>((*fields)[1]),
                             static_cast<int>((*fields)[2]), static_cast<int>((*fields)[3]),
                             static_cast<int>((*fields)[4]) };
            if (note.track < 0 || note.track >= trackCount || note.tick < 0 || note.tick >= limit
                || note.length <= 0 || note.length > limit - note.tick || note.pitch < 0 || note.pitch > 127
                || note.velocity < 1 || note.velocity > 127)
                return {};
            style.notes.push_back(note);
        }
    }
    if (schema == 3)
    {
        auto parts = keys::style::decodeParts(json["parts"]);
        if (!parts)
            return {};
        style.parts = std::move(*parts);
    }
    return style;
}


namespace keys::style
{
inline std::optional<StyleTimeline> loadStyle(const juce::File& file)
{
    juce::FileInputStream stream(file);
    const auto size = stream.getTotalLength();
    if (!stream.openedOk() || size <= 0 || size > static_cast<juce::int64>(maxStyleBytes))
        return {};
    juce::MemoryBlock bytes;
    if (stream.readIntoMemoryBlock(bytes, static_cast<juce::int64>(maxStyleBytes + 1)) != static_cast<std::size_t>(size)
        || stream.getStatus().failed())
        return {};
    // Bound nesting before passing external data to JUCE's recursive parser.
    int depth = 0;
    bool quoted = false, escaped = false, complete = false;
    for (const auto c : std::span(static_cast<const char*>(bytes.getData()), bytes.getSize()))
    {
        if (complete && c != ' ' && c != '\r' && c != '\n' && c != '\t')
            return {};
        if (c == 0)
            return {};
        if (quoted)
        {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') quoted = false;
        }
        else if (c == '"') quoted = true;
        else if ((c == '[' || c == '{') && ++depth > 16) return {};
        else if (c == ']' || c == '}')
        {
            if (--depth < 0)
                return {};
            complete = depth == 0;
        }
    }
    if (!complete || depth != 0 || quoted)
        return {};
    juce::var value;
    if (juce::JSON::parse(juce::String::fromUTF8(static_cast<const char*>(bytes.getData()), static_cast<int>(size)), value).failed()
        || (size > static_cast<juce::int64>(maxLegacyStyleBytes) && int(value["version"]) != 3))
        return {};
    return decodeStyle(value);
}

// Any future processor capture modifies only the candidate, before writing.
inline juce::Result saveStyle(const juce::File& file, const StyleTimeline& style,
                             const std::function<juce::Result(StyleTimeline&)>& capture = {})
{
    using juce::Result;
    if (!file.hasFileExtension("keysstyle") || !file.getParentDirectory().isDirectory() || file.isDirectory())
        return Result::fail("Use a .keysstyle file in an existing directory");
    auto candidate = style;
    if (capture)
    {
        try
        {
            const auto result = capture(candidate);
            if (result.failed())
                return result;
        }
        catch (...)
        {
            return Result::fail("Could not capture arranger part state");
        }
    }
    if (const auto valid = validateParts(candidate.parts); valid.failed())
        return valid;
    auto legacy = encodeLegacyStyle(candidate);
    if (!decodeStyle(legacy))
        return Result::fail("Invalid legacy bars, section ranges or notes");
    if (candidate.parts.enhanced())
    {
        legacy.getDynamicObject()->setProperty("version", 3);
        legacy.getDynamicObject()->setProperty("parts", encodeParts(candidate.parts));
    }
    const auto encoded = juce::JSON::toString(legacy, true);
    const auto limit = candidate.parts.enhanced() ? maxStyleBytes : maxLegacyStyleBytes;
    if (encoded.getNumBytesAsUTF8() > limit)
        return Result::fail("Style exceeds the encoded size limit");

    const juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream out(temporary.getFile());
        if (!out.openedOk())
            return out.getStatus();
        if (!out.write(encoded.toRawUTF8(), encoded.getNumBytesAsUTF8()))
            return Result::fail("Could not write temporary style");
        out.flush();
        if (out.getStatus().failed())
            return out.getStatus();
    }
    std::error_code error;
    const auto utf8Path = [](const juce::File& target)
    {
        const auto& path = target.getFullPathName();
        const auto* bytes = path.toRawUTF8();
        return std::filesystem::path(std::u8string(bytes, bytes + path.getNumBytesAsUTF8()));
    };
    std::filesystem::rename(utf8Path(temporary.getFile()), utf8Path(file), error);
    return error ? Result::fail("Could not replace style: " + juce::String(error.message())) : Result::ok();
}
}
