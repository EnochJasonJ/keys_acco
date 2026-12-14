#pragma once

#include "QuantizeSelectedMidiNotes.h"
#include "project/MidiEditService.h"

namespace keys::application
{
// Read-only projection of the Composition owner. The revision may be retained
// by the view, but document edits always enter the owner's command interface.
struct MidiWorkspaceVersion
{
    ProjectEpoch epoch {};
    int revision = 0;
    bool operator==(const MidiWorkspaceVersion&) const = default;
};

struct MidiWorkspaceTrack
{
    project::TrackId id {};
    juce::String name, instrument;
    bool operator==(const MidiWorkspaceTrack&) const = default;
};

struct MidiWorkspaceClip
{
    project::InstanceId id {};
    juce::String name;
    project::PlacementId placement {};
    bool operator==(const MidiWorkspaceClip&) const = default;
};

struct CreateMidiTrack
{
    ProjectEpoch epoch {};
    project::Instrument instrument {};
    juce::String name, format, identifier;
};

struct SelectMidiTrackClip
{
    ProjectEpoch epoch {};
    project::TrackId track {};
    project::InstanceId clip {};
    project::PlacementId placement {};
};

struct CreateMidiClip
{
    ProjectEpoch epoch {};
    project::TrackId track {};
    std::uint32_t bars = 0;
    juce::String name;
};

struct EditMidiTrack
{
    struct Rename { juce::String name; };
    struct Move { project::TrackId neighbour; };
    struct Delete {};

    MidiWorkspaceVersion version;
    project::TrackId track {};
    std::variant<Rename, Move, Delete> operation;
};

struct AssignMidiInstrument
{
    ProjectEpoch epoch {};
    project::TrackId track {};
    std::uint32_t generation = 0;
    project::Instrument instrument {};
    juce::String format, identifier;
    bool cancel = false;
};

struct MidiWorkspaceSnapshot
{
    MidiWorkspaceVersion version;
    juce::String title, fileError;
    std::vector<MidiWorkspaceTrack> tracks;
    std::vector<MidiWorkspaceClip> clips;
    project::TrackId track {};
    std::optional<project::MidiEditView> clip;
    project::PlacementId placement {};
    std::uint32_t offset = 0, playLength = 0, instrumentGeneration = 0;
    bool busy = false, dirty = false, canUndo = false, canRedo = false;
    bool hasClipboard = false, hasInstrument = false;
    bool instrumentLoading = false, canRetryInstrument = false, canCancelInstrument = false;
    juce::String instrumentError, requestedInstrument;
};

struct MidiWorkspacePlayback
{
    project::InstanceId clip {};
    std::uint32_t tick = 0;
    bool playing = false;
    bool operator==(const MidiWorkspacePlayback&) const = default;
};
}
