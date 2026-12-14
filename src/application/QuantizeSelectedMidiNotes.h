#pragma once

#include "project/ClipIdentity.h"
#include <optional>
#include <vector>

namespace keys::application
{
enum class ProjectEpoch : std::uint32_t {};

struct QuantizeSelectedMidiNotes
{
    ProjectEpoch epoch;
    project::MidiEditTarget target;
    std::vector<project::NoteId> ids;
    std::optional<std::uint32_t> gridTicks;
    std::optional<std::uint32_t> strengthPercent = 100;
    std::optional<std::uint32_t> swingPercent = 0;
};
}
