#pragma once

#include "QuantizeSelectedMidiNotes.h"

namespace keys::application
{
struct NoteAdjustment
{
    std::int32_t start = 0, end = 0, pitch = 0;
    std::optional<std::int32_t> velocity;
};

struct AdjustSelectedMidiNotes
{
    ProjectEpoch epoch;
    project::MidiEditTarget target;
    std::vector<project::NoteId> ids;
    // An empty value represents malformed fields at the v1 wire boundary.
    std::optional<NoteAdjustment> adjustment;
};
}
