#include "ProjectTimeline.h"
#include <limits>
#include <tuple>

namespace keys::editing
{
namespace
{
using namespace project;
using engine::Event;
using engine::EventKind;
constexpr std::size_t maxPreparedEvents = 1u << 20;
constexpr std::size_t maxPreparedNotes = maxPreparedEvents / 2;
// With the supported rate and BPM bounds, the quotient and remainder
// products in sampleAtTick fit in uint64_t for all ticks up to this ceiling.
constexpr std::uint64_t maxRunTicks = std::uint64_t{1} << 48;
}

ProjectTimeline::ProjectTimeline(unsigned rate, unsigned bpm)
    : samplesPerMinute(60ull * rate), ticksPerMinute(960ull * bpm)
{
}

ProjectTimeline::Preparation ProjectTimeline::prepare(const ProjectDocument& document, unsigned rate, unsigned bpm)
{
    if (rate < 8000 || rate > 384000 || bpm < 40 || bpm > 240)
        return {{}, "Invalid Arrangement sample rate or tempo"};
    if (const auto valid = document.validate(); valid.failed())
        return {{}, valid.getErrorMessage()};
    auto timeline = std::unique_ptr<ProjectTimeline>(new ProjectTimeline(rate, bpm));

    std::vector<const Placement*> placements;
    placements.reserve(document.arrangement.size());
    for (const auto& placement : document.arrangement)
        placements.push_back(&placement);
    std::sort(placements.begin(), placements.end(), [](auto* a, auto* b)
    {
        return std::tie(a->track, a->start, a->id) < std::tie(b->track, b->start, b->id);
    });

    std::size_t eventCount = 0, unsupported = 0, controllers = 0;
    std::uint32_t previousEnd = 0;
    for (const auto* placement : placements)
    {
        const auto* instance = document.clips.find(placement->instance);
        const auto revision = document.clips.current(instance->content);
        const auto* midi = std::get_if<MidiSource>(revision->data.get());
        if (!midi)
        {
            ++unsupported;
            continue;
        }
        controllers += !midi->events.empty();
        const auto end = std::uint64_t(placement->start) + instance->length;
        if (end > std::numeric_limits<std::uint32_t>::max())
            return {{}, "Arrangement placement end exceeds the supported tick range"};
        if (timeline->tracks.empty() || timeline->tracks.back().id != placement->track)
        {
            if (timeline->tracks.size() == engine::maxTracks)
                return {{}, "Arrangement exceeds the supported MIDI track count"};
            timeline->tracks.push_back({placement->track, {}});
            previousEnd = 0;
        }
        if (placement->start < previousEnd)
            return {{}, "Overlapping MIDI placements on track " + juce::String(static_cast<unsigned>(placement->track))
                + " at placement " + juce::String(static_cast<unsigned>(placement->id))};
        if (midi->notes.size() > maxPreparedNotes)
            return {{}, "Arrangement source exceeds the prepared note limit"};
        const auto clip = PreparedMidiClip::prepare(document, placement->instance);
        if (!clip)
            return {{}, "Invalid MIDI clip in Arrangement"};
        if (clip->events.size() + 2 > maxPreparedEvents - eventCount)
            return {{}, "Arrangement exceeds the prepared event limit"};

        auto& route = timeline->tracks.back();
        route.hasNotes |= !clip->events.empty();
        auto& entries = route.events;
        const auto start = placement->start;
        const auto track = placement->track;
        entries.push_back({start, start, {EventKind::replaceClip, track, 0, 1}});
        for (const auto& note : clip->events)
            entries.push_back({start + note.tick, start + note.onset,
                {note.velocity > 0 ? EventKind::clipOn : EventKind::clipOff, track, 0, 0,
                 note.id, note.channel, note.pitch, note.velocity}});
        previousEnd = static_cast<std::uint32_t>(end);
        entries.push_back({previousEnd, previousEnd, {EventKind::replaceClip, track}});
        timeline->length = std::max(timeline->length, previousEnd);
        eventCount += clip->events.size() + 2;
    }
    return {std::move(timeline), {}, unsupported, controllers};
}

std::uint64_t ProjectTimeline::sampleAtTick(std::uint64_t tick) const noexcept
{
    return tick / ticksPerMinute * samplesPerMinute
        + (tick % ticksPerMinute * samplesPerMinute + ticksPerMinute - 1) / ticksPerMinute;
}

std::uint32_t ProjectTimeline::projectTick(std::uint64_t projectSample) const noexcept
{
    return static_cast<std::uint32_t>(std::min(std::uint64_t{length},
        projectSample / samplesPerMinute * ticksPerMinute
        + (projectSample % samplesPerMinute) * ticksPerMinute / samplesPerMinute));
}

void ProjectTimeline::locate(std::uint32_t tick) noexcept
{
    entryTick = tick;
    for (auto& track : tracks)
        track.cursor = static_cast<std::size_t>(std::lower_bound(track.events.begin(), track.events.end(), tick,
            [](const Entry& event, std::uint32_t value) { return event.tick < value; }) - track.events.begin());
}

bool ProjectTimeline::start() noexcept
{
    if (running || draining || length == 0)
        return false;
    const auto startTick = loopEnd && (cursorTick < loopBegin || cursorTick >= loopEnd) ? loopBegin : cursorTick;
    if (startTick >= length)
        return false;
    tickBias = 0;
    sample = sampleAtTick(startTick);
    for (auto& track : tracks)
        track.failed = false;
    locate(startTick);
    running = true;
    return true;
}

void ProjectTimeline::stop() noexcept
{
    draining = draining || running;
    running = false;
}

bool ProjectTimeline::seek(std::uint32_t tick) noexcept
{
    if (running || draining || tick > length)
        return false;
    cursorTick = tick;
    sample = sampleAtTick(tick);
    return true;
}

bool ProjectTimeline::setLoop(std::uint32_t begin, std::uint32_t end) noexcept
{
    if (running || draining || begin >= end || end > length
        || (std::uint64_t(end - begin) * samplesPerMinute / ticksPerMinute) < engine::maxFrames)
        return false;
    loopBegin = begin;
    loopEnd = end;
    return true;
}

bool ProjectTimeline::clearLoop() noexcept
{
    if (running || draining)
        return false;
    loopBegin = loopEnd = 0;
    return true;
}

void ProjectTimeline::overflow(Track& track, MidiBlock& output) noexcept
{
    // Discard this route's partial block, clean up notes from prior blocks,
    // and quarantine the route until the next run.
    output.storage[0] = {0, {EventKind::replaceClip, track.id}};
    output.count = 1;
    output.overflow = true;
    track.failed = true;
    track.generation = 0;
}

bool ProjectTimeline::emit(Track& track, MidiBlock& output, unsigned offset, Event event) noexcept
{
    if (output.count >= output.storage.size() - 1)
    {
        overflow(track, output);
        return false;
    }
    output.storage[output.count++] = {offset, event};
    return true;
}

void ProjectTimeline::releaseAll(std::span<TrackBlock> output, unsigned offset) noexcept
{
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        auto& track = tracks[i];
        if (track.generation != 0)
            emit(track, output[i].midi, offset, {EventKind::replaceClip, track.id});
        track.generation = 0;
    }
}

ProjectTimeline::Chunk ProjectTimeline::nextChunk(unsigned maximumFrames) const noexcept
{
    const auto end = loopEnd != 0 ? loopEnd : length;
    auto bias = tickBias;
    auto seam = sampleAtTick(bias + end);
    if (running && sample == seam && loopEnd != 0 && bias + loopEnd - loopBegin + end <= maxRunTicks)
    {
        bias += loopEnd - loopBegin;
        seam = sampleAtTick(bias + end);
    }
    const auto position = bias == 0 ? sample
        : sample - sampleAtTick(bias + loopBegin) + sampleAtTick(loopBegin);
    if (!running || sample == seam)
        return {position, maximumFrames, false};
    return {position, static_cast<unsigned>(std::min<std::uint64_t>(maximumFrames, seam - sample)), true};
}

ProjectTimeline::RenderResult ProjectTimeline::render(unsigned frames, std::span<TrackBlock> output) noexcept
{
    if (frames == 0 || frames > engine::maxFrames || output.size() != tracks.size())
        return RenderResult::invalidBlock;
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        tracks[i].inspected = 0;
        output[i].track = tracks[i].id;
        output[i].midi.count = 0;
        output[i].midi.overflow = false;
    }
    if (draining)
    {
        releaseAll(output, 0);
        draining = false;
    }

    const auto blockStart = sample;
    const auto blockEnd = sample + frames;
    const auto endTick = loopEnd != 0 ? loopEnd : length;
    while (running && sample < blockEnd)
    {
        const auto seam = sampleAtTick(tickBias + endTick);
        if (sample == seam)
        {
            releaseAll(output, static_cast<unsigned>(sample - blockStart));
            if (loopEnd == 0)
            {
                running = false;
                break;
            }
            const auto period = loopEnd - loopBegin;
            if (tickBias + period + endTick > maxRunTicks)
            {
                running = false;
                return RenderResult::clockLimit;
            }
            tickBias += period;
            locate(loopBegin);
            continue;
        }

        const auto segmentEnd = std::min(blockEnd, seam);
        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            auto& track = tracks[i];
            auto& midi = output[i].midi;
            for (; !track.failed && track.cursor < track.events.size(); ++track.cursor)
            {
                const auto& entry = track.events[track.cursor];
                const auto when = sampleAtTick(tickBias + entry.tick);
                if (when >= segmentEnd)
                    break;
                if (++track.inspected >= midi.storage.size())
                {
                    overflow(track, midi);
                    break;
                }
                auto event = entry.event;
                if (event.kind == EventKind::replaceClip)
                {
                    track.generation = event.generation != 0 ? ++track.nextGeneration : 0;
                }
                else
                {
                    if (event.kind == EventKind::clipOff && entry.onset < entryTick)
                        continue;
                    // A seek can enter the middle of a placement without visiting its start.
                    if (track.generation == 0)
                    {
                        track.generation = ++track.nextGeneration;
                        if (!emit(track, midi, static_cast<unsigned>(when - blockStart),
                                  {EventKind::replaceClip, track.id, 0, track.generation}))
                            break;
                    }
                }
                event.generation = track.generation;
                if (!emit(track, midi, static_cast<unsigned>(when - blockStart), event))
                    break;
            }
        }
        sample = segmentEnd;
    }
    for (const auto& block : output)
        if (block.midi.overflow)
            return RenderResult::eventOverflow;
    return RenderResult::ok;
}
}
