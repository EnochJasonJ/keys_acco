#pragma once

#include "ProjectDocument.h"

namespace keys::project
{
struct TakeDestination
{
    TrackId track {};
    ContentId content {};
    InstanceId instance {};
    PlacementId placement {};
    std::uint32_t startTick = 0;
    juce::String name;
};

enum class TakeCommitStatus { applied, empty, invalid };
struct TakeCommitResult { TakeCommitStatus status; juce::String error; };

class TakeCommitter
{
public:
    // Control-thread commit of a finalized take as a new editable clip.
    static TakeCommitResult commit(ProjectDocument& document, const TakeDestination& destination,
                                   std::uint32_t length, MidiSource take);
    // Explicit extraction from a style after MidiTake::apply(). Legacy notes
    // carry no MIDI channel, so this conversion uses channel 1.
    static TakeCommitResult importRecordedRange(ProjectDocument& document, const TakeDestination& destination,
                                                const StyleTimeline& style, LegacyLane lane, BarRange range);
};
}
