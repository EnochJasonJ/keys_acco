#include "DeviceRender.h"
#include "MidiTake.h"
#include "StyleFile.h"
#include "ProjectSchedulerFixture.h"
#include "project/LegacyStyleAdapter.h"
#include "project/ArrangerClipAssignment.h"
#include "project/ArrangerPartEdits.h"
#include "project/ProjectFile.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#if JUCE_MAC
#include <mach/mach.h>
#endif

namespace
{
using namespace keys::project;
namespace session = keys::session;
using juce::JSON;
using juce::var;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); std::exit(1); } } while (false)

constexpr TrackId drums{1}, bass{2}, audio{9};
constexpr auto barTicks = StyleTimeline::ticksPerBar;

StyleTimeline legacyStyle()
{
    auto style = StyleTimeline::starter();
    style.bars.push_back({}); // A silent assigned bar still has a duration and a slot.
    style.assignments[mainCSection] = {7, 7};
    style.bars[mainASection].recordedTracks = (1u << drumsTrack) | (1u << bassTrack);
    // Include the mapped drum pitches and fallback hat, plus sustained and retriggered bass.
    style.notes = { {drumsTrack, 0, 30, 35, 95}, {drumsTrack, 480, 30, 38, 112},
                    {drumsTrack, 960, 30, 60, 70}, {bassTrack, 0, 3600, 40, 101},
                    {bassTrack, 1920, 500, 43, 88}, {bassTrack, 2500, 1900, 48, 115} };
    return style;
}

const Scene& sceneFor(const ProjectDocument& project, Section section)
{
    for (const auto& scene : project.scenes)
        if (scene.legacySection == section)
            return scene;
    CHECK(false);
    std::abort();
}

var parse(const juce::File& file)
{
    var value;
    CHECK(JSON::parse(file.loadFileAsString(), value).wasOk());
    return value;
}

ProjectDocument roundTrip(const ProjectDocument& document, const juce::File& file)
{
    const auto saved = saveProject(file, document);
    if (saved.failed())
        std::fprintf(stderr, "Save: %s\n", saved.getErrorMessage().toRawUTF8());
    CHECK(saved.wasOk());
    const auto opened = loadProject(file);
    if (!opened.document)
        std::fprintf(stderr, "Load: %s\n", opened.error.toRawUTF8());
    CHECK(opened.document && opened.error.isEmpty());
    return *opened.document;
}

ProjectDocument testLegacyImports(const StyleTimeline& style)
{
    const auto directory = juce::File::getCurrentWorkingDirectory();
    const juce::TemporaryFile input(directory.getChildFile("legacy-fixture.keysstyle"));
    const juce::TemporaryFile output(directory.getChildFile("converted-fixture.keysproject"));
    auto schemaTwo = encodeStyle(style);
    const auto text = JSON::toString(schemaTwo);
    CHECK(input.getFile().replaceWithText(text));
    juce::MemoryBlock original;
    CHECK(input.getFile().loadFileAsData(original));
    const auto imported = importLegacyStyle(input.getFile());
    CHECK(imported.document && imported.document->validate().wasOk());
    CHECK(saveProject(input.getFile(), *imported.document).failed());
    auto reopened = roundTrip(*imported.document, output.getFile());
    CHECK(reopened.tracks[0].id == drums && reopened.tracks[1].id == bass);
    CHECK(reopened.tracks[0].instrument == Instrument::drums && reopened.tracks[0].chord == ChordMode::fixed);
    CHECK(reopened.tracks[1].instrument == Instrument::bass && reopened.tracks[1].chord == ChordMode::legacyBass);
    CHECK(reopened.scenes.size() == sectionCount && reopened.clips.contents.size() == 2);
    CHECK(sceneFor(reopened, fillSection).quantization == Quantization::immediate);
    const auto& silent = sceneFor(reopened, mainCSection);
    CHECK(silent.lengthTicks == barTicks && silent.slots.size() == 2);
    CHECK(std::holds_alternative<PlayClip>(silent.slots[0].action));
    const auto rebuilt = LegacyStyleAdapter::timeline(reopened);
    CHECK(rebuilt && JSON::toString(encodeStyle(*rebuilt)) == text);
    juce::MemoryBlock after;
    CHECK(input.getFile().loadFileAsData(after) && after == original);

    auto schemaOne = schemaTwo.clone();
    schemaOne.getDynamicObject()->setProperty("version", 1);
    schemaOne.getDynamicObject()->removeProperty("notes");
    for (auto& bar : *schemaOne["bars"].getArray())
        bar.getDynamicObject()->removeProperty("recordedTracks");
    CHECK(input.getFile().replaceWithText(JSON::toString(schemaOne)));
    const auto old = importLegacyStyle(input.getFile());
    CHECK(old.document && old.document->legacy->notes.empty() && old.document->legacy->bars[0].recordedTracks == 0);
    const auto rebuiltOld = LegacyStyleAdapter::timeline(*old.document);
    CHECK(rebuiltOld && rebuiltOld->assignments == style.assignments);

    auto incomplete = schemaTwo.clone();
    incomplete["sections"].getDynamicObject()->removeProperty("Main C");
    CHECK(input.getFile().replaceWithText(JSON::toString(incomplete)));
    const auto failed = importLegacyStyle(input.getFile());
    CHECK(!failed.document && failed.error.isNotEmpty());
    CHECK(input.getFile().loadFileAsString() == JSON::toString(incomplete));

    auto sharedStyle = style;
    sharedStyle.assignments[mainBSection] = sharedStyle.assignments[mainASection];
    const auto shared = LegacyStyleAdapter::decode(encodeStyle(sharedStyle));
    CHECK(shared && std::get<PlayClip>(sceneFor(*shared, mainASection).slots[0].action).instance
                  == std::get<PlayClip>(sceneFor(*shared, mainBSection).slots[0].action).instance);
    return reopened;
}

ProjectDocument baseProject()
{
    ProjectDocument project;
    project.master = BusId{17};
    project.buses.push_back({project.master, "Master", {}, 2, {}, {}});
    return project;
}

Track addTrack(TrackId id, TrackKind kind, BusId output)
{
    Track track;
    track.id = id;
    track.kind = kind;
    track.output = output;
    return track;
}

void testDocument()
{
    const juce::TemporaryFile target(juce::File::getCurrentWorkingDirectory().getChildFile("project-é.keysproject"));
    auto project = baseProject();
    project.buses.push_back({BusId{33}, "Keys bus", project.master, 2, {0.75, 0.1, false, false}, {}});
    project.tracks = {addTrack(bass, TrackKind::midi, BusId{33}), addTrack(audio, TrackKind::audio, project.master),
                      addTrack(drums, TrackKind::midi, BusId{33})};
    constexpr unsigned char bytes[] {0, 255, 128, 1, 17};
    project.pluginStates.push_back({PluginStateId{45}, juce::MemoryBlock(bytes, sizeof(bytes))});
    project.tracks[0].instrument = Instrument::plugin;
    project.tracks[0].instrumentSlot = PluginSlot{PluginId{11}, "Unknown format", "unavailable", "42", PluginStateId{45}, true, "Offline instrument", "Fixture vendor", true};
    project.tracks[0].midiInput = "Digital keyboard";
    project.tracks[0].midiChannel = 3;
    project.tracks[1].audioInput = 3;
    project.tracks[1].audioChannels = 2;
    project.buses[1].inserts.push_back({PluginId{2}, "AU", "missing effect", "", {}, false});

    const ContentId midiContent{100}, independent{101}, audioContent{300};
    constexpr RevisionId first{1}, second{2};
    const auto initial = std::make_shared<const ClipRevision>(first, 3840, MidiSource{{ {1, 16, 96, 3, 64, 87} }, {{2, 100, 0xb2, 64, 127}}});
    project.clips.contents = {{midiContent, "Take", first, {initial}}};
    project.clips.instances = {{InstanceId{12}, midiContent, 0, 1920}, {InstanceId{13}, midiContent, 1920, 1920}};
    project.arrangement = {{PlacementId{2}, bass, InstanceId{12}, 7680}, {PlacementId{9}, drums, InstanceId{13}, 3840}};
    project.scenes = {
        {SceneId{88}, "A", SceneRole::main, Quantization::bar, barTicks, {}, {},
         {{bass, PlayClip{InstanceId{12}}}, {audio, Stop{}}, {drums, Continue{}}}},
        {SceneId{99}, "B", SceneRole::main, Quantization::bar, barTicks, SceneId{88}, {},
         {{bass, Inherit{}}, {drums, PlayClip{InstanceId{13}}}}}
    };

    project.assets.push_back({AssetId{7}, "Media/recording.wav", 48000, 48000, 2});
    project.clips.contents.push_back({audioContent, "Recording", first,
        {std::make_shared<const ClipRevision>(first, 48000, AudioSource{AssetId{7}})}});
    project.clips.instances.push_back({InstanceId{41}, audioContent, 4096, 8192, false});
    project.arrangement.push_back({PlacementId{30}, audio, InstanceId{41}, 48000, Timebase::samples});
    const auto old = project.snapshot();
    CHECK(old && old->clips.current(midiContent) == initial);
    CHECK(project.clips.duplicateContent(midiContent, independent).wasOk());
    CHECK(project.clips.current(independent)->data == initial->data);
    CHECK(project.clips.duplicateContent(midiContent, independent).failed());
    const auto edit = std::make_shared<const ClipRevision>(second, 3840, MidiSource{{ {1, 48, 72, 3, 64, 111} }, {{2, 100, 0xb2, 64, 127}}});
    CHECK(project.clips.appendRevision(midiContent, edit).wasOk());
    CHECK(project.clips.appendRevision(midiContent, edit).failed());
    CHECK(project.clips.appendRevision(midiContent,
          std::make_shared<const ClipRevision>(RevisionId{3}, 1920, MidiSource{})).failed());
    for (const auto id : { InstanceId{12}, InstanceId{13} })
        CHECK(project.clips.current(project.clips.find(id)->content) == edit);
    CHECK(project.clips.current(independent)->data == initial->data);
    CHECK(old->clips.current(midiContent) == initial);
    project.clips.instances.push_back({InstanceId{14}, independent, 0, 1920});

    auto loaded = roundTrip(project, target.getFile());
    CHECK(loaded.tracks[0].id == bass && loaded.tracks[1].id == audio && loaded.tracks[2].id == drums);
    CHECK(loaded.tracks[0].instrumentSlot->identifier == "unavailable"
        && loaded.pluginStates[0].bytes == project.pluginStates[0].bytes);
    CHECK(loaded.tracks[0].instrumentSlot->name == "Offline instrument"
        && loaded.tracks[0].instrumentSlot->vendor == "Fixture vendor"
        && loaded.tracks[0].instrumentSlot->previewDrums);
    CHECK(loaded.buses[1].mixer.pan == 0.1 && loaded.tracks[1].audioChannels == 2);
    CHECK(loaded.clips.find(midiContent)->revisions.size() == 2);
    CHECK(loaded.clips.current(midiContent)->id == second && loaded.clips.current(independent)->id == first);
    CHECK(std::get<MidiSource>(*loaded.clips.current(midiContent)->data).notes[0].velocity == 111);
    CHECK(std::get<MidiSource>(*loaded.clips.current(independent)->data).notes[0].velocity == 87);
    const auto& events = std::get<MidiSource>(*loaded.clips.current(midiContent)->data).events;
    CHECK(events.size() == 1 && events[0].status == 0xb2 && events[0].data1 == 64 && events[0].data2 == 127);
    CHECK(loaded.arrangement[0].instance == std::get<PlayClip>(loaded.scenes[0].slots[0].action).instance);
    CHECK(std::holds_alternative<Stop>(loaded.scenes[0].slots[1].action));
    CHECK(std::holds_alternative<Continue>(loaded.scenes[0].slots[2].action));
    CHECK(loaded.scenes[1].slots.size() == 2 && std::holds_alternative<Inherit>(loaded.scenes[1].slots[0].action));
    CHECK(loaded.arrangement.back().timebase == Timebase::samples && loaded.assets[0].id == AssetId{7});

    const auto validText = target.getFile().loadFileAsString();
    loaded.clips.instances[0].content = ContentId{99999};
    CHECK(!loaded.snapshot() && saveProject(target.getFile(), loaded).failed());
    CHECK(target.getFile().loadFileAsString() == validText);

    auto bad = parse(target.getFile());
    (*bad["instances"].getArray())[0].getDynamicObject()->setProperty("content", 99999);
    CHECK(target.getFile().replaceWithText(JSON::toString(bad)));
    CHECK(loadProject(target.getFile()).error.contains("Missing clip content"));

    CHECK(target.getFile().replaceWithText(validText));
    bad = parse(target.getFile());
    bad.getDynamicObject()->setProperty("version", 42);
    CHECK(target.getFile().replaceWithText(JSON::toString(bad)));
    CHECK(loadProject(target.getFile()).error.contains("Unsupported"));

    CHECK(target.getFile().replaceWithText(validText));
    bad = parse(target.getFile());
    (*bad["tracks"].getArray())[0].getDynamicObject()->setProperty("id", "2");
    CHECK(target.getFile().replaceWithText(JSON::toString(bad)));
    CHECK(loadProject(target.getFile()).error.contains("tracks[0].id"));
    CHECK(target.getFile().replaceWithText(validText + "{}"));
    CHECK(loadProject(target.getFile()).error.contains("Unexpected data"));
    CHECK(target.getFile().replaceWithText("{" + juce::String::repeatedString("[", 65)));
    CHECK(loadProject(target.getFile()).error.contains("nesting"));
    CHECK(target.getFile().replaceWithText("{"));
    CHECK(!loadProject(target.getFile()).document);
    CHECK(saveProject(target.getFile(), project).wasOk());
    CHECK(loadProject(target.getFile()).document);

    auto cycle = project;
    cycle.scenes[0].parent = cycle.scenes[1].id;
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.buses[1].output = cycle.buses[1].id;
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.pluginStates.clear();
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.assets.clear();
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.scenes[0].slots.push_back({audio, Stop{}});
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.scenes[0].slots[0].action = PlayClip{InstanceId{9999}};
    CHECK(cycle.validate().failed());
    cycle = project;
    cycle.arrangement[0].track = TrackId{99999};
    CHECK(cycle.validate().failed());
}

void testFixture(const ProjectDocument& document)
{
    const auto& mainA = sceneFor(document, mainASection);
    const auto& mainB = sceneFor(document, mainBSection);
    const test::TrackClip overrideKey { bass, document.arrangement[1].instance };
    const auto compiled = test::compileFixture(document, {mainA.id, mainB.id}, std::array{overrideKey});
    CHECK(compiled);
    session::LaunchScheduler scheduler(compiled->project, session::MusicalClock(48000, 108));
    CHECK(scheduler.start(static_cast<session::SceneId>(mainA.id)));
    CHECK(!scheduler.advance(64));
    const auto drum = scheduler.snapshot().tracks[0].effective;
    const auto queued = scheduler.launchTrack(static_cast<session::TrackId>(bass),
                                               session::PlayClip{compiled->clipId(overrideKey)});
    CHECK(queued.request);
    const auto boundary = scheduler.advance(106604);
    CHECK(boundary && boundary->offset == 106603);
    CHECK(scheduler.snapshot().tracks[0].effective->generation == drum->generation);
    CHECK(scheduler.snapshot().tracks[1].effective->id == compiled->clipId(overrideKey));
    CHECK(scheduler.launchScene(static_cast<session::SceneId>(mainB.id)).request);
    CHECK(scheduler.advance(106667) && !scheduler.snapshot().tracks[1].overridden);
    CHECK(scheduler.snapshot().scene == static_cast<session::SceneId>(mainB.id));

    auto altered = document;
    const auto mainBIndex = static_cast<std::size_t>(mainBSection);
    altered.scenes[mainBIndex].parent = mainA.id;
    altered.scenes[mainBIndex].slots[0].action = Continue{};
    altered.scenes[mainBIndex].slots[1].action = Inherit{};
    const auto actions = test::compileFixture(altered, {mainA.id, mainB.id});
    CHECK(actions && std::holds_alternative<session::Continue>(*actions->project.scenes[1].slots[0])
        && std::holds_alternative<session::Inherit>(*actions->project.scenes[1].slots[1]));
    altered.scenes[mainBIndex].slots[0].action = Stop{};
    altered.scenes[mainBIndex].slots.pop_back();
    const auto unassigned = test::compileFixture(altered, {mainA.id, mainB.id});
    CHECK(unassigned && std::holds_alternative<session::Stop>(*unassigned->project.scenes[1].slots[0])
        && !unassigned->project.scenes[1].slots[1]);
    CHECK(!test::compileFixture(altered, {mainA.id, sceneFor(document, fillSection).id}));
}
class TestDevice final : public juce::AudioIODevice
{
public:
    TestDevice() : AudioIODevice("test", "test") {}
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 512 }; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return 48000; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

void testArrangerParts()
{
    using namespace keys;
    CHECK(int(encodeStyle(StyleTimeline::starter())["version"]) == 2);
    auto timeline = StyleTimeline::starter();
    timeline.assignments[mainBSection] = timeline.assignments[mainASection];
    const auto legacyData = encodeLegacyStyle(timeline);
    ArrangerPartEdits edits(timeline);
    using Removal = ArrangerPartEdits::Removal;

    ProjectDocument project;
    project.master = BusId{1};
    project.buses.push_back({project.master, "Master", {}, 2, {}, {}});
    Track track;
    track.id = TrackId{1};
    track.name = "Diva";
    track.instrument = Instrument::plugin;
    track.output = project.master;
    track.mixer = {0.75, -0.25, false, true};
    track.instrumentSlot = PluginSlot{PluginId{2}, "AU", "aumu,Diva,Keys", "1",
                                      PluginStateId{1}, false, "Diva", "Vendor"};
    project.tracks.push_back(track);
    project.pluginStates.push_back({PluginStateId{1}, juce::MemoryBlock("preset A", 8)});
    const MidiSource source{{{1, 20, 30, 3, 64, 101}, {2, 70, 30, 4, 66, 90}},
                            {{3, 31, 0xb2, 64, 127}, {4, 31, 0xc2, 7, 0}, {5, 90, 0xe2, 0, 64}}};
    const auto revision = std::make_shared<const ClipRevision>(RevisionId{1}, 100, source);
    project.clips.contents.push_back({ContentId{1}, "Clip", RevisionId{1}, {revision}});
    project.clips.instances.push_back({InstanceId{1}, ContentId{1}, 30, 50});
    project.arrangement.push_back({PlacementId{1}, track.id, InstanceId{1}, 0});
    PartSnapshot a, b;
    CHECK(snapshotArrangerPart(a, project, track.id, InstanceId{1}, RevisionId{2}).failed());
    CHECK(snapshotArrangerPart(a, project, track.id, InstanceId{1}, RevisionId{1}).wasOk());
    CHECK(a.part.length == 50 && a.part.notes.size() == 2 && a.part.events.size() == 2);
    CHECK((a.part.notes[0] == StylePartNote{1, 0, 20, 3, 64, 101}));
    CHECK((a.part.notes[1] == StylePartNote{2, 40, 10, 4, 66, 90}));
    CHECK((a.part.events[0] == StylePartEvent{3, 1, 0xb2, 64, 127}));
    CHECK((a.part.events[1] == StylePartEvent{4, 1, 0xc2, 7, 0}));
    CHECK(a.part.format == "AU" && a.part.identifier == "aumu,Diva,Keys" && a.state[7] == 'A');
    const std::array<std::uint8_t, 1> detachedPreset{'B'};
    CHECK(snapshotArrangerPart(b, project, track.id, InstanceId{1}, RevisionId{1}, {}, detachedPreset).wasOk());
    project = {}; // Assigned snapshots retain their data with no source project.

    CHECK(edits.assign(mainASection, a).wasOk());
    auto& mainA = timeline.parts.sections[mainASection];
    const auto first = mainA.front().id;
    CHECK(edits.undo() && mainA.empty());
    CHECK(edits.redo() && mainA.front().id == first);
    CHECK(edits.assign(mainASection, b).wasOk());
    const auto second = mainA.back().id;
    CHECK(first != second && timeline.parts.states[0].bytes[7] == 'A' && timeline.parts.states[1].bytes[0] == 'B');
    CHECK(edits.assign(mainBSection, b, first).failed());
    const auto legacyDrums = style::Parts::legacyId(mainBSection, drumsTrack);
    const auto legacyBass = style::Parts::legacyId(mainBSection, bassTrack);
    CHECK(edits.assign(mainBSection, b, legacyDrums).wasOk());
    CHECK(mainA.size() == 2 && timeline.parts.sections[mainBSection][0].id == legacyDrums);
    const auto assigned = timeline.parts;
    CHECK(edits.remove(mainBSection, legacyBass, Removal::legacyOverride).failed());
    CHECK(edits.remove(mainBSection, legacyDrums, Removal::addedPart).failed());
    CHECK(edits.remove(mainASection, legacyDrums, Removal::legacyOverride).failed());
    CHECK(edits.remove(mainASection, first, Removal::legacyOverride).failed());
    CHECK(edits.remove(mainBSection, first, Removal::addedPart).failed());
    CHECK(timeline.parts == assigned);
    CHECK(edits.remove(mainBSection, legacyDrums, Removal::legacyOverride).wasOk()
        && timeline.parts.sections[mainBSection].empty() && mainA.size() == 2);
    CHECK(edits.undo() && timeline.parts == assigned);
    CHECK(edits.redo() && timeline.parts.sections[mainBSection].empty());
    CHECK(juce::JSON::toString(encodeLegacyStyle(timeline)) == juce::JSON::toString(legacyData));

    const auto firstMix = mainA.front().mixer;
    b.part.name = "Replacement";
    b.part.mixer = {1, 1, true, false};
    CHECK(edits.assign(mainASection, b, first).wasOk());
    CHECK(mainA.front().id == first && mainA.front().mixer == firstMix && mainA.back().id == second);
    CHECK(edits.undo() && mainA.front().name == "Diva");
    CHECK(edits.redo() && mainA.front().name == "Replacement");
    CHECK(edits.remove(mainASection, second, Removal::addedPart).wasOk());
    CHECK(edits.undo() && mainA.back().id == second);
    CHECK(edits.redo() && mainA.size() == 1);
    CHECK(edits.assign(mainASection, a).wasOk());
    CHECK(static_cast<std::uint32_t>(mainA.back().id) > static_cast<std::uint32_t>(second));
    timeline.parts.legacyMix[mainASection][bassTrack] = StylePartMixer{0.5, 0};
    edits.invalidate();
    CHECK(!edits.undo());

    juce::TemporaryFile path(juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("arranger-parts", ".keysstyle"));
    CHECK(style::saveStyle(path.getFile(), timeline).wasOk());
    const auto saved = path.getFile().loadFileAsString();
    auto restored = style::loadStyle(path.getFile());
    CHECK(restored && restored->parts == timeline.parts && restored->assignments == timeline.assignments);
    CHECK(int(encodeStyle(*restored)["version"]) == 3);
    CHECK(!LegacyStyleAdapter::decode(encodeStyle(*restored)));
    CHECK(style::saveStyle(path.getFile(), timeline, [&](StyleTimeline& next)
    {
        next.parts.states[0].bytes.clear();
        return juce::Result::fail("capture failed");
    }).failed());
    CHECK(path.getFile().loadFileAsString() == saved);
    CHECK(style::saveStyle(path.getFile(), timeline, [&](StyleTimeline& next)
    {
        next.parts.states[0].bytes.resize(style::maxStateBytes + 1);
        return juce::Result::ok();
    }).failed());
    CHECK(path.getFile().loadFileAsString() == saved);
    CHECK(style::saveStyle(path.getFile(), timeline, [&](StyleTimeline&) -> juce::Result
    {
        throw 1;
    }).failed());
    CHECK(path.getFile().loadFileAsString() == saved);

    auto malformed = timeline;
    malformed.parts.sections[mainASection][0].state = PartId{999};
    CHECK(!decodeStyle(encodeStyle(malformed)));
    malformed = timeline;
    malformed.parts.sections[mainASection][1].id = first;
    CHECK(!decodeStyle(encodeStyle(malformed)));
    malformed = timeline;
    malformed.parts.sections[mainASection][0].notes[0].channel = 17;
    CHECK(!decodeStyle(encodeStyle(malformed)));
    malformed = timeline;
    malformed.assignments[mainASection].last = StyleTimeline::maxBars;
    CHECK(!decodeStyle(encodeStyle(malformed)));
    auto badBase64 = encodeStyle(timeline);
    auto* parts = badBase64["parts"].getArray();
    auto* states = parts->getReference(3).getArray();
    states->getReference(0).getArray()->set(1, "bad!");
    CHECK(!decodeStyle(badBase64));
    auto wrongVersion = encodeStyle(timeline);
    wrongVersion.getDynamicObject()->setProperty("version", 2);
    CHECK(!decodeStyle(wrongVersion));
    CHECK(path.getFile().replaceWithText(saved + "{}"));
    CHECK(!style::loadStyle(path.getFile()));

    timeline.parts.states[0].bytes.resize(style::maxStateBytes, 0x7e);
    CHECK(style::saveStyle(path.getFile(), timeline).wasOk());
    restored = style::loadStyle(path.getFile());
    CHECK(restored && restored->parts.states[0].bytes == timeline.parts.states[0].bytes);
}

void testDrumAssignment()
{
    auto style = StyleTimeline::starter();
    style.notes.push_back({bassTrack, 0, 100, 40, 90});
    const auto original = style;
    const ClipInstance clip{InstanceId{1}, ContentId{1}, 120, barTicks, true};
    const ClipRevision revision(RevisionId{1}, barTicks + 240,
        MidiSource{{{1, 113, 20, 1, 36, 109}, {2, 361, 57, 1, 38, 74},
                    {3, barTicks + 119, 20, 1, 42, 43}, {4, barTicks + 120, 10, 1, 42, 42}}});
    CHECK(assignDrumClip(style, mainASection, clip, revision).wasOk());
    const std::vector<StyleNote> expected{{bassTrack, 0, 100, 40, 90}, {drumsTrack, 0, 13, 36, 109},
                                          {drumsTrack, 241, 57, 38, 74}, {drumsTrack, barTicks - 1, 1, 42, 43}};
    CHECK(style.notes == expected);
    CHECK(style.bars[0].recordedTracks == (1u << drumsTrack));
    CHECK(style.bars[0].bass == original.bars[0].bass && style.assignments == original.assignments);
    CHECK(style.bars[1].recordedTracks == original.bars[1].recordedTracks);
    auto decoded = decodeStyle(encodeStyle(style));
    CHECK(decoded && decoded->notes == expected);
    CHECK(assignDrumClip(style, mainASection, clip, revision).wasOk() && style.notes == expected);

    auto overlap = original;
    overlap.assignments[mainBSection] = overlap.assignments[mainASection];
    CHECK(assignDrumClip(overlap, mainASection, clip, revision).failed() && overlap.notes == original.notes);
    auto invalidClip = clip;
    invalidClip.length = barTicks - 1;
    CHECK(assignDrumClip(style, mainASection, invalidClip, revision).failed() && style.notes == expected);
    const ClipRevision controller(RevisionId{2}, revision.length, MidiSource{{}, {{1, 0, 0xb0, 64, 127}}});
    CHECK(assignDrumClip(style, mainASection, clip, controller).failed());
    const ClipRevision invalid(RevisionId{3}, revision.length, MidiSource{{{1, 0, 0, 1, 36, 127}}});
    CHECK(assignDrumClip(style, mainASection, clip, invalid).failed());
    auto full = original;
    full.notes.assign(StyleTimeline::maxNotes, {bassTrack, 0, 1, 40, 90});
    CHECK(assignDrumClip(full, mainASection, clip, revision).failed());
    CHECK(full.notes.size() == StyleTimeline::maxNotes);

    LiveControls commands;
    commands.setBinding(LiveControls::startStop, MidiTrigger{0xfa, 0});
    CHECK(commands.beginStyleEdit());
    commands.command(LiveControls::startStop);
    commands.handle({0, 1, {0xfa}});
    commands.stop();
    CHECK(!commands.isPlaying() && !commands.beginStyleEdit());
    commands.endStyleEdit();
    commands.handle({0, 1, {0xfa}});
    CHECK(commands.isPlaying() && !commands.beginStyleEdit());

    // A standalone decoded style drives the production arranger without a project owner.
    for (int i = 0; i < 12; ++i)
        commands.command(LiveControls::tempoUp);
    decoded->bars[0].recordedTracks |= 1u << bassTrack;
    std::erase_if(decoded->notes, [](const auto& note) { return note.track == bassTrack; });
    TestDevice device;
    Arranger arranger(commands);
    arranger.replaceTimeline(*decoded);
    arranger.audioDeviceAboutToStart(&device);
    std::array<float, 256> samples{};
    float* outputs[] = {samples.data()};
    arranger.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 1, 256, {});
    CHECK(arranger.activeSection() == mainASection);
    CHECK(std::any_of(samples.begin(), samples.end(), [](float sample) { return sample != 0; }));
    for (int block = 0; block < 375; ++block)
        arranger.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 1, 256, {});
    CHECK(arranger.activeSection() == mainASection && arranger.timelineTick() < 20);
    CHECK(std::any_of(samples.begin(), samples.end(), [](float sample) { return sample != 0; }));
    commands.stop();
    arranger.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 1, 256, {});
    CHECK(std::all_of(samples.begin(), samples.end(), [](float sample) { return sample == 0; }));
}

void testAssignedSectionTransitions()
{
    auto style = StyleTimeline::starter();
    style.bars.resize(8);
    for (auto& bar : style.bars)
        bar.recordedTracks |= 1u << bassTrack;

    const ClipInstance loop{InstanceId{1}, ContentId{1}, 0, barTicks, true};
    const ClipRevision beat(RevisionId{1}, barTicks, MidiSource{{{1, 1440, 96, 1, 36, 108}}});
    for (int section = 0; section < sectionCount; ++section)
        CHECK(assignDrumClip(style, static_cast<Section>(section), loop, beat).wasOk());

    // The Fill prefix must be skipped if entered at beat two.
    style.notes.push_back({drumsTrack, 3 * barTicks, 60, 38, 127});
    auto twoBars = style;
    twoBars.assignments[breakSection] = {6, 7};
    auto longClip = loop;
    longClip.length = 2 * barTicks;
    const ClipRevision longBeat(RevisionId{1}, 2 * barTicks, MidiSource{{{1, 191, 97, 1, 42, 63}}});
    CHECK(assignDrumClip(twoBars, breakSection, longClip, longBeat).wasOk());
    CHECK(twoBars.bars[7].recordedTracks & (1u << drumsTrack));
    CHECK((twoBars.notes.back() == StyleNote{drumsTrack, 6 * barTicks + 191, 97, 42, 63}));

    LiveControls live;
    for (int i = 0; i < 12; ++i)
        live.command(LiveControls::tempoUp);
    Arranger arranger(live);
    arranger.replaceTimeline(twoBars);
    TestDevice device;
    arranger.audioDeviceAboutToStart(&device);
    std::array<float, 257> samples{};
    float* outputs[] = {samples.data()};
    const auto render = [&](int frames)
    {
        float peak = 0;
        while (frames > 0)
        {
            const int count = std::min(frames, static_cast<int>(samples.size()));
            arranger.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 1, count, {});
            for (int i = 0; i < count; ++i)
                peak = std::max(peak, std::abs(samples[static_cast<std::size_t>(i)]));
            frames -= count;
        }
        return peak;
    };
    constexpr int barFrames = 96000;
    live.command(LiveControls::intro);
    CHECK(render(24001) == 0 && arranger.activeSection() == introSection);
    CHECK(render(13000) > 0);
    render(barFrames - 37000);
    CHECK(arranger.activeSection() == mainASection);

    render(24000);
    live.command(LiveControls::fill);
    CHECK(render(64) == 0 && arranger.activeSection() == fillSection);
    CHECK(render(13000) > 0);
    render(barFrames - 37064);
    CHECK(arranger.activeSection() == mainASection);

    live.command(LiveControls::mainB);
    render(barFrames);
    CHECK(arranger.activeSection() == mainBSection);
    live.command(LiveControls::mainC);
    render(barFrames);
    CHECK(arranger.activeSection() == mainCSection);
    live.command(LiveControls::breakBar);
    render(barFrames);
    CHECK(arranger.activeSection() == breakSection);
    CHECK(render(barFrames) > 0 && arranger.activeSection() == breakSection);
    CHECK(render(barFrames) == 0 && arranger.activeSection() == mainCSection);
    live.command(LiveControls::ending);
    render(barFrames);
    CHECK(arranger.activeSection() == endingSection);
    render(barFrames);
    CHECK(!live.isPlaying() && arranger.activeSection() == -1 && render(257) == 0);
}

void testLegacyTrace(const StyleTimeline& reference, const ProjectDocument& migrated)
{
    const auto restored = LegacyStyleAdapter::timeline(migrated);
    CHECK(restored);
    TestDevice device;
    LiveControls directControls, migratedControls;
    Arranger direct(directControls), throughProject(migratedControls);
    direct.replaceTimeline(reference);
    throughProject.replaceTimeline(*restored);
    direct.audioDeviceAboutToStart(&device);
    juce::CriticalSection callbackLock;
    keys::DeviceRender routed(callbackLock, migratedControls);
    routed.setArranger(&throughProject);
    routed.audioDeviceAboutToStart(&device);

    std::array<float, 512> expected{}, actual{};
    float* directOutputs[] {expected.data()};
    float* migratedOutputs[] {actual.data()};
    std::uint64_t rendered = 0;
    const auto render = [&](int count)
    {
        double peak = 0;
        while (count > 0)
        {
            const auto frames = std::min(count, static_cast<int>(expected.size()));
            std::uint64_t hostTimeNs = 1'000'000'000 + rendered * 1'000'000'000 / 48000;
            const juce::AudioIODeviceCallbackContext context{&hostTimeNs};
            direct.audioDeviceIOCallbackWithContext(nullptr, 0, directOutputs, 1, frames, context);
            routed.audioDeviceIOCallbackWithContext(nullptr, 0, migratedOutputs, 1, frames, context);
            CHECK(std::equal(expected.begin(), expected.begin() + frames, actual.begin()));
            CHECK(direct.activeSection() == throughProject.activeSection());
            CHECK(direct.timelineTick() == throughProject.timelineTick());
            CHECK(direct.currentBeat() == throughProject.currentBeat());
            for (int i = 0; i < frames; ++i)
                peak = std::max(peak, static_cast<double>(std::abs(expected[static_cast<std::size_t>(i)])));
            rendered += static_cast<std::uint64_t>(frames);
            count -= frames;
        }
        return peak;
    };
    const auto command = [&](LiveControls::Command event)
    {
        directControls.command(event);
        migratedControls.command(event);
    };
    const auto chord = [&](std::array<std::uint8_t, 3> notes, int expectedChord)
    {
        directControls.resetNotes();
        migratedControls.resetNotes();
        for (const auto note : notes)
        {
            const MidiEvent message{0, 3, {0x90, note, 100}};
            directControls.handle(message);
            migratedControls.handle(message);
        }
        CHECK(directControls.chord.load() == expectedChord && migratedControls.chord.load() == expectedChord);
    };

    constexpr int barFrames = 106667;
    command(LiveControls::intro);
    CHECK(render(1) > 0 && direct.activeSection() == introSection);
    render(barFrames);
    CHECK(direct.activeSection() == mainASection);
    chord({48, 52, 55}, ChordDetector::major * 12);
    CHECK(render(16000) > 0);
    chord({50, 53, 57}, ChordDetector::minor * 12 + 2);
    render(16000);
    CHECK(direct.currentBeat() == 2);

    command(LiveControls::mainB);
    command(LiveControls::fill);
    CHECK(render(1) > 0 && direct.activeSection() == fillSection && direct.currentBeat() == 2);
    render(barFrames - 32000);
    CHECK(direct.activeSection() == mainBSection && direct.currentBeat() == 1);

    command(LiveControls::mainC);
    command(LiveControls::breakBar);
    render(barFrames);
    CHECK(direct.activeSection() == breakSection);
    render(barFrames);
    CHECK(direct.activeSection() == mainCSection);
    CHECK(render(4096) < 0.01); // The valid silent source stays a playable Main.
    command(LiveControls::ending);
    render(barFrames);
    CHECK(direct.activeSection() == endingSection);
    render(barFrames);
    CHECK(direct.activeSection() == -1 && render(128) == 0);

    direct.prepareRecording({0, 0}, bassTrack);
    routed.setArranger(nullptr);
    throughProject.prepareRecording({0, 0}, bassTrack);
    directControls.recording.store(1);
    migratedControls.recording.store(1);
    routed.setArranger(&throughProject);
    CHECK(render(30000) > 0);
    CHECK(direct.recordingEpoch() == 0 && throughProject.recordingEpoch() == 0 && direct.timelineBar() == -1);
    render(barFrames - 30000 + 1);
    CHECK(direct.recordingEpoch() > 0 && throughProject.recordingEpoch() > 0);
    CHECK(direct.timelineBar() == 0 && throughProject.timelineBar() == 0);

    const auto capture = [](StyleTimeline style, double epoch)
    {
        MidiTake take({0, 0}, bassTrack, 108);
        take.capture({0, 3, {0x90, 60, 90}, epoch - 1}, epoch);
        take.capture({0, 3, {0x90, 43, 116}, epoch + 20}, epoch);
        take.capture({0, 3, {0x80, 43, 0}, epoch + 95}, epoch);
        CHECK(take.apply(style, barTicks));
        return style;
    };
    const auto directTake = capture(reference, direct.recordingEpoch());
    const auto migratedTake = capture(*restored, throughProject.recordingEpoch());
    CHECK(directTake.notes == migratedTake.notes && migratedTake.notes.back().pitch == 43);
    CHECK(std::none_of(migratedTake.notes.begin(), migratedTake.notes.end(),
        [](const auto& note) { return note.track == bassTrack && note.pitch == 60; }));
    render(barFrames);
    CHECK(direct.timelineBar() == -1 && throughProject.timelineBar() == -1 && render(64) == 0);
}

void testRecordedVoiceCleanup()
{
    auto style = StyleTimeline::starter();
    for (auto& bar : style.bars)
        bar = {};
    style.bars[0].recordedTracks = 1u << bassTrack;
    // The first note releases while still in Main A. The second spans the next bar.
    style.notes = {{bassTrack, 0, 480, 40, 110}, {bassTrack, 2304, 3000, 43, 110}};
    const auto imported = LegacyStyleAdapter::decode(encodeStyle(style));
    CHECK(imported);
    const auto restored = LegacyStyleAdapter::timeline(*imported);
    CHECK(restored);

    TestDevice device;
    LiveControls live;
    Arranger arranger(live);
    arranger.replaceTimeline(*restored);
    arranger.audioDeviceAboutToStart(&device);
    std::array<float, 512> samples{};
    float* outputs[] {samples.data()};
    const auto render = [&](int count)
    {
        float peak = 0;
        while (count > 0)
        {
            const auto frames = std::min(count, static_cast<int>(samples.size()));
            arranger.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 1, frames, {});
            for (int i = 0; i < frames; ++i)
                peak = std::max(peak, std::abs(samples[static_cast<std::size_t>(i)]));
            count -= frames;
        }
        return peak;
    };
    live.command(LiveControls::startStop);
    const auto attack = render(10000);
    CHECK(attack > 0.1f);
    live.chord.store(ChordDetector::minor * 12 + 2);
    render(39000);
    CHECK(render(4000) < attack * 0.03f);
    CHECK(render(20000) > 0.1f);
    live.command(LiveControls::mainB);
    render(106668 - 73000);
    CHECK(arranger.activeSection() == mainBSection && render(512) == 0);
}

std::uint64_t residentBytes()
{
#if JUCE_MAC
    mach_task_basic_info_data_t info {};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
        return info.resident_size;
#endif
    return 0;
}

void measure(std::uint32_t trackTotal)
{
    const auto baseline = residentBytes();
    const auto start = std::chrono::steady_clock::now();
    auto project = baseProject();
    constexpr std::uint32_t contentsPerTrack = 4, notesPerRevision = 512, placementsPerContent = 32;
    for (std::uint32_t t = 1; t <= trackTotal; ++t)
    {
        const auto track = TrackId{t};
        project.tracks.push_back(addTrack(track, TrackKind::midi, project.master));
        for (std::uint32_t i = 1; i <= contentsPerTrack; ++i)
        {
            const auto id = (t - 1) * contentsPerTrack + i;
            const auto content = ContentId{id};
            const auto instance = InstanceId{id};
            ClipContent entry{content, "Benchmark clip", RevisionId{2}, {}};
            for (std::uint32_t revision = 1; revision <= 2; ++revision)
            {
                MidiSource midi;
                midi.notes.reserve(notesPerRevision);
                for (std::uint32_t n = 0; n < notesPerRevision; ++n)
                    midi.notes.push_back({n + 1, n * 6, 6, 1, 60, 80 + static_cast<int>(revision)});
                entry.revisions.push_back(std::make_shared<const ClipRevision>(RevisionId{revision}, barTicks, std::move(midi)));
            }
            project.clips.contents.push_back(std::move(entry));
            project.clips.instances.push_back({instance, content, 0, barTicks});
            for (std::uint32_t p = 0; p < placementsPerContent; ++p)
                project.arrangement.push_back({PlacementId{(id - 1) * placementsPerContent + p + 1},
                                               track, instance, p * barTicks});
        }
    }
    const auto built = residentBytes();
    const auto checkStart = std::chrono::steady_clock::now();
    const auto snapshot = project.snapshot();
    const auto finish = std::chrono::steady_clock::now();
    const auto frozen = residentBytes();
    CHECK(snapshot && snapshot->clips.contents[0].revisions[0] == project.clips.contents[0].revisions[0]);
    const auto notes = trackTotal * contentsPerTrack * 2 * notesPerRevision;
    const auto mib = [](std::uint64_t bytes) { return static_cast<double>(bytes) / (1024 * 1024); };
    std::printf("%u tracks, %zu contents, %u notes across revisions, %zu placements, %.3f MiB MIDI payload\n",
        trackTotal, project.clips.contents.size(), notes, project.arrangement.size(), mib(notes * sizeof(MidiNote)));
    std::printf("Process RSS MiB: baseline %.3f, document %.3f, with snapshot %.3f\n",
        mib(baseline), mib(built), mib(frozen));
    std::printf("Build %.2f ms, validate and snapshot %.2f ms\n",
        std::chrono::duration<double, std::milli>(checkStart - start).count(),
        std::chrono::duration<double, std::milli>(finish - checkStart).count());
}
}

int main(int argc, char** argv)
{
    if (argc == 2 && juce::String(argv[1]) == "--measure-small")
    {
        measure(4);
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--measure-large")
    {
        measure(32);
        return 0;
    }
    const auto legacy = legacyStyle();
    const auto imported = testLegacyImports(legacy);
    testArrangerParts();
    testDrumAssignment();
    testAssignedSectionTransitions();
    testDocument();
    testFixture(imported);
    testLegacyTrace(legacy, imported);
    testRecordedVoiceCleanup();
    std::puts("PASS: project persistence, immutable clip revisions, linked and independent references, slot validation and scheduler fixture");
    std::puts("PASS: legacy schemas 1/2, original file bytes, silent assignments, exact compatibility audio and section traces, MIDI voice cleanup and recording");
}
