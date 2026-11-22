#pragma once

#include "AudioEngine.h"
#include "session/LaunchScheduler.h"

namespace keys::engine
{
// Translate Stage 1 source changes into sample-offset engine events. The
// scheduler owner supplies clip MIDI events separately, using the activation
// token below. Returning to a base clip gets a fresh token even if its
// scheduler cursor/generation continued under the override.
class SessionHandoff
{
public:
    std::span<const TimedEvent> capture(const session::SchedulerSnapshot& snapshot, std::uint32_t frame) noexcept
    {
        count = 0;
        for (auto& old : sources)
        {
            if (old.track == project::TrackId{})
                continue;
            const auto found = std::find_if(snapshot.tracks.begin(), snapshot.tracks.end(),
                [&](const session::TrackSnapshot& track) { return static_cast<project::TrackId>(track.id) == old.track; });
            if (found == snapshot.tracks.end())
            {
                if (old.activation != 0)
                    append(old.track, 0, frame);
                old = {};
            }
        }

        for (const auto& track : snapshot.tracks)
        {
            if (track.id == session::TrackId{})
                continue;
            const auto id = static_cast<project::TrackId>(track.id);
            auto source = std::find_if(sources.begin(), sources.end(), [&](const Source& value) { return value.track == id; });
            if (source == sources.end())
            {
                source = std::find_if(sources.begin(), sources.end(),
                    [](const Source& value) { return value.track == project::TrackId{}; });
                source->track = id;
            }

            const auto generation = track.effective ? track.effective->generation : 0;
            if (source->schedulerGeneration != generation)
            {
                source->schedulerGeneration = generation;
                source->activation = generation != 0 ? nextActivation++ : 0;
                append(id, source->activation, frame);
            }
        }
        return std::span(events).first(count);
    }

    std::uint64_t generationFor(project::TrackId id) const noexcept
    {
        for (const auto& source : sources)
            if (source.track == id)
                return source.activation;
        return 0;
    }

private:
    struct Source
    {
        project::TrackId track {};
        std::uint64_t schedulerGeneration = 0, activation = 0;
    };

    void append(project::TrackId track, std::uint64_t activation, std::uint32_t frame) noexcept
    {
        Event event{EventKind::replaceClip, track};
        event.generation = activation;
        events[count++] = {frame, event};
    }

    std::array<Source, 2> sources {};
    std::array<TimedEvent, 4> events {};
    std::size_t count = 0;
    std::uint64_t nextActivation = 1;
};
}
