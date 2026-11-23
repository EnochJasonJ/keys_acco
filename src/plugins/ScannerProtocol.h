#pragma once

#include <juce_core/juce_core.h>
#include <optional>

namespace keys::plugins
{
inline constexpr int protocolVersion = 1;
inline constexpr size_t maxReplyBytes = 2 * 1024 * 1024;
inline constexpr int maxItems = 4096;
inline constexpr int maxCandidateBytes = 4096;

inline bool supported(const juce::String& format) { return format == "VST3" || format == "AU"; }

inline bool validCandidate(const juce::String& format, const juce::String& candidate)
{
    if (!supported(format) || candidate.isEmpty() || candidate.getNumBytesAsUTF8() > maxCandidateBytes
        || candidate.containsAnyOf("\r\n"))
        return false;
    if (format == "VST3")
        return juce::File::isAbsolutePath(candidate) && juce::File(candidate).hasFileExtension("vst3");
    return candidate.startsWith("AudioUnit:");
}

inline juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    juce::var result(new juce::DynamicObject);
    for (const auto& [key, value] : fields)
        result.getDynamicObject()->setProperty(key, value);
    return result;
}

inline juce::var envelope(bool ok, juce::var items, const juce::String& error = {})
{
    return object({{"version", protocolVersion}, {"ok", ok}, {"items", items}, {"error", error}});
}

inline std::optional<juce::var> parseReply(const juce::String& text)
{
    juce::var value;
    // Protocol values are shallow. Bound nesting before JUCE's recursive parser.
    bool quoted = false, escaped = false, complete = false;
    int depth = 0;
    for (auto c : text)
    {
        if (complete && !juce::CharacterFunctions::isWhitespace(c)) return {};
        if (quoted)
        {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') quoted = false;
        }
        else if (c == '"') quoted = true;
        else if ((c == '{' || c == '[') && ++depth > 8) return {};
        else if (c == '}' || c == ']')
        {
            if (--depth < 0) return {};
            complete = depth == 0;
        }
    }
    if (depth != 0 || quoted || text.getNumBytesAsUTF8() > maxReplyBytes
        || juce::JSON::parse(text, value).failed() || !value.isObject()
        || !value["version"].isInt() || static_cast<int>(value["version"]) != protocolVersion
        || !value["ok"].isBool() || !value["items"].isArray()
        || value["items"].getArray()->size() > maxItems || !value["error"].isString())
        return {};
    return value;
}

inline bool validMetadata(const juce::var& item)
{
    if (!item.isObject() || !item["instrument"].isBool())
        return false;
    for (const auto* field : {"format", "id", "name", "vendor", "location", "description"})
        if (!item[field].isString() || item[field].toString().getNumBytesAsUTF8() > 8192)
            return false;
    return supported(item["format"].toString()) && item["id"].toString().isNotEmpty()
        && item["name"].toString().isNotEmpty() && item["description"].toString().isNotEmpty()
        && validCandidate(item["format"].toString(), item["location"].toString());
}
}
