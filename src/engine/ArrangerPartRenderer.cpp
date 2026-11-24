#include "ArrangerPartRenderer.h"
#include "StylePartsFile.h"

namespace keys::engine
{
using namespace project;

class ArrangerPartRenderer::Playhead final : public juce::AudioPlayHead
{
public:
    explicit Playhead(unsigned sampleRate) : rate(sampleRate) {}

    void update(std::uint64_t sample, double tick, double tempo, bool playing) noexcept
    {
        serial.fetch_add(1);
        position.store(sample);
        phase.store(tick);
        bpm.store(tempo);
        running.store(playing);
        serial.fetch_add(1);
    }

    juce::Optional<PositionInfo> getPosition() const override
    {
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            const auto before = serial.load();
            if (before & 1)
                continue;
            PositionInfo info;
            const auto ppq = phase.load() / StyleTimeline::ticksPerBeat;
            const auto sample = position.load();
            info.setTimeInSamples(static_cast<std::int64_t>(sample));
            info.setTimeInSeconds(static_cast<double>(sample) / rate);
            info.setPpqPosition(ppq);
            info.setPpqPositionOfLastBarStart(std::floor(ppq / 4) * 4);
            info.setTimeSignature(TimeSignature{4, 4});
            info.setBpm(bpm.load());
            info.setIsPlaying(running.load());
            if (serial.load() == before)
                return info;
        }
        return {};
    }

private:
    static_assert(std::atomic<double>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free
        && std::atomic<bool>::is_always_lock_free);
    const unsigned rate;
    std::atomic<std::uint64_t> serial{0}, position{0};
    std::atomic<double> phase{0}, bpm{120};
    std::atomic<bool> running{false};
};

struct ArrangerPartRenderer::Route
{
    enum Kind { release, control, attack };
    struct Event { unsigned tick, index; Kind kind; };
    StylePart part;
    TrackId track;
    unsigned dense = 0;
    plugins::HostedInstrument* instrument = nullptr;
    std::vector<Event> events;
    std::vector<int> mapped;
    std::array<std::array<unsigned, 128>, 16> held {};
    std::array<bool, 16> touched {};
    juce::MidiBuffer midi;
    std::size_t cursor = 0;
    std::uint64_t cycle = 0, generation = 0;
    bool audible = true, started = false, processed = false;
    std::atomic<bool> fault {false};

    void begin(double tick) noexcept
    {
        cycle = part.repeat ? static_cast<std::uint64_t>(tick / part.length) : 0;
        const auto localTick = tick - cycle * part.length;
        cursor = static_cast<std::size_t>(std::lower_bound(events.begin(), events.end(), localTick,
            [](const Event& event, double position) { return event.tick < position; }) - events.begin());
        started = true;
    }

    void releaseMidi(int frame) noexcept
    {
        for (int ch = 0; ch < 16; ++ch)
        {
            if (!touched[ch])
                continue;
            midi.addEvent(juce::MidiMessage::controllerEvent(ch + 1, 64, 0), frame);
            for (int pitch = 0; pitch < 128; ++pitch)
                if (held[ch][pitch] != 0)
                    midi.addEvent(juce::MidiMessage::noteOff(ch + 1, pitch), frame);
            midi.addEvent(juce::MidiMessage::allNotesOff(ch + 1), frame);
            midi.addEvent(juce::MidiMessage::controllerEvent(ch + 1, 121, 0), frame);
            midi.addEvent(juce::MidiMessage::pitchWheel(ch + 1, 8192), frame);
            held[ch].fill(0);
            touched[ch] = false;
        }
    }
};

struct ArrangerPartRenderer::SectionPlan
{
    explicit SectionPlan(unsigned rate) : mixer(rate) {}
    AudioEngine mixer;
    std::vector<std::unique_ptr<Route>> routes;
    struct Mix
    {
        PartId id {};
        std::atomic<std::uint64_t> value {0};
        bool mono = false, available = true;
        void set(const StylePartMixer& mix) noexcept
        {
            const auto side = [&](double pan)
            {
                return static_cast<std::uint64_t>(65536 * mix.gain *
                    std::sqrt(mono ? 1 + pan : 1 + std::min(0.0, pan)));
            };
            value.store(side(-mix.pan) | (side(mix.pan) << 22) |
                (std::uint64_t(mix.mute) << 44) | (std::uint64_t(mix.solo) << 45), std::memory_order_relaxed);
        }
    };
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::array<Mix, maxTracks> mix;
    std::array<HostedSourceBlock, maxTracks> sources {};
    std::array<Stereo, maxTracks> trim {};
    std::array<bool, maxTracks> audible {};
    std::size_t tracks = 0;
};

ArrangerPartRenderer::ArrangerPartRenderer(Arranger& source, LiveControls& controls, unsigned rate, unsigned frames)
    : arranger(source), live(controls), deviceRate(rate), mixCapacity(std::min(frames, unsigned(maxFrames))),
      playhead(std::make_unique<Playhead>(rate)), drums(frames), bass(frames), cue(frames),
      left(mixCapacity), right(mixCapacity), ticks(frames), chords(frames) {}

std::unique_ptr<ArrangerPartRenderer> ArrangerPartRenderer::prepare(Arranger& arranger, LiveControls& live,
    const StyleTimeline& style, unsigned rate, unsigned frames, std::span<const Binding> bindings)
{
    if (rate < 8000 || rate > 384000 || !frames || frames > 65536 || !style::validateParts(style.parts).wasOk())
        return {};
    for (const auto& binding : bindings)
        if (!binding.instrument || !binding.instrument->matches(rate, std::min(frames, unsigned(maxFrames)))
            || !binding.instrument->layoutMatches() || binding.instrument->processor().producesMidi()
            || binding.instrument->processor().getPlayHead()
            || std::count_if(bindings.begin(), bindings.end(), [&](const auto& b)
                { return b.id == binding.id || b.instrument == binding.instrument; }) != 1)
            return {};

    auto result = std::unique_ptr<ArrangerPartRenderer>(new ArrangerPartRenderer(arranger, live, rate, frames));
    // The final plan is the legacy-only route for recording and stopped chunks.
    for (unsigned index = 0; index <= sectionCount; ++index)
    {
        const bool legacy = index == sectionCount;
        auto section = std::make_unique<SectionPlan>(rate);
        ProjectDocument project;
        project.master = BusId{1};
        project.buses.push_back({project.master, "Master", {}, 2, {}, {}});
        std::vector<HostedSourceLayout> layouts;
        for (unsigned lane = 0; lane < trackCount; ++lane)
        {
            Track track;
            track.id = TrackId{lane + 1};
            track.name = lane ? "Bass" : "Drums";
            track.kind = TrackKind::audio;
            track.output = project.master;
            track.audioInput = int(lane * 2 + 1);
            track.audioChannels = 2;
            track.monitoring = MonitorMode::on;
            auto& mix = section->mix[lane];
            if (!legacy)
            {
                mix.id = style::Parts::legacyId(index, lane);
                mix.available = std::none_of(style.parts.sections[index].begin(), style.parts.sections[index].end(),
                    [&](const auto& part) { return part.id == mix.id; });
            }
            mix.set(legacy ? StylePartMixer{} : style.parts.legacyMix[index][lane].value_or(StylePartMixer{}));
            project.tracks.push_back(track);
        }
        if (!legacy)
        for (const auto& part : style.parts.sections[index])
        {
            auto route = std::make_unique<Route>();
            route->part = part;
            route->track = TrackId{static_cast<unsigned>(project.tracks.size() + 1)};
            Track track;
            track.id = route->track;
            track.name = juce::String(part.name);
            track.output = project.master;
            auto& mix = section->mix[project.tracks.size()];
            mix.id = part.id;
            track.instrument = part.instrument == PartInstrument::bass ? Instrument::bass :
                               part.instrument == PartInstrument::drums ? Instrument::drums : Instrument::plugin;
            if (part.instrument == PartInstrument::hosted)
            {
                track.instrumentSlot = PluginSlot{PluginId{static_cast<unsigned>(part.id)},
                    juce::String(part.format), juce::String(part.identifier), {}, {}};
                const auto binding = std::find_if(bindings.begin(), bindings.end(),
                    [&](const auto& b) { return b.id == part.id; });
                if (binding != bindings.end() && !part.bypass)
                {
                    route->instrument = binding->instrument;
                    route->midi.ensureSize(128 * 1024);
                    layouts.push_back({track.id, route->instrument->outputChannels(), 1.0f});
                }
                else
                {
                    mix.available = false;
                }
            }
            mix.mono = route->instrument ? route->instrument->outputChannels() == 1 : part.instrument != PartInstrument::hosted;
            mix.set(part.mixer);
            route->mapped.resize(part.notes.size(), -1);
            for (unsigned i = 0; i < part.notes.size(); ++i)
            {
                route->events.push_back({part.notes[i].tick, i, Route::attack});
                route->events.push_back({part.notes[i].tick + part.notes[i].length, i, Route::release});
            }
            if (route->instrument)
                for (unsigned i = 0; i < part.events.size(); ++i)
                    route->events.push_back({part.events[i].tick, i, Route::control});
            std::stable_sort(route->events.begin(), route->events.end(), [](auto a, auto b)
            {
                return a.tick == b.tick ? a.kind < b.kind : a.tick < b.tick;
            });
            project.tracks.push_back(track);
            section->routes.push_back(std::move(route));
        }
        PrepareOptions options;
        options.sampleRate = rate;
        options.blockCapacity = result->mixCapacity;
        options.inputChannels = 4;
        options.hostedSources = layouts;
        auto plan = RenderPlan::prepare(project, options);
        if (!plan.plan)
            return {};
        section->tracks = plan.plan->trackIds().size();
        for (auto& route : section->routes)
        {
            route->dense = *plan.plan->trackIndex(route->track);

        }
        if (section->mixer.publish(plan.plan) != PublishResult::accepted
            || section->mixer.post({EventKind::resume}) != PostResult::accepted
            || section->mixer.process({nullptr, nullptr, 0}) != ProcessResult::ok)
            return {};
        if (legacy)
            result->legacy = std::move(section);
        else
            result->sections[index] = std::move(section);
    }
    for (auto& section : result->sections)
        for (auto& route : section->routes)
            if (route->instrument)
                route->instrument->processor().setPlayHead(result->playhead.get());
    return result;
}

ArrangerPartRenderer::~ArrangerPartRenderer()
{
    retireAfterDetach();
    for (auto& section : sections)
        if (section)
            for (auto& route : section->routes)
                if (route->instrument && route->instrument->processor().getPlayHead() == playhead.get())
                    route->instrument->processor().setPlayHead(nullptr);
}

bool ArrangerPartRenderer::failed(PartId id) const noexcept
{
    for (const auto& section : sections)
        for (const auto& route : section->routes)
            if (route->part.id == id)
                return route->fault.load(std::memory_order_relaxed);
    return false;
}

void ArrangerPartRenderer::setMix(unsigned index, PartId id, const StylePartMixer& value) noexcept
{
    if (index >= sections.size() || !style::validMixer(value))
        return;
    for (auto& mix : sections[index]->mix)
        if (mix.available && mix.id == id)
        {
            mix.set(value);
            return;
        }
}

void ArrangerPartRenderer::leaveSection() noexcept
{
    if (active < 0)
        return;
    auto& section = *sections[active];
    playhead->update(nextSample, lastTick, lastBpm, false);
    for (auto& route : section.routes)
    {
        if (route->processed && route->instrument)
        {
            route->midi.clear();
            route->releaseMidi(0);
            if (!route->midi.isEmpty() && !route->instrument->renderPreparedMidi(1, route->midi))
                route->fault.store(true, std::memory_order_relaxed);
        }
        std::fill(route->mapped.begin(), route->mapped.end(), -1);
        route->started = route->processed = false;
        route->audible = true;
    }
    section.mixer.requestStop();
    section.mixer.process({nullptr, nullptr, 0});
    section.mixer.post({EventKind::resume});
    active = -1;
}

void ArrangerPartRenderer::retireAfterDetach() noexcept { leaveSection(); }

void ArrangerPartRenderer::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    arranger.audioDeviceAboutToStart(device);
    deviceMatches = !deviceStarted && device->getCurrentSampleRate() == deviceRate;
    deviceStarted = true;
    interrupted = true;
}

void ArrangerPartRenderer::audioDeviceStopped()
{
    arranger.audioDeviceStopped();
    interrupted = true;
}

void ArrangerPartRenderer::mixChunk(float* const* outputs, int channels, unsigned start, unsigned count,
                                   const Arranger::ClockPoint& clock) noexcept
{
    const int sectionIndex = clock.playing && !clock.recording ? clock.section : -1;
    const auto sample = clock.transportSample + (start - clock.frame);
    const bool repeatingPass = active >= 0 && active == sectionIndex && pass != clock.pass;
    if (active != sectionIndex)
    {
        leaveSection();
        active = sectionIndex;
    }
    pass = clock.pass;
    auto& section = active < 0 ? *legacy : *sections[active];
    auto sources = std::span(section.sources).first(section.tracks);
    std::fill(sources.begin(), sources.end(), HostedSourceBlock{});
    std::array<std::uint64_t, maxTracks> packed {};
    bool anySolo = false;
    for (std::size_t i = 0; i < section.tracks; ++i)
    {
        packed[i] = section.mix[i].value.load(std::memory_order_relaxed);
        anySolo |= section.mix[i].available && (packed[i] & (1ull << 45));
    }
    for (std::size_t i = 0; i < section.tracks; ++i)
    {
        constexpr auto gainMask = (1ull << 22) - 1;
        const auto value = packed[i];
        section.audible[i] = section.mix[i].available && !(value & (1ull << 44))
            && (!anySolo || (value & (1ull << 45)));
        section.trim[i] = section.audible[i]
            ? Stereo{float(value & gainMask) / 65536, float((value >> 22) & gainMask) / 65536} : Stereo{};
    }
    std::size_t total = 0;
    nextSample = sample + count;
    lastTick = active < 0 ? 0.0 : ticks[start + count - 1] + clock.bpm * 16.0 / deviceRate;
    lastBpm = clock.bpm;
    playhead->update(sample, active < 0 ? 0.0 : ticks[start], clock.bpm, active >= 0);

    for (auto& owned : section.routes)
    {
        auto& route = *owned;
        const auto audible = section.audible[route.dense];
        if (route.fault.load(std::memory_order_relaxed))
            continue;
        if (!audible && !route.started)
        {
            route.audible = false;
            continue;
        }
        const auto previous = total;
        auto heldBefore = route.held;
        const auto touchedBefore = route.touched;
        auto builtIn = [&](unsigned frame, EventKind kind, const StylePartNote* note = nullptr, int pitch = 0)
        {
            if (total >= ordered.size() - maxTracks)
                return false;
            auto& out = ordered[total];
            out = {{frame, {kind, route.track, 0, route.generation,
                    note ? note->id : 0u, static_cast<std::uint8_t>(note ? note->channel : 1),
                    static_cast<std::uint8_t>(pitch), static_cast<std::uint8_t>(note ? note->velocity : 0)}},
                    static_cast<unsigned>(total)};
            ++total;
            return true;
        };
        route.midi.clear();
        if (repeatingPass)
        {
            if (route.instrument)
                route.releaseMidi(0);
            std::fill(route.mapped.begin(), route.mapped.end(), -1);
            route.started = false;
        }
        if (route.instrument && route.instrument->playbackFailed())
        {
            route.fault.store(true, std::memory_order_relaxed);
            continue;
        }
        bool valid = true;
        unsigned visited = 0;
        const auto reset = [&](unsigned frame)
        {
            if (route.instrument)
                route.releaseMidi(static_cast<int>(frame));
            else
                valid = builtIn(frame, EventKind::replaceClip);
            std::fill(route.mapped.begin(), route.mapped.end(), -1);
        };
        if (!audible)
        {
            if (route.instrument)
            {
                route.releaseMidi(0);
                if (!route.midi.isEmpty())
                    route.instrument->renderPreparedMidi(static_cast<int>(count), route.midi);
            }
            else
            {
                // The normal admission limit reserves a cleanup entry per track.
                ordered[total] = {{0, {EventKind::replaceClip, route.track}}, static_cast<unsigned>(total)};
                ++total;
            }
            std::fill(route.mapped.begin(), route.mapped.end(), -1);
            route.started = route.processed = false;
            route.audible = false;
            continue;
        }
        if (!route.started)
        {
            route.begin(!route.audible || clock.mark == Arranger::ClockMark::immediateFill ? ticks[start] : 0.0);
            ++route.generation;
            if (!route.instrument)
                valid = builtIn(0, EventKind::replaceClip);
        }
        route.audible = true;
        for (unsigned frame = 0; valid && frame < count; ++frame)
        {
            const double tick = ticks[start + frame];
            if (route.part.repeat && tick >= (route.cycle + 1) * route.part.length)
            {
                ++route.generation;
                reset(frame);
                route.cycle = static_cast<std::uint64_t>(tick / route.part.length);
                route.cursor = 0;
            }
            const double local = tick - route.cycle * route.part.length;
            while (valid && route.cursor < route.events.size() && route.events[route.cursor].tick <= local)
            {
                if (++visited > AudioEngine::timedCapacity)
                {
                    valid = false;
                    break;
                }
                const auto event = route.events[route.cursor++];
                if (event.kind == Route::control)
                {
                    const auto& cc = route.part.events[event.index];
                    const auto family = cc.status & 0xf0;
                    const juce::uint8 bytes[]{static_cast<juce::uint8>(cc.status), static_cast<juce::uint8>(cc.data1),
                                              static_cast<juce::uint8>(cc.data2)};
                    route.touched[cc.status & 15] = true;
                    route.midi.addEvent(bytes, family == 0xc0 || family == 0xd0 ? 2 : 3, static_cast<int>(frame));
                    continue;
                }
                const auto& note = route.part.notes[event.index];
                auto& mapped = route.mapped[event.index];
                if (event.kind == Route::attack)
                {
                    const int chord = chords[start + frame];
                    const int pitch = note.pitch + (route.part.chordFollow && chord >= 0
                        ? chord % 12 - route.part.sourceRoot : 0);
                    if (pitch < 0 || pitch > 127)
                        continue;
                    mapped = pitch;
                    if (route.instrument)
                    {
                        route.touched[note.channel - 1] = true;
                        if (route.held[note.channel - 1][pitch]++ == 0)
                            route.midi.addEvent(juce::MidiMessage::noteOn(note.channel, pitch,
                                static_cast<juce::uint8>(note.velocity)), static_cast<int>(frame));
                    }
                    else
                        valid = builtIn(frame, EventKind::clipOn, &note, pitch);
                }
                else if (mapped >= 0)
                {
                    if (route.instrument)
                    {
                        if (--route.held[note.channel - 1][mapped] == 0)
                            route.midi.addEvent(juce::MidiMessage::noteOff(note.channel, mapped), static_cast<int>(frame));
                    }
                    else
                        valid = builtIn(frame, EventKind::clipOff, &note, mapped);
                    mapped = -1;
                }
            }
        }
        if (!valid)
        {
            total = previous;
            route.fault.store(true, std::memory_order_relaxed);
            if (route.instrument)
            {
                route.midi.clear();
                route.held = heldBefore;
                route.touched = touchedBefore;
                route.releaseMidi(0);
                if (!route.midi.isEmpty())
                    route.instrument->renderPreparedMidi(static_cast<int>(count), route.midi);
            }
            else
            {
                ordered[total] = {{0, {EventKind::replaceClip, route.track}}, static_cast<unsigned>(total)};
                ++total;
            }
            continue;
        }
        if (route.instrument && (route.processed || !route.midi.isEmpty()))
        {
            route.processed = true;
            if (route.instrument->renderPreparedMidi(static_cast<int>(count), route.midi))
                sources[route.dense] = route.instrument->sourceBlock(route.track, count);
            else
                route.fault.store(true, std::memory_order_relaxed);
        }
    }

    std::sort(ordered.begin(), ordered.begin() + total, [](auto a, auto b)
    {
        return a.event.frame == b.event.frame ? a.ordinal < b.ordinal : a.event.frame < b.event.frame;
    });
    for (std::size_t i = 0; i < total; ++i)
        merged[i] = ordered[i].event;
    const float* inputs[]{drums.data() + start, drums.data() + start, bass.data() + start, bass.data() + start};
    section.mixer.process({left.data(), right.data(), count, inputs, sources, std::span(section.trim).first(section.tracks)}, std::span(merged).first(total));
    for (int ch = 0; ch < channels; ++ch)
        if (auto* output = outputs[ch])
        {
            const auto* signal = ch == 1 ? right.data() : left.data();
            for (unsigned i = 0; i < count; ++i)
                output[start + i] = signal[i] + cue[start + i];
        }
}

void ArrangerPartRenderer::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs,
    int channels, int frames, const juce::AudioIODeviceCallbackContext& context)
{
    if (interrupted)
    {
        if (deviceMatches)
            leaveSection();
        interrupted = false;
    }
    if (!deviceMatches || frames <= 0 || std::size_t(frames) > drums.size())
    {
        if (deviceMatches)
            leaveSection();
        arranger.renderLegacyBlock(outputs, channels, frames, context);
        return;
    }
    Arranger::Stems stems{drums, bass, cue};
    Arranger::ClockTrace trace{marks, 0, false, ticks, chords};
    arranger.renderLegacyBlock(nullptr, 0, frames, context, &trace, &stems);
    if (trace.overflow || trace.count == 0)
    {
        leaveSection();
        for (int ch = 0; ch < channels; ++ch)
            if (auto* output = outputs[ch])
                for (int i = 0; i < frames; ++i)
                    output[i] = drums[i] + bass[i] + cue[i];
        return;
    }
    // Adjacent step markers inside the same pass do not split plugin processing.
    auto clock = marks[0];
    unsigned cursor = 0;
    for (std::size_t i = 1; i <= trace.count; ++i)
    {
        const bool end = i == trace.count;
        if (!end && marks[i].pass == clock.pass && marks[i].playing == clock.playing
            && marks[i].section == clock.section)
            continue;
        const auto boundary = end ? static_cast<unsigned>(frames) : marks[i].frame;
        while (cursor < boundary)
        {
            const auto count = std::min(boundary - cursor, mixCapacity);
            mixChunk(outputs, channels, cursor, count, clock);
            cursor += count;
        }
        if (!end)
            clock = marks[i];
    }
    if (!clock.playing)
        leaveSection();
}
}
