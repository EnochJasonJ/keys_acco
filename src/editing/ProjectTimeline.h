#pragma once

#include "MidiRevisionPlayer.h"

namespace keys::editing
{
// Prepared off the callback. While attached, one render owner controls playback
// and renders into caller-owned storage. Seek and loop changes require a stopped,
// drained timeline. Destroy and prepare only after the render owner detaches.
class ProjectTimeline
{
public:
    struct TrackBlock
    {
        project::TrackId track {};
        MidiBlock midi;
    };
    enum class RenderResult { ok, invalidBlock, eventOverflow, clockLimit };
    struct Preparation
    {
        std::unique_ptr<ProjectTimeline> timeline;
        juce::String error;
        std::size_t unsupportedPlacements = 0, unsupportedControllers = 0;
    };

    static Preparation prepare(const project::ProjectDocument&, unsigned sampleRate, unsigned bpm);
    bool start() noexcept;
    void stop() noexcept; // Drain cleanup with the next valid render before restarting.
    bool seek(std::uint32_t tick) noexcept;
    bool setLoop(std::uint32_t begin, std::uint32_t end) noexcept;
    bool clearLoop() noexcept;
    RenderResult render(unsigned frames, std::span<TrackBlock> output) noexcept;

    struct Chunk
    {
        std::uint64_t projectSample;
        unsigned frames;
        bool playing;
    };
    // Keeps each processing chunk on one side of a transport discontinuity.
    Chunk nextChunk(unsigned maximumFrames) const noexcept;
    project::TrackId trackId(std::size_t index) const noexcept { return tracks[index].id; }

    std::size_t trackCount() const noexcept { return tracks.size(); }
    std::uint32_t endTick() const noexcept { return length; }
    std::uint32_t projectTick(std::uint64_t projectSample) const noexcept;
    bool hasNotes(std::size_t index) const noexcept { return tracks[index].hasNotes; }
    std::uint64_t samplePosition() const noexcept { return sample; } // Unwrapped within a run.
    bool playing() const noexcept { return running; }
    bool needsCleanup() const noexcept { return draining; }

private:
    struct Entry
    {
        std::uint32_t tick, onset;
        engine::Event event;
    };
    struct Track
    {
        project::TrackId id;
        std::vector<Entry> events;
        std::size_t cursor = 0, inspected = 0;
        std::uint64_t generation = 0, nextGeneration = 0;
        bool failed = false, hasNotes = false;
    };

    ProjectTimeline(unsigned rate, unsigned bpm);
    std::uint64_t sampleAtTick(std::uint64_t tick) const noexcept;
    void locate(std::uint32_t tick) noexcept;
    void overflow(Track&, MidiBlock&) noexcept;
    bool emit(Track&, MidiBlock&, unsigned offset, engine::Event) noexcept;
    void releaseAll(std::span<TrackBlock>, unsigned offset) noexcept;

    const std::uint64_t samplesPerMinute, ticksPerMinute;
    std::vector<Track> tracks;
    std::uint32_t length = 0, cursorTick = 0, entryTick = 0;
    std::uint32_t loopBegin = 0, loopEnd = 0;
    std::uint64_t sample = 0, tickBias = 0;
    bool running = false, draining = false;
};
}
