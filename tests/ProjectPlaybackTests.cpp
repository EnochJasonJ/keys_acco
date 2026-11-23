#include "ProjectPlayback.h"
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
};

class Synth final : public juce::AudioPluginInstance
{
public:
    Synth(int channels, unsigned midiChannel, Observation& stats, unsigned fail = 0, bool measure = false, bool midiOut = false)
        : AudioPluginInstance(BusesProperties().withOutput("Out", channels == 1
            ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo())),
          channel(midiChannel), stats(stats), failAt(fail), timed(measure), hasMidiOut(midiOut) {}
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
                if (audio.getNumChannels() == 2)
                    audio.setSample(1, cursor, -0.5f * level);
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
                level = 1;
                if (stats.position)
                    stats.lastFrame = stats.position->getTimeInSamples().orFallback(0) + message.samplePosition;
            }
            if (event.isNoteOff())
            {
                ++stats.releases;
                level = 0;
            }
        }
        write(audio.getNumSamples());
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
};

std::unique_ptr<plugins::HostedInstrument> instrument(unsigned rate, unsigned frames, int channels,
    unsigned midiChannel, Observation& observation, unsigned fail = 0, bool timed = false, bool midiOut = false)
{
    auto prepared = plugins::prepareCreatedPlugin(std::make_unique<Synth>(channels, midiChannel, observation, fail, timed, midiOut),
                                                 {}, rate, frames);
    CHECK(prepared.lease);
    return std::make_unique<plugins::HostedInstrument>(std::move(prepared.lease), rate, frames);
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
    if (argc == 2 && juce::String(argv[1]) == "--bench")
    {
        std::puts("rate/frames sources total, Keys residual, mean per-fixture us (p50/p95/p99/max)");
        std::printf("bytes: delegate inline %zu, scheduler block %zu per route, hosted instrument inline %zu\n",
                    sizeof(ProjectPlayback), sizeof(editing::ProjectTimeline::TrackBlock), sizeof(plugins::HostedInstrument));
        bench(true);
        return 0;
    }
    invalidSources();
    loopAndDevice();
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
