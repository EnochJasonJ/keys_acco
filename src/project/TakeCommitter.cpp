#include "TakeCommitter.h"

namespace keys::project
{
TakeCommitResult TakeCommitter::commit(ProjectDocument& document, const TakeDestination& destination,
                                       std::uint32_t length, MidiSource take)
{
    if (take.notes.empty() && take.events.empty())
        return {TakeCommitStatus::empty, {}};
    const auto* track = findById(document.tracks, destination.track);
    if (!track || track->kind != TrackKind::midi)
        return {TakeCommitStatus::invalid, "A take requires a MIDI track"};

    auto next = document;
    constexpr RevisionId first{1};
    next.clips.contents.push_back({destination.content, destination.name, first,
        {std::make_shared<const ClipRevision>(first, length, std::move(take))}});
    next.clips.instances.push_back({destination.instance, destination.content, 0, length, true});
    next.arrangement.push_back({destination.placement, destination.track, destination.instance, destination.startTick});
    const auto valid = next.validate();
    if (valid.failed())
        return {TakeCommitStatus::invalid, valid.getErrorMessage()};
    document = std::move(next);
    return {TakeCommitStatus::applied, {}};
}

TakeCommitResult TakeCommitter::importRecordedRange(ProjectDocument& document, const TakeDestination& destination,
                                                     const StyleTimeline& style, LegacyLane lane, BarRange range)
{
    if ((lane != LegacyLane::drums && lane != LegacyLane::bass)
        || range.first < 0 || range.last < range.first || range.last >= StyleTimeline::maxBars
        || static_cast<std::size_t>(range.last) >= style.bars.size())
        return {TakeCommitStatus::invalid, "Invalid recorded bar range or lane"};

    const int track = lane == LegacyLane::drums ? drumsTrack : bassTrack;
    const int first = range.first * StyleTimeline::ticksPerBar;
    const int last = (range.last + 1) * StyleTimeline::ticksPerBar;
    MidiSource take;
    for (const auto& note : style.notes)
    {
        if (note.track != track || note.tick >= last)
            continue;
        if (note.tick < 0 || note.length <= 0)
            return {TakeCommitStatus::invalid, "Invalid legacy recorded note"};
        const auto end = static_cast<std::int64_t>(note.tick) + note.length;
        const auto originalBar = static_cast<std::size_t>(note.tick / StyleTimeline::ticksPerBar);
        if (end <= first || (style.bars[originalBar].recordedTracks & (1u << track)) == 0)
            continue;
        const auto start = std::max(first, note.tick);
        const auto stop = std::min<std::int64_t>(last, end);
        take.notes.push_back({static_cast<std::uint32_t>(take.notes.size() + 1),
                              static_cast<std::uint32_t>(start - first), static_cast<std::uint32_t>(stop - start),
                              1, note.pitch, note.velocity});
    }
    return commit(document, destination, static_cast<std::uint32_t>(last - first), std::move(take));
}
}
