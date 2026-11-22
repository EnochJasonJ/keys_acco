#pragma once

#include "ProjectDocument.h"

namespace keys::project
{
struct ProjectLoadResult
{
    std::optional<ProjectDocument> document;
    juce::String error;
};

ProjectLoadResult loadProject(const juce::File& file);
ProjectLoadResult importLegacyStyle(const juce::File& file);
juce::Result saveProject(const juce::File& file, const ProjectDocument& project);
}
