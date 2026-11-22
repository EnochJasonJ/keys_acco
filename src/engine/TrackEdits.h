#pragma once

#include "project/ProjectDocument.h"

namespace keys::engine
{
struct TrackEditResult
{
    juce::Result result;
    project::TrackId id {};
};

// Authoring transactions. The caller owns the document on the control thread.
class TrackEdits
{
public:
    static TrackEditResult create(project::ProjectDocument& document, project::Track track, std::size_t position);
    static TrackEditResult duplicate(project::ProjectDocument& document, project::TrackId id, std::size_t position);
    static juce::Result erase(project::ProjectDocument& document, project::TrackId id);
    static juce::Result reorder(project::ProjectDocument& document, project::TrackId id, std::size_t position);
};
}
