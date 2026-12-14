#include "engine/AudioEngine.h"
#include "engine/LegacyArrangerMixer.h"
#include "EngineTestDevice.h"
#include <chrono>
#include "engine/SessionHandoff.h"
#include "engine/TrackEdits.h"
#include "project/ProjectFile.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>

int runEngineBenchmark(int argc, char** argv);

namespace
{
thread_local bool inCallback = false;
thread_local unsigned heapOperations = 0;

void* allocate(std::size_t size)
{
    if (inCallback)
        ++heapOperations;
    if (auto* pointer = std::malloc(std::max<std::size_t>(size, 1)))
        return pointer;
    throw std::bad_alloc{};
}

void* allocateAligned(std::size_t size, std::align_val_t alignment)
{
    if (inCallback)
        ++heapOperations;
    const auto a = static_cast<std::size_t>(alignment);
    if (auto* pointer = std::aligned_alloc(a, ((std::max<std::size_t>(size, 1) - 1) / a + 1) * a))
        return pointer;
    throw std::bad_alloc{};
}

void deallocate(void* pointer) noexcept
{
    if (inCallback && pointer)
        ++heapOperations;
    std::free(pointer);
}
}

void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, std::align_val_t alignment) { return allocateAligned(size, alignment); }
void* operator new[](std::size_t size, std::align_val_t alignment) { return allocateAligned(size, alignment); }
void operator delete(void* pointer) noexcept { deallocate(pointer); }
void operator delete[](void* pointer) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept { deallocate(pointer); }

namespace
{
using namespace keys::engine;
using namespace keys::project;
namespace session = keys::session;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); std::exit(1); } } while (false)

constexpr TrackId a{10}, b{20}, c{30};
constexpr BusId master{100}, group{125};
const std::array<PortBinding, 3> ports{{ {"Keyboard", 15}, {"Pads", 31}, {"DIN", 44} }};

ProjectDocument document()
{
    ProjectDocument result;
    result.master = master;
    result.buses.push_back({master, "Master", {}, 2, {}, {}});
    return result;
}

Track instrument(TrackId id, Instrument kind, const char* input = "Keyboard", BusId output = master)
{
    Track result;
    result.id = id;
    result.name = "Test instrument";
    result.instrument = kind;
    result.output = output;
    result.midiInput = input;
    result.monitoring = MonitorMode::on;
    if (kind == Instrument::externalMidi)
        result.midiOutput = "DIN";
    return result;
}

Track audio(TrackId id, int input, BusId output = master)
{
    Track result;
    result.id = id;
    result.name = "Test audio";
    result.kind = TrackKind::audio;
    result.audioInput = input;
    result.audioChannels = 1;
    result.monitoring = MonitorMode::on;
    result.output = output;
    return result;
}

Event live(EventKind kind, MidiPort port = 15, std::uint8_t channel = 1, std::uint8_t pitch = 40)
{
    return {kind, {}, port, 0, 0, channel, pitch, 100};
}

Event clip(EventKind kind, TrackId track, std::uint64_t generation, std::uint32_t key = 1)
{
    return {kind, track, 0, generation, key, 1, 40, 100};
}

struct Harness
{
    explicit Harness(unsigned rate = 48000) : engine(rate) { options.sampleRate = rate; options.midiPorts = ports; }

    const RenderPlan* publish(const ProjectDocument& project)
    {
        auto prepared = RenderPlan::prepare(project, options);
        if (!prepared.plan)
            std::fprintf(stderr, "Prepare: %s\n", prepared.error.toRawUTF8());
        CHECK(prepared.plan);
        const auto* before = prepared.plan.get();
        CHECK(engine.publish(prepared.plan) == PublishResult::accepted && !prepared.plan);
        return before;
    }

    ProcessResult render(unsigned frames, std::span<const TimedEvent> timed = {}, std::span<const float* const> inputs = {})
    {
        const auto count = heapOperations;
        inCallback = true;
        const auto result = engine.process({left.data(), right.data(), frames, inputs}, timed);
        inCallback = false;
        CHECK(heapOperations == count);
        return result;
    }

    MeterFrame latest()
    {
        MeterFrame result, next;
        CHECK(engine.readMeter(result));
        while (engine.readMeter(next))
            result = next;
        return result;
    }

    std::vector<ExternalNote> external()
    {
        std::vector<ExternalNote> result;
        ExternalNote note{};
        while (engine.readExternal(note))
            result.push_back(note);
        return result;
    }

    AudioEngine engine;
    PrepareOptions options;
    std::array<float, maxFrames> left{}, right{};
};

bool close(float actual, float expected) { return std::abs(actual - expected) < 0.0001f; }

void trackTransactions()
{
    auto project = document();
    project.buses.push_back({group, "Group", master, 2, {}, {{PluginId{19}, "AU", "Bus plugin", "", {}, false}}});
    auto lead = instrument({}, Instrument::plugin, "Keyboard", group);
    lead.instrumentSlot = PluginSlot{PluginId{1}, "Unknown", "Instrument", "", {}, false};
    lead.inserts.push_back({PluginId{2}, "VST3", "Processor", "", {}, false});
    lead.monitoring = MonitorMode::armed;
    lead.armed = true;
    const auto original = TrackEdits::create(project, lead, 0);
    CHECK(original.result.wasOk() && original.id != TrackId{});
    CHECK(project.tracks[0].instrumentSlot->id == PluginId{20});

    constexpr ContentId content{2};
    constexpr InstanceId instance{3};
    constexpr RevisionId revision{1};
    project.clips.contents.push_back({content, "Shared", revision,
        {std::make_shared<const ClipRevision>(revision, 3840, MidiSource{})}});
    project.clips.instances.push_back({instance, content, 0, 3840, true});
    project.arrangement.push_back({PlacementId{90}, original.id, instance});
    project.scenes.push_back({SceneId{5}, "Main", SceneRole::main, Quantization::bar, 3840, {}, {},
                              {{original.id, PlayClip{instance}}}});

    const auto duplicate = TrackEdits::duplicate(project, original.id, 0);
    CHECK(duplicate.result.wasOk() && duplicate.id != original.id);
    CHECK(project.tracks[0].id == duplicate.id && !project.tracks[0].armed && project.tracks[1].armed);
    CHECK(project.tracks[0].monitoring == MonitorMode::armed);
    CHECK(project.tracks[0].instrumentSlot->id != project.tracks[1].instrumentSlot->id);
    CHECK(project.tracks[0].inserts[0].id != project.tracks[1].inserts[0].id);
    CHECK(project.arrangement[0].id != project.arrangement[1].id && project.arrangement[1].instance == instance);
    CHECK(std::get<PlayClip>(project.scenes[0].slots[1].action).instance == instance);
    CHECK(TrackEdits::reorder(project, duplicate.id, 1).wasOk());
    CHECK(project.tracks[0].id == original.id && project.tracks[1].id == duplicate.id);
    CHECK(TrackEdits::erase(project, duplicate.id).wasOk());
    CHECK(project.arrangement.size() == 1 && project.scenes[0].slots.size() == 1 && project.clips.contents.size() == 1);
    auto invalid = audio({}, 1, BusId{999});
    CHECK(TrackEdits::create(project, invalid, 0).result.failed() && project.tracks.size() == 1);
    const juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory().getChildFile("engine-track.keysproject"));
    CHECK(saveProject(file.getFile(), project).wasOk());
    auto reloaded = loadProject(file.getFile());
    CHECK(reloaded.document && reloaded.document->tracks[0].armed
          && reloaded.document->tracks[0].monitoring == MonitorMode::armed);
    const auto added = TrackEdits::create(*reloaded.document, audio({}, 1), 1);
    CHECK(added.result.wasOk() && added.id > duplicate.id);
    auto schemaOne = juce::JSON::parse(file.getFile());
    auto* root = schemaOne.getDynamicObject();
    CHECK(root);
    root->removeProperty("trackIdHighWater");
    root->removeProperty("placementIdHighWater");
    root->removeProperty("pluginIdHighWater");
    for (auto& track : *schemaOne["tracks"].getArray())
    {
        track.getDynamicObject()->removeProperty("monitoring");
        track.getDynamicObject()->removeProperty("armed");
    }
    CHECK(file.getFile().replaceWithText(juce::JSON::toString(schemaOne)));
    const auto older = loadProject(file.getFile());
    CHECK(older.document && older.document->tracks[0].monitoring == MonitorMode::off
          && !older.document->tracks[0].armed);
}

void independentRouting(unsigned rate, unsigned frames)
{
    auto project = document();
    project.tracks = {instrument(b, Instrument::drums, "Pads"), instrument(a, Instrument::bass), instrument(c, Instrument::bass)};
    project.tracks[1].midiChannel = 2;
    project.tracks[1].chord = ChordMode::legacyBass;
    project.tracks[2].monitoring = MonitorMode::armed;
    project.tracks[1].mixer.pan = -1.0;
    project.tracks[0].mixer.pan = 1.0;
    Harness test(rate);
    const auto* first = test.publish(project);
    CHECK(test.engine.post(live(EventKind::liveOn, 15, 1)) == PostResult::accepted);
    const TimedEvent notes[] {{7, live(EventKind::liveOn, 15, 2)}, {11, live(EventKind::liveOn, 31, 1, 36)}};
    CHECK(test.render(frames, notes) == ProcessResult::ok);
    CHECK(std::all_of(test.left.begin(), test.left.begin() + 8, [](float x) { return x == 0; }));
    CHECK(test.left[8] != 0 && test.right[10] == 0 && test.right[12] != 0);
    auto meter = test.latest();
    CHECK(meter.track[0].id == a && meter.track[0].heldNotes == 1 && meter.track[0].peak.left > 0);
    CHECK(meter.track[1].id == b && meter.track[1].heldNotes == 1 && meter.track[1].peak.right > 0);
    CHECK(meter.track[2].id == c && meter.track[2].heldNotes == 0);

    CHECK(TrackEdits::reorder(project, a, 0).wasOk());
    test.publish(project);
    CHECK(test.render(frames) == ProcessResult::ok);
    CHECK(test.engine.collectRetired().get() == first);
    meter = test.latest();
    CHECK(meter.track[0].id == a && meter.track[0].heldNotes == 1 && meter.track[1].heldNotes == 1);

    project.tracks[0].mixer.mute = true;
    test.publish(project);
    CHECK(test.render(frames) == ProcessResult::ok);
    meter = test.latest();
    CHECK(meter.track[0].heldNotes == 0 && meter.track[1].heldNotes == 1 && meter.track[0].peak.left == 0);
    CHECK(test.engine.collectRetired());
    const auto stopDrum = live(EventKind::liveOff, 31, 1, 36);
    CHECK(test.engine.post(stopDrum) == PostResult::accepted);
    CHECK(test.render(frames) == ProcessResult::ok && test.latest().track[1].heldNotes == 0);
}

void preparedTrackInserts()
{
    class Insert final : public TrackInsertProcessor
    {
    public:
        bool process(float* left, float* right, unsigned frames) noexcept override
        {
            ++calls;
            for (unsigned i = 0; i < frames; ++i)
            {
                // Two noncommuting operations and an actual three-frame delay.
                const auto dry = left[i];
                left[i] = delay[cursor];
                right[i] = 0.0f;
                delay[cursor] = std::min(dry * 2.0f, 1.0f);
                cursor = (cursor + 1) % delay.size();
            }
            return !fail;
        }
        std::array<float, 3> delay{};
        std::size_t cursor = 0;
        unsigned calls = 0;
        bool fail = false;
    } effect;
    auto project = document();
    project.tracks = {instrument(a, Instrument::plugin, ""), instrument(b, Instrument::plugin, "")};
    for (auto& track : project.tracks)
        track.instrumentSlot = PluginSlot{PluginId{static_cast<unsigned>(track.id)}, "VST3", "fixture"};
    const std::array sources{HostedSourceLayout{a, 2}, HostedSourceLayout{b, 2}};
    const std::array bindings{PreparedTrackInserts{a, &effect, 3}};
    std::array<float, 64> inA{}, inB{}, zero{}, outL{}, outR{};
    inA[5] = 0.8f;
    inB[5] = 0.25f;
    const std::array audio{HostedSourceBlock{a, inA, zero}, HostedSourceBlock{b, inB, zero}};
    const std::array events{TimedEvent{2, {EventKind::chord}}, TimedEvent{7, {EventKind::chord}}};
    PrepareOptions options;
    options.hostedSources = sources;
    options.trackInserts = bindings;
    auto prepared = RenderPlan::prepare(project, options);
    CHECK(prepared.plan && prepared.plan->latency().outputSamples == 3);
    CHECK(prepared.plan->latency().tracks[0].compensation == 0);
    CHECK(prepared.plan->latency().tracks[1].compensation == 3);
    AudioEngine engine(options.sampleRate);
    CHECK(engine.publish(prepared.plan) == PublishResult::accepted);
    std::uint32_t failures = 0;
    const auto process = [&] {
        const auto before = heapOperations;
        inCallback = true;
        const auto result = engine.process({outL.data(), outR.data(), 64, {}, audio, {}, &failures}, events);
        inCallback = false;
        CHECK(result == ProcessResult::ok && heapOperations == before);
    };
    process();
    CHECK(effect.calls == 1 && failures == 0);
    CHECK(close(outL[8], 1.25f) && outL[5] == 0 && outL[11] == 0 && outR[8] == 0);
    effect.fail = true;
    process();
    CHECK(effect.calls == 2 && failures == 1 && close(outL[8], 0.25f));

    options.trackInserts = {};
    auto bypassed = RenderPlan::prepare(project, options);
    CHECK(bypassed.plan && bypassed.plan->latency().outputSamples == 0);
    CHECK(engine.publish(bypassed.plan) == PublishResult::accepted);
    process();
    CHECK(effect.calls == 2 && close(outL[5], 1.05f) && outL[8] == 0);
    CHECK(engine.collectRetired());
    const std::array duplicate{PreparedTrackInserts{a, &effect, 3}, PreparedTrackInserts{b, &effect, 3}};
    options.trackInserts = duplicate;
    CHECK(!RenderPlan::prepare(project, options).plan);
}

void mixerAndLatency()
{
    auto project = document();
    project.buses.push_back({group, "Group", master, 2, {}, {}});
    project.tracks = {audio(a, 1, group), audio(b, 2)};
    project.tracks[0].mixer.pan = project.tracks[1].mixer.pan = -1.0;
    project.buses[0].mixer.gain = 0.5;
    Harness test;
    test.options.inputChannels = 2;
    const std::array tracks{TrackDelay{a, 11}, TrackDelay{b, 3}};
    const std::array buses{BusDelay{group, 17}, BusDelay{master, 2}};
    test.options.testTrackLatency = tracks;
    test.options.testBusLatency = buses;

    auto prepared = RenderPlan::prepare(project, test.options);
    CHECK(prepared.plan && prepared.plan->latency().outputSamples == 30);
    CHECK(prepared.plan->latency().tracks[1].intrinsic == 3 && prepared.plan->latency().tracks[1].compensation == 25);
    CHECK(test.engine.publish(prepared.plan) == PublishResult::accepted);
    std::array<float, 512> input{};
    input[60] = 1.0f;
    const float* channels[] {input.data(), input.data()};
    CHECK(test.render(64, {}, channels) == ProcessResult::ok);
    CHECK(std::all_of(test.left.begin(), test.left.begin() + 64, [](float x) { return x == 0; }));
    input.fill(0);
    CHECK(test.render(64, {}, channels) == ProcessResult::ok);
    CHECK(close(test.left[26], 1.0f) && test.left[25] == 0 && test.left[27] == 0 && test.right[26] == 0);

    test.options.testTrackLatency = {};
    test.options.testBusLatency = {};
    project.buses[1].mixer.solo = true;
    test.publish(project);
    input.fill(1);
    CHECK(test.render(256, {}, channels) == ProcessResult::ok);
    CHECK(close(test.left[255], 0.5f));
    auto meter = test.latest();
    CHECK(meter.track[0].peak.left == 1.0f && meter.track[1].peak.left == 0.0f);
    CHECK(meter.bus[0].id == group && meter.bus[1].id == master && close(meter.bus[1].peak.left, 0.5f));
    CHECK(test.engine.collectRetired());

    project.buses[1].mixer.mute = true; // Mute wins over solo.
    test.publish(project);
    CHECK(test.render(256, {}, channels) == ProcessResult::ok && test.left[255] == 0);
    CHECK(test.engine.collectRetired());

    project.buses[1].mixer.mute = false;
    project.tracks[0].mixer.gain = 0.0;
    test.publish(project);
    CHECK(test.render(512, {}, channels) == ProcessResult::ok && test.left[511] == 0.0f);
    CHECK(test.engine.collectRetired());
    project.tracks[0].mixer.gain = 1.0;
    project.tracks[0].mixer.pan = 1.0;
    test.publish(project);
    CHECK(test.render(512, {}, channels) == ProcessResult::ok);
    CHECK(test.right[0] > 0 && test.right[0] < 0.01f && close(test.right[511], 0.5f) && test.left[511] == 0);
    CHECK(test.engine.collectRetired());

    project.buses[1].output = group;
    CHECK(!RenderPlan::prepare(project, test.options).plan);
    project.buses[1].output = master;
    project.tracks[0].output = BusId{999};
    CHECK(!RenderPlan::prepare(project, test.options).plan);
    project.tracks[0].output = group;
    project.tracks[0].audioInput = 3;
    CHECK(!RenderPlan::prepare(project, test.options).plan);
    project.tracks[0].audioInput = 1;
    const std::array excessive{TrackDelay{a, 8192}};
    const std::array additional{BusDelay{group, 1}};
    test.options.testTrackLatency = excessive;
    test.options.testBusLatency = additional;
    CHECK(!RenderPlan::prepare(project, test.options).plan);
    CHECK(test.render(32, {}, channels) == ProcessResult::ok && close(test.right[31], 0.5f));
}

void drumsStayFixed()
{
    auto project = document();
    project.tracks = {instrument(a, Instrument::drums)};
    Harness fixed, withChord;
    fixed.publish(project);
    withChord.publish(project);
    Event chord{EventKind::chord};
    chord.chord = 14;
    const TimedEvent reference[] {{0, live(EventKind::liveOn, 15, 1, 36)}};
    const TimedEvent other[] {{0, chord}, reference[0]};
    CHECK(fixed.render(128, reference) == ProcessResult::ok && withChord.render(128, other) == ProcessResult::ok);
    CHECK(fixed.left == withChord.left && fixed.right == withChord.right);
    CHECK(fixed.latest().track[0].peak.left > 0.1f);
}

void externalOwnership()
{
    auto project = document();
    project.tracks = {instrument(a, Instrument::externalMidi), instrument(b, Instrument::externalMidi, "Pads")};
    project.tracks[0].chord = ChordMode::legacyBass;
    project.tracks[1].chord = ChordMode::legacyBass;
    Harness test;
    test.publish(project);
    Event chord{EventKind::chord};
    chord.chord = 14; // D minor. E (MIDI 40) becomes F (41).
    const TimedEvent play[] {{0, chord}, {1, live(EventKind::liveOn)}, {2, live(EventKind::liveOn)},
                             {3, live(EventKind::liveOn, 31)}};
    CHECK(test.render(64, play) == ProcessResult::ok);
    auto events = test.external();
    CHECK(events.size() == 1 && events[0].port == 44 && events[0].pitch == 41 && events[0].sample == 1);
    CHECK(test.latest().track[0].heldNotes == 2);

    chord.chord = 0;
    const TimedEvent release[] {{0, chord}, {5, live(EventKind::liveOff)}, {6, live(EventKind::liveOff, 31)}};
    CHECK(test.render(64, release) == ProcessResult::ok && test.external().empty());
    CHECK(test.latest().track[0].heldNotes == 1);
    CHECK(TrackEdits::erase(project, a).wasOk());
    test.publish(project);
    CHECK(test.render(64) == ProcessResult::ok);
    events = test.external();
    CHECK(events.size() == 1 && events[0].pitch == 41 && events[0].velocity == 0 && events[0].sample == 128);
    CHECK(test.engine.collectRetired());

    CHECK(test.engine.post(live(EventKind::liveOn, 31)) == PostResult::accepted);
    CHECK(test.render(64) == ProcessResult::ok);
    CHECK(test.external().size() == 1);
    project.tracks[0].mixer.mute = true;
    test.publish(project);
    CHECK(test.render(64) == ProcessResult::ok);
    events = test.external();
    CHECK(events.size() == 1 && events[0].pitch == 40 && events[0].velocity == 0);
    CHECK(test.latest().track[0].heldNotes == 0);
}

void saturationAndStop()
{
    auto project = document();
    project.tracks = {instrument(a, Instrument::externalMidi)};
    Harness test;
    test.publish(project);
    CHECK(test.engine.post(live(EventKind::liveOn)) == PostResult::accepted);
    CHECK(test.render(64) == ProcessResult::ok && test.external().size() == 1);
    for (std::size_t i = 0; i < AudioEngine::commandCapacity; ++i)
        CHECK(test.engine.post(live(EventKind::liveOn)) == PostResult::accepted);
    CHECK(test.engine.post(live(EventKind::liveOff)) == PostResult::queueFull);
    test.engine.requestStop();
    CHECK(test.render(64) == ProcessResult::ok && !test.latest().running);
    auto events = test.external();
    CHECK(events.size() == 1 && events[0].velocity == 0);

    CHECK(test.engine.post({EventKind::resume}) == PostResult::accepted);
    std::array<TimedEvent, 512> pressure{};
    for (std::size_t i = 0; i < 510; ++i)
        pressure[i] = {0, live(i % 2 == 0 ? EventKind::liveOn : EventKind::liveOff)};
    pressure[510] = {0, live(EventKind::liveOn)};
    pressure[511] = {0, live(EventKind::liveOn, 15, 1, 42)};
    CHECK(test.render(64, pressure) == ProcessResult::ok);
    CHECK(test.render(64) == ProcessResult::ok && !test.latest().running);
    events = test.external();
    CHECK(events.size() == 512);
    for (std::size_t i = 0; i < events.size(); ++i)
        CHECK((events[i].velocity > 0) == (i % 2 == 0) && events[i].pitch == 40);
}

void schedulerHandoff()
{
    auto project = document();
    project.tracks = {instrument(a, Instrument::bass), instrument(b, Instrument::drums)};
    Harness test;
    test.publish(project);

    const auto sa = static_cast<session::TrackId>(a);
    const auto sb = static_cast<session::TrackId>(b);
    constexpr session::ClipId first{1}, drumsClip{2}, overrideClip{3};
    constexpr session::SceneId mainA{1}, mainB{2};
    session::Project fixture;
    fixture.tracks = {sa, sb};
    fixture.scenes = {session::Scene{mainA, {}, {session::PlayClip{first}, session::PlayClip{drumsClip}}},
                      session::Scene{mainB, {}, {session::Continue{}, session::Continue{}}}};
    fixture.clips = {session::Clip{first, sa, 3840}, session::Clip{drumsClip, sb, 3840},
                     session::Clip{overrideClip, sa, 3840}};
    session::LaunchScheduler scheduler(fixture, session::MusicalClock(48000, 108));
    SessionHandoff bridge;
    CHECK(scheduler.start(mainA));
    const auto initial = bridge.capture(scheduler.snapshot(), 0);
    CHECK(initial.size() == 2 && test.render(64, initial) == ProcessResult::ok);
    CHECK(!scheduler.advance(64));
    const auto base = bridge.generationFor(a);
    const auto drum = bridge.generationFor(b);
    const TimedEvent notes[] {{0, clip(EventKind::clipOn, a, base)}, {0, clip(EventKind::clipOn, b, drum)}};
    CHECK(test.render(64, notes) == ProcessResult::ok);
    CHECK(!scheduler.advance(64));
    CHECK(test.latest().track[0].heldNotes == 1);

    const auto queued = scheduler.launchTrack(sa, session::PlayClip{overrideClip});
    CHECK(queued.request);
    const auto advanceTo = [&](std::uint64_t target)
    {
        while (scheduler.snapshot().position.sample + 64 <= target)
        {
            CHECK(!scheduler.advance(64));
            CHECK(test.render(64) == ProcessResult::ok);
            test.latest();
        }
        const auto boundary = scheduler.advance(64);
        CHECK(boundary && boundary->sample == target && boundary->offset < 64);
        return *boundary;
    };
    const auto change = advanceTo(queued.request->sample);
    const auto handoff = bridge.capture(scheduler.snapshot(), change.offset);
    CHECK(handoff.size() == 1 && handoff[0].frame == 43);
    const auto overrideGeneration = bridge.generationFor(a);
    CHECK(overrideGeneration != base && bridge.generationFor(b) == drum);
    const TimedEvent replace[] {handoff[0], {change.offset, clip(EventKind::clipOn, a, overrideGeneration)},
                                {change.offset + 1, clip(EventKind::clipOff, a, base)}};
    CHECK(test.render(64, replace) == ProcessResult::ok);
    auto meter = test.latest();
    CHECK(meter.track[0].heldNotes == 1 && meter.track[1].heldNotes == 1);

    const auto clear = scheduler.clearOverride(sa);
    CHECK(clear.request);
    const auto returnAt = advanceTo(clear.request->sample);
    const auto restore = bridge.capture(scheduler.snapshot(), returnAt.offset);
    CHECK(restore.size() == 1 && bridge.generationFor(a) != base);
    CHECK(test.render(64, restore) == ProcessResult::ok);
    CHECK(test.latest().track[0].heldNotes == 0);

    const TimedEvent unsorted[] {{5, clip(EventKind::clipOn, b, drum)}, {4, clip(EventKind::clipOff, b, drum)}};
    CHECK(test.render(64, unsorted) == ProcessResult::invalidEvents);
    CHECK(test.render(64) == ProcessResult::ok && !test.latest().running);
}

void publishAndRetire()
{
    auto project = document();
    project.tracks = {instrument(a, Instrument::bass)};
    Harness test;
    const auto* first = test.publish(project);
    auto second = RenderPlan::prepare(project, test.options);
    CHECK(test.engine.publish(second.plan) == PublishResult::busy && second.plan);
    CHECK(test.render(64) == ProcessResult::ok);
    CHECK(!test.engine.collectRetired());
    const auto* secondPtr = second.plan.get();
    CHECK(test.engine.publish(second.plan) == PublishResult::accepted);
    CHECK(test.render(64) == ProcessResult::ok);
    auto third = RenderPlan::prepare(project, test.options);
    CHECK(test.engine.publish(third.plan) == PublishResult::accepted);
    CHECK(test.render(64) == ProcessResult::ok);
    CHECK(test.engine.collectRetired().get() == first);
    CHECK(test.render(64) == ProcessResult::ok);
    CHECK(test.engine.collectRetired().get() == secondPtr);

    auto wrong = test.options;
    wrong.sampleRate = 44100;
    auto incompatible = RenderPlan::prepare(project, wrong);
    CHECK(test.engine.publish(incompatible.plan) == PublishResult::incompatible && incompatible.plan);

    std::atomic<bool> finish {false};
    std::atomic<unsigned> blocks {0};
    std::jthread callback([&]
    {
        while (!finish.load(std::memory_order_acquire))
        {
            CHECK(test.render(64) == ProcessResult::ok);
            blocks.fetch_add(1, std::memory_order_relaxed);
            std::this_thread::yield();
        }
    });

    unsigned collected = 0;
    for (unsigned i = 0; i < 300; ++i)
    {
        project.tracks[0].mixer.gain = (i % 2 == 0 ? 0.2 : 0.8);
        auto plan = RenderPlan::prepare(project, test.options);
        for (;;)
        {
            if (test.engine.collectRetired())
                ++collected;
            if (test.engine.publish(plan.plan) == PublishResult::accepted)
                break;
            std::this_thread::yield();
        }
    }
    finish.store(true, std::memory_order_release);
    callback.join();
    for (int i = 0; i < 2; ++i)
    {
        CHECK(test.render(64) == ProcessResult::ok);
        if (test.engine.collectRetired())
            ++collected;
    }
    CHECK(collected == 300 && blocks.load() > 0);
}
struct LegacyPair
{
    LiveControls directLive, mixedLive;
    Arranger direct{directLive}, mixed{mixedLive};
    TestDevice device;
    std::unique_ptr<LegacyArrangerMixer> adapter;
    std::array<Arranger::ClockPoint, 128> directPoints {}, mixedPoints {};
    Arranger::ClockTrace trace{directPoints}, mixedTrace{mixedPoints};
    std::array<float, 2048> directPcm{}, mixedPcm{}, right{};
    float peakDelta = 0;

    LegacyPair(unsigned rate, unsigned frames)
        : device(rate, frames), adapter(LegacyArrangerMixer::prepare(rate, frames))
    {
        CHECK(adapter);
        auto style = StyleTimeline::starter();
        for (int beat = 0; beat < 3840; beat += 4)
            style.notes.push_back({drumsTrack, beat, 1, 36, 80});
        style.bars.front().recordedTracks = 1u << drumsTrack;
        // A two-bar Main B exercises contiguous advances as well as loop re-entry.
        style.assignments[mainBSection] = {1, 2};
        direct.replaceTimeline(style);
        mixed.replaceTimeline(style);
        direct.audioDeviceAboutToStart(&device);
        mixed.audioDeviceAboutToStart(&device);
        while (directLive.bpm() != 120)
            command(LiveControls::tempoUp);
    }

    void command(LiveControls::Command action)
    {
        directLive.command(action);
        mixedLive.command(action);
    }

    void render(int frames, bool expectedMixed = true)
    {
        float* dry[] {directPcm.data()};
        float* wet[] {mixedPcm.data(), right.data()};
        heapOperations = 0;
        inCallback = true;
        const std::uint64_t hostNs = 1000000;
        direct.renderLegacyBlock(dry, 1, frames, {&hostNs}, &trace);
        const auto usedMixer = adapter->render(mixed, wet, 2, frames, {&hostNs}, &mixedTrace);
        inCallback = false;
        CHECK(usedMixer == expectedMixed && heapOperations == 0);
        CHECK(!trace.overflow && !mixedTrace.overflow && trace.count == mixedTrace.count && trace.count > 0);
        CHECK(trace.storage[0].frame == 0);
        CHECK(direct.timelineTick() == mixed.timelineTick() && direct.activeSection() == mixed.activeSection());
        for (std::size_t i = 0; i < trace.count; ++i)
        {
            CHECK(trace.storage[i] == mixedTrace.storage[i]);
            CHECK(trace.storage[i].frame <= static_cast<unsigned>(frames));
            if (i > 0)
                CHECK(trace.storage[i].frame > trace.storage[i - 1].frame
                      && trace.storage[i].transportSample == trace.storage[0].transportSample + trace.storage[i].frame);
        }
        for (int i = 0; i < frames; ++i)
        {
            peakDelta = std::max(peakDelta, std::abs(directPcm[i] - mixedPcm[i]));
            CHECK(mixedPcm[i] == right[i] && peakDelta <= 1e-6f);
        }
    }

    void until(int section, int frames)
    {
        for (int i = 0; direct.activeSection() != section && i < 10000; ++i)
            render(frames);
        CHECK(direct.activeSection() == section);
    }
};

void legacyMixerMatrix()
{
    using Mark = Arranger::ClockMark;
    for (unsigned rate : {44100u, 48000u})
        for (unsigned frames : {128u, 256u, 512u})
        {
            LegacyPair pair(rate, frames);
            pair.command(LiveControls::intro);
            pair.render(static_cast<int>(frames));
            CHECK(pair.trace.storage[0].section == introSection && pair.trace.storage[0].transportSample == 0);
            pair.until(mainASection, frames);
            const auto boundary = pair.trace.storage[pair.trace.count - 1];
            CHECK(boundary.section == mainASection && boundary.bar == 0 && boundary.sectionBar == 0);
            // Independent single-frame reference to the legacy public clock.
            LiveControls referenceLive;
            Arranger reference(referenceLive);
            reference.audioDeviceAboutToStart(&pair.device);
            while (referenceLive.bpm() != 120) referenceLive.command(LiveControls::tempoUp);
            referenceLive.command(LiveControls::intro);
            float sample = 0;
            float* output[] {&sample};
            std::uint64_t referenceFrame = 0;
            while (reference.activeSection() != mainASection && referenceFrame < rate * 3)
            {
                reference.audioDeviceIOCallbackWithContext(nullptr, 0, output, 1, 1, {});
                ++referenceFrame;
            }
            CHECK(reference.activeSection() == mainASection && boundary.transportSample == referenceFrame);

            for (int block = 0; pair.trace.storage[pair.trace.count - 1].pass == boundary.pass && block < 10000; ++block)
                pair.render(frames);
            CHECK(pair.trace.storage[pair.trace.count - 1].pass > boundary.pass && pair.direct.activeSection() == mainASection);
            pair.command(LiveControls::mainB);
            pair.until(mainBSection, frames);
            pair.render(3);
            const auto previous = pair.trace.storage[0];
            pair.command(LiveControls::fill);
            pair.render(1);
            const auto fill = pair.trace.storage[0];
            CHECK(fill.mark == Mark::immediateFill && fill.section == fillSection
                && fill.transportSample == previous.transportSample + 3 && fill.barTick >= previous.barTick
                && fill.pass > previous.pass && fill.step == previous.step);
            pair.until(mainBSection, frames);
            pair.command(LiveControls::tempoUp);
            pair.render(3);
            CHECK(pair.trace.storage[0].bpm == 121);
            pair.command(LiveControls::mainC);
            pair.until(mainCSection, frames);
            pair.command(LiveControls::breakBar);
            pair.until(breakSection, frames);
            pair.until(mainCSection, frames);
            pair.command(LiveControls::ending);
            pair.until(endingSection, frames);
            pair.until(-1, frames);
            CHECK(!pair.directLive.isPlaying() && !pair.trace.storage[pair.trace.count - 1].playing);
            pair.render(frames + 1, false); // Unprepared size selects the original renderer.

            pair.direct.prepareRecording({0, 0}, drumsTrack);
            pair.mixed.prepareRecording({0, 0}, drumsTrack);
            pair.directLive.recording.store(1);
            pair.mixedLive.recording.store(1);
            pair.render(frames);
            CHECK(pair.trace.storage[0].countIn && pair.trace.storage[0].recording && pair.trace.storage[0].bar == -1);
            CHECK(std::any_of(pair.mixedPcm.begin(), pair.mixedPcm.begin() + frames,
                              [](float value) { return value != 0; })); // Cue remains audible.
            for (int i = 0; pair.direct.recordingEpoch() == 0 && i < 10000; ++i)
                pair.render(frames);
            CHECK(pair.direct.recordingEpoch() > 0 && pair.mixed.recordingEpoch() > 0);
#if JUCE_MAC
            CHECK(pair.direct.recordingEpoch() == pair.mixed.recordingEpoch());
#endif
            CHECK(!pair.trace.storage[pair.trace.count - 1].countIn);
            for (int i = 0; pair.trace.storage[pair.trace.count - 1].playing && i < 10000; ++i)
                pair.render(frames);
            CHECK(!pair.trace.storage[pair.trace.count - 1].playing);
            pair.directLive.recording.store(0);
            pair.mixedLive.recording.store(0);
            const MidiEvent start{0, 1, {0xfa}};
            for (auto* controls : {&pair.directLive, &pair.mixedLive})
            {
                controls->setBinding(LiveControls::startStop, MidiTrigger{0xfa, 0});
                controls->learning.store(1);
                controls->handle(start);
                CHECK(!controls->isPlaying());
                controls->learning.store(0);
                controls->handle(start);
                CHECK(controls->isPlaying());
            }
            pair.render(frames);
            CHECK(pair.trace.storage[0].playing && pair.trace.storage[0].transportSample == 0);
            for (auto* controls : {&pair.directLive, &pair.mixedLive})
            {
                controls->setBinding(LiveControls::fill, MidiTrigger{0xb0, 17});
                controls->handle(MidiEvent{0, 3, {0xb0, 17, 127}});
            }
            pair.render(1);
            CHECK(pair.trace.storage[0].mark == Mark::immediateFill);

            std::array<Arranger::ClockPoint, 1> point{};
            Arranger::ClockTrace limited{point};
            // Request enough unprepared frames to cross a step boundary. Trace
            // capacity must not gate playback or alter the clock.
            std::vector<float> longBlock(rate);
            float* channels[] {longBlock.data()};
            CHECK(!pair.adapter->render(pair.mixed, channels, 1, rate, {}, &limited));
            CHECK(limited.count == 1 && limited.overflow && pair.mixedLive.isPlaying());
            std::printf("legacy stem PCM %u/%u max abs difference %.9g\n", rate, frames, pair.peakDelta);
        }

    // Mixer chunking never divides command sampling or the clock trace.
    LegacyPair oversized(48000, 2048);
    oversized.command(LiveControls::intro);
    oversized.render(2048);
    oversized.command(LiveControls::fill);
    oversized.render(2048);
    CHECK(oversized.trace.storage[0].mark == Mark::immediateFill);
}

void benchmarkLegacyMixer()
{
    using Clock = std::chrono::steady_clock;
    for (unsigned rate : {44100u, 48000u})
        for (unsigned frames : {128u, 256u, 512u})
        {
            LegacyPair pair(rate, frames);
            pair.command(LiveControls::intro);
            for (const bool enhanced : {false, true})
            {
                constexpr std::size_t blocks = 10000, warmup = 100;
                std::array<double, blocks> times{};
                std::array<float, 512> left{}, right{};
                float* outputs[] {left.data(), right.data()};
                auto& controls = enhanced ? pair.mixedLive : pair.directLive;
                for (std::size_t i = 0; i < blocks + warmup; ++i)
                {
                    if (i % 97 == 0) controls.command(LiveControls::fill);
                    if (i % 131 == 0) controls.command(LiveControls::mainB);
                    if (i % 157 == 0) controls.command(LiveControls::mainA);
                    const auto start = Clock::now();
                    if (enhanced)
                        pair.adapter->render(pair.mixed, outputs, 2, frames, {}, &pair.mixedTrace);
                    else
                        pair.direct.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frames, {});
                    const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                    if (i >= warmup) times[i - warmup] = elapsed;
                }
                std::sort(times.begin(), times.end());
                const double budget = 1000000.0 * frames / rate;
                std::printf("%u/%u %s p50/p95/p99/max %.3f/%.3f/%.3f/%.3f us, overruns %zu\n",
                    rate, frames, enhanced ? "stems+trace" : "direct", times[4999], times[9499], times[9899], times.back(),
                    static_cast<std::size_t>(std::count_if(times.begin(), times.end(),
                        [budget](double t) { return t > budget; })));
            }
        }
}

}

int main(int argc, char** argv)
{
    if (argc == 2 && juce::String(argv[1]) == "--bench-legacy-mixer")
    {
        benchmarkLegacyMixer();
        return 0;
    }
    if (argc > 1)
        return runEngineBenchmark(argc, argv);
    trackTransactions();
    legacyMixerMatrix();
    for (const unsigned rate : {44100u, 48000u})
        for (const unsigned frames : {64u, 128u, 256u, 512u})
            independentRouting(rate, frames);
    mixerAndLatency();
    preparedTrackInserts();
    drumsStayFixed();
    externalOwnership();
    saturationAndStop();
    schedulerHandoff();
    publishAndRetire();
    std::puts("PASS: transactions, independent routing at 44.1/48 kHz, 64/128/256/512 frames, mixing, latency and stable note ownership");
    std::puts("PASS: timed scheduler handoff, external note-off reservation, stop on saturation, 300 concurrent plan transfers, zero callback heap operations");
}
