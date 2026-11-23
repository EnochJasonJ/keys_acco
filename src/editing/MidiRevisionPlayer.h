#pragma once

#include "project/ProjectDocument.h"
#include "engine/AudioEngine.h"

namespace keys::editing
{
class MidiRevisionPlayer;

class PreparedMidiClip
{
public:
    static std::unique_ptr<PreparedMidiClip> prepare(const project::ProjectDocument& document,
                                                     project::InstanceId instance);
    project::ContentId contentId() const noexcept { return content; }
    project::RevisionId revisionId() const noexcept { return revision->id; }
    std::size_t eventCount() const noexcept { return events.size(); }

private:
    friend class MidiRevisionPlayer;
    friend class ProjectTimeline;
    struct NoteEvent
    {
        std::uint32_t tick, id, onset;
        std::uint8_t channel, pitch, velocity;
    };
    project::InstanceId instance {};
    project::ContentId content {};
    std::shared_ptr<const project::ClipRevision> revision;
    std::vector<NoteEvent> events;
    std::uint32_t length = 0;
    bool loop = false;
};

struct MidiBlock
{
    std::array<engine::TimedEvent, engine::AudioEngine::timedCapacity> storage {};
    std::size_t count = 0;
    bool overflow = false;

    std::span<const engine::TimedEvent> events() const noexcept { return std::span(storage).first(count); }
};

// One player owns the clip-event stream for one track. The control owner
// prepares/publishes/reclaims. The render owner starts, stops and renders.
// Destroy the player after the render owner is disconnected.
class MidiRevisionPlayer
{
public:
    static constexpr std::size_t liveCapacity = 8;
    MidiRevisionPlayer(project::TrackId track, project::InstanceId instance, std::uint32_t rate, std::uint32_t bpm);
    ~MidiRevisionPlayer();

    // Latest pending revision wins. False leaves the caller's pointer intact.
    // The control owner publishes in project order, including content relinks,
    // and collects retired clips regularly to keep publication capacity available.
    bool publish(std::unique_ptr<PreparedMidiClip>& prepared) noexcept;
    std::unique_ptr<PreparedMidiClip> collectRetired() noexcept;

    bool start() noexcept;
    void stop() noexcept;
    void render(std::uint32_t frames, MidiBlock& output) noexcept;
    project::RevisionId activeRevision() const noexcept;
    bool playing() const noexcept { return running; }

private:
    void adopt() noexcept;
    std::uint64_t sampleAtTick(std::uint64_t tick) const noexcept;
    void nextGeneration() noexcept;
    engine::TimedEvent replacement(std::uint32_t offset) const noexcept;
    bool push(MidiBlock& block, engine::TimedEvent event) noexcept;

    const project::TrackId track;
    const project::InstanceId instance;
    const std::uint64_t samplesPerMinute, ticksPerMinute;
    static_assert(std::atomic<PreparedMidiClip*>::is_always_lock_free);
    std::atomic<PreparedMidiClip*> pending {nullptr};
    engine::detail::SpscQueue<PreparedMidiClip*, liveCapacity> retired;
    std::size_t owned = 0; // Control owner only, reserves a slot for each eventual retirement.
    project::ContentId publishedContent {};
    project::RevisionId publishedRevision {};
    PreparedMidiClip* active = nullptr;
    std::uint64_t sample = 0, loopTick = 0, generation = 0, nextToken = 1;
    std::size_t cursor = 0;
    bool running = false, announce = false;
};
}
