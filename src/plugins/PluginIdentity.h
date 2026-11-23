#pragma once

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

namespace keys::plugins
{
inline juce::String stableIdentifier(const juce::PluginDescription& description)
{
    if (description.pluginFormatName == "AudioUnit")
        return description.fileOrIdentifier.fromLastOccurrenceOf("/", false, false);
    const auto uid = description.uniqueId != 0 ? description.uniqueId : description.deprecatedUid;
    // JUCE exposes a 32-bit VST3 class UID. Vendor narrows its collision domain.
    return description.manufacturerName.trim().toLowerCase() + ":" + juce::String::toHexString(uid)
        + (uid == 0 ? ":" + description.name : juce::String{});
}
}
