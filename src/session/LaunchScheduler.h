#pragma once

#include "MusicalClock.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>

namespace keys::session
{
enum class TrackId : std::uint32_t {};
enum class ClipId : std::uint32_t {};
enum class SceneId : std::uint32_t {};
enum class RequestId : std::uint64_t {};

struct PlayClip { ClipId clip; };
struct Continue {};
struct Stop {};
struct Inherit {};
using SlotAction = std::variant<PlayClip, Continue, Stop, Inherit>;

struct Clip
{
    ClipId id {};
    TrackId track {};
    std::uint32_t lengthTicks = 0;
};

struct Scene
{
    SceneId id {};
    std::optional<SceneId> parent;
    // Slots are ordered by Project::tracks. An unassigned slot cannot launch.
    std::array<std::optional<SlotAction>, 2> slots {};
};

struct Project
{
    std::array<TrackId, 2> tracks {};
    std::array<Scene, 2> scenes {};
    std::array<Clip, 8> clips {};
};

enum class LaunchError { none, stopped, unknownScene, unknownTrack, invalidScene, invalidClip, queueFull };
enum class RequestState { queued, executed, cancelled, superseded };
enum class CancelResult { cancelled, tooLate, alreadyCancelled, superseded, unknownRequest };
enum class PlaybackState { stopped, playing };

struct PendingLaunch
{
    RequestId id;
    std::uint64_t bar;
    std::uint64_t sample;
};

struct LaunchResult
{
    LaunchError error;
    std::optional<PendingLaunch> request;
};

struct RequestStatus
{
    RequestId id;
    RequestState state;
    std::optional<std::uint64_t> executionSample;
};

struct ClipPosition
{
    ClipId id;
    std::uint64_t tick;
    std::uint64_t generation;
};

struct TrackSnapshot
{
    TrackId id {};
    PlaybackState state = PlaybackState::stopped;
    std::optional<ClipPosition> base;
    std::optional<ClipPosition> effective;
    bool overridden = false; // True also for a deliberate silence override.
    std::optional<PendingLaunch> pending;
    std::optional<SlotAction> pendingAction;
};

struct SchedulerSnapshot
{
    PlaybackState transport;
    MusicalClock::Position position;
    std::optional<SceneId> scene;
    std::optional<SceneId> pendingScene;
    std::optional<PendingLaunch> sceneLaunch;
    std::optional<PendingLaunch> clearAll;
    std::array<TrackSnapshot, 2> tracks;
};

struct BlockBoundary
{
    std::uint64_t bar;
    std::uint64_t sample;
    std::uint32_t offset;
};

// Single owner. Serialize all calls between advance() calls on the owning thread.
// No device, UI, cross-thread ingress, or audio rendering is part of this prototype.
class LaunchScheduler
{
public:
    static constexpr std::size_t maxPending = 4;
    static constexpr std::size_t historyCapacity = 32;

    LaunchScheduler(Project project, MusicalClock clock, std::size_t pendingLimit = maxPending);

    // Start a valid scene at sample zero. Returns false if already running or invalid.
    bool start(SceneId scene) noexcept;
    // Stops immediately on the owner thread and cancels pending work without using a queue slot.
    void stop() noexcept;
    LaunchResult launchScene(SceneId scene) noexcept;
    LaunchResult launchTrack(TrackId track, SlotAction action) noexcept;
    LaunchResult clearOverride(TrackId track) noexcept;
    LaunchResult clearAllOverrides() noexcept;
    CancelResult cancel(RequestId id) noexcept;
    std::optional<RequestStatus> requestStatus(RequestId id) const noexcept;
    SchedulerSnapshot snapshot() const noexcept;

    // Process [current sample, current sample + frames). A boundary at the end
    // belongs to the next block. All pending commands target the next eligible bar.
    std::optional<BlockBoundary> advance(std::uint32_t frames) noexcept;

private:
    struct Pending
    {
        enum class Kind { scene, track, clearAll } kind;
        std::size_t index;
        SlotAction action;
        PendingLaunch launch;
    };

    struct Source
    {
        ClipId clip;
        std::uint32_t lengthTicks;
        std::uint64_t startTick;
        std::uint64_t generation;
    };

    struct TrackState
    {
        std::optional<Source> base;
        std::optional<Source> overrideSource;
        bool overridden = false;
    };

    LaunchResult enqueue(Pending::Kind kind, std::size_t index, SlotAction action) noexcept;
    void retire(std::size_t index, RequestState state) noexcept;
    void applyScene(std::size_t index) noexcept;
    void applyTrack(std::size_t index, const SlotAction& action) noexcept;
    void clearTrack(std::size_t index) noexcept;
    void executeBoundary() noexcept;
    std::optional<SlotAction> resolveSlot(std::size_t scene, std::size_t track) const noexcept;
    bool sceneReady(std::size_t index) const noexcept;
    std::optional<std::size_t> sceneIndex(SceneId id) const noexcept;
    std::optional<std::size_t> trackIndex(TrackId id) const noexcept;
    const Clip* findClip(ClipId id, TrackId track) const noexcept;
    Source makeSource(const Clip& clip) noexcept;

    Project project;
    MusicalClock clock;
    std::size_t pendingLimit;
    std::array<std::array<std::optional<SlotAction>, 2>, 2> resolved {};
    std::array<TrackState, 2> tracks {};
    std::optional<SceneId> activeScene;
    std::array<Pending, maxPending> pending {};
    std::size_t pendingCount = 0;
    std::array<std::optional<RequestStatus>, historyCapacity> history {};
    std::size_t historyNext = 0;
    std::uint64_t nextRequest = 1;
    std::uint64_t nextGeneration = 1;
};
}
