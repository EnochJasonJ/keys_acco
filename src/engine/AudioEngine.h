#pragma once

#include "RenderPlan.h"
#include <atomic>

namespace keys::engine
{
enum class EventKind { liveOn, liveOff, clipOn, clipOff, replaceClip, chord, resume };

struct Event
{
    EventKind kind;
    project::TrackId track {}; // Clip events and source replacement target a track ID.
    MidiPort port = 0;          // Live events fan out to armed/on input routes.
    std::uint64_t generation = 0;
    std::uint32_t note = 0;    // Unique token within a clip generation. Live uses FIFO pairing by pitch/channel.
    std::uint8_t channel = 1, pitch = 0, velocity = 0;
    int chord = -1;           // Native ChordDetector encoding.
};

struct TimedEvent { std::uint32_t frame; Event event; };
struct ExternalNote
{
    MidiPort port;
    std::uint8_t channel, pitch, velocity; // 0 velocity denotes a note-off.
    std::uint64_t sample;
};

struct TrackMeter
{
    project::TrackId id {};
    Stereo peak;
    std::uint32_t heldNotes = 0;
};
struct BusMeter { project::BusId id {}; Stereo peak; };
struct MeterFrame
{
    bool running = false;
    std::size_t tracks = 0, buses = 0;
    std::array<TrackMeter, maxTracks> track {};
    std::array<BusMeter, maxBuses> bus {};
};

struct HostedSourceBlock
{
    project::TrackId track {};
    std::span<const float> left, right; // Empty right denotes mono.
};

struct AudioBlock
{
    float* left;
    float* right;
    std::uint32_t frames;
    std::span<const float* const> inputs {};
    // Optional full dense array in the active plan's order. Blank entries are silent.
    // Nonempty channel views start at frame zero and cover exactly this block.
    std::span<const HostedSourceBlock> hosted {};
    std::span<const Stereo> trackTrim {}; // Optional dense block-local gain multipliers.
    std::uint32_t* failedInserts = nullptr; // Optional callback-local dense route bitset.
};

enum class PostResult { accepted, queueFull };
enum class PublishResult { accepted, busy, incompatible };
enum class ProcessResult { ok, invalidBlock, invalidEvents };

namespace detail
{
template <typename T, std::size_t Capacity>
class SpscQueue
{
public:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert((Capacity & (Capacity - 1)) == 0);

    bool push(const T& value) noexcept
    {
        const auto w = write.load(std::memory_order_relaxed);
        if (w - read.load(std::memory_order_acquire) == Capacity)
            return false;
        entries[w & (Capacity - 1)] = value;
        write.store(w + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& value) noexcept
    {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire))
            return false;
        value = entries[r & (Capacity - 1)];
        read.store(r + 1, std::memory_order_release);
        return true;
    }

    // Use from the consumer or producer side respectively.
    std::uint32_t readable() const noexcept
    {
        return write.load(std::memory_order_acquire) - read.load(std::memory_order_relaxed);
    }

    std::uint32_t writable() const noexcept
    {
        return Capacity - (write.load(std::memory_order_relaxed) - read.load(std::memory_order_acquire));
    }

    void discard() noexcept
    {
        read.store(write.load(std::memory_order_acquire), std::memory_order_release);
    }

private:
    std::array<T, Capacity> entries {};
    alignas(64) std::atomic<std::uint32_t> read {0};
    alignas(64) std::atomic<std::uint32_t> write {0};
};
}

// process() has one callback owner. publish/post/collect/read have one control
// owner. Call requestStop(), process a final block and drain MIDI before
// disconnecting the callback. Destroy AudioEngine only after both owners stop.
class AudioEngine
{
public:
    static constexpr std::size_t commandCapacity = 256, timedCapacity = 1024;

    explicit AudioEngine(std::uint32_t sampleRate) noexcept;
    ~AudioEngine();
    PublishResult publish(std::unique_ptr<RenderPlan>& plan) noexcept;
    std::unique_ptr<RenderPlan> collectRetired() noexcept;
    PostResult post(const Event& event) noexcept;
    void requestStop() noexcept;
    // Timed events must be in nondecreasing frame order. At a shared frame the
    // supplied order is authoritative: retire a clip before its replacement emits notes.
    // Input and output buffers must not alias.
    ProcessResult process(AudioBlock block, std::span<const TimedEvent> events = {}) noexcept;
    bool readExternal(ExternalNote& note) noexcept { return outbound.pop(note); }
    // Meter frames are best-effort. Drain regularly to see recent state.
    bool readMeter(MeterFrame& meter) noexcept { return meters.pop(meter); }

private:
    static constexpr std::size_t voicesPerTrack = 32, wires = 256;
    struct Ramp
    {
        Stereo current, target, delta;
        std::uint32_t remaining = 0;
        void retarget(Stereo next, std::uint32_t frames) noexcept;
        Stereo step() noexcept;
    };
    struct Voice
    {
        bool held = false, live = false;
        std::uint8_t channel = 1, pitch = 0, renderedPitch = 0;
        std::uint32_t note = 0;
        std::uint64_t sequence = 0;
        int wire = -1;
        float phase = 0, step = 0, level = 0;
    };
    struct TrackRuntime
    {
        project::TrackId id {};
        std::uint64_t generation = 0;
        Ramp gain;
        std::array<Voice, voicesPerTrack> voices {};
        std::uint32_t held = 0, noise = 0x12345678;
    };
    struct BusRuntime { project::BusId id {}; Ramp gain; };

    struct WireNote
    {
        MidiPort port = 0;
        std::uint8_t channel = 0, pitch = 0;
        std::uint32_t owners = 0;
    };

    void adopt() noexcept;
    void stopNow() noexcept;
    void dispatch(const Event& event) noexcept;
    void route(std::size_t index, const Event& event, bool live, bool on) noexcept;
    void noteOn(std::size_t index, const Event& event, bool live) noexcept;
    void noteOff(std::size_t index, const Event& event, bool live) noexcept;
    void releaseVoice(TrackRuntime& track, Voice& voice) noexcept;
    void releaseTrack(TrackRuntime& track, bool onlyClip = false) noexcept;
    int acquireWire(MidiPort port, const Event& event, std::uint8_t pitch) noexcept;
    std::uint8_t mappedPitch(const RenderPlan::TrackPath& path, std::uint8_t source) const noexcept;
    void render(AudioBlock block, std::uint32_t first, std::uint32_t end, MeterFrame& meter) noexcept;
    void renderInserts(AudioBlock, MeterFrame&) noexcept;
    void renderBuses(AudioBlock, std::uint32_t first, std::uint32_t end, MeterFrame&) noexcept;
    float instrumentSample(const RenderPlan::TrackPath& path, TrackRuntime& track) const noexcept;

    static_assert(std::atomic<RenderPlan*>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    std::uint32_t sampleRate;
    std::atomic<RenderPlan*> pending {nullptr}, retired {nullptr};
    RenderPlan* active = nullptr;
    std::atomic<bool> stopRequested {false};
    detail::SpscQueue<Event, commandCapacity> commands;
    detail::SpscQueue<ExternalNote, 512> outbound;
    detail::SpscQueue<MeterFrame, 8> meters;
    std::array<TrackRuntime, maxTracks> tracks {};
    std::array<BusRuntime, maxBuses> buses {};
    std::array<std::size_t, maxTracks> trackSlots {};
    std::array<WireNote, wires> wireNotes {};
    std::uint32_t soundingWires = 0;
    std::uint64_t sample = 0, eventSample = 0, sequence = 1;
    int currentChord = -1;
    bool running = true;
};
}
