#pragma once

#include "ProjectDocument.h"

namespace keys::project
{
class LegacyStyleAdapter
{
public:
    static std::optional<ProjectDocument> decode(const juce::var& legacyStyle);
    // Reconstruct a compatibility timeline for the existing arranger and parity tests.
    static std::optional<StyleTimeline> timeline(const ProjectDocument& project);

    static juce::var encodePattern(const LegacyPattern& pattern);
    static std::shared_ptr<const LegacyPattern> decodePattern(const juce::var& value);
};
}
