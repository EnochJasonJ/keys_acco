#include "Composition.h"
#include "diagnostics/MidiEditTiming.h"
#include "plugins/PluginIdentity.h"
#include "plugins/PluginRegistry.h"
#include <CoreFoundation/CoreFoundation.h>
#include <chrono>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#if KEYS_BUILD_KEYSUI
#include "keysui/PianoRollView.h"
#include "keysui/ArrangementView.h"
#endif
#include <sys/resource.h>
#include <mach/mach.h>

using namespace keys;
using namespace keys::plugins;
using namespace keys::project;
using namespace std::chrono_literals;

namespace
{
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)
using Clock = std::chrono::steady_clock;
class PreviewTestDevice final : public juce::AudioIODevice
{
public:
    PreviewTestDevice() : AudioIODevice("preview test", "test") {}
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return {44100, 48000}; }
    juce::Array<int> getAvailableBufferSizes() override { return {64, 512, 2048}; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return frames; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }

    double rate = 48000;
    int frames = 512;
};

juce::PluginDescription description(bool au)
{
    juce::PluginDescription result;
    result.name = "Fixture";
    result.manufacturerName = "Keys";
    result.pluginFormatName = au ? "AudioUnit" : "VST3";
    result.fileOrIdentifier = au ? "AudioUnit:Synths/aumu,Test,Keys" : "/KeysFixture.vst3";
    result.isInstrument = true;
    result.uniqueId = 37;
    return result;
}

struct Stats { unsigned active = 0, created = 0, released = 0, editors = 0; };

class Instrument final : public juce::AudioPluginInstance
{
public:
    Instrument(Stats& counters, juce::MemoryBlock bytes, bool effect = false)
        : AudioPluginInstance(effect
            ? BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())
            : BusesProperties().withOutput("Out", juce::AudioChannelSet::mono())),
          state(std::move(bytes)), stats(counters), asEffect(effect)
    {
        ++stats.active;
        ++stats.created;
    }
    ~Instrument() override { CHECK(!getActiveEditor()); --stats.active; }
    class Editor final : public juce::AudioProcessorEditor
    {
    public:
        Editor(Instrument& owner, Stats& stats) : AudioProcessorEditor(owner), counters(stats)
        {
            ++counters.editors;
            setSize(200, 100);
        }
        ~Editor() override { --counters.editors; }
    private:
        Stats& counters;
    };
    void fillInPluginDescription(juce::PluginDescription&) const override {}
    const juce::String getName() const override { return "Fixture"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override { CHECK(!getActiveEditor()); ++stats.released; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        ++blocks;
        if (asEffect)
        {
            audio.applyGain(0.25f);
            return;
        }
        int frame = 0;
        for (const auto event : midi)
        {
            while (frame < event.samplePosition)
                audio.setSample(0, frame++, level);
            if (event.getMessage().isNoteOn()) level = 0.5f;
            if (event.getMessage().isNoteOff()) level = 0.0f;
        }
        while (frame < audio.getNumSamples())
            audio.setSample(0, frame++, level);
    }
    void reset() override { level = 0; }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return !asEffect; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this, stats); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& output) override
    {
        if (captureFails) throw std::runtime_error("capture");
        output = state;
    }
    void setStateInformation(const void* data, int size) override { state = juce::MemoryBlock(data, static_cast<std::size_t>(size)); }
    juce::MemoryBlock state;
    bool captureFails = false;
    unsigned blocks = 0;
private:
    Stats& stats;
    const bool asEffect;
    float level = 0;
};

juce::MemoryBlock bytes(char value) { return {&value, 1}; }

ProjectDocument project(const juce::PluginDescription& vst, const juce::PluginDescription& au)
{
    ProjectDocument doc;
    doc.master = BusId{1};
    doc.buses.push_back({doc.master, "Master", {}, 2, {}, {}});
    doc.pluginStates = {{PluginStateId{1}, bytes('a')}, {PluginStateId{2}, bytes('b')}, {PluginStateId{3}, bytes('c')}};
    for (unsigned id = 1; id <= 4; ++id)
    {
        const auto& plugin = id == 3 ? au : vst;
        Track track;
        track.id = TrackId{id};
        track.name = "Track " + juce::String(id);
        track.instrument = keys::project::Instrument::plugin;
        track.output = doc.master;
        track.mixer = {0.25 * id, 0.25};
        track.instrumentSlot = PluginSlot{PluginId{id}, id == 3 ? "AU" : "VST3",
            id == 4 ? "missing" : stableIdentifier(plugin), "1", PluginStateId{id == 4 ? 1u : id},
            false, plugin.name, "Keys"};
        doc.tracks.push_back(track);
    }
    const MidiSource notes{{{1, 0, 240, 1, 60, 100}}, {}};
    doc.clips.contents.push_back({ContentId{1}, "Clip", RevisionId{1},
        {std::make_shared<const ClipRevision>(RevisionId{1}, 960, notes)}});
    doc.clips.instances.push_back({InstanceId{1}, ContentId{1}, 0, 960, true});
    doc.arrangement.push_back({PlacementId{1}, TrackId{1}, InstanceId{1}, 0});
    return doc;
}

template <typename Predicate>
void waitFor(Predicate predicate)
{
    const auto until = Clock::now() + 4s;
    while (!predicate() && Clock::now() < until)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    CHECK(predicate());
}

struct Host
{
    const juce::PluginDescription vst = description(false), au = description(true);
    Stats stats;
    juce::CriticalSection mutex;
    LiveControls live;
    DeviceRender render{mutex, live};
    PreviewTestDevice device;
    Composition composition{render, live, [this] { return render.sampleRate() != 0; }, [](auto, auto) {}};
    std::optional<PluginLoadRequest> request;
    std::function<void(PluginLoadResult)> completion;

    Host()
    {
        render.audioDeviceAboutToStart(&device);
        composition.setPluginLoader([this](PluginLoadRequest next, std::function<void(PluginLoadResult)> done)
        {
            CHECK(!completion);
            request = std::move(next);
            completion = std::move(done);
        });
    }

    Instrument* complete(bool success = true)
    {
        waitFor([&] { return static_cast<bool>(completion); });
        auto done = std::exchange(completion, {});
        auto next = std::move(*request);
        request.reset();
        if (!success)
        {
            done({PluginLoadStatus::creationFailed, "fixture load failed", {}});
            return nullptr;
        }
        auto instrument = std::make_unique<Instrument>(stats, next.state, next.effectOnly);
        auto* ptr = instrument.get();
        done(prepareCreatedPlugin(std::move(instrument), {}, next.sampleRate, next.maximumFrames));
        return ptr;
    }

    juce::var action(const char* name, unsigned id = 0, std::optional<juce::var> generation = {},
                     bool discard = false, bool useAu = false)
    {
        const auto state = composition.state();
        const auto targetGeneration = generation ? *generation : state["hostedInstrument"]["generation"];
        return composition.request(object({{"version", 1}, {"epoch", state["epoch"]}, {"action", name},
            {"track", static_cast<int>(id)}, {"generation", targetGeneration}, {"format", useAu ? "AU" : "VST3"},
            {"identifier", stableIdentifier(useAu ? au : vst)}, {"discard", discard}}));
    }

    void loadAll()
    {
        for (unsigned i = 0; i < 3; ++i)
            complete();
        waitFor([&] { return int(composition.state()["pendingInstruments"]) == 0; });
    }
};

double milliseconds(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double residentMiB()
{
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    CHECK(task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS);
    return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
}

void editorLifetimes()
{
    Stats stats;
    auto first = prepareCreatedPlugin(std::make_unique<Instrument>(stats, bytes('a')), {}, 48000, 512);
    auto second = prepareCreatedPlugin(std::make_unique<Instrument>(stats, bytes('b')), {}, 48000, 512);
    HostedInstrument a(std::move(first.lease), 48000, 512), b(std::move(second.lease), 48000, 512);
    auto editorA = a.createEditor(), editorB = b.createEditor();
    CHECK(editorA && editorB && stats.editors == 2);
    CHECK(editorA->getAudioProcessor() != editorB->getAudioProcessor());
    editorA.reset();
    CHECK(!a.processor().getActiveEditor() && b.processor().getActiveEditor() == editorB.get());
    editorA = a.createEditor();
    CHECK(stats.editors == 2);
}

void projectLifecycle()
{
    Host host;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::TemporaryFile projectFile(cwd.getNonexistentChildFile("hosted-composition", ".keysproject"));
    juce::TemporaryFile cacheFile(cwd.getNonexistentChildFile("hosted-cache", ".json"));
    juce::Array<juce::var> descriptions;
    for (const auto& plugin : {host.vst, host.au})
        descriptions.add(object({{"format", plugin.pluginFormatName == "VST3" ? "VST3" : "AU"},
            {"id", stableIdentifier(plugin)}, {"name", plugin.name}, {"vendor", plugin.manufacturerName},
            {"location", plugin.fileOrIdentifier}, {"instrument", true},
            {"description", plugin.createXml()->toString()}}));
    descriptions.add(object({{"format", "AU"}}));
    CHECK(cacheFile.getFile().replaceWithText(juce::JSON::toString(envelope(true, descriptions))));
    PluginRegistry registry({}, cacheFile.getFile());
    host.composition.setPluginLookup([&](const auto& format, const auto& identifier)
    { return registry.descriptionFor(format, identifier); });
    CHECK(saveProject(projectFile.getFile(), project(host.vst, host.au)).wasOk());
    const auto opening = Clock::now();
    CHECK(host.composition.openFrom(projectFile.getFile()).wasOk());
    CHECK(int(host.composition.state()["pendingInstruments"]) == 4);
    auto* a = host.complete();
    auto* b = host.complete();
    waitFor([&] { return host.request.has_value(); });
    CHECK(host.request->identity.format == "AU");
    auto* c = host.complete();
    waitFor([&] { return int(host.composition.state()["pendingInstruments"]) == 0; });
    const auto firstRestore = milliseconds(opening);
    CHECK(a != b && b != c && a->state == bytes('a') && b->state == bytes('b') && c->state == bytes('c'));
    CHECK(!bool(host.composition.state()["dirty"]) && host.stats.active == 3);
    CHECK(!bool(registry.status()["running"]));
    const auto* statuses = host.composition.state()["hostedInstruments"].getArray();
    CHECK(statuses && (*statuses)[3]["instrument"]["status"].toString() == "missing");

    CHECK(bool(host.action("play")["ok"]));
    std::array<float, 512> left{}, right{};
    float* output[] {left.data(), right.data()};
    host.render.audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 512, {});
    CHECK(left[64] > 0);
    CHECK(!bool(host.action("deleteTrack", 1)["ok"]));
    CHECK(bool(host.action("stop")["ok"]));

    const auto residentBefore = residentMiB();
    const auto beforeSelection = Clock::now();
    for (unsigned i = 0; i < 300; ++i)
        CHECK(bool(host.action("select", i % 4 + 1)["ok"]));
    CHECK(host.stats.active == 3 && host.stats.created == 3);
    const auto selectionTime = milliseconds(beforeSelection);
    const auto residentAfterSelection = residentMiB();

    a->state = bytes('x');
    b->state = bytes('y');
    const auto previous = projectFile.getFile().loadFileAsString();
    b->captureFails = true;
    CHECK(host.composition.saveTo(projectFile.getFile()).failed());
    CHECK(projectFile.getFile().loadFileAsString() == previous);
    b->captureFails = false;
    c->state.setSize(4 * 1024 * 1024 + 1);
    CHECK(host.composition.saveTo(projectFile.getFile()).failed());
    CHECK(projectFile.getFile().loadFileAsString() == previous);
    c->state = bytes('z');
    CHECK(host.composition.saveTo(projectFile.getFile()).wasOk());
    auto reopened = loadProject(projectFile.getFile());
    CHECK(reopened.document && reopened.document->tracks.size() == 4);
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto& track = reopened.document->tracks[i];
        const auto* state = findById(reopened.document->pluginStates, track.instrumentSlot->state);
        CHECK(state && state->bytes == bytes("xyza"[i]) && track.mixer.gain == 0.25 * (i + 1));
    }

    // Replace twice before completing creation, then delete the track with the
    // second request in flight. Both returned processors must be discarded.
    CHECK(bool(host.action("select", 1)["ok"]));
    const auto staleEditor = host.composition.state()["hostedInstrument"]["generation"];
    CHECK(bool(host.action("loadInstrument", 1, {}, false, true)["ok"]));
    waitFor([&] { return host.request.has_value(); });
    CHECK(bool(host.action("loadInstrument", 1, {}, false, true)["ok"]));
    CHECK(!bool(host.action("instrumentEditor", 1, staleEditor)["ok"]));
    host.complete();
    waitFor([&] { return host.request.has_value(); });
    CHECK(bool(host.action("deleteTrack", 1)["ok"]));
    host.complete();
    CHECK(host.stats.active == 2);

    // Change device configuration epoch while restoring. Restart at the same
    // rate and block size, so a value-only configuration check would miss it.
    CHECK(host.composition.openFrom(projectFile.getFile()).wasOk());
    waitFor([&] { return host.request.has_value(); });
    host.render.audioDeviceStopped();
    host.render.audioDeviceAboutToStart(&host.device);
    host.complete();
    CHECK(host.stats.active == 0);
    CHECK(host.composition.state()["hostedInstrument"]["status"].toString() == "failed");
    CHECK(bool(host.action("retryInstrument", 1)["ok"]));
    host.complete();
    CHECK(host.stats.active == 1);
    host.complete(false);
    host.complete();
    waitFor([&] { return int(host.composition.state()["pendingInstruments"]) == 0; });
    CHECK(host.stats.active == 2);

    // Reopen while a request from the old epoch is still outstanding. The
    // new project's queue waits for that completion before creating anything.
    CHECK(host.composition.openFrom(projectFile.getFile()).wasOk());
    waitFor([&] { return host.request.has_value(); });
    CHECK(host.composition.openFrom(projectFile.getFile()).wasOk());
    host.complete();
    CHECK(host.stats.active == 0);
    host.loadAll();
    CHECK(host.stats.active == 3);
    const auto residentBeforeReopens = residentMiB();
    const auto stabilityStart = Clock::now();
    for (unsigned i = 0; i < 12; ++i)
    {
        CHECK(host.composition.openFrom(projectFile.getFile()).wasOk());
        CHECK(host.stats.active == 0);
        host.loadAll();
        CHECK(host.stats.active == 3);
    }
    const auto reopenTime = milliseconds(stabilityStart);
    const auto residentAfterReopens = residentMiB();
    const auto readyCount = host.stats.active;
    host.render.audioDeviceStopped();
    host.render.audioDeviceAboutToStart(&host.device);
    const auto reprepareStart = Clock::now();
    CHECK(!bool(host.action("play")["ok"]));
    waitFor([&] { return host.request.has_value(); });
    CHECK(host.request->state == bytes('x'));
    host.complete();
    CHECK(host.stats.active == readyCount && bool(host.action("play")["ok"]));
    const auto reprepareTime = milliseconds(reprepareStart);
    host.composition.stop();
    CHECK(bool(host.action("new", 0, {}, true)["ok"]));
    CHECK(host.stats.active == 0 && host.stats.created == host.stats.released);

    rusage usage{};
    CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
    std::printf("hosted object %zu bytes; fake restore %.2f ms; 300 selections %.2f ms; "
                "12 reopens %.2f ms; device reprepare %.2f ms; peak process RSS %.2f MiB\n",
                sizeof(HostedInstrument), firstRestore, selectionTime, reopenTime, reprepareTime,
                usage.ru_maxrss / (1024.0 * 1024.0));
    std::printf("RSS MiB: selection %.2f -> %.2f; repeated reopen %.2f -> %.2f; closed %.2f\n",
                residentBefore, residentAfterSelection, residentBeforeReopens, residentAfterReopens, residentMiB());

    const auto create = [&](const char* kind, const juce::String& identifier)
    {
        return host.composition.request(object({{"version", 1}, {"epoch", host.composition.state()["epoch"]},
            {"action", "track"}, {"instrument", kind}, {"format", "VST3"}, {"identifier", identifier}}));
    };
    CHECK(!bool(create("plugin", "missing")["ok"]));
    CHECK(host.composition.state()["tracks"].getArray()->isEmpty());
    CHECK(bool(create("plugin", stableIdentifier(host.vst))["ok"]));
    CHECK(host.composition.state()["tracks"].getArray()->size() == 1);
    CHECK(host.composition.state()["hostedInstrument"]["name"].toString() == "Fixture");
    host.complete(false);
    CHECK(host.composition.state()["hostedInstrument"]["status"].toString() == "failed");
    const auto id = static_cast<unsigned>(int(host.composition.state()["track"]));
    CHECK(bool(host.action("retryInstrument", id)["ok"]));
    host.complete();
    CHECK(bool(host.composition.state()["hostedInstrument"]["ready"]));
    CHECK(bool(create("drums", {})["ok"]));
    CHECK(host.composition.state()["tracks"].getArray()->size() == 2);
    CHECK(host.stats.active == 1);

}

void midiQuantizeBridge()
{
    Host host;
    const auto request = [&](const char* action)
    {
        return object({{"version", 1}, {"epoch", host.composition.state()["epoch"]}, {"action", action}});
    };
    const auto send = [&](const char* action) { return host.composition.request(request(action)); };
    const auto quantize = [&](const juce::var& ids, const juce::var& grid)
    {
        auto value = request("quantize");
        auto* fields = value.getDynamicObject();
        fields->setProperty("target", host.composition.state()["clip"]);
        fields->setProperty("ids", ids);
        fields->setProperty("grid", grid);
        return value;
    };
    const auto checkReply = [](const juce::var& reply, const char* error, bool conflict = false)
    {
        CHECK(reply.getDynamicObject()->getProperties().size() == 4);
        CHECK(reply["ok"].isBool() && bool(reply["ok"]) == (*error == '\0'));
        CHECK(reply["conflict"].isBool() && bool(reply["conflict"]) == conflict);
        CHECK(reply["error"].isString() && reply["error"].toString() == error);
        CHECK(int(reply["state"]["version"]) == 1);
    };
    const juce::var selected(juce::Array<juce::var>{7});
    checkReply(host.composition.request(quantize(selected, 240)), "Select an editable MIDI clip");

    auto doc = project(host.vst, host.au);
    const MidiSource notes{{{7, 120, 48, 1, 48, 100}, {9, 720, 80, 1, 60, 90}}, {}};
    doc.clips.contents.front().revisions.front() = std::make_shared<const ClipRevision>(RevisionId{1}, 960, notes);
    host.composition.setPluginLookup([&](const auto& format, const auto& identifier)
    {
        const auto& plugin = format == "AU" ? host.au : host.vst;
        return stableIdentifier(plugin) == identifier ? plugin.createXml()->toString() : juce::String{};
    });
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("quantize-bridge", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    CHECK(host.composition.openFrom(file.getFile()).wasOk());
    host.loadAll();
    const auto before = host.composition.state();
    CHECK(!bool(before["dirty"]) && !bool(before["canUndo"]));
    const auto original = quantize(selected, 240);

    auto wrongEpoch = quantize(selected, 240);
    wrongEpoch.getDynamicObject()->setProperty("epoch", int(before["epoch"]) - 1);
    checkReply(host.composition.request(wrongEpoch), "This project changed. Retry in the current project.", true);
    checkReply(host.composition.request(quantize(selected, 240.5)), "Invalid edit or notes do not fit");
    checkReply(host.composition.request(quantize(selected, 0)), "Gesture contains an invalid note, selection or range");
    for (const juce::var& ids : {juce::var(juce::Array<juce::var>{}), juce::var(juce::Array<juce::var>{7, 7}),
                                 juce::var(juce::Array<juce::var>{7, 999})})
        checkReply(host.composition.request(quantize(ids, 240)), "Gesture contains an invalid note, selection or range");
    CHECK(host.composition.state() == before);

    checkReply(send("play"), "");
    const auto edited = host.composition.request(original);
    checkReply(edited, "");
    const auto applied = edited["state"];
    const auto* editedNotes = applied["clip"]["notes"].getArray();
    CHECK(editedNotes && editedNotes->size() == 2);
    CHECK(int((*editedNotes)[0][0]) == 7 && int((*editedNotes)[0][1]) == 240 && int((*editedNotes)[0][2]) == 48);
    CHECK((*editedNotes)[1] == (*before["clip"]["notes"].getArray())[1]);
    CHECK(bool(applied["dirty"]) && bool(applied["canUndo"]) && bool(applied["playing"]));
    checkReply(host.composition.request(original), "This clip changed. Review the current revision and retry the edit.", true);
    checkReply(host.composition.request(quantize(selected, 240)), "");
    CHECK(host.composition.state() == applied);

    // The old note plays in the current pass. The edited revision starts on the next pass.
    const auto sampleAt = [&](std::uint64_t tick)
    {
        const auto ticksPerMinute = 960ull * host.live.bpm();
        return (tick * 60 * 48000 + ticksPerMinute - 1) / ticksPerMinute;
    };
    const auto checkOnsets = [&](std::span<const std::uint64_t> onsets)
    {
        float previousSample = 0;
        for (std::uint64_t frame = 0; frame <= onsets.back(); frame += 512)
        {
            std::array<float, 512> left{}, right{};
            float* output[]{left.data(), right.data()};
            host.render.audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 512, {});
            for (const auto onset : onsets)
                if (frame <= onset && onset < frame + left.size())
                {
                    const auto offset = onset - frame;
                    CHECK((offset == 0 ? previousSample : left[offset - 1]) == 0 && left[offset] > 0);
                }
            previousSample = left.back();
        }
    };
    checkOnsets(std::array{sampleAt(120), sampleAt(960 + 240)});
    checkReply(send("stop"), "");
    const auto undone = send("undo");
    checkReply(undone, "");
    CHECK(!bool(undone["state"]["canUndo"]) && bool(undone["state"]["canRedo"]));
    CHECK(undone["state"]["clip"]["notes"] == before["clip"]["notes"]);
    const auto redone = send("redo");
    checkReply(redone, "");
    CHECK(redone["state"]["clip"]["notes"] == applied["clip"]["notes"]);
    CHECK(host.composition.saveTo(file.getFile()).wasOk());
    CHECK(host.composition.openFrom(file.getFile()).wasOk());
    CHECK(host.composition.state()["clip"]["notes"] == applied["clip"]["notes"]);
    checkReply(host.composition.request(original), "This project changed. Retry in the current project.", true);

    const auto state = host.composition.state();
    const application::QuantizeSelectedMidiNotes command{
        static_cast<application::ProjectEpoch>(int(state["epoch"])),
        {InstanceId{1}, ContentId{1}, static_cast<RevisionId>(int(state["clip"]["revision"]))},
        {7}, 300
    };
    const auto result = host.composition.execute(command);
    CHECK(result.status == MidiEditStatus::applied && result.target && result.target->revision != command.target.revision);
    CHECK(int((*host.composition.state()["clip"]["notes"].getArray())[0][1]) == 300);
    CHECK(host.composition.execute(command).status == MidiEditStatus::staleRevision);

    const auto afterTyped = host.composition.state();
    const auto quantizeWith = [&](const juce::var& strength, const juce::var& swing)
    {
        auto value = quantize(selected, 240);
        value.getDynamicObject()->setProperty("strength", strength);
        value.getDynamicObject()->setProperty("swing", swing);
        return host.composition.request(value);
    };
    checkReply(quantizeWith(0, 100), "");
    checkReply(quantizeWith(100, juce::var{}), "Invalid edit or notes do not fit");
    checkReply(quantizeWith(100, "50"), "Invalid edit or notes do not fit");
    checkReply(quantizeWith(-1, 100), "Invalid edit or notes do not fit");
    checkReply(quantizeWith(100, 101), "Gesture contains an invalid note, selection or range");
    CHECK(host.composition.state() == afterTyped);
    const auto swung = quantizeWith(50, 100);
    checkReply(swung, "");
    CHECK(int((*swung["state"]["clip"]["notes"].getArray())[0][1]) == 310);
    checkReply(send("undo"), "");
    CHECK(host.composition.state()["clip"]["notes"] == afterTyped["clip"]["notes"]);
    checkReply(send("redo"), "");
    CHECK(host.composition.state()["clip"]["notes"] == swung["state"]["clip"]["notes"]);
    host.loadAll();
    checkReply(send("play"), "");
    checkOnsets(std::array{sampleAt(310)});
    checkReply(send("stop"), "");
    CHECK(host.composition.saveTo(file.getFile()).wasOk());
    CHECK(host.composition.openFrom(file.getFile()).wasOk());
    CHECK(host.composition.state()["clip"]["notes"] == swung["state"]["clip"]["notes"]);

    // The same hosted fixture verifies sample-offset adoption of a typed move.
    host.loadAll();
    const auto moving = host.composition.workspaceSnapshot();
    checkReply(send("play"), "");
    CHECK(host.composition.execute(application::AdjustSelectedMidiNotes{
        moving.version.epoch, moving.clip->target, {7}, application::NoteAdjustment{40, 40, 0, {}}})
        .status == MidiEditStatus::applied);
    checkOnsets(std::array{sampleAt(310), sampleAt(960 + 350)});
    checkReply(send("stop"), "");
}

void arrangerAssignmentBridge()
{
    Host host;
    auto doc = project(host.vst, host.au);
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("arranger-bridge", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    CHECK(host.composition.openFrom(file.getFile()).wasOk());
    CHECK(bool(host.composition.request(object({{"version", 1}, {"epoch", host.composition.state()["epoch"]},
        {"action", "select"}, {"track", 1}, {"clip", 1}}))["ok"]));
    unsigned callbacks = 0;
    StyleTimeline style = StyleTimeline::starter();
    host.composition.setStyleAssignment([&](const auto& request, const PartSnapshot* snapshot)
    {
        CHECK(snapshot && snapshot->part.instrument == PartInstrument::hosted);
        CHECK(snapshot->part.notes[0].pitch == 60 && snapshot->state.size() == 1 && snapshot->state[0] == 'a');
        ++callbacks;
        if (request["action"].toString() == "styleAssignmentCommit")
        {
            ArrangerPartEdits edits(style);
            CHECK(edits.assign(mainASection, *snapshot).wasOk());
        }
        return object({{"ok", true}});
    });
    const auto send = [&](const char* action, const juce::var& revision, int track = 1)
    {
        const auto state = host.composition.state();
        return host.composition.request(object({{"version", 1}, {"epoch", state["epoch"]}, {"action", action},
            {"sourceTrack", track}, {"target", state["clip"]}, {"sourceRevision", revision}}));
    };
    const auto reviewed = send("styleAssignmentInspect", {});
    CHECK(bool(reviewed["ok"]) && reviewed["sourceRevision"].isInt());
    CHECK(!bool(send("styleAssignmentCommit", int(reviewed["sourceRevision"]) - 1)["ok"]));
    CHECK(!bool(send("styleAssignmentCommit", reviewed["sourceRevision"], 2)["ok"]));
    CHECK(callbacks == 1);
    CHECK(bool(send("styleAssignmentCommit", reviewed["sourceRevision"])["ok"]));
    CHECK(callbacks == 2 && style.parts.sections[mainASection].size() == 1);
}

void workspaceContract()
{
    Host host;
    auto doc = project(host.vst, host.au);
    doc.tracks.resize(1);
    doc.tracks.front().instrumentSlot.reset();
    doc.tracks.front().instrument = keys::project::Instrument::bass;
    doc.pluginStates.clear();
    const MidiSource notes{{{7, 120, 48, 1, 48, 100}, {9, 720, 80, 1, 60, 90}}, {}};
    doc.clips.contents.front().revisions = {std::make_shared<const ClipRevision>(RevisionId{1}, 960, notes)};
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-workspace", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());

    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto before = owner.workspaceSnapshot();
    CHECK(before.clip && before.tracks.size() == 1 && before.clips.size() == 1);
    CHECK(before.clip->target.instance == InstanceId{1} && before.playLength == 960);
    const auto command = [&](const char* action)
    {
        auto reply = owner.request(object({{"version", 1}, {"action", action},
            {"epoch", static_cast<juce::int64>(owner.workspaceVersion().epoch)}}), false);
        CHECK(reply["state"].isVoid());
        CHECK(bool(reply["ok"]));
    };
    command("play");
    std::array<float, 512> left{}, right{};
    float* output[]{left.data(), right.data()};
    for (int i = 0; i < 8; ++i)
        host.render.audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 512, {});
    const auto running = owner.workspacePlayback();
    CHECK(running.playing && running.tick > 0 && running.clip == before.clip->target.instance);
    CHECK(owner.execute({before.version.epoch, before.clip->target, {7}, 240}).status == MidiEditStatus::applied);
    const auto after = owner.workspaceSnapshot();
    CHECK(after.version.revision > before.version.revision && after.canUndo && after.dirty);
    const auto& afterNotes = std::get<MidiSource>(*after.clip->revision->data).notes;
    CHECK(afterNotes[0].id == 7 && afterNotes[0].tick == 240 && afterNotes[1].id == 9);
    CHECK(std::get<MidiSource>(*before.clip->revision->data).notes[0].tick == 120);
    CHECK(owner.execute({before.version.epoch, before.clip->target, {7}, 240}).status == MidiEditStatus::staleRevision);
    command("undo");
    CHECK(owner.workspaceSnapshot().canRedo);
    command("redo");
    CHECK(owner.workspacePlayback().playing);
    command("stop");
    CHECK(!owner.workspacePlayback().playing && owner.workspacePlayback().tick == 0);
    CHECK(owner.saveTo(file.getFile()).wasOk());
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto reopened = owner.workspaceSnapshot();
    CHECK(reopened.version.epoch != before.version.epoch && !reopened.dirty && !reopened.canUndo);
    CHECK(owner.execute({before.version.epoch, before.clip->target, {7}, 240}).status == MidiEditStatus::staleProject);
    CHECK(std::get<MidiSource>(*reopened.clip->revision->data).notes[0].tick == 240);
    owner.setBridgeStatePublishing(true);
    CHECK(owner.state()["clip"]["notes"].getArray()->size() == 2);
}

void workspaceTrackContract()
{
    using namespace keys::application;
    Host host;
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    const auto empty = owner.workspaceSnapshot();
    const auto epoch = empty.version.epoch;
    CHECK(empty.tracks.empty() && empty.clips.empty() && !empty.clip);
    CHECK(owner.execute(CreateMidiClip{epoch, {}, 1, {}}).failed());
    CHECK(owner.execute(CreateMidiTrack{ProjectEpoch{static_cast<std::uint32_t>(epoch) + 1},
        keys::project::Instrument::bass, {}, {}, {}}).failed());
    CHECK(owner.execute(CreateMidiTrack{epoch, keys::project::Instrument::bass, "Same", {}, {}}).wasOk());
    const auto bass = owner.workspaceSnapshot();
    CHECK(bass.track != TrackId{} && bass.tracks[0].instrument == "Bass" && bass.clips.empty());
    CHECK(owner.execute(CreateMidiClip{epoch, bass.track, 17, {}}).failed());
    CHECK(owner.execute(CreateMidiClip{epoch, bass.track, 2, "Bass clip"}).wasOk());
    const auto first = owner.workspaceSnapshot();
    CHECK(first.clip && first.playLength == 2 * StyleTimeline::ticksPerBar);
    CHECK(owner.execute(CreateMidiTrack{epoch, keys::project::Instrument::drums, "Same", {}, {}}).wasOk());
    const auto drums = owner.workspaceSnapshot();
    CHECK(drums.track != bass.track && drums.tracks.size() == 2 && !drums.clip);
    CHECK(drums.tracks[1].instrument == "Drums" && drums.tracks[0].name == drums.tracks[1].name);
    CHECK(owner.execute(CreateMidiClip{epoch, bass.track, 1, {}}).failed());
    CHECK(owner.execute(SelectMidiTrackClip{epoch, drums.track, first.clip->target.instance}).failed());
    CHECK(owner.workspaceVersion() == drums.version);
    CHECK(owner.execute(CreateMidiClip{epoch, drums.track, 1, "Drums clip"}).wasOk());
    const auto second = owner.workspaceSnapshot();
    CHECK(second.clip && second.clips.size() == 1 && second.clip->target.instance != first.clip->target.instance);
    CHECK(owner.execute(SelectMidiTrackClip{epoch, bass.track, first.clip->target.instance}).wasOk());
    const auto send = [&](const char* action, TrackId track = {}, InstanceId clip = {})
    {
        return owner.request(object({{"version", 1}, {"action", action}, {"epoch", static_cast<juce::int64>(epoch)},
            {"track", static_cast<juce::int64>(track)}, {"clip", static_cast<juce::int64>(clip)}}));
    };
    CHECK(bool(send("play")["ok"]) && owner.workspacePlayback().playing);
#if KEYS_BUILD_KEYSUI
    keys::ui::PianoRollView roll;
    roll.resize(800, 350);
    CHECK(roll.bind(owner.workspaceSnapshot()));
    CHECK(roll.pressNote({120, 120}, false, 240, 240) && roll.hasNoteCreation());
#endif
    CHECK(bool(send("select", drums.track)["ok"]) && !owner.workspacePlayback().playing);
    const auto switched = owner.workspaceSnapshot();
    CHECK(switched.track == drums.track && !switched.clip && switched.clips.size() == 1);
#if KEYS_BUILD_KEYSUI
    CHECK(roll.bind(switched) && !roll.hasNoteCreation() && roll.notes().empty());
    CHECK(!roll.bind(switched));
#endif
    const auto wire = send("select", drums.track, second.clip->target.instance);
    CHECK(bool(wire["ok"]) && static_cast<juce::int64>(wire["state"]["clip"]["id"])
        == static_cast<juce::int64>(second.clip->target.instance));
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-tracks", ".keysproject"));
    CHECK(owner.saveTo(file.getFile()).wasOk());
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto reopened = owner.workspaceSnapshot();
    CHECK(reopened.version.epoch != epoch && reopened.track == bass.track);
    CHECK(reopened.tracks == drums.tracks && reopened.clip
        && reopened.clip->target.instance == first.clip->target.instance
        && reopened.clip->target.content == first.clip->target.content);
    CHECK(owner.execute(SelectMidiTrackClip{epoch, drums.track, {}}).failed());
}

void workspaceStructuralTracks()
{
    using namespace keys::application;
    Host host;
    auto& owner = host.composition;
    auto doc = project(host.vst, host.au);
    doc.tracks.resize(2);
    for (auto& track : doc.tracks)
    {
        track.name = "Duplicate";
        track.instrument = keys::project::Instrument::bass;
        track.instrumentSlot.reset();
    }
    doc.pluginStates.clear();
    doc.clips.instances.push_back({InstanceId{2}, ContentId{1}, 0, 960, true});
    doc.arrangement.push_back({PlacementId{2}, TrackId{2}, InstanceId{2}, 0});
    Scene scene;
    scene.id = SceneId{1};
    scene.name = "Main";
    scene.lengthTicks = StyleTimeline::ticksPerBar;
    scene.slots.push_back({TrackId{1}, PlayClip{InstanceId{1}}});
    doc.scenes.push_back(scene);
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-track-history", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto before = owner.workspaceSnapshot();
    const auto edit = [&](auto operation, TrackId track = TrackId{1})
    {
        return owner.execute(EditMidiTrack{owner.workspaceVersion(), track, std::move(operation)});
    };
    CHECK(edit(EditMidiTrack::Rename{" "}).failed());
    CHECK(edit(EditMidiTrack::Rename{" Duplicate "}).wasOk() && owner.workspaceVersion() == before.version);
    CHECK(edit(EditMidiTrack::Rename{" Melody "}).wasOk());
    CHECK(owner.execute(EditMidiTrack{before.version, TrackId{1}, EditMidiTrack::Delete{}}).failed());
    CHECK(edit(EditMidiTrack::Move{TrackId{2}}).wasOk());
    const auto moved = owner.workspaceSnapshot();
    CHECK(moved.tracks.front().id == TrackId{2} && moved.track == TrackId{1}
        && moved.clip->revision == before.clip->revision);
    CHECK(bool(host.action("undo")["ok"]) && owner.workspaceSnapshot().tracks.front().name == "Melody");
    CHECK(bool(host.action("undo")["ok"]) && owner.workspaceSnapshot().tracks.front().name == "Duplicate");
    CHECK(bool(host.action("redo")["ok"]) && bool(host.action("redo")["ok"]));
    CHECK(bool(host.action("play")["ok"]));
    CHECK(edit(EditMidiTrack::Delete{}).failed());
    CHECK(bool(host.action("stop")["ok"]));
    CHECK(owner.execute(QuantizeSelectedMidiNotes{before.version.epoch, before.clip->target, {1}, 240}).status
        == MidiEditStatus::noChange);
    CHECK(owner.execute(EditMidiNotes{before.version.epoch, before.clip->target,
        InsertNote{120, 60, 1, 64, 100}}).status == MidiEditStatus::applied);
    CHECK(edit(EditMidiTrack::Delete{}).wasOk());
    CHECK(owner.workspaceSnapshot().track == TrackId{2} && !owner.workspaceSnapshot().clip);
    CHECK(owner.saveTo(file.getFile()).wasOk());
    auto deleted = loadProject(file.getFile());
    CHECK(deleted.document && deleted.document->arrangement.size() == 1 && deleted.document->scenes[0].slots.empty());
    CHECK(deleted.document->clips.find(InstanceId{1}) != nullptr);
    CHECK(bool(host.action("undo")["ok"]));
    const auto restored = owner.workspaceSnapshot();
    CHECK(restored.track == TrackId{1} && restored.clip && restored.clip->target.instance == InstanceId{1});
    CHECK(owner.saveTo(file.getFile()).wasOk());
    auto saved = loadProject(file.getFile());
    CHECK(saved.document && saved.document->arrangement.front().id == PlacementId{1}
        && saved.document->scenes[0].slots[0].track == TrackId{1});
    CHECK(bool(host.action("undo")["ok"]));
    CHECK(std::get<MidiSource>(*owner.workspaceSnapshot().clip->revision->data).notes.size() == 1);
    CHECK(bool(host.action("redo")["ok"]) && bool(host.action("redo")["ok"]));
    CHECK(edit(EditMidiTrack::Delete{}, TrackId{2}).wasOk());
    CHECK(owner.workspaceSnapshot().tracks.empty() && !owner.workspaceSnapshot().clip);
    CHECK(bool(host.action("undo")["ok"]) && owner.workspaceSnapshot().track == TrackId{2});
    CHECK(bool(host.action("redo")["ok"]) && owner.workspaceSnapshot().tracks.empty());
    CHECK(owner.execute(CreateMidiTrack{before.version.epoch, keys::project::Instrument::bass, {}, {}, {}}).wasOk());
    CHECK(owner.workspaceSnapshot().track == TrackId{3} && !owner.workspaceSnapshot().canRedo);
}

void undoHostedTrackRemoval()
{
    using namespace keys::application;
    Host host;
    auto doc = project(host.vst, host.au);
    doc.tracks.resize(1);
    doc.pluginStates.resize(1);
    auto& owner = host.composition;
    owner.setPluginLookup([&](auto&&, auto&&) { return host.vst.createXml()->toString(); });
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-track-hosted-history", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk() && owner.openFrom(file.getFile()).wasOk());
    auto* original = host.complete();
    CHECK(bool(host.action("instrumentEditor", 1)["ok"]) && host.stats.editors == 1);
    original->state = bytes('x');
    original->captureFails = true;
    CHECK(!bool(host.action("deleteTrack", 1)["ok"]) && host.stats.active == 1 && host.stats.editors == 1);
    original->captureFails = false;
    CHECK(bool(host.action("deleteTrack", 1)["ok"]) && host.stats.active == 0 && host.stats.editors == 0);
    CHECK(bool(host.action("undo")["ok"]));
    waitFor([&] { return host.request.has_value(); });
    CHECK(host.request->state == bytes('x'));
    CHECK(bool(host.action("redo")["ok"]) && owner.workspaceSnapshot().tracks.empty());
    CHECK(bool(host.action("undo")["ok"]));
    host.complete();
    CHECK(host.stats.active == 0);
    auto* restored = host.complete();
    CHECK(restored->state == bytes('x') && host.stats.active == 1 && host.stats.editors == 0);
}

void sharedInstrumentAssignment()
{
    using namespace keys::application;
    using Kind = keys::project::Instrument;
    Host host;
    auto& owner = host.composition;
    owner.setPluginLookup([&](const auto& format, const auto& id)
    {
        const auto& plugin = format == "AU" ? host.au : host.vst;
        return id == stableIdentifier(plugin) ? plugin.createXml()->toString() : juce::String{};
    });
    auto seed = project(host.vst, host.au);
    seed.tracks.resize(1);
    seed.tracks[0].instrument = Kind::bass;
    seed.tracks[0].instrumentSlot.reset();
    seed.pluginStates.clear();
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("software-instrument", ".keysproject"));
    CHECK(saveProject(file.getFile(), seed).wasOk() && owner.openFrom(file.getFile()).wasOk());
    const auto initial = owner.workspaceSnapshot();
    const auto assign = [&](Kind kind, bool au = false, bool cancel = false)
    {
        const auto snapshot = owner.workspaceSnapshot();
        return owner.execute(AssignMidiInstrument{snapshot.version.epoch, snapshot.track,
            snapshot.instrumentGeneration, kind, au ? "AU" : "VST3", stableIdentifier(au ? host.au : host.vst), cancel});
    };
    CHECK(assign(Kind::plugin).wasOk());
    auto* first = host.complete();
    first->state = bytes('p');
    CHECK(owner.workspaceSnapshot().clip->revision == initial.clip->revision);
    CHECK(bool(host.action("instrumentEditor", 1)["ok"]) && host.stats.editors == 1);
    CHECK(assign(Kind::plugin, true).wasOk());
    host.complete(false);
    CHECK(host.stats.active == 1 && host.stats.editors == 1 && owner.workspaceSnapshot().instrumentError.isNotEmpty());
    CHECK(assign(Kind::plugin, true).wasOk());
    waitFor([&] { return host.request.has_value(); });
    CHECK(assign(Kind::none, false, true).wasOk());
    host.complete();
    CHECK(host.stats.active == 1 && host.stats.editors == 1);
    CHECK(bool(host.action("loadInstrument", 1, {}, false, true)["ok"]));
    auto* second = host.complete();
    CHECK(host.stats.active == 1 && host.stats.editors == 0);
    second->state = bytes('q');
    CHECK(bool(host.action("undo")["ok"]));
    auto* restored = host.complete();
    CHECK(restored->state == bytes('p') && owner.workspaceSnapshot().clip->revision == initial.clip->revision);
    CHECK(bool(host.action("redo")["ok"]));
    CHECK(host.complete()->state == bytes('q'));
    CHECK(assign(Kind::drums).wasOk() && host.stats.active == 0);
    CHECK(bool(host.action("undo")["ok"]) && host.complete()->state == bytes('q'));
    CHECK(owner.execute(CreateMidiTrack{initial.version.epoch, Kind::plugin, {}, "AU", stableIdentifier(host.au)}).wasOk());
    auto* independent = host.complete();
    CHECK(independent->state != bytes('q') && host.stats.active == 2);
    CHECK(owner.saveTo(file.getFile()).wasOk());
    const auto persisted = loadProject(file.getFile());
    CHECK(persisted.document && persisted.document->tracks.size() == 2);
    const auto& a = persisted.document->tracks[0];
    const auto& b = persisted.document->tracks[1];
    CHECK(a.id == initial.track && a.instrumentSlot->id != b.instrumentSlot->id);
    CHECK(a.instrumentSlot->identifier == b.instrumentSlot->identifier);
    CHECK(findById(persisted.document->pluginStates, a.instrumentSlot->state)->bytes == bytes('q'));
    CHECK(a.output == seed.tracks[0].output && a.mixer.gain == seed.tracks[0].mixer.gain);
    CHECK(persisted.document->arrangement.size() == 1 && persisted.document->arrangement[0].track == a.id);
}

void arrangementTransactions()
{
    using namespace application;
    Host host;
    auto doc = project(host.vst, host.au);
    doc.arrangement.push_back({PlacementId{2}, TrackId{1}, InstanceId{1}, 600});
    doc.scenes.push_back({SceneId{1}, "Scene", SceneRole::main, Quantization::bar, 3840, {}, {},
                          {{TrackId{1}, PlayClip{InstanceId{1}}}}});
    juce::TemporaryFile fixture(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("placement-transactions", ".keysproject"));
    CHECK(saveProject(fixture.getFile(), doc).wasOk());
    auto& owner = host.composition;
    CHECK(owner.openFrom(fixture.getFile()).wasOk());
    const auto epoch = owner.workspaceVersion().epoch;
    auto target = [&](unsigned id) {
        const auto found = owner.arrangementTarget(PlacementId{id});
        CHECK(found);
        return *found;
    };
    const auto undo = [&] { CHECK(bool(host.action("undo")["ok"])); };
    const auto redo = [&] { CHECK(bool(host.action("redo")["ok"])); };
    const auto old = target(1);
    CHECK(owner.execute(EditArrangementClip{epoch, old, 240,
        EditArrangementClip::Move{TrackId{1}, 120}}).failed());
    CHECK(!owner.workspaceSnapshot().dirty && !owner.workspaceSnapshot().canUndo);
    CHECK(owner.execute(EditArrangementClip{epoch, old, 240,
        EditArrangementClip::Move{TrackId{2}, 120}}).wasOk());
    CHECK(target(1).track == TrackId{2} && target(1).start == 240 && target(1).source.instance == InstanceId{1});
    CHECK(owner.execute(EditArrangementClip{epoch, old, 0, EditArrangementClip::Remove{}}).failed());
    CHECK(owner.execute(EditArrangementClip{epoch, target(1), 0,
        EditArrangementClip::Trim{true, 360}}).wasOk());
    const auto sharedTrim = target(1);
    CHECK(sharedTrim.source.instance == InstanceId{2} && sharedTrim.offset == 120 && sharedTrim.length == 840);
    CHECK(target(2).source.instance == InstanceId{1} && target(2).offset == 0);
    CHECK(owner.execute(EditArrangementClip{epoch, target(1), 0,
        EditArrangementClip::Trim{false, 1080}}).wasOk());
    CHECK(target(1).source.instance == InstanceId{2} && target(1).length == 720);
    CHECK(owner.execute(EditArrangementClip{epoch, target(1), 0, EditArrangementClip::Trim{false, 1201}}).failed());
    undo();
    CHECK(target(1).length == 840);
    undo();
    CHECK(target(1).source.instance == InstanceId{1} && target(1).start == 240);
    undo();
    CHECK(target(1).start == 0 && target(2).start == 600); // Historical overlap is restored verbatim.
    redo();
    redo();
    redo();
    CHECK(owner.execute(EditArrangementClip{epoch, target(1), 240, EditArrangementClip::Duplicate{}}).wasOk());
    const auto linked = target(3);
    CHECK(linked.start == 1200 && linked.source.instance != target(1).source.instance
          && linked.source.content == target(1).source.content);
    CHECK(owner.execute(EditArrangementClip{epoch, linked, 0, EditArrangementClip::Duplicate{true}}).wasOk());
    const auto independent = target(4);
    CHECK(independent.start == 1920 && independent.source.content != linked.source.content);
    CHECK(owner.execute(EditArrangementClip{epoch, linked, 0, EditArrangementClip::Remove{}}).wasOk());
    CHECK(!owner.arrangementTarget(linked.placement));
    undo();
    CHECK(target(3).source.instance == linked.source.instance);
    CHECK(owner.execute(CreateArrangementClip{epoch, TrackId{3}, 120, 1, 240, "New clip"}).wasOk());
    CHECK(target(5).start == 240 && !owner.workspaceSnapshot().canRedo);
    CHECK(owner.saveTo(fixture.getFile()).wasOk());
    const auto persisted = loadProject(fixture.getFile());
    CHECK(persisted.document && persisted.document->validate().wasOk());
    const auto& saved = *persisted.document;
    CHECK(saved.arrangement.size() == 5 && saved.placementIdHighWater == 5);
    CHECK(std::get<PlayClip>(saved.scenes.front().slots.front().action).instance == InstanceId{1});
    const auto compare = [&](ContentId id) {
        const auto notes = std::get<MidiSource>(*saved.clips.current(id)->data).notes;
        CHECK(notes.size() == 1 && notes[0].id == 1 && notes[0].tick == 0 && notes[0].length == 240
              && notes[0].channel == 1 && notes[0].pitch == 60 && notes[0].velocity == 100);
    };
    compare(independent.source.content);
    compare(linked.source.content);
    CHECK(owner.openFrom(fixture.getFile()).wasOk());
    CHECK(target(4).source.instance == independent.source.instance && target(2).start == 600);
    CHECK(owner.execute(EditArrangementClip{epoch, independent, 0, EditArrangementClip::Remove{}}).failed());
    const auto newEpoch = owner.workspaceVersion().epoch;
    CHECK(owner.execute(EditArrangementClip{newEpoch, target(5), 0, EditArrangementClip::Remove{}}).wasOk());
    CHECK(owner.execute(CreateArrangementClip{newEpoch, TrackId{3}, 0, 1, 0, {}}).wasOk());
    CHECK(target(6).source.instance != target(4).source.instance && !owner.arrangementTarget(PlacementId{5}));
}

juce::var persistenceProjection(Composition& owner)
{
    using namespace keys::application;
    const auto start = owner.workspaceSnapshot();
    juce::Array<juce::var> tracks;
    for (const auto& track : start.tracks)
    {
        CHECK(owner.execute(SelectMidiTrackClip{start.version.epoch, track.id, {}}).wasOk());
        const auto clips = owner.workspaceSnapshot().clips;
        const auto placements = owner.state()["clips"];
        juce::Array<juce::var> contents;
        for (const auto& clip : clips)
        {
            CHECK(owner.execute(SelectMidiTrackClip{start.version.epoch, track.id, clip.id}).wasOk());
            const auto expected = owner.state()["clip"];
            const auto native = owner.workspaceSnapshot().clip;
            CHECK(native && native->target.instance == clip.id);
            juce::Array<juce::var> notes;
            for (const auto& note : std::get<MidiSource>(*native->revision->data).notes)
                notes.add(juce::Array<juce::var>{static_cast<juce::int64>(note.id), static_cast<juce::int64>(note.tick),
                    static_cast<juce::int64>(note.length), note.channel, note.pitch, note.velocity});
            CHECK(juce::JSON::toString(expected["notes"], true) == juce::JSON::toString(notes, true));
            contents.add(expected);
        }
        tracks.add(object({{"id", static_cast<juce::int64>(track.id)}, {"name", track.name},
                           {"instrument", track.instrument}, {"placements", placements}, {"clips", contents}}));
    }
    return tracks;
}

void persistenceProcess(bool writing, const juce::File& file, const juce::File& expected)
{
    using namespace keys::application;
    using Kind = keys::project::Instrument;
    Host host;
    auto& owner = host.composition;
    owner.setPluginLookup([&](const auto& format, const auto& id)
    {
        const auto& plugin = format == "AU" ? host.au : host.vst;
        return id == stableIdentifier(plugin) && (writing || format == "AU")
            ? plugin.createXml()->toString() : juce::String{};
    });

#if KEYS_BUILD_KEYSUI
    const auto exercisePlayback = [&]
    {
        const auto epoch = owner.workspaceVersion().epoch;
        CHECK(owner.execute(PlayArrangement{epoch, 3840, 120, std::pair{3840u, 7680u}}).wasOk());
        std::array<float, 512> left {}, right {};
        float* outputs[]{left.data(), right.data()};
        for (unsigned block = 0; block < 16; ++block)
            host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
        CHECK(owner.arrangementPlayback().playing && owner.arrangementPlayback().tick > 3840);
        if (!writing)
            CHECK(owner.arrangementPlayback().status.contains("2 silent tracks"));
        owner.stopArrangement();
        CHECK(!owner.arrangementPlayback().playing);
    };
#endif

    if (writing)
    {
        const auto epoch = owner.workspaceVersion().epoch;
        for (unsigned i = 0; i < 3; ++i)
        {
            const auto kind = i == 0 ? Kind::bass : Kind::plugin;
            const auto& plugin = i == 1 ? host.au : host.vst;
            CHECK(owner.execute(CreateMidiTrack{epoch, kind, "Track " + juce::String(i + 1),
                    i == 1 ? "AU" : "VST3", stableIdentifier(plugin)}).wasOk());
            if (kind == Kind::plugin)
                host.complete()->state = bytes(static_cast<char>('a' + i));
            const auto track = owner.workspaceSnapshot().track;
            if (i == 0)
                CHECK(owner.execute(CreateMidiClip{epoch, track, 1, "Empty first clip"}).wasOk());
            for (unsigned j = 0; j < 2; ++j)
            {
                CHECK(owner.execute(CreateMidiClip{epoch, track, 1, "Populated clip " + juce::String(j + 1)}).wasOk());
                const auto target = owner.workspaceSnapshot().clip->target;
                CHECK(owner.execute(EditMidiNotes{epoch, target, InsertNote{120 + i * 240, 60 + j * 120,
                        2, 52 + static_cast<int>(i), 37 + static_cast<int>(j)}}).status == MidiEditStatus::applied);
                const auto wire = owner.state();
                CHECK(bool(owner.request(object({{"version", 1}, {"epoch", wire["epoch"]}, {"action", "insert"},
                    {"target", wire["clip"]}, {"tick", 1100 + static_cast<int>(j) * 240}, {"length", 360},
                    {"pitch", 71 + static_cast<int>(j)}, {"velocity", 109 - static_cast<int>(i)}}))["ok"]));
            }
        }
        const auto hostedPlacement = owner.arrangementTarget(PlacementId{4});
        CHECK(hostedPlacement);
        CHECK(owner.execute(EditArrangementClip{epoch, *hostedPlacement, 0,
            EditArrangementClip::Move{TrackId{2}, 12000}}).wasOk());
        CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{4}), 0,
            EditArrangementClip::Duplicate{true}}).wasOk());
        CHECK(bool(host.action("undo")["ok"]) && bool(host.action("redo")["ok"]));
        CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{2}), 0,
            EditArrangementClip::Duplicate{false, true}}).wasOk());
        CHECK(owner.execute(SelectMidiTrackClip{epoch, TrackId{1}, InstanceId{2}}).wasOk());
        const auto snapshot = owner.workspaceSnapshot();
        CHECK(owner.execute(AssignMidiInstrument{epoch, snapshot.track, snapshot.instrumentGeneration,
              Kind::drums, {}, {}}).wasOk());
        CHECK(bool(host.action("undo")["ok"]) && bool(host.action("redo")["ok"]));
#if KEYS_BUILD_KEYSUI
        exercisePlayback();
#endif
        CHECK(expected.replaceWithText(juce::JSON::toString(persistenceProjection(owner), true)));
    }
    else
    {
        CHECK(owner.openFrom(file).wasOk());
        const auto verifyInitial = [&]
        {
            const auto snapshot = owner.workspaceSnapshot();
            CHECK(snapshot.track == TrackId{1} && snapshot.clip && snapshot.clip->target.instance == InstanceId{2});
            CHECK(std::get<MidiSource>(*snapshot.clip->revision->data).notes.size() == 2);
#if KEYS_BUILD_KEYSUI
            keys::ui::PianoRollView roll;
            roll.resize(1000, 600);
            CHECK(roll.bind(snapshot) && roll.notes().size() == 2);
#endif
        };
        verifyInitial();
        host.complete(false); // AU fails to prepare. VST3 is missing from discovery.
        waitFor([&] { return static_cast<int>(owner.state()["pendingInstruments"]) == 0; });
        verifyInitial();
        CHECK(juce::JSON::toString(persistenceProjection(owner), true) == expected.loadFileAsString());
        CHECK(owner.execute(SelectMidiTrackClip{owner.workspaceVersion().epoch, TrackId{2}, {}}).wasOk());
        CHECK(owner.state()["hostedInstrument"]["status"].toString() == "failed");
        CHECK(owner.execute(SelectMidiTrackClip{owner.workspaceVersion().epoch, TrackId{3}, {}}).wasOk());
        CHECK(owner.state()["hostedInstrument"]["status"].toString() == "missing");
#if KEYS_BUILD_KEYSUI
        exercisePlayback();
#endif
    }
    CHECK(owner.saveTo(file).wasOk());
}

void nativePersistenceAcrossProcesses()
{
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::TemporaryFile projectFile(cwd.getNonexistentChildFile("keys-multitrack-reopen", ".keysproject"));
    juce::TemporaryFile expected(cwd.getNonexistentChildFile("keys-multitrack-expected", ".json"));
    const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    const auto run = [&](const char* mode)
    {
        juce::ChildProcess child;
        CHECK(child.start(juce::StringArray{self, mode, projectFile.getFile().getFullPathName(),
                                                            expected.getFile().getFullPathName()}));
        const auto output = child.readAllProcessOutput();
        if (output.isNotEmpty())
            std::fprintf(stderr, "%s", output.toRawUTF8());
        CHECK(child.waitForProcessToFinish(4000) && child.getExitCode() == 0);
    };
    run("--write-persistence-fixture");
    const auto initial = projectFile.getFile().loadFileAsString();
    CHECK(initial.isNotEmpty());
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        run("--reopen-persistence-fixture");
        CHECK(projectFile.getFile().loadFileAsString() == initial);
    }
}

#if KEYS_BUILD_KEYSUI
void arrangementViewport()
{
    Host host;
    auto doc = project(host.vst, host.au);
    doc.clips.contents.push_back({ContentId{2}, "Empty", RevisionId{1},
        {std::make_shared<const ClipRevision>(RevisionId{1}, 7680, MidiSource{})}});
    doc.clips.instances.push_back({InstanceId{2}, ContentId{2}, 480, 5760, false});
    doc.arrangement.push_back({PlacementId{2}, TrackId{1}, InstanceId{2}, 120});
    doc.arrangement.push_back({PlacementId{3}, TrackId{1}, InstanceId{1}, 120}); // exact shared instance and overlap
    doc.arrangement.push_back({PlacementId{4}, TrackId{3}, InstanceId{1}, UINT32_MAX - 24});
    for (std::uint32_t i = 5; i < 305; ++i)
        doc.arrangement.push_back({PlacementId{i}, TrackId{2}, InstanceId{1}, (i - 5) * 67});
    doc.assets.push_back({AssetId{1}, "unavailable.wav", 960, 48000, 1});
    doc.clips.contents.push_back({ContentId{3}, "Audio", RevisionId{1},
        {std::make_shared<const ClipRevision>(RevisionId{1}, 960, AudioSource{AssetId{1}})}});
    doc.clips.instances.push_back({InstanceId{3}, ContentId{3}, 0, 960, false});
    Track audio;
    audio.id = TrackId{5};
    audio.name = "Audio lane";
    audio.kind = TrackKind::audio;
    audio.output = doc.master;
    doc.tracks.push_back(audio);
    doc.arrangement.push_back({PlacementId{305}, audio.id, InstanceId{3}, 41000, Timebase::samples});
    std::swap(doc.tracks[0], doc.tracks[1]); // Stable track order differs from ID order.
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("arrangement-viewport", ".keysproject");
    juce::TemporaryFile disposable(file);
    CHECK(saveProject(file, doc).wasOk());
    CHECK(host.composition.openFrom(file).wasOk());
    const auto before = juce::JSON::toString(host.composition.state(), true);
    const auto version = host.composition.arrangementVersion();
    auto snapshot = host.composition.arrangementSnapshot();
    CHECK(snapshot.version == version && snapshot.lanes.size() == 5 && snapshot.contents.size() == 2);
    CHECK(snapshot.lanes[0].id == TrackId{2} && snapshot.lanes[1].id == TrackId{1});
    CHECK(snapshot.lanes[3].placements.empty() && snapshot.lanes[4].unavailable == 1);
    CHECK(snapshot.lanes[1].placements[0].linked && snapshot.lanes[1].placements[2].linked);
    CHECK(snapshot.lanes[1].placements[0].content == snapshot.lanes[1].placements[2].content);
    CHECK(snapshot.lanes[1].placements[1].offset == 480 && snapshot.lanes[1].placements[1].length == 5760);
    CHECK(snapshot.contents[snapshot.lanes[1].placements[1].content].empty);
    CHECK(snapshot.lanes[2].placements[0].end() == std::uint64_t{UINT32_MAX} + 936);
    keys::ui::ArrangementView view;
    view.resize(850, 12000);
    view.bind(std::move(snapshot));
    const auto checkCull = [&]
    {
        for (const auto& lane : view.visibleLanes())
        {
            std::vector<PlacementId> expected, actual;
            for (const auto& clip : view.lanes()[lane.lane].placements)
                if (view.toX(clip.start) < view.width() && view.toX(clip.end()) > view.headerWidth)
                    expected.push_back(clip.id);
            for (const auto& item : view.visibleClips())
                if (item.lane == lane.lane)
                    actual.push_back(view.lanes()[item.lane].placements[item.clip].id);
            CHECK(expected == actual);
        }
    };
    checkCull();
    for (int i = 0; i < 50; ++i)
    {
        const auto target = 450.0;
        const auto tick = view.toTick(target);
        view.zoom(target, i % 2 == 0 ? 1.3 : 1 / 1.3);
        CHECK(std::abs(double(view.toTick(target)) - double(tick)) <= 1);
        view.scroll(17, 0);
        checkCull();
    }
    const auto oldVersion = view.version();
    view.scroll(-100000, 0);
    std::vector<double> overlappingRows;
    for (const auto& clip : view.visibleClips())
        if (clip.lane == 1)
            overlappingRows.push_back(clip.bounds.top);
    CHECK(overlappingRows.size() == 3);
    CHECK(overlappingRows[0] < overlappingRows[1] && overlappingRows[1] < overlappingRows[2]);
    CHECK(view.click({view.toX(160), overlappingRows[2] + 4}));
    CHECK(view.selection() && view.selection()->id == PlacementId{3});
    view.resize(800, 80);
    CHECK(view.adjacent(1) && view.selection()->id == PlacementId{4});
    CHECK(view.toX(view.selection()->start) >= view.headerWidth);
    CHECK(view.visibleLanes().size() < view.lanes().size());
    CHECK(view.version() == oldVersion && host.composition.arrangementVersion() == version);
    CHECK(juce::JSON::toString(host.composition.state(), true) == before);
    CHECK(host.composition.openFrom(file).wasOk());
    view.bind(host.composition.arrangementSnapshot());
    CHECK(view.selection() && view.selection()->id == host.composition.workspaceSnapshot().placement
          && view.cursor() == view.selection()->start);
}
void arrangementPianoRollBinding()
{
    using namespace application;
    Host host;
    auto doc = project(host.vst, host.au);
    for (auto& track : doc.tracks)
    {
        track.instrument = keys::project::Instrument::bass;
        track.instrumentSlot.reset();
    }
    doc.arrangement.push_back({PlacementId{2}, TrackId{1}, InstanceId{1}, 3840});
    doc.arrangement.push_back({PlacementId{3}, TrackId{2}, InstanceId{1}, 7680});
    juce::TemporaryFile file(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("arrangement-roll-binding", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    auto& owner = host.composition;
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto epoch = owner.workspaceVersion().epoch;
    CHECK(owner.workspaceSnapshot().placement == PlacementId{1});
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{2}).wasOk());
    const auto legacySelect = object({{"version", 1}, {"epoch", owner.state()["epoch"]},
        {"action", "select"}, {"track", 1}, {"clip", 1}});
    CHECK(bool(owner.request(legacySelect)["ok"]) && owner.workspaceSnapshot().placement == PlacementId{2});
    CHECK(owner.state()["placement"] == juce::var(static_cast<juce::int64>(2)));

    keys::ui::PianoRollView roll;
    roll.resize(900, 600);
    CHECK(roll.bind(owner.workspaceSnapshot()));
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{3}).wasOk());
    CHECK(roll.bind(owner.workspaceSnapshot()) && owner.workspaceSnapshot().track == TrackId{2});
    CHECK(bool(host.action("play")["ok"]));
    CHECK(owner.workspacePlayback().playing);
    CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{3}), 0,
        EditArrangementClip::Move{TrackId{2}, 8000}}).wasOk());
    CHECK(owner.workspacePlayback().playing && !roll.bind(owner.workspaceSnapshot()));
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{1}).wasOk());
    CHECK(!owner.workspacePlayback().playing && roll.bind(owner.workspaceSnapshot()));
    const auto stale = owner.workspaceSnapshot().clip->target;
    CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{1}), 0,
        EditArrangementClip::Trim{false, 700}}).wasOk());
    auto trimmed = owner.workspaceSnapshot();
    CHECK(trimmed.placement == PlacementId{1} && trimmed.playLength == 700
          && trimmed.clip->target.instance != stale.instance);
    CHECK(roll.bind(trimmed));
    CHECK(owner.execute(EditMidiNotes{epoch, stale, InsertNote{600, 60, 1, 70, 90}}).status != MidiEditStatus::applied);

    const auto edited = owner.execute(AdjustSelectedMidiNotes{epoch, trimmed.clip->target, {1}, NoteAdjustment{0, 0, 0, 69}});
    CHECK(edited.status == MidiEditStatus::applied);
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{2}).wasOk());
    CHECK(std::get<MidiSource>(*owner.workspaceSnapshot().clip->revision->data).notes[0].velocity == 69);
    CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{2}), 0,
        EditArrangementClip::Duplicate{true}}).wasOk());
    const auto independent = owner.workspaceSnapshot();
    CHECK(independent.placement == PlacementId{4});
    CHECK(owner.execute(AdjustSelectedMidiNotes{epoch, independent.clip->target, {1}, NoteAdjustment{0, 0, 0, 90}}).status
          == MidiEditStatus::applied);
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{2}).wasOk());
    CHECK(std::get<MidiSource>(*owner.workspaceSnapshot().clip->revision->data).notes[0].velocity == 69);
    CHECK(bool(host.action("undo")["ok"])); // Undo independent note edit from linked view.
    CHECK(bool(host.action("redo")["ok"]));
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{4}).wasOk());
    CHECK(std::get<MidiSource>(*owner.workspaceSnapshot().clip->revision->data).notes[0].velocity == 90);
    CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{4}), 0,
        EditArrangementClip::Remove{}}).wasOk());
    CHECK(owner.workspaceSnapshot().placement == PlacementId{2});
    CHECK(bool(host.action("undo")["ok"]) && owner.workspaceSnapshot().placement == PlacementId{4});
    CHECK(owner.saveTo(file.getFile()).wasOk());
    CHECK(owner.openFrom(file.getFile()).wasOk());
    CHECK(owner.workspaceSnapshot().placement == PlacementId{1});
    CHECK(owner.selectArrangementPlacement(owner.workspaceVersion().epoch, PlacementId{4}).wasOk());
    CHECK(owner.workspaceSnapshot().clip->target.content == independent.clip->target.content);
}

void workspaceTrackEffects()
{
    using namespace keys::application;
    Host host;
    auto vst = host.vst;
    auto au = host.au;
    vst.isInstrument = au.isInstrument = false;
    host.composition.setEffectLookup([&](const auto& format, const auto& id)
    {
        const auto& description = format == "AU" ? au : vst;
        return stableIdentifier(description) == id ? description.createXml()->toString() : juce::String{};
    });
    auto& owner = host.composition;
    const auto start = owner.workspaceVersion().epoch;
    CHECK(owner.execute(CreateMidiTrack{start, keys::project::Instrument::bass, "Effects"}).wasOk());
    const auto track = owner.workspaceSnapshot().track;
    CHECK(owner.execute(CreateMidiClip{start, track, 1, "Music"}).wasOk());
    const auto target = owner.workspaceSnapshot().clip->target;
    CHECK(owner.execute(EditMidiNotes{start, target, InsertNote{0, 960, 1, 48, 90}}).status == MidiEditStatus::applied);

    const auto send = [&](const char* action, unsigned slot = 0, bool isAU = false, int direction = 0, bool bypass = false)
    {
        return owner.request(object({{"version", 1}, {"action", action}, {"track", static_cast<juce::int64>(track)},
            {"epoch", owner.state()["epoch"]}, {"slot", static_cast<int>(slot)}, {"direction", direction},
            {"bypass", bypass}, {"format", isAU ? "AU" : "VST3"}, {"identifier", stableIdentifier(isAU ? au : vst)}}));
    };
    const auto rows = [&] { return send("effectState")["effects"]; };
    CHECK(bool(send("addEffect")["ok"]) && bool(send("effectState")["effectPending"]));
    auto* first = host.complete();
    first->state = bytes('a');
    const auto firstID = static_cast<unsigned>(int((*rows().getArray())[0]["id"]));
    CHECK(firstID && rows().size() == 1);

    CHECK(owner.execute(PlayArrangement{start, 0, 120, {}}).wasOk());
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    CHECK(first->blocks == 1 && owner.arrangementPlayback().playing);
    CHECK(bool(send("addEffect", 0, true)["ok"]));
    host.complete(false);
    CHECK(rows().size() == 1 && owner.arrangementPlayback().playing);
    CHECK(bool(send("addEffect", 0, true)["ok"]));
    host.complete()->state = bytes('b');
    CHECK(rows().size() == 2 && !owner.arrangementPlayback().playing);
    const auto secondID = static_cast<unsigned>(int((*rows().getArray())[1]["id"]));
    CHECK(secondID != firstID);
    CHECK(bool(send("moveEffect", secondID, false, -1)["ok"]));
    CHECK(unsigned(int((*rows().getArray())[0]["id"])) == secondID);
    CHECK(bool(host.action("undo")["ok"]) && unsigned(int((*rows().getArray())[0]["id"])) == firstID);
    CHECK(bool(host.action("redo")["ok"]) && unsigned(int((*rows().getArray())[0]["id"])) == secondID);
    CHECK(bool(send("bypassEffect", firstID, false, 0, true)["ok"]));
    CHECK(bool(send("play")["ok"]));
    host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    CHECK(first->blocks == 1 && owner.workspacePlayback().playing);
    owner.stop();
    CHECK(bool(send("effectEditor", secondID)["ok"]) && host.stats.editors == 1);
    CHECK(bool(send("removeEffect", secondID)["ok"]) && host.stats.editors == 0 && host.stats.active == 1);
    CHECK(bool(host.action("undo")["ok"]));
    CHECK(host.complete()->state == bytes('b') && rows().size() == 2);
    CHECK(bool(host.action("redo")["ok"]) && rows().size() == 1);
    CHECK(bool(send("bypassEffect", firstID)["ok"]));

    juce::TemporaryFile stored(".keysproject");
    CHECK(owner.saveTo(stored.getFile()).wasOk());
    CHECK(owner.openFrom(stored.getFile()).wasOk());
    CHECK(host.complete()->state == bytes('a') && rows().size() == 1);
    CHECK(owner.workspaceSnapshot().clip->target.content == target.content);
    CHECK(bool(send("addEffect")["ok"]));
    CHECK(bool(host.action("new", 0, {}, true)["ok"]));
    host.complete();
    CHECK(rows().size() == 0 && host.stats.active == 0 && owner.workspaceSnapshot().tracks.empty());
}

void workspaceProjectWorkflow()
{
    using namespace keys::application;
    Host host;
    auto& owner = host.composition;
    const auto start = owner.workspaceVersion().epoch;
    CHECK(owner.execute(CreateMidiTrack{start, keys::project::Instrument::bass, "Original"}).wasOk());
    CHECK(owner.execute(CreateMidiClip{start, owner.workspaceSnapshot().track, 1, "Music"}).wasOk());
    const auto target = owner.workspaceSnapshot().clip->target;
    CHECK(owner.execute(EditMidiNotes{start, target, InsertNote{120, 240, 1, 64, 90}}).status == MidiEditStatus::applied);
    const auto edited = owner.workspaceSnapshot().clip->target.revision;
    CHECK(owner.requestProjectChange(ProjectEpoch{}, Composition::ProjectChange::create).failed());
    CHECK(owner.workspaceSnapshot().dirty && owner.workspaceSnapshot().clip->target.revision == edited);

    juce::TemporaryFile stored(".keysproject"), copy(".keysproject");
    CHECK(owner.saveTo(stored.getFile()).wasOk());
    CHECK(owner.saveTo(stored.getFile().getChildFile("no-directory.keysproject")).failed());
    CHECK(!owner.openFrom(copy.getFile()).wasOk());
    CHECK(owner.workspaceVersion().epoch == start && owner.workspaceSnapshot().tracks.size() == 1);
    CHECK(owner.saveTo(copy.getFile()).wasOk());
    CHECK(copy.getFile().loadFileAsString() == stored.getFile().loadFileAsString());
    CHECK(owner.requestProjectChange(start, Composition::ProjectChange::create).wasOk());
    CHECK(owner.workspaceVersion().epoch != start && owner.workspaceSnapshot().tracks.empty());
    CHECK(owner.openFrom(copy.getFile()).wasOk() && !owner.workspaceSnapshot().dirty);
    const auto reopened = owner.workspaceSnapshot();
    CHECK(reopened.clip && reopened.clip->target.content == target.content);
    const auto& notes = std::get<MidiSource>(*reopened.clip->revision->data).notes;
    CHECK(notes.size() == 1 && notes.front().id == 1 && notes.front().tick == 120
          && notes.front().length == 240 && notes.front().pitch == 64 && notes.front().velocity == 90);
}

void arrangementDesktopOwnership()
{
    using namespace application;
    Host host;
    auto doc = project(host.vst, host.au);
    doc.tracks[0].instrument = keys::project::Instrument::bass;
    doc.tracks[0].instrumentSlot.reset();
    doc.arrangement.push_back({PlacementId{2}, TrackId{2}, InstanceId{1}, 0});
    doc.arrangement.push_back({PlacementId{3}, TrackId{3}, InstanceId{1}, 0});
    doc.arrangement.push_back({PlacementId{4}, TrackId{4}, InstanceId{1}, 0});
    auto& owner = host.composition;
    owner.setPluginLookup([&](const auto& format, const auto& identifier) {
        const auto& plugin = format == "AU" ? host.au : host.vst;
        return stableIdentifier(plugin) == identifier ? plugin.createXml()->toString() : juce::String{};
    });
    juce::TemporaryFile projectFile(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("arrangement-ownership", ".keysproject"));
    CHECK(saveProject(projectFile.getFile(), doc).wasOk());
    CHECK(owner.openFrom(projectFile.getFile()).wasOk());
    auto* vst = host.complete();
    auto* au = host.complete();
    waitFor([&] { return int(owner.state()["pendingInstruments"]) == 0; });
    const auto epoch = owner.workspaceVersion().epoch;
    const auto play = PlayArrangement{epoch, 0, 120, std::pair{0u, 480u}};
    std::array<float, 1024> left {}, right {};
    float* outputs[]{left.data(), right.data()};
    auto render = [&](int frames = 512) {
        host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frames, {});
    };

    CHECK(owner.execute(PlayArrangement{epoch, 0, 239, std::pair{0u, 1u}}).failed());
    CHECK(!vst->getPlayHead() && !au->getPlayHead());
    CHECK(owner.execute(play).wasOk());
    CHECK(vst->getPlayHead() && au->getPlayHead());
    CHECK(owner.arrangementPlayback().status.contains("1 silent tracks"));
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{2}).wasOk());
    CHECK(owner.arrangementPlayback().playing && !owner.workspacePlayback().playing);
    render();
    CHECK(std::ranges::any_of(left, [](float sample) { return sample != 0; }));
    CHECK(owner.arrangementPlayback().tick > 0 && owner.arrangementPlayback().tick < 480);
    CHECK(owner.seekArrangement(epoch, 960).failed() && owner.arrangementPlayback().playing);
    CHECK(owner.seekArrangement(epoch, 120).wasOk());
    render();
    CHECK(owner.arrangementPlayback().tick >= 120 && owner.arrangementPlayback().tick < 480);
    host.live.command(LiveControls::startStop);
    render();
    CHECK(!owner.arrangementPlayback().playing && host.live.isPlaying());
    owner.tick();
    CHECK(owner.arrangementPlayback().status.contains("interrupted"));
    CHECK(!vst->getPlayHead() && !au->getPlayHead());
    CHECK(owner.execute(play).failed());
    host.live.stop();

    CHECK(owner.execute(play).wasOk());
    render();
    host.render.audioDeviceAboutToStart(&host.device); // Same rate and buffer, new epoch.
    owner.tick();
    CHECK(!owner.arrangementPlayback().playing && !vst->getPlayHead() && !au->getPlayHead());
    CHECK(owner.execute(play).wasOk());
    render(1024); // Unexpected block; decline it at the existing device boundary.
    owner.tick();
    CHECK(!owner.arrangementPlayback().playing && owner.arrangementPlayback().status.contains("fault"));
    CHECK(std::ranges::all_of(left, [](float sample) { return sample == 0; }));

    CHECK(owner.execute(PlayArrangement{epoch, 0, 240, {}}).wasOk());
    for (int i = 0; i < 30 && owner.arrangementPlayback().playing; ++i)
        render();
    owner.tick();
    CHECK(!owner.arrangementPlayback().playing && owner.arrangementPlayback().status == "End of Arrangement");
    CHECK(!vst->getPlayHead() && !au->getPlayHead());
    CHECK(owner.execute(play).wasOk());
    // The device restart queued new hosted generations. The existing
    // built-in route can still preview without waiting for those requests.
    CHECK(owner.selectArrangementPlacement(epoch, PlacementId{1}).wasOk());
    CHECK(bool(host.action("play")["ok"])); // Preview replaces the Arrangement borrower.
    CHECK(!owner.arrangementPlayback().playing && owner.workspacePlayback().playing);
    CHECK(owner.execute(play).wasOk() && !owner.workspacePlayback().playing);
    CHECK(owner.execute(EditArrangementClip{epoch, *owner.arrangementTarget(PlacementId{1}), 0,
        EditArrangementClip::Move{TrackId{1}, 1200}}).wasOk());
    CHECK(!owner.arrangementPlayback().playing && !vst->getPlayHead() && !au->getPlayHead());
}

void benchmarkArrangementPreparation()
{
    using namespace application;
    Host host;
    auto doc = project(host.vst, host.au);
    doc.tracks.clear();
    doc.arrangement.clear();
    doc.clips = {};
    MidiSource midi;
    for (std::uint32_t i = 0; i < 256; ++i)
        midi.notes.push_back({i + 1, i * 12, 8, 1, 36 + static_cast<int>(i % 36), 90});
    doc.clips.contents.push_back({ContentId{1}, "Warm benchmark", RevisionId{1},
        {std::make_shared<const ClipRevision>(RevisionId{1}, 3840, std::move(midi))}});
    doc.clips.instances.push_back({InstanceId{1}, ContentId{1}, 0, 3840, true});
    for (std::uint32_t i = 1; i <= 16; ++i)
    {
        Track track;
        track.id = TrackId{i};
        track.name = juce::String(i);
        track.output = doc.master;
        track.instrument = keys::project::Instrument::bass;
        if (i > 8)
        {
            const bool au = i % 2 != 0;
            const auto& description = au ? host.au : host.vst;
            track.instrument = keys::project::Instrument::plugin;
            track.instrumentSlot = PluginSlot{PluginId{i}, au ? "AU" : "VST3", stableIdentifier(description),
                "1", {}, false, description.name};
        }
        doc.tracks.push_back(std::move(track));
        doc.arrangement.push_back({PlacementId{i}, TrackId{i}, InstanceId{1}, 0});
    }
    host.composition.setPluginLookup([&](const auto& format, const auto& identifier) {
        const auto& plugin = format == "AU" ? host.au : host.vst;
        return stableIdentifier(plugin) == identifier ? plugin.createXml()->toString() : juce::String{};
    });
    juce::TemporaryFile fixture(juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("arrangement-prepare-perf", ".keysproject"));
    CHECK(saveProject(fixture.getFile(), doc).wasOk());
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    CHECK(owner.openFrom(fixture.getFile()).wasOk());
    for (int i = 0; i < 8; ++i)
        host.complete();
    waitFor([&] { return int(owner.state()["pendingInstruments"]) == 0; });
    const auto launch = PlayArrangement{owner.workspaceVersion().epoch, 0, 120, {}};
    std::array<float, 512> left {}, right {};
    float* outputs[]{left.data(),right.data()};
    std::puts("prepare_ms,attach_ms,first_simulated_block_ms");
    for (int sample = 0; sample < 36; ++sample)
    {
        ArrangementStartTimings timing;
        CHECK(owner.execute(launch, &timing).wasOk());
        const auto start = Clock::now();
        host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
        CHECK(owner.arrangementPlayback().tick > 0);
        if (sample >= 4)
            std::printf("%.4f,%.4f,%.4f\n", timing.preparationMs, timing.attachmentMs, milliseconds(start));
        owner.stopArrangement();
    }
}

void benchmarkArrangementProjection(const juce::File& file)
{
    Host host;
    host.composition.setBridgeStatePublishing(false);
    const auto open = Clock::now();
    CHECK(host.composition.openFrom(file).wasOk());
    std::printf("open_ms=%.4f\n", milliseconds(open));
    std::puts("projection_ms,index_and_cull_ms,visible");
    for (int iteration = 0; iteration < 36; ++iteration)
    {
        keys::ui::ArrangementView view;
        view.resize(1280, 695);
        const auto begin = Clock::now();
        auto snapshot = host.composition.arrangementSnapshot();
        const auto projectMs = milliseconds(begin);
        const auto index = Clock::now();
        view.bind(std::move(snapshot));
        const auto indexMs = milliseconds(index);
        if (iteration >= 4)
            std::printf("%.4f,%.4f,%zu\n", projectMs, indexMs, view.visibleClips().size());
    }
}
#endif

#if KEYS_BUILD_KEYSUI
void benchmarkTrackEdits(const juce::File& file)
{
    using namespace keys::application;
    Host host;
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    CHECK(owner.openFrom(file).wasOk());
    const auto initial = owner.workspaceSnapshot();
    CHECK(initial.tracks.size() == 1 && initial.clip);
    const auto epoch = initial.version.epoch;
    for (int i = 1; i < 32; ++i)
        CHECK(owner.execute(CreateMidiTrack{epoch, keys::project::Instrument::bass, {}, {}, {}}).wasOk());
    const auto track = initial.track;
    const auto peer = owner.workspaceSnapshot().tracks[1].id;
    CHECK(owner.execute(SelectMidiTrackClip{epoch, track, initial.clip->target.instance}).wasOk());
    keys::ui::PianoRollView roll;
    roll.resize(1012, 650);
    CHECK(roll.bind(owner.workspaceSnapshot()));
    const auto us = [](auto a, auto b) { return std::chrono::duration<double, std::micro>(b - a).count(); };
    std::puts("operation,sample,owner_us,snapshot_us,roll_bind_us");
    for (int i = -4; i < 32; ++i)
    {
        const auto run = [&](const char* label, auto operation, bool rebind)
        {
            const auto start = Clock::now();
            operation();
            const auto returned = Clock::now();
            const auto snapshot = owner.workspaceSnapshot();
            const auto projected = Clock::now();
            CHECK(roll.bind(snapshot) == rebind);
            const auto bound = Clock::now();
            if (i >= 0)
                std::printf("%s,%d,%.3f,%.3f,%.3f\n", label, i, us(start, returned),
                    us(returned, projected), us(projected, bound));
        };
        const auto apply = [&](auto operation)
        {
            CHECK(owner.execute(EditMidiTrack{owner.workspaceVersion(), track, std::move(operation)}).wasOk());
        };
        const auto undo = [&] {
            CHECK(bool(owner.request(object({{"version", 1}, {"action", "undo"},
                {"epoch", static_cast<juce::int64>(epoch)}}), false)["ok"]));
        };
        run("rename", [&] { apply(EditMidiTrack::Rename{i % 2 ? "Track A" : "Track B"}); }, false);
        run("move", [&] { apply(EditMidiTrack::Move{peer}); }, false);
        run("delete", [&] { apply(EditMidiTrack::Delete{}); }, true);
        run("undo-delete", undo, true);
    }
}

void benchmarkTrackSwitch(const juce::File& file)
{
    using namespace keys::application;
    const auto us = [](auto a, auto b) { return std::chrono::duration<double, std::micro>(b - a).count(); };
    Host host;
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    CHECK(owner.openFrom(file).wasOk());
    const auto initial = owner.workspaceSnapshot();
    CHECK(initial.tracks.size() == 1 && initial.clip);
    const auto epoch = initial.version.epoch;
    std::puts("tracks,notes,action,sample,owner_us,snapshot_us,roll_bind_us");
    for (const auto count : {1, 32})
    {
        if (count == 32)
            for (int i = 1; i < count; ++i)
                CHECK(owner.execute(CreateMidiTrack{epoch, keys::project::Instrument::bass, {}, {}, {}}).wasOk());
        const auto otherTrack = owner.workspaceSnapshot().tracks.back().id;
        keys::ui::PianoRollView roll;
        roll.resize(1012, 650);
        for (int i = -4; i < 32; ++i)
            for (const auto& command : {SelectMidiTrackClip{epoch, otherTrack, {}},
                                       SelectMidiTrackClip{epoch, initial.track, initial.clip->target.instance}})
            {
                const auto begin = Clock::now();
                CHECK(owner.execute(command).wasOk());
                const auto executed = Clock::now();
                const auto snapshot = owner.workspaceSnapshot();
                const auto projected = Clock::now();
                roll.bind(snapshot);
                const auto bound = Clock::now();
                if (i >= 0)
                    std::printf("%d,%zu,%s,%d,%.3f,%.3f,%.3f\n", count,
                        std::get<MidiSource>(*initial.clip->revision->data).notes.size(),
                        snapshot.clip ? "clip" : "track", i, us(begin, executed), us(executed, projected), us(projected, bound));
            }
    }
}
#endif

void workspaceAdjustContract()
{
    using namespace keys::application;
    Host host;
    auto doc = project(host.vst, host.au);
    doc.tracks.resize(1);
    doc.tracks.front().instrumentSlot.reset();
    doc.tracks.front().instrument = keys::project::Instrument::bass;
    doc.pluginStates.clear();
    const MidiSource notes{{{7, 120, 48, 1, 48, 100}, {9, 720, 80, 1, 60, 90}}, {}};
    doc.clips.contents.front().revisions = {std::make_shared<const ClipRevision>(RevisionId{1}, 960, notes)};
    doc.clips.contents.push_back({ContentId{2}, "Independent", RevisionId{1},
        {std::make_shared<const ClipRevision>(RevisionId{1}, 960, notes)}});
    doc.clips.instances.push_back({InstanceId{2}, ContentId{1}, 80, 880, true});
    doc.clips.instances.push_back({InstanceId{3}, ContentId{2}, 0, 960, true});
    doc.arrangement.push_back({PlacementId{2}, TrackId{1}, InstanceId{2}, 960});
    doc.arrangement.push_back({PlacementId{3}, TrackId{1}, InstanceId{3}, 1920});
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-adjust", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    auto& owner = host.composition;
    CHECK(owner.openFrom(file.getFile()).wasOk());
    const auto before = owner.workspaceSnapshot();
    auto typed = AdjustSelectedMidiNotes{before.version.epoch, before.clip->target, {7, 9}, NoteAdjustment{24, 24, 2, {}}};
    const auto send = [&](const char* action)
    {
        return owner.request(object({{"version", 1}, {"action", action},
            {"epoch", static_cast<juce::int64>(owner.workspaceVersion().epoch)}}));
    };
    const auto wire = [&](const MidiWorkspaceSnapshot& snapshot, juce::var pitch)
    {
        const auto target = snapshot.clip->target;
        return owner.request(object({{"version", 1}, {"action", "adjust"},
            {"epoch", static_cast<juce::int64>(snapshot.version.epoch)},
            {"target", object({{"id", static_cast<int>(target.instance)}, {"content", static_cast<int>(target.content)},
                {"revision", static_cast<int>(target.revision)}})},
            {"ids", juce::Array<juce::var>{7, 9}}, {"start", 24}, {"end", 24}, {"pitch", pitch}}));
    };
    auto invalid = typed;
    invalid.ids.push_back(99);
    CHECK(owner.execute(invalid).status == MidiEditStatus::invalidEdit);
    CHECK(!bool(wire(before, "2")["ok"]) && owner.workspaceVersion() == before.version);
    CHECK(bool(send("play")["ok"]));
    CHECK(owner.execute(typed).status == MidiEditStatus::applied);
    CHECK(owner.execute(typed).status == MidiEditStatus::staleRevision);
    const auto projected = owner.state()["clip"]["notes"];
    CHECK(int((*projected.getArray())[0][1]) == 144 && int((*projected.getArray())[0][2]) == 48);
    CHECK(bool(send("undo")["ok"]) && !owner.workspaceSnapshot().canUndo && owner.workspaceSnapshot().canRedo);
    auto noChange = typed;
    noChange.target = owner.workspaceSnapshot().clip->target;
    noChange.adjustment = NoteAdjustment{};
    CHECK(owner.execute(noChange).status == MidiEditStatus::noChange && owner.workspaceSnapshot().canRedo);
    CHECK(bool(send("redo")["ok"]) && owner.state()["clip"]["notes"] == projected);
    CHECK(bool(send("undo")["ok"]) && bool(wire(owner.workspaceSnapshot(), 2)["ok"]));
    CHECK(owner.state()["clip"]["notes"] == projected);
    {
        auto& look = juce::LookAndFeel::getDefaultLookAndFeel();
        const bool nativeAlerts = look.isUsingNativeAlertWindows();
        look.setUsingNativeAlertWindows(false);
        juce::Component parent;
        bool answered = false;
        owner.requestQuit(parent, [&](bool quit) { CHECK(!quit); answered = true; });
        const auto queued = owner.workspaceSnapshot();
        auto busy = typed;
        busy.target = queued.clip->target;
        CHECK(queued.busy && owner.execute(busy).status == MidiEditStatus::busy);
        CHECK(!bool(wire(queued, 2)["ok"]) && owner.state()["clip"]["notes"] == projected);
        auto* modals = juce::ModalComponentManager::getInstance();
        waitFor([&] { return modals->getNumModalComponents() > 0; });
        CHECK(modals->cancelAllModalComponents());
        waitFor([&] { return answered; });
        look.setUsingNativeAlertWindows(nativeAlerts);
    }
    std::array<float, 512> left{}, right{};
    float* output[]{left.data(), right.data()};
    for (int i = 0; i < 61; ++i)
        host.render.audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 512, {});
    CHECK(owner.workspacePlayback().playing && owner.workspacePlayback().tick > 0);
    CHECK(bool(send("stop")["ok"]) && !owner.workspacePlayback().playing);
    CHECK(owner.saveTo(file.getFile()).wasOk());
    const auto loaded = loadProject(file.getFile());
    CHECK(loaded.document && loaded.document->clips.find(InstanceId{2})->content == ContentId{1});
    CHECK(std::get<MidiSource>(*loaded.document->clips.current(ContentId{1})->data).notes[0].tick == 144);
    CHECK(std::get<MidiSource>(*loaded.document->clips.current(ContentId{2})->data).notes[0].tick == 120);
    CHECK(owner.openFrom(file.getFile()).wasOk() && owner.state()["clip"]["notes"] == projected);
    CHECK(owner.execute(typed).status == MidiEditStatus::staleProject);
}

void workspaceNoteLifecycle()
{
    using namespace keys::application;
    Host host;
    auto seed = project(host.vst, host.au);
    seed.tracks.resize(1);
    seed.tracks.front().instrumentSlot.reset();
    seed.tracks.front().instrument = keys::project::Instrument::bass;
    seed.pluginStates.clear();
    const MidiSource notes{{{7, 120, 90, 3, 50, 87}, {9, 401, 140, 5, 60, 92}, {11, 1770, 145, 1, 73, 64}}, {}};
    seed.clips.contents.front().revisions = {std::make_shared<const ClipRevision>(RevisionId{1}, 1920, notes)};
    seed.clips.instances.front().length = 1920;
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-note-lifecycle", ".keysproject"));
    CHECK(saveProject(file.getFile(), seed).wasOk());
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    CHECK(owner.openFrom(file.getFile()).wasOk());

    const auto send = [&](const char* action, juce::NamedValueSet extra = {}, bool includeState = true)
    {
        const auto now = owner.workspaceSnapshot();
        const auto target = now.clip->target;
        auto command = object({{"version", 1}, {"action", action}, {"epoch", static_cast<juce::int64>(now.version.epoch)},
            {"target", object({{"id", static_cast<int>(target.instance)}, {"content", static_cast<int>(target.content)},
                               {"revision", static_cast<int>(target.revision)}})}});
        for (const auto& field : extra)
            command.getDynamicObject()->setProperty(field.name, field.value);
        return owner.request(command, includeState);
    };
    const auto execute = [&](auto operation)
    {
        const auto now = owner.workspaceSnapshot();
        return owner.execute(EditMidiNotes{now.version.epoch, now.clip->target, std::move(operation)});
    };
    const auto stateNotes = [&] { return owner.state()["clip"]["notes"]; };
    const auto initial = stateNotes();
    const auto first = owner.workspaceSnapshot();
    const auto stale = EditMidiNotes{first.version.epoch, first.clip->target, DeleteNotes{{7}}};

    for (const auto note : {InsertNote{1920, 1, 1, 60, 100}, InsertNote{1919, 2, 1, 60, 100},
                            InsertNote{0, 0, 1, 60, 100}, InsertNote{0, 1, 1, -1, 100},
                            InsertNote{0, 1, 1, 128, 100}, InsertNote{0, 1, 1, 60, 0}})
        CHECK(execute(note).status == MidiEditStatus::invalidEdit);
    CHECK(execute(DeleteNotes{{7, 999}}).status == MidiEditStatus::invalidEdit);
    CHECK(execute(DuplicateMidiNotes{{7, 11}, 1}).status == MidiEditStatus::invalidEdit); // Whole copy exceeds the clip.
    CHECK(!bool(send("duplicate", {{"ids", juce::Array<juce::var>{7, 11}}, {"grid", 1}})["ok"]));
    CHECK(!bool(send("insert", {{"tick", "0"}, {"length", 1}, {"pitch", 60}, {"velocity", 100}})["ok"]));
    CHECK(stateNotes() == initial && !owner.workspaceSnapshot().canUndo);

    CHECK(bool(send("copy", {{"ids", juce::Array<juce::var>{7}}})["ok"]) && owner.workspaceSnapshot().hasClipboard);
    const auto duplicated = execute(DuplicateMidiNotes{{9, 7}, 240});
    CHECK(duplicated.status == MidiEditStatus::applied && duplicated.allocatedNotes);
    CHECK(duplicated.allocatedNotes->first == 12 && duplicated.allocatedNotes->last == 13);
    const auto group = stateNotes();
    CHECK(int((*group.getArray())[3][1]) == 720 && int((*group.getArray())[4][1]) == 1001);
    CHECK(int((*group.getArray())[3][2]) == 90 && int((*group.getArray())[3][3]) == 3);
    CHECK(int((*group.getArray())[4][4]) == 60 && int((*group.getArray())[4][5]) == 92);
    CHECK(owner.execute(stale).status == MidiEditStatus::staleRevision);
    CHECK(bool(send("undo")["ok"]) && stateNotes() == initial && !owner.workspaceSnapshot().canUndo);
    CHECK(bool(send("redo")["ok"]) && stateNotes() == group);
    CHECK(bool(send("paste", {{"tick", 30}})["ok"]));
    const auto pasted = stateNotes();
    CHECK(int(pasted.getArray()->getLast()[1]) == 30 && int(pasted.getArray()->getLast()[4]) == 50);
    CHECK(bool(send("undo")["ok"]) && stateNotes() == group);

    CHECK(owner.openFrom(file.getFile()).wasOk());
    CHECK(owner.execute(stale).status == MidiEditStatus::staleProject);
    CHECK(bool(send("duplicate", {{"ids", juce::Array<juce::var>{9, 7}}, {"grid", 240}})["ok"]));
    CHECK(stateNotes() == group); // Native and v1 wire use exactly the same grouping and order.
    CHECK(bool(send("play")["ok"]));
    const auto created = execute(InsertNote{1919, 1, 1, 127, 100});
    CHECK(created.status == MidiEditStatus::applied && created.allocatedNotes && created.allocatedNotes->first == 14);
    const auto single = execute(DuplicateMidiNotes{{7}, 1});
    CHECK(single.allocatedNotes && single.allocatedNotes->first == 15);
    const auto afterSingle = stateNotes();
    CHECK(int(afterSingle.getArray()->getLast()[1]) == 210);
    CHECK(execute(DeleteNotes{{12}}).status == MidiEditStatus::applied && bool(send("undo")["ok"]));
    CHECK(stateNotes() == afterSingle);
    const auto deleted = execute(DeleteNotes{{12, 14, 15}});
    CHECK(deleted.status == MidiEditStatus::applied && !deleted.allocatedNotes && owner.workspacePlayback().playing);
    CHECK(stateNotes().getArray()->size() == 4);
    const auto afterDelete = stateNotes();
    CHECK(bool(send("undo")["ok"]) && stateNotes() == afterSingle);
    CHECK(bool(send("delete", {{"ids", juce::Array<juce::var>{12, 14, 15}}})["ok"]) && stateNotes() == afterDelete);
    CHECK(bool(send("undo")["ok"]) && bool(send("redo")["ok"]) && stateNotes() == afterDelete);
    CHECK(bool(send("stop")["ok"]) && owner.saveTo(file.getFile()).wasOk() && owner.openFrom(file.getFile()).wasOk());
    CHECK(stateNotes() == afterDelete);
    CHECK(bool(send("insert", {{"tick", 0}, {"length", 1}, {"pitch", 0}, {"velocity", 100}})["ok"]));
    const auto finalNotes = stateNotes();
    CHECK(int(finalNotes.getArray()->getLast()[0]) == 16); // An undone or deleted ID is never reused.

#if KEYS_BUILD_KEYSUI
    keys::ui::PianoRollView roll;
    roll.resize(960, 500);
    CHECK(roll.bind(owner.workspaceSnapshot(), AllocatedMidiNoteIds{7, 11}));
    roll.zoom({0, 250}, 3, 1);
    CHECK(roll.selection().contains(11) && std::none_of(roll.notes().begin(), roll.notes().end(),
        [](const auto& note) { return note.id == 11; }));
    const auto& ids = roll.selection().identities();
    CHECK(execute(DeleteNotes{{ids.begin(), ids.end()}}).status == MidiEditStatus::applied);
    CHECK(roll.bind(owner.workspaceSnapshot()) && roll.selection().size() == 0);
    const auto withoutOffscreen = stateNotes();
    CHECK(std::none_of(withoutOffscreen.getArray()->begin(), withoutOffscreen.getArray()->end(),
        [](const auto& note) { return int(note[0]) == 11; }));
    CHECK(bool(send("undo")["ok"]) && stateNotes() == finalNotes);
#endif
    const auto scope = owner.workspaceSnapshot();
    CHECK(execute(CopyMidiNotes{{7, 9}}).status == MidiEditStatus::noChange);
    CHECK(owner.workspaceSnapshot().canUndo == scope.canUndo && owner.workspaceSnapshot().hasClipboard);
    CHECK(execute(CutMidiNotes{{7, 999}}).status == MidiEditStatus::invalidEdit);
    CHECK(execute(PasteMidiNotes{1919}).status == MidiEditStatus::invalidEdit);
    CHECK(stateNotes() == finalNotes); // Failed cut leaves the original clipboard intact.
    CHECK(bool(send("play")["ok"]));
    const auto update = owner.execute(AdjustSelectedMidiNotes{scope.version.epoch, scope.clip->target,
        {7, 9}, NoteAdjustment{0, 0, 0, 127}});
    CHECK(update.status == MidiEditStatus::applied && owner.workspacePlayback().playing);
    const auto updated = stateNotes();
    CHECK(int((*updated.getArray())[0][5]) == 127 && int((*updated.getArray())[1][5]) == 127);
    CHECK(bool(send("undo")["ok"]) && stateNotes() == finalNotes);
    CHECK(bool(send("adjust", {{"ids", juce::Array<juce::var>{7, 9}}, {"start", 0}, {"end", 0},
        {"pitch", 0}, {"velocity", 127}})["ok"]) && stateNotes() == updated);
    CHECK(execute(CutMidiNotes{{7, 9}}).status == MidiEditStatus::applied);
    const auto paste = execute(PasteMidiNotes{600});
    CHECK(paste.status == MidiEditStatus::applied && paste.allocatedNotes
          && paste.allocatedNotes->last == paste.allocatedNotes->first + 1);
    const auto afterClipboard = stateNotes();
    CHECK(int((*afterClipboard.getArray())[afterClipboard.getArray()->size() - 2][1]) == 600
          && int(afterClipboard.getArray()->getLast()[1]) == 881
          && int(afterClipboard.getArray()->getLast()[5]) == 127);
    CHECK(bool(send("stop")["ok"]) && owner.saveTo(file.getFile()).wasOk()
          && owner.openFrom(file.getFile()).wasOk() && stateNotes() == afterClipboard);
}

#if KEYS_BUILD_KEYSUI
void viewportFromRevision()
{
    using namespace keys::application;
    keys::ui::PianoRollView view;
    MidiWorkspaceSnapshot snapshot;
    snapshot.version = {ProjectEpoch{1}, 1};
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{1}},
        std::make_shared<const ClipRevision>(RevisionId{1}, 7680,
            MidiSource{{{11, 80, 200, 1, 60, 100}, {29, 160, 80, 1, 60, 90}}, {}})};
    view.resize(1000, 500);
    CHECK(view.bind(snapshot) && view.notes().size() == 2);
    const auto hit = view.transform().toScreen(180, 60);
    view.click({hit.x, hit.y + 3}, false);
    CHECK(view.selection().size() == 1 && view.selection().contains(29));
    view.marquee({0, hit.y - 1, hit.x + 60, hit.y + 8}, false);
    CHECK(view.selection().size() == 2);
    const keys::viewport::Point anchor{300, 240};
    const auto musical = view.transform().toMusic(anchor);
    view.zoom(anchor, 1.25, 1.15);
    const auto anchored = view.transform().toScreen(musical.x, musical.y);
    CHECK(std::abs(anchored.x - anchor.x) < 0.5 && std::abs(anchored.y - anchor.y) < 0.5);
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{2}},
        std::make_shared<const ClipRevision>(RevisionId{2}, 7680, MidiSource{{{29, 160, 80, 1, 60, 90}}, {}})};
    CHECK(view.bind(snapshot) && view.selection().size() == 1 && view.selection().contains(29));
    snapshot.version.epoch = ProjectEpoch{2};
    CHECK(view.bind(snapshot) && view.selection().size() == 0);
    snapshot.clip.reset();
    CHECK(view.bind(snapshot) && view.notes().empty());
}

void noteDragGestures()
{
    using namespace keys::application;
    using keys::viewport::Point;
    keys::ui::PianoRollView view;
    view.resize(960, 500);
    MidiWorkspaceSnapshot snapshot;
    snapshot.version = {ProjectEpoch{8}, 1};
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{1}},
        std::make_shared<const ClipRevision>(RevisionId{1}, 3840,
            MidiSource{{{11, 240, 240, 1, 60, 100}, {29, 240, 240, 1, 60, 90},
                        {31, 3550, 240, 1, 61, 90}}, {}})};
    CHECK(view.bind(snapshot));
    const auto centre = [&](int tick, int pitch)
    {
        auto at = view.transform().toScreen(tick, pitch);
        at.y += view.transform().pixelsPerLane * 0.5;
        return at;
    };
    const auto body = centre(360, 60);
    CHECK(view.pressNote(body, false, 240));
    CHECK(view.selection().size() == 1 && view.selection().contains(29));
    CHECK(!view.finishNoteDrag({body.x + 1, body.y}) && !view.hasNoteDrag());

    CHECK(view.pressNote(centre(3600, 61), true, 240) && view.selection().size() == 2);
    view.zoom(body, 2, 1); // Note 31 stays selected outside the zoomed visible range.
    CHECK(view.notes().size() == 2);
    const auto zoomedBody = centre(360, 60);
    CHECK(view.pressNote(zoomedBody, false, 240) && view.selection().size() == 2);
    CHECK(view.updateNoteDrag({zoomedBody.x + 130, zoomedBody.y - 11}));
    std::vector<keys::viewport::Rect> draft;
    view.draftNotes(draft);
    CHECK(draft.size() == 1 && view.notes().size() == 2);
    auto move = view.finishNoteDrag({zoomedBody.x + 130, zoomedBody.y - 11});
    CHECK(move && move->ids == std::vector<NoteId>({29, 31}) && move->epoch == ProjectEpoch{8});
    CHECK(move->target.revision == RevisionId{1});
    CHECK(move->adjustment->start == 50 && move->adjustment->end == 50 && move->adjustment->pitch == 1);

    const auto left = centre(241, 60);
    CHECK(view.pressNote(left, false, 1));
    const auto trim = view.finishNoteDrag({left.x + 8.5, left.y - 33});
    CHECK(trim && trim->adjustment->start == 17 && trim->adjustment->end == 0 && trim->adjustment->pitch == 0);
    const auto right = centre(479, 60);
    CHECK(view.pressNote(right, false, 1));
    const auto shorten = view.finishNoteDrag({right.x - 1000, right.y});
    CHECK(shorten && shorten->adjustment->start == 0 && shorten->adjustment->end == -239);
    CHECK(view.pressNote(right, false, 1) && view.cancelNoteDrag() && !view.finishNoteDrag({right.x + 20, right.y}));
    CHECK(view.pressNote(zoomedBody, false, 1));
    snapshot.version.epoch = ProjectEpoch{9};
    CHECK(view.bind(snapshot) && !view.finishNoteDrag({zoomedBody.x + 20, zoomedBody.y}));

    view.zoom(centre(360, 60), 2, 1);
    view.scroll({90, 0}); // Left edge is now clipped, so the visible edge is a body hit.
    const auto clipped = Point{0.5, centre(360, 60).y};
    CHECK(view.pressNote(clipped, false, 1));
    const auto clippedMove = view.finishNoteDrag({clipped.x + 10, clipped.y});
    CHECK(clippedMove && clippedMove->adjustment->start == clippedMove->adjustment->end);
}

void pencilGesturesAndSelection()
{
    using namespace keys::application;
    keys::ui::PianoRollView roll;
    roll.resize(960, 500);
    MidiWorkspaceSnapshot snapshot;
    snapshot.version = {ProjectEpoch{8}, 1};
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{1}},
        std::make_shared<const ClipRevision>(RevisionId{1}, 3840, MidiSource{})};
    CHECK(roll.bind(snapshot));
    const auto point = [&](int tick, int pitch)
    {
        auto p = roll.transform().toScreen(tick, pitch);
        p.y += roll.transform().pixelsPerLane / 2;
        return p;
    };
    const auto anchor = point(182, 72);
    CHECK(!roll.pressNote(anchor, false, 240) && !roll.hasNoteCreation()); // Pointer can marquee.
    CHECK(roll.pressNote(anchor, false, 240, 240) && roll.hasNoteCreation());
    std::vector<keys::viewport::Rect> drafts;
    roll.draftNotes(drafts);
    CHECK(drafts.size() == 1 && roll.notes().empty() && roll.selection().size() == 0);
    auto insert = roll.finishNoteCreation(anchor);
    CHECK(insert && insert->epoch == ProjectEpoch{8} && insert->target.revision == RevisionId{1});
    auto note = std::get<InsertNote>(insert->operation);
    CHECK(note.tick == 240 && note.length == 240 && note.pitch == 72 && note.channel == 1 && note.velocity == 100);
    CHECK(!roll.finishNoteCreation(anchor));

    CHECK(roll.pressNote(anchor, false, 1, 240));
    note = std::get<InsertNote>(roll.finishNoteCreation(anchor)->operation);
    CHECK(note.tick == 182 && note.length == 240);
    CHECK(roll.pressNote(anchor, false, 240, 240) && roll.updateNoteDrag(point(760, 74)));
    note = std::get<InsertNote>(roll.finishNoteCreation(point(760, 74))->operation);
    CHECK(note.tick == 240 && note.length == 480 && note.pitch == 72);
    CHECK(roll.pressNote(anchor, false, 240, 240));
    note = std::get<InsertNote>(roll.finishNoteCreation(point(0, 72))->operation);
    CHECK(note.length == 1);
    const auto nearEnd = point(3839, 72);
    CHECK(roll.pressNote(nearEnd, false, 240, 240));
    note = std::get<InsertNote>(roll.finishNoteCreation(nearEnd)->operation);
    CHECK(note.tick == 3839 && note.length == 1);
    CHECK(roll.pressNote(anchor, false, 240, 240) && roll.cancelNoteDrag() && !roll.finishNoteCreation(anchor));
    CHECK(roll.pressNote(anchor, false, 240, 240));
    roll.zoom(anchor, 1.5, 1);
    CHECK(!roll.finishNoteCreation(anchor));
    CHECK(roll.pressNote(anchor, false, 240, 240));

    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{2}},
        std::make_shared<const ClipRevision>(RevisionId{2}, 3840,
            MidiSource{{{12, 240, 240, 1, 72, 100}, {13, 3400, 100, 1, 72, 100}}, {}})};
    CHECK(roll.bind(snapshot, AllocatedMidiNoteIds{12, 13}) && !roll.finishNoteCreation(anchor));
    CHECK(roll.selection().size() == 2 && roll.selection().contains(13) && roll.notes().size() == 1);
    CHECK(roll.pressNote(point(300, 72), false, 240, 240) && roll.hasNoteDrag() && !roll.hasNoteCreation());
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{2}, RevisionId{3}},
        std::make_shared<const ClipRevision>(RevisionId{3}, 3840, MidiSource{})};
    CHECK(roll.bind(snapshot) && roll.selection().size() == 0 && !roll.finishNoteDrag(anchor));
}

void velocityGestures()
{
    using namespace keys::application;
    keys::ui::PianoRollView roll;
    roll.resize(960, 500);
    MidiWorkspaceSnapshot snapshot;
    snapshot.version = {ProjectEpoch{1}, 2};
    snapshot.clip = MidiEditView{{InstanceId{1}, ContentId{1}, RevisionId{1}},
        std::make_shared<const ClipRevision>(RevisionId{1}, 3840,
            MidiSource{{{4, 180, 100, 1, 55, 72}, {7, 480, 100, 1, 67, 100}}, {}})};
    CHECK(roll.bind(snapshot, AllocatedMidiNoteIds{4, 7}));
    CHECK(roll.visibleVelocities().size() == 2);
    const auto x = roll.transform().toScreen(180, 0).x;
    const keys::viewport::Point hit{x, 529};
    CHECK(roll.pressVelocity(hit, false) && !roll.finishNoteDrag(hit));
    CHECK(roll.pressVelocity(hit, false) && roll.updateNoteDrag({x, 420}));
    CHECK(roll.draftVelocity() == 127);
    const auto command = roll.finishNoteDrag({x, 600});
    CHECK(command && command->ids == std::vector<NoteId>({4, 7}));
    CHECK(command->adjustment->velocity == 1 && command->adjustment->start == 0 && command->adjustment->pitch == 0);
    CHECK(roll.pressVelocity(hit, false) && roll.cancelNoteDrag() && !roll.finishNoteDrag({x, 500}));
    roll.setPasteTick(x, 240);
    CHECK(roll.pasteTick() == 240);
    roll.setPasteTick(x, 1);
    CHECK(roll.pasteTick() == 180);
    snapshot.version.epoch = ProjectEpoch{2};
    CHECK(roll.bind(snapshot) && roll.pasteTick() == 0);
}
#endif

void qualifiedEditor(juce::AudioPluginFormat& format, const juce::String& identifier,
                     const juce::String& name, const char* wireFormat)
{
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, identifier);
    juce::PluginDescription actual;
    for (const auto* description : found)
        if (name.isEmpty() || description->name == name)
            actual = *description;
    CHECK(actual.isInstrument && actual.name.isNotEmpty());

    Host host;
    auto doc = project(actual, actual);
    doc.tracks.resize(1);
    doc.pluginStates.clear();
    auto& slot = *doc.tracks.front().instrumentSlot;
    slot.format = wireFormat;
    slot.identifier = stableIdentifier(actual);
    slot.state = {};
    slot.name = actual.name;
    host.composition.setPluginLoader(loadPlugin);
    host.composition.setPluginLookup([&](const auto& requestedFormat, const auto& requestedId)
    {
        return requestedFormat == wireFormat && requestedId == stableIdentifier(actual)
            ? actual.createXml()->toString() : juce::String{};
    });
    host.composition.setBridgeStatePublishing(false);
    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("keysui-format-editor", ".keysproject"));
    CHECK(saveProject(file.getFile(), doc).wasOk());
    CHECK(host.composition.openFrom(file.getFile()).wasOk());
    waitFor([&] { return host.composition.workspaceSnapshot().hasInstrument; });
    const auto view = host.composition.workspaceSnapshot();
    const auto command = object({{"version", 1}, {"action", "instrumentEditor"}, {"track", 1},
        {"epoch", static_cast<juce::int64>(view.version.epoch)},
        {"generation", static_cast<juce::int64>(view.instrumentGeneration)}});
    CHECK(bool(host.composition.request(command, false)["ok"]));
    juce::DocumentWindow* editor = nullptr;
    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
        if (auto* window = dynamic_cast<juce::DocumentWindow*>(juce::TopLevelWindow::getTopLevelWindow(i));
            window && window->getName().contains(actual.name))
            editor = window;
    CHECK(editor && editor->isVisible() && editor->getPeer() != nullptr);
    editor->closeButtonPressed();
    CHECK(!editor->isVisible() && bool(host.composition.request(command, false)["ok"]) && editor->isVisible());
    // Replacing the owning document must close and release the floating editor.
    const auto count = juce::TopLevelWindow::getNumTopLevelWindows();
    CHECK(bool(host.composition.request(object({{"version", 1}, {"action", "new"}, {"discard", true},
        {"epoch", static_cast<juce::int64>(view.version.epoch)}}), false)["ok"]));
    CHECK(juce::TopLevelWindow::getNumTopLevelWindows() < count);
    std::printf("production_workspace_editor=%s floating_open_hide_reopen_retire=1\n", wireFormat);
}

#if KEYS_BUILD_KEYSUI
void benchmarkNoteLifecycle(const juce::File& file)
{
    using namespace keys::application;
    using namespace keys::editing;
    constexpr unsigned warmups = 4, samples = 32, frameCount = 512;
    Host host;
    auto& owner = host.composition;
    owner.setBridgeStatePublishing(false);
    const auto send = [&](const char* action)
    {
        return owner.request(object({{"version", 1}, {"action", action},
            {"epoch", static_cast<juce::int64>(owner.workspaceVersion().epoch)}}), false);
    };
    const auto micros = [](Clock::time_point from)
    {
        return std::chrono::duration<double, std::micro>(Clock::now() - from).count();
    };
    const auto stage = [](const EditTimes& times, EditStage id) { return times[static_cast<std::size_t>(id)]; };
    std::array<float, frameCount> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    std::puts("operation,notes,affected,sample,draft_model_us,transaction_us,running_return_us,preview_prepare_us,"
              "publish_us,native_refresh_us");
    for (const std::string_view op : {"create", "delete", "duplicate", "velocity", "cut", "paste"})
        for (const unsigned affected : {1u, 128u, 2048u})
        {
            if (op == "create" && affected != 1)
                continue;
            for (unsigned sample = 0; sample < samples + warmups; ++sample)
            {
                if (sample % 12 == 0)
                {
                    CHECK(owner.openFrom(file).wasOk());
                    CHECK(bool(send("play")["ok"]));
                }
                const auto snapshot = owner.workspaceSnapshot();
                const auto& noteData = std::get<MidiSource>(*snapshot.clip->revision->data).notes;
                CHECK(noteData.size() >= affected);
                keys::ui::PianoRollView roll;
                roll.resize(1226, 650);
                CHECK(roll.bind(snapshot, AllocatedMidiNoteIds{1, affected}));
                EditMidiNotes command{snapshot.version.epoch, snapshot.clip->target, {}};
                std::optional<AdjustSelectedMidiNotes> velocityCommand;
                double draftTime = 0;
                if (op == "create")
                {
                    auto start = roll.transform().toScreen(0, 60);
                    start.x += 0.1;
                    start.y += roll.transform().pixelsPerLane / 2;
                    auto finish = roll.transform().toScreen(960, 60);
                    finish.y = start.y;
                    CHECK(roll.pressNote(start, false, 240, 240) && roll.hasNoteCreation());
                    std::vector<keys::viewport::Rect> draft;
                    roll.draftNotes(draft); // Reserve outside the measured sample.
                    const auto begin = Clock::now();
                    CHECK(roll.updateNoteDrag(finish));
                    roll.draftNotes(draft);
                    draftTime = micros(begin);
                    CHECK(draft.size() == 1);
                    command = *roll.finishNoteCreation(finish);
                }
                else if (op == "velocity")
                {
                    const auto x = roll.transform().toScreen(noteData.front().tick, 0).x;
                    const auto y = roll.transform().height;
                    CHECK(roll.pressVelocity({x, y + 30}, false));
                    const auto begin = Clock::now();
                    CHECK(roll.updateNoteDrag({x, y + 8}));
                    draftTime = micros(begin);
                    velocityCommand = roll.finishNoteDrag({x, y + 8});
                    CHECK(velocityCommand && velocityCommand->ids.size() == affected);
                }
                else
                {
                    const auto& selected = roll.selection().identities();
                    CHECK(selected.size() == affected);
                    std::vector<NoteId> ids(selected.begin(), selected.end());
                    if (op == "delete")
                        command.operation = DeleteNotes{std::move(ids)};
                    else if (op == "duplicate")
                        command.operation = DuplicateMidiNotes{std::move(ids), 240};
                    else if (op == "cut")
                        command.operation = CutMidiNotes{std::move(ids)};
                    else
                    {
                        CHECK(owner.execute(EditMidiNotes{snapshot.version.epoch, snapshot.clip->target,
                            CopyMidiNotes{std::move(ids)}}).status == MidiEditStatus::noChange);
                        command.operation = PasteMidiNotes{snapshot.clip->revision->length / 2};
                    }
                }

                EditTimes times{};
                double running, refresh;
                {
                    const CaptureEditTimes capture(times);
                    const auto begin = Clock::now();
                    const auto result = velocityCommand ? owner.execute(std::move(*velocityCommand))
                                                        : owner.execute(std::move(command));
                    running = micros(begin);
                    CHECK(result.status == MidiEditStatus::applied && owner.workspacePlayback().playing);
                    const auto refreshing = Clock::now();
                    CHECK(roll.bind(owner.workspaceSnapshot(), result.allocatedNotes));
                    refresh = micros(refreshing);
                    CHECK(roll.selection().size() == (op == "delete" || op == "cut" ? 0 : affected));
                }
                host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frameCount, {});
                CHECK(bool(send("undo")["ok"]));
                if (sample >= warmups)
                    std::printf("%s,%zu,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", op.data(), noteData.size(),
                        affected, sample - warmups, draftTime, stage(times, EditStage::transaction), running,
                        stage(times, EditStage::prepare), stage(times, EditStage::publish), refresh);
            }
            CHECK(bool(send("stop")["ok"]));
        }
}

void benchmarkAdjust(unsigned samples)
{
    using namespace keys::application;
    using namespace keys::editing;
    constexpr unsigned rate = 48000, frameCount = 512, warmups = 4, batchSize = 16;
    std::puts("notes,selected,sample,service,execute,native,react,undo,peak_rss_bytes,"
              "admission,target,copy,selection,adjust,revision,validation,history,plan,"
              "prepare,playbackIds,playbackSort,publish,nativeSnapshot,nativeIndex,reactSnapshot,transaction");
    const auto micros = [](Clock::time_point from) { return std::chrono::duration<double, std::micro>(Clock::now() - from).count(); };
    for (const unsigned size : {1024u, 4096u, 16384u, 65536u, 262144u})
    {
        Host host;
        auto seed = project(host.vst, host.au);
        seed.tracks.resize(1);
        seed.tracks.front().instrumentSlot.reset();
        seed.tracks.front().instrument = keys::project::Instrument::bass;
        seed.pluginStates.clear();
        MidiSource source;
        source.notes.reserve(size);
        for (unsigned id = 1; id <= size; ++id)
            source.notes.push_back({id, 120 + id / 8 * 120, 60 + id % 16 * 30, 1,
                                    36 + static_cast<int>(id * 37 % 60), 68});
        const auto extent = source.notes.back().tick + 7680;
        auto& content = seed.clips.contents.front();
        content.midiIdHighWater = size;
        content.revisions = {std::make_shared<const ClipRevision>(RevisionId{1}, extent, std::move(source))};
        seed.clips.instances.front().length = extent;
        juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
            .getNonexistentChildFile("keys-adjust-benchmark", ".keysproject"));
        // Big fixtures need compact JSON to stay within the production reader's
        // file limit. Use the real serializer for the surrounding project.
        {
            auto skeleton = seed;
            skeleton.clips.contents.front().revisions = {
                std::make_shared<const ClipRevision>(RevisionId{1}, extent, MidiSource{})};
            CHECK(saveProject(file.getFile(), skeleton).wasOk());
            auto fileData = juce::JSON::parse(file.getFile());
            const auto midi = (*(*fileData["contents"].getArray())[0]["revisions"].getArray())[0]["source"];
            juce::Array<juce::var> notes;
            notes.ensureStorageAllocated(static_cast<int>(size));
            for (const auto& note : std::get<MidiSource>(*content.revisions.front()->data).notes)
                notes.add(object({{"id", static_cast<int>(note.id)}, {"tick", static_cast<int>(note.tick)},
                    {"length", static_cast<int>(note.length)}, {"channel", note.channel}, {"pitch", note.pitch},
                    {"velocity", note.velocity}}));
            midi.getDynamicObject()->setProperty("notes", juce::var(std::move(notes)));
            CHECK(file.getFile().replaceWithText(juce::JSON::toString(fileData, true)));
        }

        auto& owner = host.composition;
        owner.setBridgeStatePublishing(false);
        const auto send = [&](const char* action)
        {
            return owner.request(object({{"version", 1}, {"action", action},
                {"epoch", static_cast<juce::int64>(owner.workspaceVersion().epoch)}}), false);
        };
        std::array<float, frameCount> left{}, right{};
        float* outputs[]{left.data(), right.data()};
        CHECK(host.render.sampleRate() == rate);

        for (const unsigned selected : {1u, 8u, 128u, size / 2, size})
        {
            std::vector<NoteId> ids;
            ids.reserve(selected);
            for (unsigned i = 0; i < selected; ++i)
                ids.push_back(1 + i * static_cast<std::uint64_t>(size) / selected);
            // Exercise the same IDs in a non-canonical order. The wire has its
            // own request limit. This matrix uses the production typed route.
            std::reverse(ids.begin(), ids.end());
            const MidiEdit standalone = AdjustNotes{ids, 17, 17, 1, {}};
            for (unsigned run = 0; run < samples + warmups; ++run)
            {
                if (run % batchSize == 0)
                {
                    CHECK(owner.openFrom(file.getFile()).wasOk());
                    CHECK(bool(send("play")["ok"]));
                }
                const auto before = owner.workspaceSnapshot();
                keys::ui::PianoRollView roll;
                roll.resize(1226, 650);
                CHECK(roll.bind(before));
                auto model = seed; // Reuse immutable input. Setup stays outside timing.
                MidiEditService editor(model);
                const auto original = editor.view(InstanceId{1})->target;
                const auto directStart = Clock::now();
                CHECK(editor.commit(original, std::span(&standalone, 1)).status == MidiEditStatus::applied);
                const auto serviceTime = micros(directStart);

                auto command = AdjustSelectedMidiNotes{before.version.epoch, before.clip->target, ids,
                                                        NoteAdjustment{17, 17, 1, {}}};
                EditTimes timing{};
                double executeTime, nativeTime, reactTime;
                {
                    const CaptureEditTimes capture(timing);
                    const auto executeStart = Clock::now();
                    CHECK(owner.execute(std::move(command)).status == MidiEditStatus::applied);
                    executeTime = micros(executeStart);
                    CHECK(owner.workspacePlayback().playing);
                    const auto nativeStart = Clock::now();
                    CHECK(roll.bind(owner.workspaceSnapshot()));
                    nativeTime = micros(nativeStart);
                    const auto reactStart = Clock::now();
                    const auto state = owner.state();
                    reactTime = micros(reactStart);
                    CHECK(state["clip"]["notes"].getArray()->size() == static_cast<int>(size));
                }
                host.render.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frameCount, {});
                const auto undoStart = Clock::now();
                CHECK(bool(send("undo")["ok"]));
                const auto undoTime = micros(undoStart);
                if (run >= warmups)
                {
                    rusage usage{};
                    CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
                    std::printf("%u,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%lld", size, selected, run - warmups,
                        serviceTime, executeTime, nativeTime, reactTime, undoTime, static_cast<long long>(usage.ru_maxrss));
                    for (const auto value : timing)
                        std::printf(",%.3f", value);
                    std::puts("");
                }
            }
            CHECK(bool(send("stop")["ok"]));
        }
    }
}
#endif

}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 4)
    {
        const std::string_view mode(argv[1]);
        if (mode == "--write-persistence-fixture" || mode == "--reopen-persistence-fixture")
        {
            persistenceProcess(mode == "--write-persistence-fixture",
                juce::File(juce::String::fromUTF8(argv[2])), juce::File(juce::String::fromUTF8(argv[3])));
            return 0;
        }
    }
#if KEYS_BUILD_KEYSUI
    if (argc == 2 && std::string_view(argv[1]) == "--bench-arrangement-preparation")
    {
        benchmarkArrangementPreparation();
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--bench-arrangement")
    {
        benchmarkArrangementProjection(juce::File(juce::String::fromUTF8(argv[2])));
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--bench-track-edits")
    {
        benchmarkTrackEdits(juce::File(juce::String::fromUTF8(argv[2])));
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--bench-track-switch")
    {
        benchmarkTrackSwitch(juce::File(juce::String::fromUTF8(argv[2])));
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--bench-note-lifecycle")
    {
        benchmarkNoteLifecycle(juce::File(juce::String::fromUTF8(argv[2])));
        return 0;
    }
    if (argc == 2 || argc == 3)
        if (std::string_view(argv[1]) == "--bench-adjust")
        {
            unsigned samples = 64;
            if (argc == 3)
            {
                const std::string_view value = argv[2];
                const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), samples);
                CHECK(ec == std::errc{} && end == value.data() + value.size() && samples >= 2 && samples <= 512);
            }
            benchmarkAdjust(samples);
            return 0;
        }
#endif
    if (argc == 2 && std::string_view(argv[1]) == "--keysui-apple-au")
    {
        juce::AudioUnitPluginFormat au;
        qualifiedEditor(au, "AudioUnit:Synths/aumu,dls ,appl", {}, "AU");
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--keysui-vst3")
    {
        juce::VST3PluginFormat vst;
        qualifiedEditor(vst, juce::String::fromUTF8(argv[2]), "KeysUI Editor Fixture", "VST3");
        return 0;
    }
    editorLifetimes();
    midiQuantizeBridge();
    arrangerAssignmentBridge();
    projectLifecycle();
    workspaceContract();
    workspaceTrackContract();
    workspaceStructuralTracks();
    undoHostedTrackRemoval();
    sharedInstrumentAssignment();
    arrangementTransactions();
    nativePersistenceAcrossProcesses();
    workspaceAdjustContract();
    workspaceNoteLifecycle();
#if KEYS_BUILD_KEYSUI
    arrangementViewport();
    arrangementPianoRollBinding();
    workspaceTrackEffects();
    workspaceProjectWorkflow();
    arrangementDesktopOwnership();
    viewportFromRevision();
    noteDragGestures();
    pencilGesturesAndSelection();
    velocityGestures();
#endif
}
