#include "TrackEdits.h"
#include <limits>

namespace keys::engine
{
namespace
{
using namespace project;

template <typename Id>
void reserve(std::uint32_t& highWater, Id id)
{
    highWater = std::max(highWater, static_cast<std::uint32_t>(id));
}

template <typename Id>
bool assign(std::uint32_t& highWater, Id& id)
{
    if (highWater == std::numeric_limits<std::uint32_t>::max())
        return false;
    id = Id{++highWater};
    return true;
}

void reserveExisting(ProjectDocument& document)
{
    for (const auto& track : document.tracks)
    {
        reserve(document.trackIdHighWater, track.id);
        if (track.instrumentSlot)
            reserve(document.pluginIdHighWater, track.instrumentSlot->id);
        for (const auto& slot : track.inserts)
            reserve(document.pluginIdHighWater, slot.id);
    }
    for (const auto& bus : document.buses)
        for (const auto& slot : bus.inserts)
            reserve(document.pluginIdHighWater, slot.id);
    for (const auto& placement : document.arrangement)
        reserve(document.placementIdHighWater, placement.id);
}

bool freshIds(ProjectDocument& document, Track& track)
{
    if (!assign(document.trackIdHighWater, track.id))
        return false;
    if (track.instrumentSlot && !assign(document.pluginIdHighWater, track.instrumentSlot->id))
        return false;
    for (auto& insert : track.inserts)
        if (!assign(document.pluginIdHighWater, insert.id))
            return false;
    return true;
}

TrackEditResult insert(ProjectDocument& document, Track track, std::size_t position, TrackId copyFrom)
{
    if (position > document.tracks.size())
        return {juce::Result::fail("Track position is out of range")};
    auto next = document;
    reserveExisting(next);
    if (!freshIds(next, track))
        return {juce::Result::fail("Track or plugin ID space exhausted")};
    const auto id = track.id;
    next.tracks.insert(next.tracks.begin() + static_cast<std::ptrdiff_t>(position), std::move(track));

    if (copyFrom != TrackId{})
    {
        for (auto placement : document.arrangement)
            if (placement.track == copyFrom)
            {
                placement.track = id;
                if (!assign(next.placementIdHighWater, placement.id))
                    return {juce::Result::fail("Placement ID space exhausted")};
                next.arrangement.push_back(placement);
            }

        for (auto& scene : next.scenes)
        {
            const auto source = std::find_if(scene.slots.begin(), scene.slots.end(),
                [copyFrom](const SceneSlot& slot) { return slot.track == copyFrom; });
            if (source != scene.slots.end())
            {
                auto slot = *source;
                slot.track = id;
                scene.slots.push_back(slot);
            }
        }
    }

    const auto valid = next.validate();
    if (valid.failed())
        return {valid};
    document = std::move(next);
    return {juce::Result::ok(), id};
}
}

TrackEditResult TrackEdits::create(project::ProjectDocument& document, project::Track track, std::size_t position)
{
    return insert(document, std::move(track), position, {});
}

TrackEditResult TrackEdits::duplicate(project::ProjectDocument& document, project::TrackId id, std::size_t position)
{
    const auto* track = project::findById(document.tracks, id);
    if (!track)
        return {juce::Result::fail("Unknown track")};
    auto copy = *track;
    copy.armed = false;
    return insert(document, std::move(copy), position, id);
}

juce::Result TrackEdits::erase(project::ProjectDocument& document, project::TrackId id)
{
    auto next = document;
    reserveExisting(next);
    if (std::erase_if(next.tracks, [id](const auto& track) { return track.id == id; }) == 0)
        return juce::Result::fail("Unknown track");
    std::erase_if(next.arrangement, [id](const auto& placement) { return placement.track == id; });
    for (auto& scene : next.scenes)
        std::erase_if(scene.slots, [id](const auto& slot) { return slot.track == id; });
    if (const auto valid = next.validate(); valid.failed())
        return valid;
    document = std::move(next);
    return juce::Result::ok();
}

juce::Result TrackEdits::reorder(project::ProjectDocument& document, project::TrackId id, std::size_t position)
{
    auto& tracks = document.tracks;
    const auto source = std::find_if(tracks.begin(), tracks.end(), [id](const auto& track) { return track.id == id; });
    if (source == tracks.end() || position >= tracks.size())
        return juce::Result::fail("Unknown track or position out of range");
    const auto target = tracks.begin() + static_cast<std::ptrdiff_t>(position);
    if (source < target)
        std::rotate(source, source + 1, target + 1);
    else if (source > target)
        std::rotate(target, source, source + 1);
    return juce::Result::ok();
}
}
