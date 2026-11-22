#pragma once

#include "project/ProjectDocument.h"
#include "session/LaunchScheduler.h"
#include <span>

namespace keys::project::test
{
struct TrackClip
{
    TrackId track;
    InstanceId instance;
};

struct SchedulerFixture
{
    session::Project project;
    std::array<TrackClip, 8> clipKeys {};

    session::ClipId clipId(TrackClip key) const noexcept;
};

std::optional<SchedulerFixture> compileFixture(const ProjectDocument& document,
                                               std::array<SceneId, 2> selectedScenes,
                                               std::span<const TrackClip> overrides = {});
}
