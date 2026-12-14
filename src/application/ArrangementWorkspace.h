#pragma once

#include "MidiWorkspace.h"
#include <string>

namespace keys::application
{
// Control-thread presentation data. No note buffers or mutable document
// references cross into the timeline view.
struct ArrangementWorkspaceVersion
{
    ProjectEpoch epoch {};
    std::uint64_t revision = 0;
    bool operator==(const ArrangementWorkspaceVersion&) const = default;
};

struct ArrangementContent
{
    project::ContentId id {};
    std::string name;
    bool empty = false;
};

struct ArrangementPlacement
{
    project::PlacementId id {};
    project::InstanceId instance {};
    std::uint32_t start = 0, offset = 0, length = 0;
    std::size_t content = 0;
    bool linked = false;
    std::uint64_t end() const noexcept { return std::uint64_t{start} + length; }
};

struct ArrangementLane
{
    project::TrackId id {};
    std::string name;
    bool midi = false;
    std::vector<ArrangementPlacement> placements;
    std::size_t unavailable = 0;
};

struct ArrangementWorkspaceSnapshot
{
    ArrangementWorkspaceVersion version;
    std::vector<ArrangementLane> lanes;
    std::vector<ArrangementContent> contents;
    std::optional<project::PlacementId> selectionHint;
};
}

namespace keys::application
{
struct ArrangementTarget
{
    project::PlacementId placement {};
    project::TrackId track {};
    project::MidiEditTarget source {};
    std::uint32_t start = 0, offset = 0, length = 0;
};

struct CreateArrangementClip
{
    ProjectEpoch epoch {};
    project::TrackId track {};
    std::optional<std::uint64_t> tick; // Empty uses the existing append workflow.
    std::uint32_t bars = 1, grid = 0;
    juce::String name;
};

struct EditArrangementClip
{
    struct Move { project::TrackId track {}; std::uint64_t tick = 0; };
    struct Trim { bool left = false; std::uint64_t tick = 0; };
    struct Duplicate { bool independent = false, append = false; };
    struct Remove {};
    ProjectEpoch epoch {};
    ArrangementTarget target;
    std::uint32_t grid = 0;
    std::variant<Move, Trim, Duplicate, Remove> operation;
};
struct PlayArrangement
{
    ProjectEpoch epoch {};
    std::uint32_t tick = 0, bpm = 120;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> loop;
};

struct ArrangementStartTimings
{
    double preparationMs = 0, attachmentMs = 0;
};

struct ArrangementPlaybackState
{
    std::uint32_t tick = 0;
    bool playing = false;
    juce::String status;
    bool operator==(const ArrangementPlaybackState&) const = default;
};
}
