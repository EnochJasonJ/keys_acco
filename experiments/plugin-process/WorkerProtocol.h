#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>

namespace keys::insert
{
constexpr std::uint32_t magic = 0x4b494e53;
constexpr std::uint32_t version = 3;
constexpr int mappingFd = 37;
constexpr unsigned maxFrames = 512, maxEffects = 4, maxState = 256 * 1024;
static_assert(std::atomic<std::uint32_t>::is_always_lock_free
    && std::atomic<std::uint64_t>::is_always_lock_free);

enum class SlotState : std::uint32_t { empty, input, output };
enum class Command : std::uint32_t { start, pause, capture, restore, openEditor, closeEditor, shutdown };
enum class Reply : std::uint32_t { ok, invalid, unavailable, failed };
enum class Status : std::uint32_t { boot, loading, ready, rejected, stopped };
enum class Fault : std::uint32_t { none, initHang, processHang, crash, late, stale, editorHang, resetHang };
enum class DspStage : std::uint32_t { idle, pickup, resetWait, processing };
enum class MainStage : std::uint32_t { dispatch, reset, control };

inline auto nowNs()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct alignas(64) Slot
{
    std::atomic<SlotState> state {SlotState::empty};
    std::uint32_t generation = 0, frames = 0;
    std::uint64_t sequence = 0, firstSample = 0, submitted = 0, pickedUp = 0, started = 0, finished = 0, published = 0;
    bool success = false, expired = false, reset = false;
    std::array<float, 2 * maxFrames> samples {};
};

struct alignas(64) Control
{
    std::atomic<std::uint32_t> request {}, response {};
    std::uint32_t requestGeneration = 0, responseGeneration = 0, effect = 0, size = 0;
    Command command {};
    Reply result {};
    std::array<std::uint8_t, maxState> bytes {};
};

// Each process sees a private mapping for one ordered chain. The parent writes
// immutable configuration before spawn. Slot/control ownership moves only via
// release/acquire. There are no process-local pointers in this mapping.
struct Mapping
{
    std::uint32_t signature = magic, protocol = version, layoutBytes = 0;
    std::uint32_t generation = 0, rate = 0, frames = 0;
    std::atomic<Status> status {Status::boot};
    std::atomic<Fault> fault {Fault::none};
    std::atomic<std::uint32_t> dspHeartbeat {}, mainHeartbeat {}, schedulerResult {};
    std::atomic<DspStage> dspStage {DspStage::idle};
    std::atomic<MainStage> mainStage {MainStage::dispatch};
    std::atomic<std::uint64_t> dspSequence {};
    std::atomic<std::uint64_t> consumedThrough {};
    std::uint32_t latency = 0, tail = 0;
    std::array<Slot, 3> audio;
    Control control;
};

inline bool validConfiguration(const Mapping& m)
{
    return m.signature == magic && m.protocol == version && m.layoutBytes == sizeof(Mapping)
        && m.generation != 0 && (m.rate == 44100 || m.rate == 48000)
        && (m.frames == 64 || m.frames == 128 || m.frames == 256 || m.frames == 512);
}

inline bool validJob(const Mapping& m, const Slot& s)
{
    return m.frames != 0 && s.generation == m.generation && s.frames == m.frames
        && s.sequence != 0 && s.sequence - 1 <= std::numeric_limits<std::uint64_t>::max() / m.frames
        && s.firstSample == (s.sequence - 1) * std::uint64_t{m.frames};
}

static_assert(std::atomic<Status>::is_always_lock_free && std::atomic<SlotState>::is_always_lock_free
    && std::atomic<Fault>::is_always_lock_free && std::atomic<DspStage>::is_always_lock_free
    && std::atomic<MainStage>::is_always_lock_free);
}
