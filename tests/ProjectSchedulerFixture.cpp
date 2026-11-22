#include "ProjectSchedulerFixture.h"

namespace keys::project::test
{
session::ClipId SchedulerFixture::clipId(TrackClip key) const noexcept
{
    for (std::size_t i = 0; i < clipKeys.size(); ++i)
        if (project.clips[i].id != session::ClipId{} && clipKeys[i].track == key.track
            && clipKeys[i].instance == key.instance)
            return project.clips[i].id;
    return {};
}

std::optional<SchedulerFixture> compileFixture(const ProjectDocument& document,
                                               std::array<SceneId, 2> selectedScenes,
                                               std::span<const TrackClip> overrides)
{
    SchedulerFixture fixture;
    auto& project = fixture.project;
    if (document.tracks.size() != project.tracks.size() || document.validate().failed()
        || selectedScenes[0] == selectedScenes[1])
        return {};
    for (std::size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = document.tracks[i];
        if (track.kind != TrackKind::midi)
            return {};
        project.tracks[i] = static_cast<session::TrackId>(track.id);
    }

    std::size_t clipCount = 0;
    const auto compileClip = [&](TrackClip key)
    {
        if (const auto cached = fixture.clipId(key); cached != session::ClipId{})
            return cached;

        const auto* track = findById(document.tracks, key.track);
        const auto* instance = document.clips.find(key.instance);
        if (!track || !instance || !instance->loop || clipCount == project.clips.size())
            return session::ClipId{};
        const auto revision = document.clips.current(instance->content);
        if (const auto* legacy = std::get_if<LegacySource>(revision->data.get()))
            if (track->instrument != (legacy->lane == LegacyLane::drums ? Instrument::drums : Instrument::bass))
                return session::ClipId{};
        if (std::holds_alternative<AudioSource>(*revision->data))
            return session::ClipId{};

        const session::ClipId id{static_cast<std::uint32_t>(clipCount + 1)};
        fixture.clipKeys[clipCount] = key;
        project.clips[clipCount++] = {id, static_cast<session::TrackId>(key.track), instance->length};
        return id;
    };

    for (std::size_t i = 0; i < selectedScenes.size(); ++i)
    {
        const auto* scene = findById(document.scenes, selectedScenes[i]);
        if (!scene || scene->role != SceneRole::main || scene->quantization != Quantization::bar)
            return {};
        auto& compiled = project.scenes[i];
        compiled.id = static_cast<session::SceneId>(scene->id);
        if (scene->parent != SceneId{})
        {
            if (std::find(selectedScenes.begin(), selectedScenes.end(), scene->parent) == selectedScenes.end())
                return {};
            compiled.parent = static_cast<session::SceneId>(scene->parent);
        }
        for (std::size_t track = 0; track < project.tracks.size(); ++track)
            for (const auto& slot : scene->slots)
            {
                if (slot.track != document.tracks[track].id)
                    continue;
                if (const auto* play = std::get_if<PlayClip>(&slot.action))
                {
                    const auto clip = compileClip({slot.track, play->instance});
                    if (clip == session::ClipId{})
                        return {};
                    compiled.slots[track] = session::PlayClip{clip};
                }
                else if (std::holds_alternative<Continue>(slot.action))
                    compiled.slots[track] = session::Continue{};
                else if (std::holds_alternative<Stop>(slot.action))
                    compiled.slots[track] = session::Stop{};
                else
                    compiled.slots[track] = session::Inherit{};
            }
    }

    for (const auto key : overrides)
        if (compileClip(key) == session::ClipId{})
            return {};
    return fixture;
}
}
