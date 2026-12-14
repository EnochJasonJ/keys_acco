#pragma once

#include <cstdint>

namespace keys::project
{
enum class ContentId : std::uint32_t {};
enum class RevisionId : std::uint32_t {};
enum class InstanceId : std::uint32_t {};
using NoteId = std::uint32_t;

struct MidiEditTarget
{
    InstanceId instance {};
    ContentId content {};
    RevisionId revision {};
};
}
