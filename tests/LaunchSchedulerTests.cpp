#include "session/LaunchScheduler.h"
#include <cstdio>
#include <cstdlib>
#include <new>

namespace
{
bool countAllocations = false;
std::size_t allocations = 0;

void* allocate(std::size_t size)
{
    if (countAllocations)
        ++allocations;
    if (auto* pointer = std::malloc(size == 0 ? 1 : size))
        return pointer;
    throw std::bad_alloc{};
}

void* allocateAligned(std::size_t size, std::align_val_t alignment)
{
    if (countAllocations)
        ++allocations;
    const auto align = static_cast<std::size_t>(alignment);
    if (auto* pointer = std::aligned_alloc(align, (size == 0 ? 1 : (size - 1) / align + 1) * align))
        return pointer;
    throw std::bad_alloc{};
}
}

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, std::align_val_t alignment) { return allocateAligned(size, alignment); }
void* operator new[](std::size_t size, std::align_val_t alignment) { return allocateAligned(size, alignment); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept { std::free(pointer); }

namespace
{
using namespace keys::session;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); std::exit(1); } } while (false)

constexpr TrackId drums{12}, bass{38};
constexpr SceneId mainA{101}, mainB{202};
constexpr ClipId drumsA{1001}, bassA{1002}, drumsB{2001}, bassB{2002}, bassSolo{3002};
constexpr auto barTicks = MusicalClock::ticksPerBar;

Project fixture()
{
    Project project;
    project.tracks = { drums, bass };
    project.scenes = { Scene{mainA, {}, { PlayClip{drumsA}, PlayClip{bassA} }},
                       Scene{mainB, {}, { PlayClip{drumsB}, PlayClip{bassB} }} };
    project.clips = { Clip{drumsA, drums, barTicks * 2}, Clip{bassA, bass, barTicks * 3},
                      Clip{drumsB, drums, barTicks * 2}, Clip{bassB, bass, barTicks * 3},
                      Clip{bassSolo, bass, barTicks} };
    return project;
}

PendingLaunch accepted(const LaunchResult& result)
{
    CHECK(result.error == LaunchError::none && result.request);
    return *result.request;
}

ClipPosition effective(const LaunchScheduler& scheduler, std::size_t track)
{
    const auto state = scheduler.snapshot().tracks[track].effective;
    CHECK(state);
    return *state;
}

std::optional<BlockBoundary> advance(LaunchScheduler& scheduler, std::uint32_t frames)
{
    const auto before = allocations;
    countAllocations = true;
    const auto result = scheduler.advance(frames);
    countAllocations = false;
    CHECK(allocations == before);
    return result;
}

BlockBoundary advanceTo(LaunchScheduler& scheduler, const PendingLaunch& launch, std::uint32_t frames)
{
    for (;;)
    {
        const auto start = scheduler.snapshot().position.sample;
        CHECK(start <= launch.sample);
        if (auto boundary = advance(scheduler, frames))
        {
            CHECK(boundary->sample == launch.sample && boundary->bar == launch.bar);
            CHECK(boundary->offset == launch.sample - start && boundary->offset < frames);
            return *boundary;
        }
    }
}

RequestStatus status(const LaunchScheduler& scheduler, const PendingLaunch& launch)
{
    const auto value = scheduler.requestStatus(launch.id);
    CHECK(value);
    return *value;
}

void timingAndOverride(std::uint32_t rate, std::uint32_t buffer, std::uint64_t firstBar)
{
    LaunchScheduler scheduler(fixture(), MusicalClock(rate, 108));
    CHECK(scheduler.start(mainA));
    CHECK(!advance(scheduler, buffer));
    const auto change = accepted(scheduler.launchScene(mainB));
    CHECK(change.bar == 1 && change.sample == firstBar);
    CHECK(scheduler.snapshot().scene == mainA && scheduler.snapshot().pendingScene == mainB);
    CHECK(status(scheduler, change).state == RequestState::queued);
    const auto boundary = advanceTo(scheduler, change, buffer);
    CHECK(boundary.offset == firstBar % buffer && boundary.offset != 0);
    CHECK(scheduler.snapshot().scene == mainB && !scheduler.snapshot().pendingScene);
    CHECK(effective(scheduler, 0).id == drumsB && effective(scheduler, 1).id == bassB);
    CHECK(status(scheduler, change).executionSample == firstBar);
    CHECK(scheduler.cancel(change.id) == CancelResult::tooLate);

    const auto drumBefore = effective(scheduler, 0);
    const auto originalBass = effective(scheduler, 1);
    const auto cancelled = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    CHECK(scheduler.cancel(cancelled.id) == CancelResult::cancelled);
    CHECK(scheduler.cancel(cancelled.id) == CancelResult::alreadyCancelled);
    CHECK(!scheduler.snapshot().tracks[1].pending);
    const auto solo = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    CHECK(std::holds_alternative<PlayClip>(*scheduler.snapshot().tracks[1].pendingAction));
    advanceTo(scheduler, solo, buffer);
    CHECK(effective(scheduler, 0).id == drumsB && effective(scheduler, 0).generation == drumBefore.generation);
    CHECK(effective(scheduler, 0).tick >= barTicks);
    CHECK(effective(scheduler, 1).id == bassSolo && scheduler.snapshot().tracks[1].overridden);
    CHECK(effective(scheduler, 1).tick < barTicks);

    const auto restore = accepted(scheduler.clearOverride(bass));
    advanceTo(scheduler, restore, buffer);
    CHECK(!scheduler.snapshot().tracks[1].overridden);
    CHECK(effective(scheduler, 1).id == bassB && effective(scheduler, 1).generation == originalBass.generation);
    CHECK(effective(scheduler, 1).tick >= barTicks * 2);
    CHECK(effective(scheduler, 0).generation == drumBefore.generation);
}

void clockRoundingAndCutoff()
{
    MusicalClock clock(44100, 137);
    for (std::uint64_t bar = 0; bar <= 4096; ++bar)
    {
        const auto numerator = bar * 44100 * 240;
        const auto sample = clock.sampleAtBar(bar);
        CHECK(sample * 137 >= numerator);
        CHECK(sample == 0 || (sample - 1) * 137 < numerator);
    }

    LaunchScheduler scheduler(fixture(), MusicalClock(48000, 108));
    CHECK(scheduler.start(mainA));
    CHECK(!advance(scheduler, 1));
    const auto request = accepted(scheduler.launchScene(mainB));
    CHECK(!advance(scheduler, static_cast<std::uint32_t>(request.sample - 1)));
    CHECK(!advance(scheduler, 0));
    CHECK(scheduler.snapshot().scene == mainA);
    CHECK(scheduler.cancel(request.id) == CancelResult::cancelled);
    CHECK(!advance(scheduler, 1));
    CHECK(scheduler.snapshot().scene == mainA);
    const auto afterCutoff = accepted(scheduler.launchScene(mainB));
    CHECK(afterCutoff.bar == 2);

    scheduler.stop();
    CHECK(scheduler.start(mainA));
    const auto atStart = accepted(scheduler.launchScene(mainB));
    CHECK(atStart.sample == 0 && advanceTo(scheduler, atStart, 64).offset == 0);
}

void ordering()
{
    LaunchScheduler scheduler(fixture(), MusicalClock(44100, 108));
    CHECK(scheduler.start(mainA));
    advance(scheduler, 1);
    const auto superseded = accepted(scheduler.launchScene(mainA));
    const auto scene = accepted(scheduler.launchScene(mainB));
    const auto overrideRequest = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    CHECK(scheduler.cancel(superseded.id) == CancelResult::superseded);
    advanceTo(scheduler, scene, 128);
    CHECK(status(scheduler, overrideRequest).state == RequestState::superseded);
    CHECK(effective(scheduler, 1).id == bassB);

    const auto earlierTrack = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    const auto laterScene = accepted(scheduler.launchScene(mainA));
    advanceTo(scheduler, laterScene, 128);
    CHECK(status(scheduler, earlierTrack).state == RequestState::superseded);
    CHECK(effective(scheduler, 1).id == bassA);

    const auto drumStop = accepted(scheduler.launchTrack(drums, Stop{}));
    const auto staleBass = accepted(scheduler.launchTrack(bass, Stop{}));
    const auto bassClip = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    CHECK(scheduler.cancel(staleBass.id) == CancelResult::superseded);
    advanceTo(scheduler, bassClip, 256);
    CHECK(status(scheduler, drumStop).executionSample == status(scheduler, bassClip).executionSample);
    CHECK(scheduler.snapshot().tracks[0].overridden && !scheduler.snapshot().tracks[0].effective);
    CHECK(effective(scheduler, 1).id == bassSolo);

    const auto oldDrums = accepted(scheduler.launchTrack(drums, Stop{}));
    const auto all = accepted(scheduler.clearAllOverrides());
    const auto newBass = accepted(scheduler.launchTrack(bass, Stop{}));
    advanceTo(scheduler, all, 256);
    CHECK(status(scheduler, oldDrums).state == RequestState::superseded);
    CHECK(status(scheduler, newBass).state == RequestState::executed);
    CHECK(effective(scheduler, 0).id == drumsA);
    CHECK(scheduler.snapshot().tracks[1].overridden && !scheduler.snapshot().tracks[1].effective);

    const auto relaunch = accepted(scheduler.launchScene(mainA));
    advanceTo(scheduler, relaunch, 256);
    CHECK(!scheduler.snapshot().tracks[1].overridden && effective(scheduler, 1).id == bassA);
}

void explicitSlots()
{
    auto project = fixture();
    project.scenes[1].parent = mainA;
    project.scenes[1].slots = { Continue{}, Inherit{} };
    LaunchScheduler scheduler(project, MusicalClock(48000, 108));
    CHECK(scheduler.start(mainA));
    advance(scheduler, 1);
    const auto drum = effective(scheduler, 0);
    const auto bassSource = effective(scheduler, 1);
    const auto change = accepted(scheduler.launchScene(mainB));
    advanceTo(scheduler, change, 512);
    CHECK(effective(scheduler, 0).generation == drum.generation && effective(scheduler, 0).tick >= barTicks);
    CHECK(effective(scheduler, 1).id == bassA && effective(scheduler, 1).generation != bassSource.generation);

    const auto silence = accepted(scheduler.launchTrack(bass, Stop{}));
    advanceTo(scheduler, silence, 512);
    const auto keep = accepted(scheduler.launchTrack(bass, Continue{}));
    advanceTo(scheduler, keep, 512);
    CHECK(scheduler.snapshot().tracks[1].overridden && !scheduler.snapshot().tracks[1].effective);
    const auto inherit = accepted(scheduler.launchTrack(bass, Inherit{}));
    advanceTo(scheduler, inherit, 512);
    CHECK(!scheduler.snapshot().tracks[1].overridden && effective(scheduler, 1).id == bassA);

    project.scenes[1].slots[1] = Stop{};
    LaunchScheduler stopSlot(project, MusicalClock(48000, 108));
    CHECK(stopSlot.start(mainB));
    CHECK(!stopSlot.snapshot().tracks[0].effective && !stopSlot.snapshot().tracks[1].base);

    project.scenes[1].slots[1].reset();
    LaunchScheduler unassigned(project, MusicalClock(48000, 108));
    CHECK(unassigned.start(mainA));
    CHECK(unassigned.launchScene(mainB).error == LaunchError::invalidScene);
    CHECK(unassigned.snapshot().scene == mainA && !unassigned.snapshot().pendingScene);

    project.scenes[1].slots[1] = Inherit{};
    project.scenes[1].parent = mainB;
    LaunchScheduler cyclic(project, MusicalClock(48000, 108));
    CHECK(!cyclic.start(mainB));
}

void overflowAndStop()
{
    auto project = fixture();
    LaunchScheduler scheduler(project, MusicalClock(48000, 108), 2);
    CHECK(scheduler.launchScene(mainA).error == LaunchError::stopped);
    CHECK(scheduler.start(mainA));
    CHECK(scheduler.launchScene(SceneId{55}).error == LaunchError::unknownScene);
    CHECK(scheduler.launchTrack(bass, PlayClip{drumsA}).error == LaunchError::invalidClip);
    CHECK(scheduler.launchTrack(TrackId{55}, Stop{}).error == LaunchError::unknownTrack);
    const auto scene = accepted(scheduler.launchScene(mainB));
    const auto oldBass = accepted(scheduler.launchTrack(bass, PlayClip{bassSolo}));
    CHECK(scheduler.launchTrack(drums, Stop{}).error == LaunchError::queueFull);
    CHECK(scheduler.clearAllOverrides().error == LaunchError::queueFull);
    const auto replacement = accepted(scheduler.launchTrack(bass, Stop{}));
    CHECK(scheduler.cancel(oldBass.id) == CancelResult::superseded);

    scheduler.stop();
    CHECK(!scheduler.snapshot().scene && !scheduler.snapshot().tracks[0].effective);
    CHECK(scheduler.snapshot().transport == PlaybackState::stopped);
    CHECK(scheduler.cancel(scene.id) == CancelResult::alreadyCancelled);
    CHECK(scheduler.cancel(replacement.id) == CancelResult::alreadyCancelled);
    CHECK(!advance(scheduler, 512));
    CHECK(scheduler.start(mainA));
    CHECK(!advance(scheduler, 512));
    CHECK(scheduler.snapshot().scene == mainA);

    for (std::size_t i = 0; i < LaunchScheduler::historyCapacity; ++i)
    {
        const auto request = accepted(scheduler.launchTrack(bass, Stop{}));
        CHECK(scheduler.cancel(request.id) == CancelResult::cancelled);
    }
    CHECK(scheduler.cancel(scene.id) == CancelResult::unknownRequest);
}
}

int main()
{
    for (const std::uint32_t buffer : { 64, 128, 256, 512 })
    {
        timingAndOverride(44100, buffer, 98000);
        timingAndOverride(48000, buffer, 106667);
    }
    clockRoundingAndCutoff();
    ordering();
    explicitSlots();
    overflowAndStop();
    std::puts("PASS: hybrid scheduler at 44.1/48 kHz and 64/128/256/512 frames");
    std::puts("PASS: bar offsets, slot semantics, overrides, cancellations, priority, queue-full stop, and no C++ allocations during advancement");
}
