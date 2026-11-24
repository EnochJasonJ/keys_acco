#include "Composition.h"
#include "plugins/PluginIdentity.h"
#include "plugins/PluginRegistry.h"
#include <CoreFoundation/CoreFoundation.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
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
    Instrument(Stats& counters, juce::MemoryBlock bytes)
        : AudioPluginInstance(BusesProperties().withOutput("Out", juce::AudioChannelSet::mono())), stats(counters),
          state(std::move(bytes))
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
        for (const auto event : midi)
        {
            if (event.getMessage().isNoteOn()) level = 0.5f;
            if (event.getMessage().isNoteOff()) level = 0.0f;
        }
        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(0, i, level);
    }
    void reset() override { level = 0; }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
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
private:
    Stats& stats;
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
        auto instrument = std::make_unique<Instrument>(stats, next.state);
        auto* ptr = instrument.get();
        done(prepareCreatedPlugin(std::move(instrument), {}, next.sampleRate, next.maximumFrames));
        return ptr;
    }

    juce::var action(const char* name, unsigned id = 0, std::optional<juce::var> generation = {},
                     bool discard = false)
    {
        const auto state = composition.state();
        const auto targetGeneration = generation ? *generation : state["hostedInstrument"]["generation"];
        return composition.request(object({{"version", 1}, {"epoch", state["epoch"]}, {"action", name},
            {"track", static_cast<int>(id)}, {"generation", targetGeneration}, {"format", "VST3"},
            {"identifier", stableIdentifier(vst)}, {"discard", discard}}));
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
    CHECK(bool(host.action("loadInstrument", 1)["ok"]));
    waitFor([&] { return host.request.has_value(); });
    CHECK(bool(host.action("loadInstrument", 1)["ok"]));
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

}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    editorLifetimes();
    arrangerAssignmentBridge();
    projectLifecycle();
}
