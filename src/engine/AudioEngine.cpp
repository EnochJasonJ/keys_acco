#include "AudioEngine.h"
#include "ChordDetector.h"
#include <cmath>

namespace keys::engine
{
namespace
{
using namespace project;

float triangle(float phase) noexcept { return 1.0f - 4.0f * std::abs(phase - 0.5f); }

void accumulate(Stereo& sum, Stereo value) noexcept
{
    sum.left += value.left;
    sum.right += value.right;
}

void peak(Stereo& value, Stereo sample) noexcept
{
    value.left = std::max(value.left, std::abs(sample.left));
    value.right = std::max(value.right, std::abs(sample.right));
}
}

AudioEngine::AudioEngine(std::uint32_t rate) noexcept : sampleRate(rate) {}

AudioEngine::~AudioEngine()
{
    delete active;
    delete pending.load(std::memory_order_relaxed);
    delete retired.load(std::memory_order_relaxed);
}

PublishResult AudioEngine::publish(std::unique_ptr<RenderPlan>& plan) noexcept
{
    if (!plan || plan->sampleRate != sampleRate)
        return PublishResult::incompatible;
    auto* next = plan.release();
    RenderPlan* expected = nullptr;
    if (pending.compare_exchange_strong(expected, next, std::memory_order_release, std::memory_order_relaxed))
        return PublishResult::accepted;
    plan.reset(next);
    return PublishResult::busy;
}

std::unique_ptr<RenderPlan> AudioEngine::collectRetired() noexcept
{
    return std::unique_ptr<RenderPlan>(retired.exchange(nullptr, std::memory_order_acquire));
}

PostResult AudioEngine::post(const Event& event) noexcept
{
    if (commands.push(event))
        return PostResult::accepted;
    // A dropped note-off must not become an indefinitely sounding note.
    requestStop();
    return PostResult::queueFull;
}

void AudioEngine::requestStop() noexcept { stopRequested.store(true, std::memory_order_release); }

void AudioEngine::Ramp::retarget(Stereo next, std::uint32_t frames) noexcept
{
    if (next.left == target.left && next.right == target.right)
        return;
    target = next;
    remaining = frames;
    const auto count = static_cast<float>(frames);
    delta = {(target.left - current.left) / count, (target.right - current.right) / count};
}

Stereo AudioEngine::Ramp::step() noexcept
{
    if (remaining != 0)
    {
        if (--remaining == 0)
            current = target;
        else
            accumulate(current, delta);
    }
    return current;
}

void AudioEngine::adopt() noexcept
{
    if (retired.load(std::memory_order_acquire) != nullptr)
        return;
    auto* next = pending.exchange(nullptr, std::memory_order_acquire);
    if (!next)
        return;

    if (active)
        for (std::size_t i = 0; i < active->tracks.size(); ++i)
        {
            const auto& before = active->tracks[i];
            auto& runtime = tracks[trackSlots[i]];
            const auto index = next->trackIndex(before.id);
            if (!index)
            {
                releaseTrack(runtime);
                runtime = TrackRuntime{};
                continue;
            }

            const auto& after = next->tracks[*index];
            if (!after.audible || after.instrument != before.instrument || after.midiOutput != before.midiOutput)
                releaseTrack(runtime);
            else if (!after.monitor || before.midiInput != after.midiInput || before.midiChannel != after.midiChannel)
                for (auto& voice : runtime.voices)
                    if (voice.held && voice.live)
                        releaseVoice(runtime, voice);
        }

    for (std::size_t i = 0; i < next->tracks.size(); ++i)
    {
        const auto& path = next->tracks[i];
        auto slot = std::find_if(tracks.begin(), tracks.end(), [&](const TrackRuntime& track) { return track.id == path.id; });
        if (slot == tracks.end())
        {
            slot = std::find_if(tracks.begin(), tracks.end(), [](const TrackRuntime& track) { return track.id == TrackId{}; });
            slot->id = path.id;
            slot->gain.current = slot->gain.target = path.gain;
        }
        slot->gain.retarget(path.gain, next->rampFrames);
        trackSlots[i] = static_cast<std::size_t>(slot - tracks.begin());
    }

    const auto previousBuses = buses;
    for (std::size_t i = 0; i < next->buses.size(); ++i)
    {
        const auto& path = next->buses[i];
        const auto previous = std::find_if(previousBuses.begin(), previousBuses.end(),
            [&](const BusRuntime& bus) { return bus.id == path.id; });
        buses[i] = previous == previousBuses.end() ? BusRuntime{path.id, {path.gain, path.gain, {}}} : *previous;
        buses[i].gain.retarget(path.gain, next->rampFrames);
    }
    for (auto i = next->buses.size(); i < buses.size(); ++i)
        buses[i] = {};

    auto* old = active;
    active = next;
    if (old)
        retired.store(old, std::memory_order_release);
}

void AudioEngine::stopNow() noexcept
{
    for (auto& track : tracks)
    {
        releaseTrack(track);
        track.generation = 0;
    }
    if (active)
    {
        for (auto& track : active->tracks)
            track.delay.reset();
        for (auto& bus : active->buses)
            bus.delay.reset();
    }
    commands.discard();
    currentChord = -1;
    running = false;
}

int AudioEngine::acquireWire(MidiPort port, const Event& event, std::uint8_t pitch) noexcept
{
    int free = -1;
    for (std::size_t i = 0; i < wireNotes.size(); ++i)
    {
        auto& wire = wireNotes[i];
        if (wire.owners > 0 && wire.port == port && wire.channel == event.channel && wire.pitch == pitch)
        {
            ++wire.owners;
            return static_cast<int>(i);
        }
        if (wire.owners == 0 && free < 0)
            free = static_cast<int>(i);
    }
    // Reserve a queue slot for every eventual wire note-off. One more slot
    // carries this note-on and one is reserved for its own release.
    if (free < 0 || outbound.writable() < soundingWires + 2
        || !outbound.push({port, event.channel, pitch, event.velocity, eventSample}))
        return -1;
    wireNotes[static_cast<std::size_t>(free)] = {port, event.channel, pitch, 1};
    ++soundingWires;
    return free;
}

void AudioEngine::releaseVoice(TrackRuntime& track, Voice& voice) noexcept
{
    if (voice.wire >= 0)
    {
        auto& wire = wireNotes[static_cast<std::size_t>(voice.wire)];
        if (--wire.owners == 0)
        {
            const auto sent = outbound.push({wire.port, wire.channel, wire.pitch, 0, eventSample});
            jassert(sent); // Capacity was reserved when the note-on was emitted.
            juce::ignoreUnused(sent);
            --soundingWires;
        }
    }
    voice.held = false;
    --track.held;
}

void AudioEngine::releaseTrack(TrackRuntime& track, bool onlyClip) noexcept
{
    if (track.held == 0)
        return;
    for (auto& voice : track.voices)
        if (voice.held && (!onlyClip || !voice.live))
            releaseVoice(track, voice);
}

std::uint8_t AudioEngine::mappedPitch(const RenderPlan::TrackPath& path, std::uint8_t source) const noexcept
{
    if (path.instrument == Instrument::drums || path.chord == ChordMode::fixed || currentChord < 0)
        return source;

    constexpr std::array thirds {4, 3, 4, 3, 4, 2, 5, 3, 4};
    constexpr std::array fifths {7, 7, 7, 7, 7, 7, 7, 6, 8};
    const auto quality = static_cast<std::size_t>(currentChord / 12);
    auto pitch = source + currentChord % 12;
    if (source % 12 == 4)
        pitch += thirds[quality] - 4;
    else if (source % 12 == 7)
        pitch += fifths[quality] - 7;
    return static_cast<std::uint8_t>(std::clamp(pitch, 0, 127));
}

void AudioEngine::noteOn(std::size_t index, const Event& event, bool live) noexcept
{
    const auto& path = active->tracks[index];
    auto& track = tracks[trackSlots[index]];
    if (path.instrument != Instrument::bass && path.instrument != Instrument::drums && path.instrument != Instrument::externalMidi)
        return;

    if (!live)
        for (const auto& voice : track.voices)
            if (voice.held && !voice.live && voice.note == event.note)
                return;
    auto slot = std::find_if(track.voices.begin(), track.voices.end(), [](const Voice& voice) { return !voice.held; });
    if (slot == track.voices.end())
    {
        requestStop();
        return;
    }

    const auto pitch = mappedPitch(path, event.pitch);
    int wire = -1;
    if (path.instrument == Instrument::externalMidi)
    {
        wire = acquireWire(path.midiOutput, event, pitch);
        if (wire < 0)
        {
            requestStop();
            return;
        }
    }

    *slot = {true, live, event.channel, event.pitch, pitch, event.note, sequence++, wire, 0.25f,
             std::min(active->pitchSteps[pitch], 0.49f), static_cast<float>(event.velocity) / 127.0f};
    ++track.held;
}

void AudioEngine::noteOff(std::size_t index, const Event& event, bool live) noexcept
{
    auto& track = tracks[trackSlots[index]];
    Voice* match = nullptr;
    for (auto& voice : track.voices)
    {
        if (!voice.held || voice.live != live)
            continue;
        const bool same = live ? voice.channel == event.channel && voice.pitch == event.pitch : voice.note == event.note;
        if (same && (!match || voice.sequence < match->sequence))
            match = &voice;
    }
    if (match)
        releaseVoice(track, *match);
}

void AudioEngine::route(std::size_t index, const Event& event, bool live, bool on) noexcept
{
    const auto& path = active->tracks[index];
    const auto& track = tracks[trackSlots[index]];
    if (live ? (!path.monitor || path.midiInput != event.port || (path.midiChannel != 0 && path.midiChannel != event.channel))
             : (event.generation == 0 || event.generation != track.generation || event.note == 0))
        return;
    if (on && event.velocity > 0)
    {
        if (path.audible)
            noteOn(index, event, live);
    }
    else
        noteOff(index, event, live);
}

void AudioEngine::dispatch(const Event& event) noexcept
{
    if (event.kind == EventKind::resume)
    {
        running = true;
        return;
    }
    if (!running || !active)
        return;
    if (event.kind == EventKind::chord)
    {
        if (event.chord >= -1 && event.chord <= ChordDetector::augmented * 12 + 11)
            currentChord = event.chord;
        return;
    }
    if (event.kind == EventKind::replaceClip)
    {
        if (const auto index = active->trackIndex(event.track))
        {
            auto& track = tracks[trackSlots[*index]];
            if (track.generation != event.generation)
            {
                releaseTrack(track, true);
                track.generation = event.generation;
            }
        }
        return;
    }
    if (event.channel < 1 || event.channel > 16 || event.pitch > 127 || event.velocity > 127)
        return;
    if (event.kind == EventKind::liveOn || event.kind == EventKind::liveOff)
    {
        if (event.port != 0)
            for (std::size_t index = 0; index < active->tracks.size(); ++index)
                route(index, event, true, event.kind == EventKind::liveOn);
    }
    else if (const auto index = active->trackIndex(event.track))
        route(*index, event, false, event.kind == EventKind::clipOn);
}

float AudioEngine::instrumentSample(const RenderPlan::TrackPath& path, TrackRuntime& track) const noexcept
{
    float value = 0.0f;
    auto remaining = track.held;
    for (auto& voice : track.voices)
    {
        if (!voice.held)
            continue;
        --remaining;
        if (voice.level != 0.0f)
        {
            if (path.instrument == Instrument::bass)
            {
                value += 0.24f * voice.level * triangle(voice.phase);
                voice.phase += voice.step;
            }
            else if (voice.renderedPitch == kickNotes[0] || voice.renderedPitch == kickNotes[1])
            {
                value += 0.28f * voice.level * triangle(voice.phase);
                voice.phase += active->kickStep * (1.0f + 2.0f * voice.level);
                voice.level *= active->kickDecay;
            }
            else
            {
                track.noise ^= track.noise << 13;
                track.noise ^= track.noise >> 17;
                track.noise ^= track.noise << 5;
                const auto noise = static_cast<float>(track.noise & 0xffffu) / 32768.0f - 1.0f;
                const bool snare = voice.renderedPitch == snareNotes[0] || voice.renderedPitch == snareNotes[1];
                value += (snare ? 0.18f : 0.07f) * voice.level * noise;
                voice.level *= snare ? active->snareDecay : active->hatDecay;
            }
            if (voice.phase >= 1.0f)
                voice.phase -= 1.0f;
            if (voice.level < 0.000001f)
                voice.level = 0.0f;
        }
        if (remaining == 0)
            break;
    }
    return value;
}

void AudioEngine::render(AudioBlock block, std::uint32_t first, std::uint32_t end, MeterFrame& meter) noexcept
{
    if (!active || !running || first == end || active->tracks.empty())
        return;
    if (!active->hasTrackInserts)
        for (auto& bus : active->buses)
            std::fill(bus.buffer.begin() + first, bus.buffer.begin() + end, Stereo{});

    const auto inputAt = [&](int channel, std::uint32_t frame)
    {
        if (channel >= 0 && static_cast<std::size_t>(channel) < block.inputs.size())
            if (const auto* input = block.inputs[static_cast<std::size_t>(channel)])
                return input[frame];
        return 0.0f;
    };
    for (std::size_t index = 0; index < active->tracks.size(); ++index)
    {
        auto& path = active->tracks[index];
        auto& runtime = tracks[trackSlots[index]];
        const auto* source = !block.hosted.empty() && !block.hosted[index].left.empty() ? &block.hosted[index] : nullptr;
        const bool monitorAudio = path.monitor && path.inputChannels > 0;
        const bool hasInstrument = runtime.held != 0 && (path.instrument == Instrument::bass || path.instrument == Instrument::drums);
        if (!path.audible || (!source && !monitorAudio && !hasInstrument && path.delay.samples.empty() && runtime.gain.remaining == 0))
            continue;
        auto& buffer = active->buses[path.bus].buffer;
        for (auto frame = first; frame < end; ++frame)
        {
            Stereo signal;
            if (source)
                signal = {source->left[frame], source->right.empty() ? source->left[frame] : source->right[frame]};
            else if (monitorAudio)
            {
                signal.left = inputAt(path.inputChannel, frame);
                signal.right = path.inputChannels == 1 ? signal.left : inputAt(path.inputChannel + 1, frame);
            }
            else if (hasInstrument)
                signal.left = signal.right = instrumentSample(path, runtime);
            if (path.inserts)
            {
                path.insertScratch[frame] = signal.left;
                path.insertScratch[active->capacity + frame] = signal.right;
                continue;
            }
            const auto gain = runtime.gain.step();
            const auto trim = index < block.trackTrim.size() ? block.trackTrim[index] : Stereo{1, 1};
            signal.left *= gain.left * trim.left;
            signal.right *= gain.right * trim.right;
            peak(meter.track[index].peak, signal);
            accumulate(buffer[frame], path.delay.exchange(signal));
        }
    }

    if (!active->hasTrackInserts)
        renderBuses(block, first, end, meter);
}

void AudioEngine::renderInserts(AudioBlock block, MeterFrame& meter) noexcept
{
    for (std::size_t index = 0; index < active->tracks.size(); ++index)
    {
        auto& path = active->tracks[index];
        if (!path.inserts || !path.audible)
            continue;
        auto* left = path.insertScratch.data();
        auto* right = left + active->capacity;
        if (!path.inserts->process(left, right, block.frames))
        {
            if (block.failedInserts)
                *block.failedInserts |= std::uint32_t{1} << index;
            path.delay.reset();
            continue;
        }
        auto& runtime = tracks[trackSlots[index]];
        auto& bus = active->buses[path.bus].buffer;
        const auto trim = index < block.trackTrim.size() ? block.trackTrim[index] : Stereo{1, 1};
        for (unsigned frame = 0; frame < block.frames; ++frame)
        {
            const auto gain = runtime.gain.step();
            const Stereo signal {left[frame] * gain.left * trim.left, right[frame] * gain.right * trim.right};
            peak(meter.track[index].peak, signal);
            accumulate(bus[frame], path.delay.exchange(signal));
        }
    }
}

void AudioEngine::renderBuses(AudioBlock block, std::uint32_t first, std::uint32_t end, MeterFrame& meter) noexcept
{
    for (std::size_t index = 0; index < active->buses.size(); ++index)
    {
        auto& path = active->buses[index];
        auto& runtime = buses[index];
        if (path.mute)
            continue;
        const bool master = path.output == active->buses.size();
        for (auto frame = first; frame < end; ++frame)
        {
            auto signal = path.buffer[frame];
            if (path.channels == 1)
                signal.left = signal.right = (signal.left + signal.right) * 0.5f;
            const auto gain = runtime.gain.step();
            signal.left *= gain.left;
            signal.right *= gain.right;
            peak(meter.bus[index].peak, signal);
            signal = path.delay.exchange(signal);
            if (!master)
                accumulate(active->buses[path.output].buffer[frame], signal);
            else
            {
                if (block.left)
                    block.left[frame] = signal.left;
                if (block.right)
                    block.right[frame] = signal.right;
            }
        }
    }
}

ProcessResult AudioEngine::process(AudioBlock block, std::span<const TimedEvent> events) noexcept
{
    eventSample = sample;
    adopt();
    const bool stopping = stopRequested.exchange(false, std::memory_order_acq_rel);
    if (stopping)
        stopNow();

    if (block.left)
        std::fill_n(block.left, block.frames, 0.0f);
    if (block.right)
        std::fill_n(block.right, block.frames, 0.0f);
    if (block.frames > maxFrames || (active && block.frames > active->capacity))
    {
        stopNow();
        return ProcessResult::invalidBlock;
    }
    if (!block.hosted.empty())
    {
        bool valid = active && block.hosted.size() == active->tracks.size();
        for (std::size_t i = 0; valid && i < block.hosted.size(); ++i)
        {
            const auto& source = block.hosted[i];
            if (source.left.empty() && source.right.empty() && source.track == project::TrackId{})
                continue;
            const auto& path = active->tracks[i];
            valid = source.track == path.id && source.left.size() == block.frames && block.frames != 0
                && ((path.hostedChannels == 1 && source.right.empty())
                    || (path.hostedChannels == 2 && source.right.size() == block.frames));
        }
        if (!valid)
        {
            stopNow();
            return ProcessResult::invalidBlock;
        }
    }
    bool invalid = events.size() > timedCapacity;
    std::uint32_t previous = 0;
    for (const auto& event : events.first(std::min(events.size(), timedCapacity)))
    {
        invalid = invalid || event.frame >= block.frames || event.frame < previous;
        previous = event.frame;
    }
    if (invalid)
    {
        stopNow();
        sample += block.frames;
        return ProcessResult::invalidEvents;
    }

    MeterFrame meter;
    if (!stopping)
    {
        const bool hasInserts = active && active->hasTrackInserts && block.frames != 0;
        if (hasInserts)
        {
            for (auto& path : active->tracks)
                if (path.inserts)
                {
                    std::fill_n(path.insertScratch.data(), block.frames, 0.0f);
                    std::fill_n(path.insertScratch.data() + active->capacity, block.frames, 0.0f);
                }
            for (auto& bus : active->buses)
                std::fill_n(bus.buffer.data(), block.frames, Stereo{});
        }
        auto remaining = commands.readable();
        Event command{};
        while (remaining-- > 0 && commands.pop(command))
            dispatch(command);

        std::uint32_t cursor = 0;
        for (const auto& event : events)
        {
            render(block, cursor, event.frame, meter);
            eventSample = sample + event.frame;
            dispatch(event.event);
            cursor = event.frame;
        }
        render(block, cursor, block.frames, meter);
        if (hasInserts && running)
        {
            renderInserts(block, meter);
            renderBuses(block, 0, block.frames, meter);
        }
    }

    if (active)
    {
        meter.tracks = active->tracks.size();
        meter.buses = active->buses.size();
        for (std::size_t i = 0; i < meter.tracks; ++i)
        {
            meter.track[i].id = active->tracks[i].id;
            meter.track[i].heldNotes = tracks[trackSlots[i]].held;
        }
        for (std::size_t i = 0; i < meter.buses; ++i)
            meter.bus[i].id = active->buses[i].id;
    }
    meter.running = running;
    meters.push(meter);
    sample += block.frames;
    return ProcessResult::ok;
}
}
