#include "LaunchScheduler.h"

namespace keys::session
{
LaunchScheduler::LaunchScheduler(Project definition, MusicalClock musicalClock, std::size_t limit)
    : project(definition), clock(musicalClock), pendingLimit(limit)
{
    if (limit == 0 || limit > maxPending
        || project.tracks[0] == TrackId{} || project.tracks[1] == TrackId{}
        || project.tracks[0] == project.tracks[1]
        || project.scenes[0].id == SceneId{} || project.scenes[1].id == SceneId{}
        || project.scenes[0].id == project.scenes[1].id)
        throw std::invalid_argument("Invalid scheduler project or capacity");

    for (std::size_t i = 0; i < project.clips.size(); ++i)
    {
        const auto& clip = project.clips[i];
        if (clip.id == ClipId{})
            continue;
        if (clip.lengthTicks == 0 || !trackIndex(clip.track))
            throw std::invalid_argument("Invalid clip length or track");
        for (std::size_t previous = 0; previous < i; ++previous)
            if (project.clips[previous].id == clip.id)
                throw std::invalid_argument("Duplicate clip ID");
    }

    for (std::size_t scene = 0; scene < project.scenes.size(); ++scene)
        for (std::size_t track = 0; track < tracks.size(); ++track)
            resolved[scene][track] = resolveSlot(scene, track);
}

std::optional<std::size_t> LaunchScheduler::sceneIndex(SceneId id) const noexcept
{
    for (std::size_t i = 0; i < project.scenes.size(); ++i)
        if (project.scenes[i].id == id)
            return i;
    return {};
}

std::optional<std::size_t> LaunchScheduler::trackIndex(TrackId id) const noexcept
{
    for (std::size_t i = 0; i < project.tracks.size(); ++i)
        if (project.tracks[i] == id)
            return i;
    return {};
}

const Clip* LaunchScheduler::findClip(ClipId id, TrackId track) const noexcept
{
    for (const auto& clip : project.clips)
        if (id != ClipId{} && clip.id == id && clip.track == track)
            return &clip;
    return nullptr;
}

std::optional<SlotAction> LaunchScheduler::resolveSlot(std::size_t scene, std::size_t track) const noexcept
{
    // Resolution longer than the scene count implies a cycle.
    for (std::size_t visited = 0; visited < project.scenes.size(); ++visited)
    {
        const auto& definition = project.scenes[scene];
        const auto& slot = definition.slots[track];
        if (!slot)
            return {};
        if (const auto* play = std::get_if<PlayClip>(&*slot))
            return findClip(play->clip, project.tracks[track]) ? slot : std::nullopt;
        if (!std::holds_alternative<Inherit>(*slot))
            return slot;
        const auto parent = definition.parent ? sceneIndex(*definition.parent) : std::nullopt;
        if (!parent)
            return {};
        scene = *parent;
    }
    return {};
}

bool LaunchScheduler::sceneReady(std::size_t index) const noexcept
{
    for (const auto& slot : resolved[index])
        if (!slot)
            return false;
    return true;
}

bool LaunchScheduler::start(SceneId scene) noexcept
{
    const auto index = sceneIndex(scene);
    if (activeScene || !index || !sceneReady(*index))
        return false;
    clock.reset();
    applyScene(*index);
    return true;
}

void LaunchScheduler::stop() noexcept
{
    while (pendingCount != 0)
        retire(0, RequestState::cancelled);
    activeScene.reset();
    tracks = {};
}

LaunchResult LaunchScheduler::launchScene(SceneId scene) noexcept
{
    const auto index = sceneIndex(scene);
    if (!index)
        return { LaunchError::unknownScene, {} };
    if (!sceneReady(*index))
        return { LaunchError::invalidScene, {} };
    return enqueue(Pending::Kind::scene, *index, Continue{});
}

LaunchResult LaunchScheduler::launchTrack(TrackId track, SlotAction action) noexcept
{
    const auto index = trackIndex(track);
    if (!index)
        return { LaunchError::unknownTrack, {} };
    if (const auto* play = std::get_if<PlayClip>(&action))
        if (!findClip(play->clip, track))
            return { LaunchError::invalidClip, {} };
    return enqueue(Pending::Kind::track, *index, action);
}

LaunchResult LaunchScheduler::clearOverride(TrackId track) noexcept
{
    return launchTrack(track, Inherit{});
}

LaunchResult LaunchScheduler::clearAllOverrides() noexcept
{
    return enqueue(Pending::Kind::clearAll, 0, Inherit{});
}

LaunchResult LaunchScheduler::enqueue(Pending::Kind kind, std::size_t index, SlotAction action) noexcept
{
    if (!activeScene)
        return { LaunchError::stopped, {} };

    for (std::size_t i = 0; i < pendingCount; ++i)
    {
        const auto& entry = pending[i];
        if (entry.kind == kind && (kind != Pending::Kind::track || entry.index == index))
        {
            retire(i, RequestState::superseded);
            break;
        }
    }
    if (pendingCount == pendingLimit)
        return { LaunchError::queueFull, {} };

    const auto bar = clock.nextLaunchBar();
    const PendingLaunch request { RequestId{nextRequest++}, bar, clock.sampleAtBar(bar) };
    pending[pendingCount++] = { kind, index, action, request };
    return { LaunchError::none, request };
}

void LaunchScheduler::retire(std::size_t index, RequestState state) noexcept
{
    const auto executionSample = state == RequestState::executed
        ? std::optional{clock.position().sample} : std::nullopt;
    history[historyNext] = RequestStatus{pending[index].launch.id, state, executionSample};
    historyNext = (historyNext + 1) % history.size();

    --pendingCount;
    for (auto i = index; i < pendingCount; ++i)
        pending[i] = pending[i + 1];
}

std::optional<RequestStatus> LaunchScheduler::requestStatus(RequestId id) const noexcept
{
    for (std::size_t i = 0; i < pendingCount; ++i)
        if (pending[i].launch.id == id)
            return RequestStatus{id, RequestState::queued, {}};
    for (const auto& record : history)
        if (record && record->id == id)
            return record;
    return {};
}

CancelResult LaunchScheduler::cancel(RequestId id) noexcept
{
    for (std::size_t i = 0; i < pendingCount; ++i)
        if (pending[i].launch.id == id)
        {
            retire(i, RequestState::cancelled);
            return CancelResult::cancelled;
        }
    const auto record = requestStatus(id);
    if (!record)
        return CancelResult::unknownRequest;
    if (record->state == RequestState::executed)
        return CancelResult::tooLate;
    return record->state == RequestState::superseded
        ? CancelResult::superseded : CancelResult::alreadyCancelled;
}

LaunchScheduler::Source LaunchScheduler::makeSource(const Clip& clip) noexcept
{
    return { clip.id, clip.lengthTicks, clock.position().tick, nextGeneration++ };
}

void LaunchScheduler::clearTrack(std::size_t index) noexcept
{
    tracks[index].overrideSource.reset();
    tracks[index].overridden = false;
}

void LaunchScheduler::applyScene(std::size_t index) noexcept
{
    activeScene = project.scenes[index].id;
    for (std::size_t track = 0; track < tracks.size(); ++track)
    {
        clearTrack(track);
        const auto& action = *resolved[index][track];
        if (const auto* play = std::get_if<PlayClip>(&action))
            tracks[track].base = makeSource(*findClip(play->clip, project.tracks[track]));
        else if (std::holds_alternative<Stop>(action))
            tracks[track].base.reset();
    }
}

void LaunchScheduler::applyTrack(std::size_t index, const SlotAction& action) noexcept
{
    auto& track = tracks[index];
    if (const auto* play = std::get_if<PlayClip>(&action))
    {
        track.overrideSource = makeSource(*findClip(play->clip, project.tracks[index]));
        track.overridden = true;
    }
    else if (std::holds_alternative<Stop>(action))
    {
        track.overrideSource.reset();
        track.overridden = true;
    }
    else if (std::holds_alternative<Inherit>(action))
        clearTrack(index);
}

void LaunchScheduler::executeBoundary() noexcept
{
    // A full scene owns the boundary, regardless of the relative submission order.
    for (std::size_t i = 0; i < pendingCount; ++i)
    {
        if (pending[i].kind == Pending::Kind::scene)
        {
            applyScene(pending[i].index);
            retire(i, RequestState::executed);
            while (pendingCount != 0)
                retire(0, RequestState::superseded);
            return;
        }
    }

    // A clear-all supersedes older track requests, but newer track requests can
    // establish a fresh override. The array retains acceptance order.
    while (pendingCount != 0)
    {
        const auto& entry = pending[0];
        if (entry.kind == Pending::Kind::clearAll)
        {
            for (std::size_t track = 0; track < tracks.size(); ++track)
                clearTrack(track);
        }
        else
        {
            bool laterClear = false;
            for (std::size_t i = 1; i < pendingCount; ++i)
                if (pending[i].kind == Pending::Kind::clearAll)
                    laterClear = true;
            if (laterClear)
            {
                retire(0, RequestState::superseded);
                continue;
            }
            applyTrack(entry.index, entry.action);
        }
        retire(0, RequestState::executed);
    }
}

std::optional<BlockBoundary> LaunchScheduler::advance(std::uint32_t frames) noexcept
{
    if (!activeScene)
        return {};

    std::optional<BlockBoundary> boundary;
    if (pendingCount != 0)
    {
        const auto startSample = clock.position().sample;
        const auto launch = pending[0].launch;
        const auto offset = launch.sample - startSample;
        if (offset < frames)
        {
            const auto frame = static_cast<std::uint32_t>(offset);
            clock.advance(frame);
            executeBoundary();
            frames -= frame;
            boundary = BlockBoundary{launch.bar, launch.sample, frame};
        }
    }
    clock.advance(frames);
    return boundary;
}

SchedulerSnapshot LaunchScheduler::snapshot() const noexcept
{
    SchedulerSnapshot result {};
    result.transport = activeScene ? PlaybackState::playing : PlaybackState::stopped;
    result.position = clock.position();
    result.scene = activeScene;

    const auto describe = [tick = result.position.tick](const std::optional<Source>& source)
        -> std::optional<ClipPosition>
    {
        if (!source)
            return {};
        return ClipPosition{source->clip, (tick - source->startTick) % source->lengthTicks, source->generation};
    };
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = tracks[i];
        auto& view = result.tracks[i];
        view.id = project.tracks[i];
        view.base = describe(track.base);
        view.overridden = track.overridden;
        view.effective = track.overridden ? describe(track.overrideSource) : view.base;
        view.state = view.effective ? PlaybackState::playing : PlaybackState::stopped;
    }
    for (std::size_t i = 0; i < pendingCount; ++i)
    {
        const auto& entry = pending[i];
        switch (entry.kind)
        {
            case Pending::Kind::scene:
                result.pendingScene = project.scenes[entry.index].id;
                result.sceneLaunch = entry.launch;
                break;
            case Pending::Kind::track:
                result.tracks[entry.index].pending = entry.launch;
                result.tracks[entry.index].pendingAction = entry.action;
                break;
            case Pending::Kind::clearAll:
                result.clearAll = entry.launch;
                break;
        }
    }
    return result;
}
}
