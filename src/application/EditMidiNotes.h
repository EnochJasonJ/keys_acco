#pragma once

#include "QuantizeSelectedMidiNotes.h"
#include "project/MidiEditService.h"

namespace keys::application
{
struct DuplicateMidiNotes
{
    std::vector<project::NoteId> ids;
    std::uint32_t grid;
};

struct CopyMidiNotes { std::vector<project::NoteId> ids; };
struct CutMidiNotes { std::vector<project::NoteId> ids; };
struct PasteMidiNotes { std::uint32_t tick; };

struct EditMidiNotes
{
    ProjectEpoch epoch;
    project::MidiEditTarget target;
    // An empty operation represents malformed input at the v1 boundary.
    std::variant<std::monostate, project::InsertNote, project::DeleteNotes, DuplicateMidiNotes,
                 CopyMidiNotes, CutMidiNotes, PasteMidiNotes> operation;
};
}
