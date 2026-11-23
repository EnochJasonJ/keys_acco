#include "engine/AudioEngine.h"
#include "DeviceRender.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <thread>

#if JUCE_MAC || JUCE_LINUX
#include <sys/resource.h>
#endif

namespace
{
using namespace keys::engine;
using namespace keys::project;
using Clock = std::chrono::steady_clock;
constexpr std::uint32_t rate = 48000, frames = 256;
constexpr std::size_t blocks = 600;
constexpr auto period = std::chrono::duration<double>(static_cast<double>(frames) / rate);
class TestDevice final : public juce::AudioIODevice
{
public:
    TestDevice() : AudioIODevice("test", "test") {}
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { frames }; }
    int getDefaultBufferSize() override { return frames; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return frames; }
    double getCurrentSampleRate() override { return 48000; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

double peakRam()
{
#if JUCE_MAC || JUCE_LINUX
    rusage usage {};
    if (getrusage(RUSAGE_SELF, &usage) != 0)
        return -1;
    #if JUCE_MAC
    return static_cast<double>(usage.ru_maxrss) / (1024.0 * 1024.0);
    #else
    return static_cast<double>(usage.ru_maxrss) / 1024.0;
    #endif
#else
    return -1;
#endif
}

template <typename Render, typename After>
void measure(const char* label, bool active, Render render, After after)
{
    for (std::size_t block = 0; block < 20; ++block)
    {
        render(block);
        after();
    }
    std::array<double, blocks> timings{};
    const auto start = Clock::now();
    const auto cpuStart = std::clock();
    auto deadline = start;
    const auto step = std::chrono::duration_cast<Clock::duration>(period);
    std::size_t deadlineMisses = 0;
    for (std::size_t index = 0; index < blocks; ++index)
    {
        deadline += step;
        const auto before = Clock::now();
        render(index + 20);
        const auto completed = Clock::now();
        timings[index] = std::chrono::duration<double, std::micro>(completed - before).count();
        if (completed > deadline)
            ++deadlineMisses;
        after();
        std::this_thread::sleep_until(deadline);
    }
    const auto cpu = 100.0 * static_cast<double>(std::clock() - cpuStart) / CLOCKS_PER_SEC
                        / std::chrono::duration<double>(Clock::now() - start).count();
    double mean = 0;
    std::size_t overruns = 0;
    for (const auto duration : timings)
    {
        mean += duration;
        overruns += duration > period.count() * 1000000.0 ? 1 : 0;
    }
    std::sort(timings.begin(), timings.end());
    std::printf("%s,%s,%.2f,%.2f,%.2f,%.2f,%zu,%zu,%.3f,%.2f\n", label,
        active ? "active" : "idle", mean / blocks, timings[569], timings[593], timings.back(), overruns, deadlineMisses, cpu, peakRam());
}
}

int runEngineBenchmark(int argc, char** argv)
{
    if (argc != 4 || juce::String(argv[1]) != "--bench")
        return 2;
    const auto mode = juce::String(argv[3]);
    if (mode != "idle" && mode != "active")
        return 2;
    const auto active = mode == "active";
    std::array<float, frames> left{}, right{};
    const auto target = juce::String(argv[2]);
    if (target == "legacy" || target == "legacy-routed")
    {
        LiveControls controls;
        Arranger arranger(controls);
        TestDevice device;
        juce::CriticalSection callbackLock;
        keys::DeviceRender routed(callbackLock, controls);
        juce::AudioIODeviceCallback* renderer = &arranger;
        // Match the new engine's two-track work: a kick and bass note at
        // every eighth-note boundary, authored at the same pitch and velocity.
        if (active)
        {
            auto style = StyleTimeline::starter();
            for (auto& bar : style.bars)
                bar = {0, 0, 0, 0, 0, false, (1u << drumsTrack) | (1u << bassTrack)};
            for (int tick = 0; tick < StyleTimeline::ticksPerBar; tick += StyleTimeline::ticksPerBeat / 2)
            {
                style.notes.push_back({drumsTrack, tick, StyleTimeline::ticksPerBeat / 2, 36, 100});
                style.notes.push_back({bassTrack, tick, StyleTimeline::ticksPerBeat / 2, 36, 100});
            }
            arranger.replaceTimeline(style);
            controls.command(LiveControls::startStop);
        }
        if (target == "legacy-routed")
        {
            routed.setArranger(&arranger);
            renderer = &routed;
        }
        renderer->audioDeviceAboutToStart(&device);
        float* output[] {left.data(), right.data()};
        measure(argv[2], active, [&](std::size_t)
        {
            renderer->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, frames, {});
        }, [] {});
        return 0;
    }

    const auto trackTotal = target.getIntValue();
    if (trackTotal != 0 && trackTotal != 2 && trackTotal != 8 && trackTotal != 32)
        return 2;
    ProjectDocument document;
    document.master = BusId{1};
    document.buses.push_back({document.master, "Master", {}, 2, {}, {}});
    constexpr MidiPort input = 18;
    const std::array binding{PortBinding{"Bench input", input}};
    for (int i = 0; i < trackTotal; ++i)
    {
        Track track;
        track.id = TrackId{static_cast<std::uint32_t>(i + 1)};
        track.instrument = i % 2 == 0 ? Instrument::drums : Instrument::bass;
        track.output = document.master;
        track.mixer.gain = 1.0 / std::max(1, trackTotal / 2);
        track.midiInput = binding[0].name;
        track.monitoring = MonitorMode::on;
        document.tracks.push_back(track);
    }
    AudioEngine engine(rate);
    PrepareOptions options;
    options.midiPorts = binding;
    options.blockCapacity = frames;
    auto plan = RenderPlan::prepare(document, options);
    if (engine.publish(plan.plan) != PublishResult::accepted)
        return 1;
    std::uint64_t eighth = 0;
    const auto render = [&](std::size_t index)
    {
        const auto next = (eighth * rate * 60 + 215) / 216;
        const auto start = index * frames;
        const bool present = active && next < start + frames;
        const auto offset = present ? static_cast<std::uint32_t>(next - start) : 0;
        const TimedEvent notes[] {{offset, {EventKind::liveOff, {}, input, 0, 0, 1, 36, 0}},
                                  {offset, {EventKind::liveOn, {}, input, 0, 0, 1, 36, 100}}};
        if (present)
            ++eighth;
        const auto events = present ? std::span<const TimedEvent>(notes) : std::span<const TimedEvent>{};
        if (engine.process({left.data(), right.data(), frames}, events) != ProcessResult::ok)
            std::abort();
    };
    measure(argv[2], active, render, [&]
    {
        MeterFrame meter;
        engine.readMeter(meter);
    });
    return 0;
}
