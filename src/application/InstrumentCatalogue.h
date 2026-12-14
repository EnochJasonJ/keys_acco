#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>

namespace keys::application
{
inline bool matchesInstrumentSearch(const juce::String& label, const juce::StringArray& terms)
{
    return std::all_of(terms.begin(), terms.end(),
        [&label](const auto& term) { return label.containsIgnoreCase(term); });
}
}
