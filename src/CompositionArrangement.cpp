#include "Composition.h"

#include <limits>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace keys
{
namespace
{
using namespace project;
using namespace application;
using juce::Result;
constexpr auto tickLimit = std::uint64_t{std::numeric_limits<std::uint32_t>::max()};

template <typename Entries>
auto nextIdentity(const Entries& entries, std::uint32_t high = 0)
{
    using Id = decltype(entries.front().id);
    for (const auto& item : entries)
        high = std::max(high, static_cast<std::uint32_t>(item.id));
    return high < tickLimit ? Id{high + 1} : Id{};
}

std::uint64_t snapTick(std::uint64_t tick, std::uint32_t grid, bool forward)
{
    if (grid == 0 || tick > tickLimit)
        return tick;
    const auto step = tick / grid;
    const auto rest = tick % grid;
    return (step + (forward ? rest != 0 : rest * 2 >= grid)) * grid;
}

std::uint64_t appendTick(const ProjectDocument& document, TrackId lane)
{
    std::unordered_map<InstanceId, std::uint32_t> lengths;
    lengths.reserve(document.clips.instances.size());
    for (const auto& clip : document.clips.instances)
        lengths.emplace(clip.id, clip.length);
    std::uint64_t end = 0;
    for (const auto& item : document.arrangement)
        if (item.track == lane && item.timebase == Timebase::ticks)
            end = std::max(end, std::uint64_t{item.start} + lengths.at(item.instance));
    return end;
}

Result checkPlacement(const ProjectDocument& doc, TrackId track, std::uint64_t start, std::uint64_t length,
                      PlacementId except = {})
{
    const auto* lane = findById(doc.tracks, track);
    if (!lane || lane->kind != TrackKind::midi)
        return Result::fail("Choose a MIDI track");
    if (length == 0 || start > tickLimit || length > tickLimit - start)
        return Result::fail("Placement must fit inside the timeline");
    const auto end = start + length;
    // Resolve window lengths once if a lane contains many distinct instances.
    std::unordered_map<InstanceId, std::uint32_t> lengths;
    for (const auto& item : doc.arrangement)
    {
        if (item.id == except || item.track != track || item.timebase != Timebase::ticks || item.start >= end)
            continue;
        if (lengths.empty())
        {
            lengths.reserve(doc.clips.instances.size());
            for (const auto& clip : doc.clips.instances)
                lengths.emplace(clip.id, clip.length);
        }
        if (std::uint64_t{item.start} + lengths.at(item.instance) > start)
            return Result::fail("Placement overlaps another clip on this track");
    }
    return Result::ok();
}

bool samePlacement(const Placement& a, const Placement& b)
{
    return std::tie(a.id, a.track, a.instance, a.start, a.timebase) == std::tie(b.id, b.track, b.instance, b.start, b.timebase);
}

bool sameWindow(const ClipInstance& a, const ClipInstance& b)
{
    return std::tie(a.id, a.content, a.offset, a.length, a.loop) == std::tie(b.id, b.content, b.offset, b.length, b.loop);
}

bool sharedInstance(const ProjectDocument& doc, InstanceId id)
{
    if (std::ranges::count(doc.arrangement, id, &Placement::instance) > 1)
        return true;
    for (const auto& scene : doc.scenes)
        for (const auto& slot : scene.slots)
            if (const auto* play = std::get_if<PlayClip>(&slot.action); play && play->instance == id)
                return true;
    return false;
}

PlacementId adjacentPlacement(const ProjectDocument& doc, const Placement& removed)
{
    std::unordered_set<ContentId> midi;
    for (const auto& content : doc.clips.contents)
        if (!content.revisions.empty() && std::holds_alternative<MidiSource>(*content.revisions.front()->data))
            midi.insert(content.id);
    std::unordered_set<InstanceId> editable;
    for (const auto& instance : doc.clips.instances)
        if (midi.contains(instance.content))
            editable.insert(instance.id);
    const Placement* previous = nullptr;
    const Placement* next = nullptr;
    const auto key = [](const auto& item) { return std::tie(item.start, item.id); };
    for (const auto& item : doc.arrangement)
        if (item.track == removed.track && item.id != removed.id && item.timebase == Timebase::ticks
            && editable.contains(item.instance))
        {
            if (key(item) < key(removed))
            {
                if (!previous || key(item) > key(*previous))
                    previous = &item;
            }
            else if (!next || key(item) < key(*next))
                next = &item;
        }
    if (const auto* candidate = next ? next : previous)
        return candidate->id;
    return {};
}
}

struct Composition::PlacementChange
{
    std::optional<Placement> before, after;
    std::optional<ClipInstance> beforeWindow, afterWindow;
    std::optional<ClipInstance> addedInstance;
    std::optional<ClipContent> newContent;
    ContentId copySource {};
    PlacementId redoFocus {};
};

std::optional<ArrangementTarget> Composition::arrangementTarget(PlacementId id) const
{
    const auto* placement = findById(document.arrangement, id);
    if (!placement || placement->timebase != Timebase::ticks)
        return {};
    const auto view = service->view(placement->instance);
    if (!view)
        return {};
    const auto& instance = *document.clips.find(placement->instance);
    return ArrangementTarget{placement->id, placement->track, view->target, placement->start, instance.offset, instance.length};
}

void Composition::focusPlacement(PlacementId id, TrackId fallbackTrack)
{
    if (const auto target = arrangementTarget(id))
        focusClip(target->track, target->source.instance, id);
    else
        focusClip(fallbackTrack, {}, {});
}

Result Composition::selectArrangementPlacement(ProjectEpoch epoch, PlacementId id)
{
    if (const auto target = arrangementTarget(id))
        return execute(SelectMidiTrackClip{epoch, target->track, target->source.instance, id});
    return Result::fail("Select an editable MIDI placement");
}

Result Composition::execute(const CreateArrangementClip& command)
{
    return createArrangementClip(command);
}

Result Composition::execute(const EditArrangementClip& command)
{
    return editArrangementClip(command);
}

Result Composition::createArrangementClip(const CreateArrangementClip& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    if (command.bars < 1 || command.bars > 16)
        return Result::fail("Choose a length from 1 to 16 bars");
    const auto length = command.bars * StyleTimeline::ticksPerBar;
    const auto start = command.tick ? snapTick(*command.tick, command.grid, false) : appendTick(document, command.track);
    if (const auto valid = checkPlacement(document, command.track, start, length); valid.failed())
        return valid;
    const auto place = nextIdentity(document.arrangement, document.placementIdHighWater);
    const auto instance = nextIdentity(document.clips.instances);
    const auto content = nextIdentity(document.clips.contents);
    if (place == PlacementId{} || instance == InstanceId{} || content == ContentId{})
        return Result::fail("Clip identity space exhausted");
    constexpr RevisionId first{1};
    auto name = command.name.trim().substring(0, 64);
    if (name.isEmpty())
        name = "Clip " + juce::String(static_cast<unsigned>(content));
    PlacementChange change;
    change.addedInstance = ClipInstance{instance, content, 0, length, true};
    change.newContent = ClipContent{content, std::move(name), first,
        {std::make_shared<const ClipRevision>(first, length, MidiSource{})}};
    change.after = Placement{place, command.track, instance, static_cast<std::uint32_t>(start)};
    change.redoFocus = place;
    return commitPlacement(std::move(change));
}

Result Composition::editArrangementClip(const EditArrangementClip& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    const auto& captured = command.target;
    const auto now = arrangementTarget(captured.placement);
    if (!now || now->track != captured.track || now->source.instance != captured.source.instance
        || now->source.content != captured.source.content || now->source.revision != captured.source.revision
        || now->start != captured.start || now->offset != captured.offset || now->length != captured.length)
        return Result::fail("Placement changed. Select it again.");
    const auto& place = *findById(document.arrangement, captured.placement);
    const auto& instance = *document.clips.find(place.instance);
    const auto revision = document.clips.current(instance.content);
    PlacementChange change;
    change.before = place;
    if (std::holds_alternative<EditArrangementClip::Remove>(command.operation))
    {
        change.redoFocus = adjacentPlacement(document, place);
        return commitPlacement(std::move(change));
    }

    auto edited = place;
    auto window = instance;
    std::uint64_t start = place.start;
    if (const auto* move = std::get_if<EditArrangementClip::Move>(&command.operation))
    {
        edited.track = move->track;
        start = snapTick(move->tick, command.grid, false);
    }
    else if (const auto* trim = std::get_if<EditArrangementClip::Trim>(&command.operation))
    {
        const auto edge = snapTick(trim->tick, command.grid, false);
        const auto end = std::uint64_t{place.start} + instance.length;
        if (edge > tickLimit)
            return Result::fail("Trim edge exceeds the timeline");
        if (trim->left)
        {
            if (edge >= end || edge + instance.offset < place.start)
                return Result::fail("Left trim exceeds the source window");
            window.offset = static_cast<std::uint32_t>(edge + instance.offset - place.start);
            window.length = static_cast<std::uint32_t>(end - edge);
            start = edge;
        }
        else
        {
            if (edge <= place.start || edge - place.start > revision->length - instance.offset)
                return Result::fail("Right trim exceeds the source window");
            window.length = static_cast<std::uint32_t>(edge - place.start);
        }
        if (!sameWindow(instance, window))
        {
            if (sharedInstance(document, instance.id))
            {
                window.id = nextIdentity(document.clips.instances);
                if (window.id == InstanceId{})
                    return Result::fail("Clip instance identity space exhausted");
                change.addedInstance = window;
                edited.instance = window.id;
            }
            else
            {
                change.beforeWindow = instance;
                change.afterWindow = window;
            }
        }
    }
    else
    {
        const auto& duplicate = std::get<EditArrangementClip::Duplicate>(command.operation);
        start = duplicate.append ? appendTick(document, place.track)
            : snapTick(std::uint64_t{place.start} + instance.length, command.grid, true);
        edited.id = nextIdentity(document.arrangement, document.placementIdHighWater);
        window.id = nextIdentity(document.clips.instances);
        if (edited.id == PlacementId{} || window.id == InstanceId{})
            return Result::fail("Placement or clip identity space exhausted");
        if (duplicate.independent)
        {
            window.content = nextIdentity(document.clips.contents);
            if (window.content == ContentId{})
                return Result::fail("Clip content identity space exhausted");
            change.copySource = instance.content;
        }
        edited.instance = window.id;
        change.before.reset();
        change.addedInstance = window;
    }
    if (start == place.start && samePlacement(edited, place) && sameWindow(window, instance))
        return Result::ok();
    if (const auto valid = checkPlacement(document, edited.track, start, window.length,
                                          change.before ? place.id : PlacementId{}); valid.failed())
        return valid;
    edited.start = static_cast<std::uint32_t>(start);
    change.after = edited;
    change.redoFocus = edited.id;
    return commitPlacement(std::move(change));
}

Result Composition::commitPlacement(PlacementChange change)
{
    const auto id = change.before ? change.before->id : change.after->id;
    const auto original = std::ranges::find(document.arrangement, id, &Placement::id);
    const auto index = static_cast<std::size_t>(original - document.arrangement.begin());
    const auto previousPlacement = selectedPlacement;
    const auto previousTrack = selectedTrack;
    auto apply = [this, edit = std::move(change), id, index, previousPlacement, previousTrack, initialized = false](bool forward) mutable
    {
        const auto& from = forward ? edit.before : edit.after;
        const auto& to = forward ? edit.after : edit.before;
        const auto existing = std::ranges::find(document.arrangement, id, &Placement::id);
        if (from ? (existing == document.arrangement.end() || !samePlacement(*existing, *from))
                 : (existing != document.arrangement.end()))
            return Result::fail("Placement history conflicts with the current project");
        if (to && !findById(document.tracks, to->track))
            return Result::fail("The placement track no longer exists");

        auto instance = document.clips.instances.end();
        if (edit.beforeWindow)
        {
            const auto& expected = forward ? *edit.beforeWindow : *edit.afterWindow;
            instance = std::ranges::find(document.clips.instances, expected.id, &ClipInstance::id);
            if (instance == document.clips.instances.end() || !sameWindow(*instance, expected))
                return Result::fail("Placement source window changed");
        }
        stopArrangement();
        if (to && !from)
            document.arrangement.reserve(document.arrangement.size() + 1);
        if (!initialized)
        {
            if (edit.addedInstance)
                document.clips.instances.reserve(document.clips.instances.size() + 1);
            if (edit.copySource != ContentId{})
            {
                const auto result = document.clips.duplicateContent(edit.copySource, edit.addedInstance->content);
                if (result.failed())
                    return result;
            }
            if (edit.newContent)
            {
                document.clips.contents.push_back(std::move(*edit.newContent));
                edit.newContent.reset();
            }
            if (edit.addedInstance)
                document.clips.instances.push_back(*edit.addedInstance);
            document.placementIdHighWater = std::max(document.placementIdHighWater, static_cast<std::uint32_t>(id));
            initialized = true;
        }
        if (edit.beforeWindow)
        {
            if (selectedClip == instance->id && preview)
                stopPreview();
            *instance = forward ? *edit.afterWindow : *edit.beforeWindow;
        }
        if (from && to)
            *existing = *to;
        else if (from)
            document.arrangement.erase(existing);
        else if (to)
            document.arrangement.insert(document.arrangement.begin() + std::min(index, document.arrangement.size()), *to);

        if (forward)
            focusPlacement(edit.redoFocus, to ? to->track : from->track);
        else
            focusPlacement(previousPlacement, previousTrack);
        return Result::ok();
    };
    if (const auto applied = apply(true); applied.failed())
        return applied;
    service->rememberStructuralEdit(std::move(apply));
    ++arrangementRevision;
    quitRequest.modified();
    changed();
    return Result::ok();
}
}
