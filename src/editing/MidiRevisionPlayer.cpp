#include "MidiRevisionPlayer.h"
#include "diagnostics/MidiEditTiming.h"
#include <stdexcept>

namespace keys::editing
{
using namespace project;
using engine::Event;
using engine::EventKind;

std::unique_ptr<PreparedMidiClip> PreparedMidiClip::prepare(const ProjectDocument& document, InstanceId id)
{
    const EditTimer preparation(EditStage::prepare);
    const auto* instance = document.clips.find(id);
    const auto revision = instance ? document.clips.current(instance->content) : nullptr;
    const auto* midi = revision ? std::get_if<MidiSource>(revision->data.get()) : nullptr;
    if (!midi || instance->length == 0 || instance->offset > revision->length
        || instance->length > revision->length - instance->offset)
        return {};

    auto prepared = std::unique_ptr<PreparedMidiClip>(new PreparedMidiClip);
    prepared->instance = id;
    prepared->content = instance->content;
    prepared->revision = revision;
    prepared->length = instance->length;
    prepared->loop = instance->loop;
    const auto origin = static_cast<std::uint64_t>(instance->offset);
    const auto end = origin + instance->length;
    prepared->events.reserve(midi->notes.size() * 2);
    std::vector<std::uint32_t> noteIds;
    noteIds.reserve(midi->notes.size());
    for (const auto& note : midi->notes)
    {
        const auto release = static_cast<std::uint64_t>(note.tick) + note.length;
        if (note.id == 0 || note.length == 0 || release > revision->length
            || note.channel < 1 || note.channel > 16 || note.pitch < 0 || note.pitch > 127
            || note.velocity < 1 || note.velocity > 127)
            return {};
        noteIds.push_back(note.id);
        if (note.tick >= end || release <= origin)
            continue;
        const auto channel = static_cast<std::uint8_t>(note.channel);
        const auto pitch = static_cast<std::uint8_t>(note.pitch);
        const auto onset = static_cast<std::uint32_t>(std::max(origin, static_cast<std::uint64_t>(note.tick)) - origin);
        prepared->events.push_back({onset, note.id, onset, channel, pitch, static_cast<std::uint8_t>(note.velocity)});
        // The source release at the loop end also handles notes crossing the trim.
        if (release < end)
            prepared->events.push_back({static_cast<std::uint32_t>(release - origin), note.id, onset, channel, pitch, 0});
    }

    {
        const EditTimer timing(EditStage::playbackIds);
        std::sort(noteIds.begin(), noteIds.end());
        if (std::adjacent_find(noteIds.begin(), noteIds.end()) != noteIds.end())
            return {};
    }
    const EditTimer sorting(EditStage::playbackSort);
    std::sort(prepared->events.begin(), prepared->events.end(), [](const auto& a, const auto& b)
    {
        if (a.tick != b.tick)
            return a.tick < b.tick;
        if ((a.velocity == 0) != (b.velocity == 0))
            return a.velocity == 0;
        return a.id < b.id;
    });
    return prepared;
}

MidiRevisionPlayer::MidiRevisionPlayer(TrackId id, InstanceId clip, std::uint32_t rate, std::uint32_t bpm)
    : track(id), instance(clip), samplesPerMinute(60ull * rate), ticksPerMinute(bpm * 960ull)
{
    if (track == TrackId{} || instance == InstanceId{} || rate < 8000 || rate > 384000 || bpm < 40 || bpm > 240)
        throw std::invalid_argument("Invalid clip player identity or timing");
}

MidiRevisionPlayer::~MidiRevisionPlayer()
{
    delete active;
    delete pending.load(std::memory_order_relaxed);
    while (collectRetired()) {}
}

bool MidiRevisionPlayer::publish(std::unique_ptr<PreparedMidiClip>& prepared) noexcept
{
    const EditTimer timing(EditStage::publish);
    if (!prepared || prepared->instance != instance || owned >= liveCapacity
        || (prepared->content == publishedContent && prepared->revision->id < publishedRevision))
        return false;
    publishedContent = prepared->content;
    publishedRevision = prepared->revision->id;
    ++owned;
    const auto* replaced = pending.exchange(prepared.release(), std::memory_order_acq_rel);
    if (replaced)
    {
        delete replaced;
        --owned;
    }
    return true;
}

std::unique_ptr<PreparedMidiClip> MidiRevisionPlayer::collectRetired() noexcept
{
    PreparedMidiClip* released = nullptr;
    if (retired.pop(released))
        --owned;
    return std::unique_ptr<PreparedMidiClip>(released);
}

void MidiRevisionPlayer::adopt() noexcept
{
    if (auto* next = pending.exchange(nullptr, std::memory_order_acquire))
    {
        if (active)
        {
            const auto stored = retired.push(active);
            jassert(stored); // Every accepted publication reserves space for eventual retirement.
            juce::ignoreUnused(stored);
        }
        active = next;
    }
}

bool MidiRevisionPlayer::start() noexcept
{
    adopt();
    if (!active)
        return false;
    running = true;
    sample = loopTick = 0;
    nextGeneration();
    announce = true;
    return true;
}

void MidiRevisionPlayer::nextGeneration() noexcept
{
    generation = nextToken++;
    cursor = 0;
}

void MidiRevisionPlayer::stop() noexcept
{
    if (running)
        announce = true;
    running = false;
    generation = 0;
}

RevisionId MidiRevisionPlayer::activeRevision() const noexcept
{
    return running ? active->revision->id : RevisionId{};
}

std::uint64_t MidiRevisionPlayer::sampleAtTick(std::uint64_t tick) const noexcept
{
    return tick / ticksPerMinute * samplesPerMinute
        + (tick % ticksPerMinute * samplesPerMinute + ticksPerMinute - 1) / ticksPerMinute;
}

engine::TimedEvent MidiRevisionPlayer::replacement(std::uint32_t offset) const noexcept
{
    Event event{EventKind::replaceClip, track};
    event.generation = generation;
    return {offset, event};
}

bool MidiRevisionPlayer::push(MidiBlock& block, engine::TimedEvent event) noexcept
{
    if (block.count == block.storage.size() - 1)
    {
        stop();
        announce = false;
        block.storage[block.count++] = replacement(event.frame);
        block.overflow = true;
        return false;
    }
    block.storage[block.count++] = event;
    return true;
}

void MidiRevisionPlayer::render(std::uint32_t frames, MidiBlock& output) noexcept
{
    output.count = 0;
    output.overflow = false;
    if (frames == 0)
        return;
    if (announce)
    {
        push(output, replacement(0));
        announce = false;
    }
    if (!running)
        return;

    const auto end = sample + frames;
    while (running)
    {
        const auto boundaryTick = loopTick + active->length;
        const bool hasNote = cursor < active->events.size();
        const auto nextTick = hasNote ? loopTick + active->events[cursor].tick : boundaryTick;
        const auto at = sampleAtTick(nextTick);
        if (at >= end)
            break;
        const auto offset = static_cast<std::uint32_t>(at - sample);
        if (hasNote)
        {
            const auto& note = active->events[cursor++];
            if (!push(output, {offset, {note.velocity > 0 ? EventKind::clipOn : EventKind::clipOff, track, 0,
                                        generation, note.id, note.channel, note.pitch, note.velocity}}))
                break;
            continue;
        }

        if (active->loop)
        {
            loopTick = boundaryTick;
            adopt();
            nextGeneration();
        }
        else
        {
            stop();
            announce = false;
        }
        if (!push(output, replacement(offset)))
            break;
    }
    sample = end;
}
}
