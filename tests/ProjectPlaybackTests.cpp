#include "ProjectPlayback.h"
#include "EngineTestDevice.h"
#include "engine/ArrangerPartRenderer.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <new>
#include <stdexcept>

using namespace keys;
using namespace keys::project;
using Clock = std::chrono::steady_clock;

namespace
{
thread_local bool rendering = false;
thread_local unsigned heapOperations = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

void* allocate(std::size_t size, std::size_t alignment)
{
    if (rendering) ++heapOperations;
    const auto bytes = std::max<std::size_t>(size, 1);
    auto* pointer = alignment == 0 ? std::malloc(bytes)
        : std::aligned_alloc(alignment, ((bytes - 1) / alignment + 1) * alignment);
    if (pointer) return pointer;
    throw std::bad_alloc{};
}
void deallocate(void* pointer) noexcept
{
    if (rendering && pointer) ++heapOperations;
    std::free(pointer);
}
}

void* operator new(std::size_t n) { return allocate(n, 0); }
void* operator new[](std::size_t n) { return allocate(n, 0); }
void* operator new(std::size_t n, std::align_val_t a) { return allocate(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return allocate(n, static_cast<std::size_t>(a)); }
void operator delete(void* p) noexcept { deallocate(p); }
void operator delete[](void* p) noexcept { deallocate(p); }
void operator delete(void* p, std::size_t) noexcept { deallocate(p); }
void operator delete[](void* p, std::size_t) noexcept { deallocate(p); }
void operator delete(void* p, std::align_val_t) noexcept { deallocate(p); }
void operator delete[](void* p, std::align_val_t) noexcept { deallocate(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { deallocate(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { deallocate(p); }

namespace
{
struct Observation
{
    unsigned calls = 0, attacks = 0, releases = 0;
    juce::Optional<juce::AudioPlayHead::PositionInfo> position;
    std::uint64_t lastFrame = 0;
    double processing = 0;
    int lastPitch = -1, releasedPitch = -1;
    unsigned sustainResets = 0;
};

class Synth : public juce::AudioPluginInstance
{
public:
    static BusesProperties outputs(int channels)
    {
        auto buses = BusesProperties().withOutput("Out", channels == 1
            ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        for (int channel = 2; channel < channels; channel += 2)
            buses = buses.withOutput("Aux " + juce::String(channel), juce::AudioChannelSet::stereo());
        return buses;
    }

    Synth(int channels, unsigned midiChannel, Observation& stats, unsigned fail = 0, bool measure = false, bool midiOut = false)
        : Synth(outputs(channels), midiChannel, stats, fail, measure, midiOut) {}
protected:
    Synth(const BusesProperties& buses, unsigned midiChannel, Observation& stats, unsigned fail,
          bool measure, bool midiOut)
        : AudioPluginInstance(buses),
          channel(midiChannel), stats(stats), failAt(fail), timed(measure), hasMidiOut(midiOut) {}
public:
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const auto begin = timed ? Clock::now() : Clock::time_point{};
        if (++stats.calls == failAt)
            throw 1;
        if (auto* head = getPlayHead())
            stats.position = head->getPosition();
        int cursor = 0;
        const auto write = [&](int end)
        {
            for (; cursor < end; ++cursor)
            {
                audio.setSample(0, cursor, level);
                if (audio.getNumChannels() >= 2)
                    audio.setSample(1, cursor, -0.5f * level);
                if (audio.getNumChannels() > 2)
                {
                    audio.setSample(2, cursor, 0.25f * level);
                    audio.setSample(3, cursor, 0.125f * level);
                }
            }
        };
        for (const auto message : midi)
        {
            CHECK(message.samplePosition >= cursor && message.samplePosition < audio.getNumSamples());
            write(message.samplePosition);
            const auto event = message.getMessage();
            CHECK(event.getChannel() == channel);
            if (event.isNoteOn())
            {
                ++stats.attacks;
                stats.lastPitch = event.getNoteNumber();
                level = 1;
                if (stats.position)
                    stats.lastFrame = stats.position->getTimeInSamples().orFallback(0) + message.samplePosition;
            }
            if (event.isNoteOff())
            {
                ++stats.releases;
                stats.releasedPitch = event.getNoteNumber();
                level = 0;
            }
            if (event.isControllerOfType(64) && event.getControllerValue() == 0)
                ++stats.sustainResets;
        }
        write(audio.getNumSamples());
        if (hasMidiOut) midi.swapWith(outgoing);
        if (timed)
            stats.processing += std::chrono::duration<double, std::micro>(Clock::now() - begin).count();
    }
    void reset() override { level = 0; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void fillInPluginDescription(juce::PluginDescription&) const override {}
    const juce::String getName() const override { return "Fixture"; }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return hasMidiOut; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
private:
    unsigned channel;
    Observation& stats;
    unsigned failAt;
    bool timed, hasMidiOut;
    float level = 0;
    juce::MidiBuffer outgoing;
};

std::unique_ptr<plugins::HostedInstrument> instrument(unsigned rate, unsigned frames, int channels,
    unsigned midiChannel, Observation& observation, unsigned fail = 0, bool timed = false, bool midiOut = false)
{
    auto prepared = plugins::prepareCreatedPlugin(std::make_unique<Synth>(channels, midiChannel, observation, fail, timed, midiOut),
                                                 {}, rate, frames);
    CHECK(prepared.lease);
    return std::make_unique<plugins::HostedInstrument>(std::move(prepared.lease), rate, frames);
}

void multibusInstrument()
{
    Observation observation;
    auto synth = instrument(48000, 256, 16, 1, observation, 0, false, true);
    CHECK(plugins::supportedInstrumentLayout(synth->processor()));
    CHECK(synth->outputChannels() == 2);
    juce::MidiBuffer notes;
    notes.ensureSize(1024);
    notes.addEvent(juce::MidiMessage::noteOn(1, 36, juce::uint8(100)), 7);
    rendering = true;
    CHECK(synth->renderPreparedMidi(128, notes));
    CHECK(synth->renderPreparedMidi(128, notes));
    rendering = false;
    CHECK(heapOperations == 0 && notes.getNumEvents() == 1 && observation.attacks == 2);
    const auto block = synth->sourceBlock(TrackId{1}, 128);
    CHECK(block.left[7] == 1.25f && block.right[7] == -0.375f);
}

void arrangerParts(unsigned rate, unsigned frames, unsigned count, bool benchmark, bool fail = false)
{
    LiveControls controls;
    Arranger arranger(controls);
    auto style = StyleTimeline::starter();
    std::vector<Observation> observations(count);
    std::vector<std::unique_ptr<plugins::HostedInstrument>> instruments;
    std::vector<engine::ArrangerPartRenderer::Binding> bindings;
    for (unsigned i = 0; i < count; ++i)
    {
        StylePart part;
        part.id = PartId{++style.parts.highWater};
        part.name = "Fixture";
        part.instrument = PartInstrument::hosted;
        part.format = i % 2 ? "AU" : "VST3";
        part.identifier = "Fixture";
        part.pluginName = "Fixture";
        part.length = StyleTimeline::ticksPerBar;
        part.notes = {{1, 0, part.length, int(i + 1), 60, 100}};
        part.events = {{2, 0, 0xb0 + int(i), 64, 127}};
        part.chordFollow = i == 0;
        instruments.push_back(instrument(rate, frames, i % 2 + 1, i + 1, observations[i], fail && i == 1 ? 2 : 0, benchmark));
        bindings.push_back({part.id, instruments.back().get()});
        style.parts.sections[mainASection].push_back(std::move(part));
    }
    auto timeline = Arranger::prepareTimeline(style);
    arranger.swapTimeline(timeline);
    auto renderer = engine::ArrangerPartRenderer::prepare(arranger, controls, style, rate, frames, bindings);
    CHECK(renderer);
    TestDevice device(rate, frames);
    renderer->audioDeviceAboutToStart(&device);
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    std::array<double, 512> elapsed {};
    const auto render = [&]
    {
        rendering = true;
        renderer->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frames, {});
        rendering = false;
        CHECK(heapOperations == 0);
    };
    controls.chord.store(5);
    controls.command(LiveControls::startStop);
    render();
    CHECK(observations[0].lastPitch == 65);
    CHECK(observations[0].lastFrame == 0);
    CHECK(observations[0].position->getIsPlaying());
    CHECK(observations[0].position->getBpm().orFallback(0) == controls.bpm());
    if (count > 1)
    {
        CHECK(observations[1].lastPitch == 60);
        CHECK(observations[1].attacks == 1);
        CHECK(left[frames - 1] != right[frames - 1]);
    }
    controls.chord.store(9);
    if (benchmark)
    {
        for (auto& stats : observations) stats.processing = 0;
        for (auto& duration : elapsed)
        {
            const auto start = Clock::now();
            render();
            duration = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        }
        std::sort(elapsed.begin(), elapsed.end());
        double vendor = 0, total = 0;
        for (const auto& stats : observations) vendor += stats.processing;
        for (const auto duration : elapsed) total += duration;
        std::printf("Arranger %u/%u routes=%u us p50/p95/p99/max %.2f/%.2f/%.2f/%.2f mean fixture/host %.2f/%.2f\n",
            rate, frames, count, elapsed[255], elapsed[485], elapsed[506], elapsed.back(),
            vendor / elapsed.size(), (total - vendor) / elapsed.size());
    }
    else
    {
        render();
        CHECK(observations[0].calls == 2);
        if (fail) CHECK(renderer->failed(bindings[1].id));
        controls.command(LiveControls::fill);
        render();
        CHECK(observations[0].releasedPitch == 65 && observations[0].sustainResets == 1);
        CHECK(!observations[0].position->getIsPlaying());
        CHECK(observations[0].position->getTimeInSamples().orFallback(-1) == frames * 2);
        for (unsigned block = 0; block < 4 * rate / frames && observations[0].attacks == 1; ++block)
            render();
        CHECK(observations[0].lastPitch == 69 && observations[0].attacks == 2);
        controls.command(LiveControls::tempoUp);
        render();
        CHECK(observations[0].position->getBpm().orFallback(0) == controls.bpm());
    }
    if (!benchmark && !fail && count > 1)
    {
        const auto otherCalls = observations[1].calls;
        const auto firstCalls = observations[0].calls;
        renderer->setMix(mainASection, bindings[0].id, StylePartMixer{1, -1, true, false});
        render();
        CHECK(observations[0].attacks == observations[0].releases);
        CHECK(observations[0].calls == firstCalls + 1);
        CHECK(observations[1].calls == otherCalls + 1);
        render();
        CHECK(observations[0].calls == firstCalls + 1);

        // Solo the stereo route and hard-pan it independently.
        renderer->setMix(mainASection, bindings[1].id, StylePartMixer{0.5, 1, false, true});
        render();
        CHECK(std::abs(left[frames - 1]) < 1e-6);
        CHECK(std::abs(right[frames - 1] + 0.25f) < 1e-6);
    }
    controls.stop();
    render();
    CHECK(observations[0].attacks == observations[0].releases);
    CHECK(!renderer->failed(bindings.front().id));
}

ProjectDocument project(unsigned tracks, bool dense = false)
{
    ProjectDocument doc;
    doc.master = BusId{1};
    doc.buses = {{BusId{1}, "Master", {}, 2, {}, {}}, {BusId{2}, "Group", BusId{1}, 2, {0.5, 0}, {}}};
    for (unsigned id = 1; id <= tracks; ++id)
    {
        Track track;
        track.id = TrackId{id};
        track.name = "Track " + juce::String(id);
        track.instrument = Instrument::plugin;
        track.instrumentSlot = PluginSlot{PluginId{id}, "VST3", "Fixture", {}, {}};
        track.output = id == 1 ? BusId{2} : doc.master;
        if (id == 1) track.mixer = {0.5, -1};
        if (id == 2) track.mixer = {1, 0.75};
        doc.tracks.push_back(track);
        MidiSource source;
        const unsigned channel = (id - 1) % 16 + 1;
        const auto length = dense ? 3840u : 120u;
        if (dense)
            for (unsigned tick = 0; tick < length; tick += 4)
                source.notes.push_back({tick + 1, tick, 4, static_cast<int>(channel), 60, 100});
        else
            source.notes = {{1, 12, 28, static_cast<int>(channel), 60, 100},
                            {2, 40, 80, static_cast<int>(channel), 60, 100}};
        doc.clips.contents.push_back({ContentId{id}, "Clip", RevisionId{1},
            {std::make_shared<const ClipRevision>(RevisionId{1}, length, std::move(source))}});
        doc.clips.instances.push_back({InstanceId{id}, ContentId{id}, 0, length, true});
        doc.arrangement.push_back({PlacementId{id}, track.id, InstanceId{id}, 0});
    }
    return doc;
}

ProjectPlayback::RenderReport render(ProjectPlayback& player, float* left, float* right, unsigned frames)
{
    heapOperations = 0;
    rendering = true;
    const auto result = player.render(left, right, frames);
    rendering = false;
    CHECK(heapOperations == 0);
    return result;
}

std::vector<float> mix(unsigned rate, unsigned frames, bool fail)
{
    auto doc = project(4);
    doc.tracks[2].instrument = Instrument::bass;
    doc.tracks[2].instrumentSlot.reset();
    doc.tracks[2].mixer.pan = 1; // Built-in contribution appears only in the right channel.
    Observation monoStats, stereoStats;
    auto mono = instrument(rate, frames, 1, 1, monoStats);
    auto stereo = instrument(rate, frames, 2, 2, stereoStats, fail ? 1 : 0);
    const ProjectPlayback::Binding bindings[]{{TrackId{2}, stereo.get()}, {TrackId{1}, mono.get()}};
    auto prepared = ProjectPlayback::prepare(doc, rate, 120, frames, bindings);
    CHECK(prepared.playback && prepared.playback->start());
    auto& player = *prepared.playback;
    std::vector<float> left(4096), right(left.size());
    unsigned failed = 0;
    for (unsigned i = 0; i < left.size(); i += frames)
    {
        const auto before = monoStats.calls;
        const auto report = render(player, left.data() + i, right.data() + i, frames);
        failed |= report.failedRoutes;
        CHECK(!report.engineRejected && !report.overflowRoutes && !report.builtInOverflow);
        // Only the final block may split for a stopped cleanup snapshot.
        CHECK(i + frames >= (120 * rate + 1919) / 1920 || monoStats.calls <= before + 1);
    }
    const auto attack = (12 * rate + 1919) / 1920;
    CHECK(left[attack - 1] == 0 && right[attack - 1] == 0);
    CHECK(std::abs(left[attack] - (fail ? 0.125f : 0.375f)) < 1e-6);
    CHECK(monoStats.attacks == 2 && monoStats.releases == 2);
    CHECK(stereoStats.attacks == (fail ? 0u : 2u) && failed == (fail ? 2u : 0u));
    CHECK(!player.playing() && monoStats.position && !monoStats.position->getIsPlaying());
    CHECK(right.back() == 0 && left.back() == 0);
    player.stop();
    CHECK(player.seek(20) && player.start());
    std::array<float, 512> seekLeft{}, seekRight{};
    render(player, seekLeft.data(), seekRight.data(), frames);
    CHECK(seekLeft[0] == 0); // No chase after a seek into the first note.
    player.stop();
    right.insert(right.end(), left.begin(), left.end());
    return right;
}

void loopAndDevice()
{
    auto doc = project(1);
    Observation stats;
    auto mono = instrument(48000, 512, 1, 1, stats);
    const ProjectPlayback::Binding bindings[]{{TrackId{1}, mono.get()}};
    auto player = ProjectPlayback::prepare(doc, 48000, 120, 512, bindings).playback;
    CHECK(player && player->setLoop(12, 100) && player->start());
    std::array<float, 512> left{}, right{};
    for (int i = 0; i < 12; ++i)
        CHECK(!render(*player, left.data(), right.data(), 512).engineRejected);
    CHECK(stats.attacks >= 5 && stats.releases >= 4);
    CHECK(stats.position && stats.position->getIsLooping() && stats.position->getIsPlaying());
    CHECK(stats.position->getBpm().orFallback(0.0) == 120);
    CHECK(stats.position->getTimeSignature()->numerator == 4 && stats.position->getTimeSignature()->denominator == 4);
    CHECK(stats.position->getLoopPoints()->ppqStart == 12.0 / 960);
    CHECK(stats.position->getLoopPoints()->ppqEnd == 100.0 / 960);
    CHECK(stats.position->getPpqPosition().hasValue());
    CHECK(stats.lastFrame >= 300 && stats.lastFrame <= 1000);
    const auto calls = stats.calls;
    player->audioDeviceStopped();
    CHECK(!player->playing() && stats.calls == calls);
    CHECK(!render(*player, left.data(), right.data(), 512).engineRejected && stats.calls == calls);
    player->stop();
    CHECK(stats.calls == calls + 1 && stats.position && !stats.position->getIsPlaying());
    player.reset();
    CHECK(!mono->processor().getPlayHead());
}

class Effect final : public Synth
{
public:
    Effect(Observation& stats, bool clip)
        : Synth(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                .withOutput("Out", juce::AudioChannelSet::stereo()),
                1, stats, 0, false, false), clipper(clip)
    {
        if (clipper)
            setLatencySamples(3);
    }
    bool acceptsMidi() const override { return false; }
    double getTailLengthSeconds() const override { return clipper ? 0.001 : 0; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        ++calls;
        for (int f = 0; f < buffer.getNumSamples(); ++f)
        {
            for (int c = 0; c < 2; ++c)
            {
                const auto sample = buffer.getSample(c, f);
                if (!clipper)
                    buffer.setSample(c, f, sample * 2.0f);
                else
                {
                    buffer.setSample(c, f, delayed[c][next]);
                    delayed[c][next] = std::clamp(sample, -1.0f, 1.0f);
                }
            }
            next = (next + 1) % 3;
        }
    }
    void reset() override { delayed = {}; next = 0; ++resets; }
    unsigned calls = 0, resets = 0;
private:
    bool clipper;
    std::array<std::array<float, 3>, 2> delayed{};
    unsigned next = 0;
};

void preparedEffectPlayback()
{
    constexpr unsigned rate = 48000, frames = 64;
    auto doc = project(1);
    Observation observation;
    auto input = instrument(rate, frames, 2, 1, observation);
    const std::array sources{ProjectPlayback::Binding{TrackId{1}, input.get()}};
    auto multiply = std::make_unique<Effect>(observation, false);
    auto clip = std::make_unique<Effect>(observation, true);
    auto* processing = clip.get();
    plugins::HostedEffect a(plugins::prepareCreatedPlugin(std::move(multiply), {}, rate, frames).lease, rate, frames);
    plugins::HostedEffect b(plugins::prepareCreatedPlugin(std::move(clip), {}, rate, frames).lease, rate, frames);
    const auto run = [&](bool reverse)
    {
        plugins::EffectChain chain;
        CHECK(chain.append(reverse ? b : a) && chain.append(reverse ? a : b));
        CHECK(!chain.append(a) && chain.latencySamples() == 3 && chain.tailSamples() == 48);
        const std::array effects{ProjectPlayback::InsertBinding{TrackId{1}, chain}};
        auto player = ProjectPlayback::prepare(doc, rate, 120, frames, sources, effects).playback;
        CHECK(player && player->start());
        std::array<float, 3072> left{}, right{};
        for (unsigned sample = 0; sample < 3008; sample += frames)
        {
            const auto report = render(*player, left.data() + sample, right.data() + sample, frames);
            CHECK(!report.failedRoutes && !report.engineRejected);
        }
        CHECK(player->playing());
        CHECK(!render(*player, left.data() + 3008, right.data() + 3008, frames).failedRoutes);
        CHECK(!player->playing() && player->transport().status == ProjectPlayback::Status::ended);
        CHECK(left[302] == 0 && left[303] > 0 && left[3000] > 0 && left[3003] == 0);
        const auto resetCount = processing->resets;
        player->audioDeviceStopped();
        CHECK(processing->resets == resetCount);
        player->stop();
        CHECK(processing->resets == resetCount + 1);
        return left[303];
    };
    CHECK(std::abs(run(true) - 2 * run(false)) < 1.0e-6f);
}

void invalidSources()
{
    auto doc = project(1);
    engine::HostedSourceLayout layout{TrackId{1}, 2};
    engine::PrepareOptions options;
    options.hostedSources = {&layout, 1};
    auto prepared = engine::RenderPlan::prepare(doc, options);
    CHECK(prepared.plan);
    engine::AudioEngine mixer(48000);
    CHECK(mixer.publish(prepared.plan) == engine::PublishResult::accepted);
    float samples[3]{};
    engine::HostedSourceBlock view{TrackId{1}, {samples, 3}, {}};
    const auto process = [&](std::size_t count)
    {
        return mixer.process({nullptr, nullptr, 3, {}, {&view, count}});
    };
    CHECK(process(1) == engine::ProcessResult::invalidBlock);
    view.right = {samples, 2};
    CHECK(process(1) == engine::ProcessResult::invalidBlock);
    view.right = {samples, 3};
    view.track = TrackId{2};
    CHECK(process(1) == engine::ProcessResult::invalidBlock);
    view.track = TrackId{1};
    CHECK(process(1) == engine::ProcessResult::ok);
    const engine::HostedSourceBlock wrongCount[] {view, view};
    CHECK(mixer.process({nullptr, nullptr, 3, {}, wrongCount}) == engine::ProcessResult::invalidBlock);
    const engine::HostedSourceBlock aliasing[] {view};
    CHECK(mixer.process({nullptr, nullptr, 1025, {}, aliasing}) == engine::ProcessResult::invalidBlock);
    layout.channels = 3;
    CHECK(!engine::RenderPlan::prepare(doc, options).plan);

    Observation stats;
    auto withMidiOut = instrument(48000, 256, 2, 1, stats, 0, false, true);
    const ProjectPlayback::Binding binding{TrackId{1}, withMidiOut.get()};
    CHECK(ProjectPlayback::prepare(doc, 48000, 120, 256, {&binding, 1}).error.contains("MIDI output"));
}

void builtInArrangementBench(bool withEffects = false)
{
    for (const auto rate : {44100u, 48000u})
        for (const auto frames : {64u, 128u, 256u, 512u, 1024u})
        {
            auto doc = project(8, true);
            for (auto& track : doc.tracks)
            {
                track.instrument = track.id == project::TrackId{1} ? Instrument::drums : Instrument::bass;
                track.instrumentSlot.reset();
            }
            Observation unused;
            std::vector<std::unique_ptr<plugins::HostedEffect>> effects;
            std::vector<ProjectPlayback::InsertBinding> chains;
            if (withEffects)
                for (const auto& track : doc.tracks)
                {
                    plugins::EffectChain chain;
                    for (const bool clipping : {true, false})
                    {
                        auto prepared = plugins::prepareCreatedPlugin(std::make_unique<Effect>(unused, clipping), {}, rate, frames);
                        CHECK(prepared.lease);
                        effects.push_back(std::make_unique<plugins::HostedEffect>(std::move(prepared.lease), rate, frames));
                        CHECK(chain.append(*effects.back()));
                    }
                    chains.push_back({track.id, chain});
                }
            auto player = ProjectPlayback::prepare(doc, rate, 120, frames, {}, chains).playback;
            CHECK(player && player->hasAudibleNotes() && player->setLoop(0, 3840) && player->start());
            std::array<float, 1024> left{}, right{};
            const auto blocks = (60 * rate + frames - 1) / frames;
            const auto budget = 1e6 * double(frames) / rate;
            std::vector<double> samples;
            samples.reserve(blocks);
            std::size_t misses = 0;
            for (unsigned n = 0; n < blocks; ++n)
            {
                const auto begin = Clock::now();
                const auto report = render(*player, left.data(), right.data(), frames);
                const auto us = std::chrono::duration<double, std::micro>(Clock::now() - begin).count();
                CHECK(!report.engineRejected && !report.clockLimit && !report.failedRoutes && !report.overflowRoutes);
                misses += us >= budget;
                samples.push_back(us);
            }
            std::ranges::sort(samples);
            const auto p99 = samples[blocks * 99 / 100 - 1];
            std::printf("%u/%u 8 built-in, %u blocks, p50/p95/p99/max %.3f/%.3f/%.3f/%.3f us, misses %zu\n",
                        rate, frames, blocks, samples[blocks / 2 - 1], samples[blocks * 95 / 100 - 1], p99,
                        samples.back(), misses);
            CHECK(p99 < 0.7 * budget);
        }
}

void bench(bool print)
{
    for (const auto rate : {44100u, 48000u})
        for (const auto frames : {128u, 256u, 512u})
            for (const unsigned count : {1u, 2u, 8u, 16u})
            {
                const auto doc = project(count + 1, true); // Last route is unavailable.
                std::vector<Observation> stats(count);
                std::vector<std::unique_ptr<plugins::HostedInstrument>> owned;
                std::vector<ProjectPlayback::Binding> bindings;
                for (unsigned i = 0; i < count; ++i)
                {
                    owned.push_back(instrument(rate, frames, 2, i + 1, stats[i], 0, print));
                    bindings.push_back({TrackId{i + 1}, owned.back().get()});
                }
                auto player = ProjectPlayback::prepare(doc, rate, 120, frames, bindings).playback;
                CHECK(player && player->setLoop(0, 3840) && player->start());
                std::array<float, 512> left{}, right{};
                const unsigned blocks = print ? 5000 : 48;
                std::vector<double> total, exclusive, vendor;
                for (auto* samples : {&total, &exclusive, &vendor})
                    samples->reserve(blocks);
                const auto cpuStart = std::clock();
                for (unsigned block = 0; block < blocks; ++block)
                {
                    for (auto& stat : stats) stat.processing = 0;
                    const auto start = Clock::now();
                    const auto report = render(*player, left.data(), right.data(), frames);
                    const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                    CHECK(!report.engineRejected && !report.overflowRoutes && !report.failedRoutes);
                    double plugin = 0;
                    for (const auto& stat : stats) plugin += stat.processing;
                    total.push_back(elapsed);
                    exclusive.push_back(std::max(0.0, elapsed - plugin));
                    vendor.push_back(plugin / count);
                }
                const auto cpuPerBlock = 1e6 * (std::clock() - cpuStart) / (CLOCKS_PER_SEC * double(blocks));
                for (const auto& stat : stats) CHECK(stat.calls >= blocks && stat.attacks > 0);
                if (!print) continue;
                std::printf("%u/%u %u + 1 unavailable ", rate, frames, count);
                for (auto* data : {&total, &exclusive, &vendor})
                {
                    std::sort(data->begin(), data->end());
                    std::printf("%.2f/%.2f/%.2f/%.2f ", (*data)[blocks / 2 - 1],
                        (*data)[blocks * 95 / 100 - 1], (*data)[blocks * 99 / 100 - 1], data->back());
                }
                std::printf("cpu %.2f us/block\n", cpuPerBlock);
            }
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 2 && juce::String(argv[1]) == "--arrangement-effects-bench")
    {
        builtInArrangementBench(true);
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--arrangement-built-in-bench")
    {
        builtInArrangementBench();
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--bench")
    {
        std::puts("rate/frames sources total, Keys residual, mean per-fixture us (p50/p95/p99/max)");
        std::printf("bytes: delegate inline %zu, scheduler block %zu per route, hosted instrument inline %zu\n",
                    sizeof(ProjectPlayback), sizeof(editing::ProjectTimeline::TrackBlock), sizeof(plugins::HostedInstrument));
        bench(true);
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--arranger-bench")
    {
        for (unsigned count : {1u, 2u, 4u, 6u}) arrangerParts(48000, 256, count, true);
        return 0;
    }
    for (unsigned rate : {44100u, 48000u})
        for (unsigned frames : {128u, 256u, 512u}) arrangerParts(rate, frames, 2, false);
    arrangerParts(48000, 256, 2, false, true);
    multibusInstrument();
    invalidSources();
    loopAndDevice();
    preparedEffectPlayback();
    for (const auto rate : {44100u, 48000u})
    {
        const auto reference = mix(rate, 128, false);
        for (const auto frames : {256u, 512u})
            CHECK(reference == mix(rate, frames, false));
    }
    const auto both = mix(48000, 256, false);
    const auto failed = mix(48000, 256, true);
    // The stereo fixture's right channel is inverted and half-amplitude.
    // Subtracting the failed-route run also cancels the built-in contribution.
    CHECK(std::abs((both[300] - failed[300]) - (-0.25f)) < 1e-6);
    bench(false);
}
