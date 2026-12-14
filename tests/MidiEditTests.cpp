#include "editing/MidiRevisionPlayer.h"
#include "editing/ProjectTimeline.h"
#include <tuple>
#include "CompositionPreview.h"
#include "DeviceRender.h"
#include "ProjectQuit.h"
#include "project/MidiEditService.h"
#include "project/MidiQuantize.h"
#include "project/TakeCommitter.h"
#include "project/ProjectFile.h"
#include "MidiTake.h"
#include "StyleFile.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <numeric>
#include <thread>

#if JUCE_MAC || JUCE_LINUX
#include <sys/resource.h>
#endif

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
using namespace keys::editing;
using namespace keys::project;
namespace engine = keys::engine;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); std::exit(1); } } while (false)

constexpr TrackId track{100};
constexpr BusId master{1};
constexpr ContentId content{4}, fork{6};
constexpr InstanceId first{15}, linked{31};
constexpr RevisionId initial{1};

ProjectDocument projectWith(MidiSource source, std::uint32_t length = 960, bool loop = true)
{
    ProjectDocument result;
    result.master = master;
    result.buses.push_back({master, "Master", {}, 2, {}, {}});
    Track midi;
    midi.id = track;
    midi.name = "MIDI";
    midi.instrument = Instrument::bass;
    midi.chord = ChordMode::legacyBass;
    midi.output = master;
    result.tracks.push_back(midi);
    result.clips.contents.push_back({content, "Clip", initial,
        {std::make_shared<const ClipRevision>(initial, length, std::move(source))}});
    result.clips.instances = {{first, content, 0, length, loop}, {linked, content, 0, length, loop}};
    result.arrangement.push_back({PlacementId{1}, track, first, 0});
    result.scenes.push_back({SceneId{1}, "Main A", SceneRole::main, Quantization::bar, 3840, {}, {},
                             {{track, PlayClip{linked}}}});
    CHECK(result.validate().wasOk());
    return result;
}

ProjectDocument fixture()
{
    return projectWith({{{2, 101, 72, 3, 60, 80}, {7, 263, 132, 5, 64, 90}}, {{20, 125, 0xb2, 64, 127}}});
}

MidiEditTarget target(const MidiEditService& service, InstanceId id = first)
{
    const auto view = service.view(id);
    CHECK(view);
    return view->target;
}

const MidiSource& midi(const ProjectDocument& document, ContentId id = content)
{
    const auto revision = document.clips.current(id);
    CHECK(revision);
    return std::get<MidiSource>(*revision->data);
}

MidiEditResult apply(MidiEditService& service, MidiEdit command, InstanceId id = first)
{
    return service.commit(target(service, id), std::span(&command, 1));
}

void gesturesAndValidation()
{
    auto document = fixture();
    MidiEditService service(document);
    const auto before = service.view(first)->revision;
    const auto start = target(service);
    const auto inserted = apply(service, InsertNote{5, 8, 16, 72, 55});
    CHECK(inserted.status == MidiEditStatus::applied && inserted.target);
    CHECK(midi(document).notes.back().id == 21 && midi(document).notes.back().channel == 16);
    CHECK(service.view(linked)->revision == service.view(first)->revision);
    CHECK(std::get<MidiSource>(*before->data).notes.size() == 2);

    const MidiEdit stale = DeleteNotes{{2}};
    CHECK(service.commit(start, std::span(&stale, 1)).status == MidiEditStatus::staleRevision);
    CHECK(!service.copy(start, std::array<NoteId, 1>{2}));

    const MidiEdit gesture[] {AdjustNotes{{2, 7}, 20, 20, 3, {}},
                              AdjustNotes{{2, 7}, 0, 16, 0, 112}};
    const auto adjusted = service.commit(target(service), gesture);
    CHECK(adjusted.status == MidiEditStatus::applied);
    CHECK(document.clips.find(content)->revisions.size() == 3);
    CHECK(midi(document).notes[0].tick == 121 && midi(document).notes[1].tick == 283);
    CHECK(midi(document).notes[0].length == 88 && midi(document).notes[1].length == 148);
    CHECK(midi(document).notes[0].pitch == 63 && midi(document).notes[1].velocity == 112);
    CHECK(midi(document).events[0].id == 20 && midi(document).events[0].tick == 125 && midi(document).events[0].data2 == 127);

    CHECK(service.undo().status == MidiEditStatus::applied);
    CHECK(target(service).revision > adjusted.target->revision && midi(document).notes[0].tick == 101);
    CHECK(midi(document).notes.size() == 3); // Both completed adjustments were one undo step.
    CHECK(service.redo().status == MidiEditStatus::applied);
    CHECK(midi(document).notes[0].length == 88 && midi(document).notes[1].velocity == 112);
    CHECK(target(service).revision > adjusted.target->revision);

    const auto invalidAgainst = document.clips.current(content);
    for (const auto invalidNote : {InsertNote{0, 1, 0, 60, 30}, InsertNote{0, 1, 17, 60, 30},
                                   InsertNote{2, 0, 1, 60, 4}, InsertNote{959, 2, 1, 60, 3},
                                   InsertNote{1, 2, 1, 128, 3}, InsertNote{1, 2, 1, 60, 128},
                                   InsertNote{1, 2, 1, 60, 0}})
        CHECK(apply(service, invalidNote).status == MidiEditStatus::invalidEdit);

    const MidiEdit invalidGesture[] {DeleteNotes{{21}}, AdjustNotes{{2, 7}, -122, -122}};
    CHECK(service.commit(target(service), invalidGesture).status == MidiEditStatus::invalidEdit);
    CHECK(document.clips.current(content) == invalidAgainst);
    CHECK(apply(service, DeleteNotes{{2, 2}}).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, DeleteNotes{{20}}).status == MidiEditStatus::invalidEdit); // Channel events cannot be removed as notes.
    CHECK(apply(service, AdjustNotes{{2}, 0, 0}).status == MidiEditStatus::noChange);

    CHECK(apply(service, QuantizeNotes{{2, 7}, 120, 100, true}).status == MidiEditStatus::applied);
    CHECK(midi(document).notes[0].tick == 120 && midi(document).notes[1].tick == 240);
    CHECK(midi(document).notes[0].length == 120 && midi(document).notes[1].length == 120);
    CHECK(apply(service, QuantizeNotes{{21}, 120, 50, false}).status == MidiEditStatus::applied);
    CHECK(midi(document).notes[2].tick == 2 && midi(document).notes[2].length == 8);
    CHECK(apply(service, QuantizeNotes{{2}, 0, 100, false}).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, QuantizeNotes{{2}, 120, 101, false}).status == MidiEditStatus::invalidEdit);

    const std::array<NoteId, 2> ids{7, 2};
    const auto clipboard = service.copy(target(service), ids);
    CHECK(clipboard && clipboard->notes[0].tick == 0 && clipboard->notes[1].tick == 120);
    CHECK(apply(service, PasteNotes{*clipboard, 850}).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, PasteNotes{*clipboard, 500}).status == MidiEditStatus::applied);
    CHECK(midi(document).notes[3].tick == 500 && midi(document).notes[4].tick == 620);
    CHECK(midi(document).notes[3].id == 22 && midi(document).notes[4].id == 23);
    CHECK(midi(document).notes[4].channel == 5 && midi(document).notes[4].velocity == 112);
    CHECK(apply(service, DeleteNotes{{22, 23}}).status == MidiEditStatus::applied);
    CHECK(midi(document).notes.size() == 3 && midi(document).events.size() == 1);
    CHECK(service.undo().status == MidiEditStatus::applied && midi(document).notes.size() == 5);
    CHECK(service.redo().status == MidiEditStatus::applied && midi(document).notes.size() == 3);

    const juce::TemporaryFile output(juce::File::getCurrentWorkingDirectory().getChildFile("edit-fixture.keysproject"));
    CHECK(saveProject(output.getFile(), document).wasOk());
    auto loaded = loadProject(output.getFile());
    CHECK(loaded.document);
    auto& reopened = *loaded.document;
    CHECK(reopened.clips.find(content)->revisions.size() == document.clips.find(content)->revisions.size());
    CHECK(midi(reopened).events[0].status == 0xb2 && reopened.clips.midiIdHighWater(content) == 23);
    MidiEditService reedit(reopened);
    CHECK(reedit.undo().status == MidiEditStatus::noChange);
    CHECK(apply(reedit, InsertNote{45, 60, 1, 1, 1}).status == MidiEditStatus::applied && midi(reopened).notes.back().id == 24);
}

void quantizeSwingArithmetic()
{
    struct Case
    {
        std::uint32_t tick, grid;
        unsigned swing, strength;
        std::uint32_t expected, length = 960, duration = 1;
    };
    const Case cases[] {
        {120, 240, 0, 100, 240}, {159, 240, 100, 100, 0}, {160, 240, 100, 100, 320},
        {399, 240, 100, 100, 320}, {400, 240, 100, 100, 480}, {119, 240, 0, 50, 59},
        {121, 240, 0, 50, 181}, {252, 240, 50, 50, 266}, {6, 5, 50, 100, 6},
        {1, 1, 100, 100, 1}, {399, 240, 100, 0, 399},
        {319, 240, 100, 100, 320, 420, 100}, {405, 240, 100, 100, 440, 540, 100},
        {0, 240, 100, 100, 0, 480, 480}
    };
    for (const auto& item : cases)
    {
        auto document = projectWith({{{7, item.tick, item.duration, 2, 60, 90}}}, item.length);
        MidiEditService service(document);
        const auto result = apply(service, QuantizeNotes{{7}, item.grid, item.strength, false, item.swing});
        CHECK(result.status == (item.expected == item.tick ? MidiEditStatus::noChange : MidiEditStatus::applied));
        const auto& note = midi(document).notes.front();
        CHECK(note.tick == item.expected && note.id == 7 && note.length == item.duration);
    }

    for (std::int64_t grid = 1; grid <= 64; ++grid)
        for (const unsigned swing : {0u, 1u, 25u, 50u, 75u, 99u, 100u})
            for (std::int64_t tick = 0; tick < 7 * grid; ++tick)
            {
                const auto offset = (grid * swing + 150) / 300;
                auto best = 10 * grid;
                for (std::int64_t index = -2; index <= 9; ++index)
                {
                    const auto line = index * grid + (index % 2 != 0 ? offset : 0);
                    if (std::abs(line - tick) <= std::abs(best - tick))
                        best = line;
                }
                CHECK(quantizeMidiTick(tick, grid, 100, swing) == best);
                if (swing == 0)
                    for (const unsigned strength : {0u, 50u, 100u})
                    {
                        const auto delta = (((tick + grid / 2) / grid) * grid - tick) * strength;
                        const auto previousSnap = tick + (delta + (delta < 0 ? -50 : 50)) / 100;
                        CHECK(quantizeMidiTick(tick, grid, strength, 0) == previousSnap);
                    }
            }

    constexpr auto limit = std::numeric_limits<std::uint32_t>::max();
    CHECK(quantizeMidiTick(limit - 1, limit, 100, 100) == static_cast<std::int64_t>(limit) + limit / 3);
    CHECK(quantizeMidiTick(limit, limit, 50, 100) == static_cast<std::int64_t>(limit) + (limit / 3 + 1) / 2);
    auto large = projectWith({{{7, limit - 2, 1, 1, 60, 90}}}, limit);
    MidiEditService largeService(large);
    CHECK(apply(largeService, QuantizeNotes{{7}, limit, 100, false, 100}).status == MidiEditStatus::applied);
    CHECK(midi(large).notes.front().tick == limit - 1);
}

void adjustUnorderedIds()
{
    // Persisted vector order is preserved across adjustments. Note and
    // channel-event IDs share a namespace even in an unordered old project.
    auto document = projectWith({{{17, 200, 40, 1, 60, 99}, {2, 100, 20, 2, 72, 80},
                                  {35, 600, 100, 3, 40, 90}},
                                 {{27, 125, 0xb2, 64, 127}, {7, 250, 0xb1, 1, 32}}});
    MidiEditService service(document);
    const auto before = document.clips.current(content);
    for (const auto& ids : {std::vector<NoteId>{17, 99}, std::vector<NoteId>{17, 17}, std::vector<NoteId>{2, 27}})
        CHECK(apply(service, AdjustNotes{ids, 8, 8, 1}).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, AdjustNotes{{17, 2}, 0, -20, 0}).status == MidiEditStatus::invalidEdit);
    CHECK(document.clips.current(content) == before && !service.canUndo());

    CHECK(apply(service, AdjustNotes{{35, 2}, -10, -10, 2}).status == MidiEditStatus::applied);
    const auto moved = document.clips.current(content);
    CHECK(service.view(linked)->revision == moved);
    CHECK(midi(document).notes[0].id == 17 && midi(document).notes[0].tick == 200);
    CHECK(midi(document).notes[1].id == 2 && midi(document).notes[1].tick == 90 && midi(document).notes[1].pitch == 74);
    CHECK(midi(document).notes[2].id == 35 && midi(document).notes[2].tick == 590);
    CHECK(midi(document).events[0].id == 27 && midi(document).events[1].id == 7);
    CHECK(service.undo().status == MidiEditStatus::applied && document.clips.current(content)->data == before->data);
    CHECK(service.redo().status == MidiEditStatus::applied && document.clips.current(content)->data == moved->data);

    auto duplicate = midi(document);
    duplicate.events.back().id = duplicate.notes.front().id;
    CHECK(document.clips.appendRevision(content, std::make_shared<const ClipRevision>(
        RevisionId{99}, moved->length, std::move(duplicate))).failed());
    CHECK(document.clips.midiIdHighWater(content) == 35 && midi(document).events[1].id == 7);
    CHECK(apply(service, InsertNote{42, 12, 1, 64, 85}).status == MidiEditStatus::applied);
    CHECK(midi(document).notes.back().id == 36 && document.validate().wasOk());
}

void quantizeSwingTransaction()
{
    auto document = projectWith({{{2, 101, 72, 3, 60, 80}, {7, 263, 132, 5, 64, 90}, {13, 450, 40, 1, 50, 99}},
                                 {{20, 125, 0xb2, 64, 127}}});
    auto& instance = document.clips.instances.front();
    instance.offset = 80;
    instance.length = 880;
    MidiEditService service(document);
    const auto base = target(service);
    const auto revision = service.view(first)->revision;
    const MidiEdit swing = QuantizeNotes{{7, 2}, 240, 50, false, 100};
    const MidiEdit invalidGesture[]{swing, QuantizeNotes{{2}, 240, 100, false, 101}};
    CHECK(service.commit(base, invalidGesture).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, QuantizeNotes{{2}, 240, 100, true, 100}).status == MidiEditStatus::invalidEdit);
    CHECK(apply(service, QuantizeNotes{{2, 999}, 240, 100, false, 100}).status == MidiEditStatus::invalidEdit);
    CHECK(service.view(first)->revision == revision && !service.canUndo());

    CHECK(service.commit(base, std::span(&swing, 1)).status == MidiEditStatus::applied);
    CHECK(service.view(first)->revision == service.view(linked)->revision);
    const auto& notes = midi(document).notes;
    CHECK(notes[0].id == 2 && notes[0].tick == 50 && notes[0].length == 72);
    CHECK(notes[0].channel == 3 && notes[0].pitch == 60 && notes[0].velocity == 80);
    CHECK(notes[1].id == 7 && notes[1].tick == 292 && notes[1].length == 132);
    CHECK(notes[2].id == 13 && notes[2].tick == 450 && notes[2].length == 40);
    CHECK(midi(document).events[0].id == 20 && midi(document).events[0].status == 0xb2
          && midi(document).events[0].tick == 125 && midi(document).events[0].data1 == 64 && midi(document).events[0].data2 == 127);
    CHECK(instance.offset == 80 && instance.length == 880);
    CHECK(service.commit(base, std::span(&swing, 1)).status == MidiEditStatus::staleRevision);
    CHECK(service.undo().status == MidiEditStatus::applied);
    CHECK(midi(document).notes[0].tick == 101 && midi(document).notes[1].tick == 263);
    const auto undone = service.view(first)->revision;
    CHECK(apply(service, QuantizeNotes{{7, 2}, 240, 0, false, 100}).status == MidiEditStatus::noChange);
    CHECK(service.view(first)->revision == undone && service.canRedo() && !service.canUndo());
    CHECK(service.redo().status == MidiEditStatus::applied);
    CHECK(midi(document).notes[0].tick == 50 && midi(document).notes[1].tick == 292);

    CHECK(service.makeIndependent(target(service, linked), fork).status == MidiEditStatus::applied);
    CHECK(apply(service, QuantizeNotes{{7}, 240, 100, false, 100}, linked).status == MidiEditStatus::applied);
    CHECK(midi(document).notes[1].tick == 292 && midi(document, fork).notes[1].tick == 320);

    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory()
        .getNonexistentChildFile("quantize-swing", ".keysproject"));
    CHECK(saveProject(file.getFile(), document).wasOk());
    const auto loaded = loadProject(file.getFile());
    CHECK(loaded.document);
    CHECK(midi(*loaded.document).notes[0].tick == 50 && midi(*loaded.document).notes[1].tick == 292);
    CHECK(midi(*loaded.document, fork).notes[1].id == 7 && midi(*loaded.document, fork).notes[1].tick == 320);
    CHECK(loaded.document->clips.find(first)->offset == 80 && loaded.document->clips.find(linked)->content == fork);
}

void linkedAndIndependent()
{
    auto document = fixture();
    MidiEditService service(document);
    const auto frozen = document.snapshot();
    CHECK(frozen && frozen->clips.current(content) == service.view(first)->revision);
    CHECK(apply(service, AdjustNotes{{2}, 0, 0, -12, {}}).status == MidiEditStatus::applied);
    CHECK(service.view(linked)->revision == service.view(first)->revision && midi(document).notes[0].pitch == 48);
    CHECK(midi(*frozen).notes[0].pitch == 60);
    const auto previous = target(service, linked);
    CHECK(service.makeIndependent(previous, fork).status == MidiEditStatus::applied);
    CHECK(service.view(linked)->revision->data == service.view(first)->revision->data);
    CHECK(target(service, linked).content == fork);
    CHECK(std::get<PlayClip>(document.scenes[0].slots[0].action).instance == linked);
    const MidiEdit stale = AdjustNotes{{2}, 0, 0, 2};
    CHECK(service.commit(previous, std::span(&stale, 1)).status == MidiEditStatus::staleRevision);
    CHECK(apply(service, AdjustNotes{{2}, 0, 0, 6}, linked).status == MidiEditStatus::applied);
    const auto forkEdited = target(service, linked);
    CHECK(midi(document, fork).notes[0].pitch == 54 && midi(document).notes[0].pitch == 48);

    CHECK(service.undo().status == MidiEditStatus::applied);
    CHECK(target(service, linked).revision > forkEdited.revision && midi(document, fork).notes[0].pitch == 48);
    CHECK(service.undo().status == MidiEditStatus::applied && target(service, linked).content == content);
    CHECK(service.commit(previous, std::span(&stale, 1)).status == MidiEditStatus::staleRevision);
    CHECK(service.redo().status == MidiEditStatus::applied && target(service, linked).content == fork);
    CHECK(service.redo().status == MidiEditStatus::applied && midi(document, fork).notes[0].pitch == 54);
    auto altered = midi(document, fork);
    altered.notes[0].pitch = 56;
    CHECK(document.clips.appendRevision(fork, std::make_shared<const ClipRevision>(RevisionId{40}, 960, altered)).wasOk());
    CHECK(service.undo().status == MidiEditStatus::historyConflict);
}

void recordedTake()
{
    auto style = StyleTimeline::starter();
    style.notes = {{drumsTrack, 3900, 10, 36, 100}, {bassTrack, 3900, 80, 45, 87}};
    const auto originalStyle = style;
    constexpr double epoch = 8000.0;
    MidiTake take({1, 1}, bassTrack, 120);
    take.capture({0, 3, {0x93, 60, 100}, epoch - 1}, epoch);
    take.capture({0, 3, {0x93, 43, 113}, epoch + 10}, epoch);
    take.capture({0, 3, {0x83, 43, 0}, epoch + 190}, epoch);
    CHECK(take.apply(style, 4800));
    CHECK(style.bars[1].recordedTracks == (1u << bassTrack) && style.notes.size() == 2);
    CHECK(style.notes[0] == originalStyle.notes[0] && style.notes[1].tick == 3859 && style.notes[1].length == 346);
    CHECK(style.notes[1].pitch == 43);

    auto document = fixture();
    const TakeDestination destination{track, ContentId{100}, InstanceId{200}, PlacementId{300}, 3840, "Recorded Bass"};
    CHECK(TakeCommitter::importRecordedRange(document, destination, originalStyle, LegacyLane::bass, {1, 1}).status
                   == TakeCommitStatus::empty);
    CHECK(TakeCommitter::commit(document, destination, 960, MidiSource{}).status == TakeCommitStatus::empty);
    CHECK(document.clips.contents.size() == 1);
    const auto encoded = juce::JSON::toString(encodeStyle(style));
    CHECK(TakeCommitter::importRecordedRange(document, destination, style, LegacyLane::bass, {1, 1}).status
                   == TakeCommitStatus::applied);
    CHECK(juce::JSON::toString(encodeStyle(style)) == encoded);
    CHECK(midi(document, destination.content).notes[0].channel == 1 && midi(document, destination.content).notes[0].tick == 19);
    CHECK(midi(document, destination.content).notes[0].velocity == 113 && document.arrangement.back().start == 3840);
    MidiEditService editor(document);
    CHECK(apply(editor, AdjustNotes{{1}, 0, 0, 2}, destination.instance).status == MidiEditStatus::applied);
    CHECK(midi(document, destination.content).notes[0].pitch == 45 && style.notes[1].pitch == 43);

    const TakeDestination native{track, ContentId{101}, InstanceId{201}, PlacementId{301}, 0, "Native MIDI take"};
    CHECK(TakeCommitter::commit(document, native, 960, MidiSource{{{1, 24, 120, 16, 88, 100}}}).status
                   == TakeCommitStatus::applied);
    CHECK(midi(document, native.content).notes[0].channel == 16);
}

void guardRender(MidiRevisionPlayer& player, std::uint32_t frames, MidiBlock& block)
{
    const auto count = heapOperations;
    inCallback = true;
    player.render(frames, block);
    inCallback = false;
    CHECK(count == heapOperations);
}

void playbackHandoff()
{
    auto document = projectWith({{{1, 0, 960, 1, 40, 110}}});
    document.tracks[0].instrument = Instrument::externalMidi;
    document.tracks[0].midiOutput = "Test MIDI";
    const std::array ports{engine::PortBinding{"Test MIDI", 20}};
    engine::PrepareOptions options;
    options.midiPorts = ports;
    engine::AudioEngine renderer(48000);
    auto plan = engine::RenderPlan::prepare(document, options);
    CHECK(renderer.publish(plan.plan) == engine::PublishResult::accepted);

    MidiEditService editor(document);
    MidiRevisionPlayer player(track, first, 48000, 120);
    auto original = PreparedMidiClip::prepare(document, first);
    auto staleSnapshot = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(original) && player.start());
    CHECK(player.activeRevision() == initial);

    std::array<float, 512> left{}, right{};
    MidiBlock block;
    const auto render = [&](unsigned frames, std::span<const engine::TimedEvent> events)
    {
        const auto count = heapOperations;
        inCallback = true;
        const auto result = renderer.process({left.data(), right.data(), frames}, events);
        inCallback = false;
        CHECK(result == engine::ProcessResult::ok && heapOperations == count);
    };
    const auto expectWire = [&](std::uint8_t pitch, bool on, std::uint64_t sample)
    {
        engine::ExternalNote note{};
        CHECK(renderer.readExternal(note) && note.port == 20 && note.pitch == pitch
              && (note.velocity != 0) == on && note.sample == sample);
    };
    engine::Event chord{engine::EventKind::chord};
    chord.chord = 14; // D minor maps the authored E to F.
    CHECK(renderer.post(chord) == engine::PostResult::accepted);
    guardRender(player, 64, block);
    CHECK(block.count == 2 && block.storage[0].event.kind == engine::EventKind::replaceClip);
    const auto oldToken = block.storage[0].event.generation;
    render(64, block.events());
    expectWire(41, true, 0);

    CHECK(apply(editor, AdjustNotes{{1}, 0, 0, 3}).status == MidiEditStatus::applied);
    auto next = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(next));
    CHECK(apply(editor, AdjustNotes{{1}, 0, 0, 1}).status == MidiEditStatus::applied);
    const auto newest = target(editor).revision;
    next = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(next)); // Supersedes the intermediate revision.
    CHECK(!player.publish(staleSnapshot) && staleSnapshot);

    unsigned position = 64;
    while (position < 23980)
    {
        const auto frames = std::min(512u, 23980u - position);
        guardRender(player, frames, block);
        CHECK(block.count == 0 && player.activeRevision() == initial);
        render(frames, block.events());
        position += frames;
    }
    chord.chord = 5; // A chord change never changes the stored pitch of the note to release.
    CHECK(renderer.post(chord) == engine::PostResult::accepted);
    guardRender(player, 64, block);
    CHECK(player.activeRevision() == newest && block.count == 2 && block.storage[0].frame == 20);
    CHECK(block.storage[0].event.generation != oldToken && block.storage[1].event.pitch == 44);
    const engine::TimedEvent events[] {block.storage[0], block.storage[1],
        {21, {engine::EventKind::clipOff, track, 0, oldToken, 1, 1, 40, 0}}};
    render(64, events);
    expectWire(41, false, 24000);
    expectWire(49, true, 24000);
    engine::ExternalNote extra{};
    CHECK(!renderer.readExternal(extra)); // The stale release cannot cut the new note.
    const auto retired = player.collectRetired();
    CHECK(retired && retired->revisionId() == initial);
    player.stop();
    guardRender(player, 64, block);
    CHECK(block.count == 1 && block.storage[0].event.generation == 0);
    render(64, block.events());
    expectWire(49, false, 24044);
}

void deletionReleasesLoopNote()
{
    auto document = projectWith({{{1, 0, 960, 1, 60, 110}}});
    document.tracks[0].instrument = Instrument::externalMidi;
    document.tracks[0].chord = ChordMode::fixed;
    document.tracks[0].midiOutput = "Test MIDI";
    const std::array ports{engine::PortBinding{"Test MIDI", 20}};
    engine::PrepareOptions options;
    options.midiPorts = ports;
    engine::AudioEngine engine(48000);
    auto plan = engine::RenderPlan::prepare(document, options);
    CHECK(engine.publish(plan.plan) == engine::PublishResult::accepted);
    MidiEditService editor(document);
    MidiRevisionPlayer player(track, first, 48000, 120);
    auto prepared = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(prepared) && player.start());
    MidiBlock block;
    std::array<float, 512> left{}, right{};
    const auto render = [&](unsigned frames)
    {
        guardRender(player, frames, block);
        const auto count = heapOperations;
        inCallback = true;
        const auto rendered = engine.process({left.data(), right.data(), frames}, block.events());
        inCallback = false;
        CHECK(rendered == engine::ProcessResult::ok && count == heapOperations);
    };
    render(64);
    engine::ExternalNote note{};
    CHECK(engine.readExternal(note) && note.pitch == 60 && note.velocity != 0 && note.sample == 0);
    CHECK(apply(editor, DeleteNotes{{1}}).status == MidiEditStatus::applied);
    prepared = PreparedMidiClip::prepare(document, first);
    CHECK(prepared && prepared->eventCount() == 0 && player.publish(prepared));
    for (unsigned position = 64; position < 24000;)
    {
        const auto count = std::min(512u, 24000u - position);
        render(count);
        CHECK(!engine.readExternal(note) && player.activeRevision() == initial);
        position += count;
    }
    render(512);
    CHECK(player.playing() && player.activeRevision() == target(editor).revision);
    CHECK(engine.readExternal(note) && note.pitch == 60 && note.velocity == 0 && note.sample == 24000);
    CHECK(!engine.readExternal(note)); // Empty revision emits no replacement onset.
    player.stop();
    render(512);
    CHECK(!engine.readExternal(note));
}

void oneShotAndTrim()
{
    auto document = projectWith({{{1, 0, 960, 2, 60, 110}}}, 960, false);
    MidiEditService editor(document);
    MidiRevisionPlayer player(track, first, 44100, 137);
    auto prepared = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(prepared) && !player.playing());
    CHECK(apply(editor, AdjustNotes{{1}, 0, 0, 1}).status == MidiEditStatus::applied);
    const auto firstLaunch = target(editor).revision;
    prepared = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(prepared) && player.start() && player.activeRevision() == firstLaunch);
    MidiBlock block;
    guardRender(player, 64, block);
    CHECK(block.count == 2 && block.storage[1].event.pitch == 61);

    CHECK(apply(editor, AdjustNotes{{1}, 0, 0, 2}).status == MidiEditStatus::applied);
    const auto nextLaunch = target(editor).revision;
    prepared = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(prepared));
    unsigned elapsed = 64;
    while (elapsed < 19314)
    {
        const auto frames = std::min(512u, 19314u - elapsed);
        guardRender(player, frames, block);
        CHECK(player.activeRevision() == firstLaunch && block.count == 0);
        elapsed += frames;
    }
    guardRender(player, 64, block);
    CHECK(!player.playing() && player.activeRevision() == RevisionId{});
    CHECK(block.count == 1 && block.storage[0].frame == 0 && block.storage[0].event.generation == 0);
    CHECK(player.start() && player.activeRevision() == nextLaunch);
    guardRender(player, 64, block);
    CHECK(block.count == 2 && block.storage[1].event.pitch == 63);

    auto trimmed = projectWith({{{1, 30, 90, 16, 66, 90}, {2, 200, 60, 1, 68, 100}}});
    trimmed.clips.instances[0].offset = 60;
    trimmed.clips.instances[0].length = 120;
    MidiRevisionPlayer trim(track, first, 48000, 120);
    prepared = PreparedMidiClip::prepare(trimmed, first);
    CHECK(prepared && prepared->eventCount() == 2 && trim.publish(prepared) && trim.start());
    guardRender(trim, 1, block);
    CHECK(block.count == 2 && block.storage[1].frame == 0 && block.storage[1].event.channel == 16);
}

void boundedHandoff()
{
    auto document = projectWith({{{1, 0, 4, 1, 40, 100}}}, 4);
    MidiRevisionPlayer player(track, first, 48000, 120);
    MidiBlock block;
    auto clip = PreparedMidiClip::prepare(document, first);
    CHECK(player.publish(clip) && player.start());
    for (std::size_t i = 1; i < MidiRevisionPlayer::liveCapacity; ++i)
    {
        clip = PreparedMidiClip::prepare(document, first);
        CHECK(player.publish(clip));
        guardRender(player, 100, block);
        guardRender(player, 1, block);
    }
    clip = PreparedMidiClip::prepare(document, first);
    CHECK(!player.publish(clip) && clip);
    for (std::size_t i = 1; i < MidiRevisionPlayer::liveCapacity; ++i)
        CHECK(player.collectRetired());
    CHECK(!player.collectRetired() && player.publish(clip));

    MidiSource dense;
    for (std::uint32_t id = 1; id < 1150; ++id)
        dense.notes.push_back({id, 0, 4, 1, 40, 100});
    auto burst = projectWith(std::move(dense), 4);
    MidiRevisionPlayer overflow(track, first, 48000, 120);
    clip = PreparedMidiClip::prepare(burst, first);
    CHECK(overflow.publish(clip) && overflow.start());
    guardRender(overflow, 64, block);
    CHECK(block.overflow && !overflow.playing() && block.count == block.storage.size());
    CHECK(block.storage.back().event.kind == engine::EventKind::replaceClip && block.storage.back().event.generation == 0);
}

void projectQuit()
{
    using Quit = keys::ProjectQuit;
    using Action = Quit::Action;
    using Choice = Quit::Choice;

    Quit clean;
    CHECK(clean.request(true) == Action::wait);
    CHECK(clean.request(false) == Action::quit);
    CHECK(clean.request(false) == Action::wait);

    Quit dirty;
    dirty.modified();
    CHECK(dirty.request(false) == Action::confirm);
    CHECK(dirty.request(false) == Action::wait);
    CHECK(dirty.choose(Choice::cancel) == Action::wait && dirty.hasChanges());
    CHECK(dirty.request(false) == Action::confirm);
    CHECK(dirty.choose(Choice::discard) == Action::quit);

    Quit saving;
    saving.modified();
    CHECK(saving.request(false) == Action::confirm && saving.choose(Choice::save) == Action::save);
    CHECK(saving.choose(Choice::save) == Action::wait && saving.request(false) == Action::wait);
    CHECK(saving.saved(false) == Action::wait && saving.hasChanges()); // Failed write
    CHECK(saving.request(false) == Action::confirm && saving.choose(Choice::save) == Action::save);
    CHECK(saving.saved(false) == Action::wait && saving.hasChanges()); // Cancelled Save As
    CHECK(saving.request(false) == Action::confirm && saving.choose(Choice::save) == Action::save);
    CHECK(saving.saved(true) == Action::wait && saving.hasChanges()); // Still dirty
    CHECK(saving.request(false) == Action::confirm && saving.choose(Choice::save) == Action::save);
    saving.markClean();
    CHECK(saving.saved(true) == Action::quit && !saving.hasChanges());

    auto document = fixture();
    MidiEditService service(document);
    Quit edit;
    const auto record = [&](const MidiEditResult& result)
    {
        CHECK(result.status == MidiEditStatus::applied);
        edit.modified();
    };
    record(apply(service, DeleteNotes{{2}}));
    CHECK(edit.hasChanges());
    edit.markClean();
    CHECK(!edit.hasChanges());
    record(service.undo());
    CHECK(edit.hasChanges());
    edit.markClean();
    record(service.redo());
    CHECK(edit.hasChanges());
}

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

void desktopRenderLifecycle()
{
    juce::CriticalSection callbackLock;
    LiveControls legacy;
    keys::DeviceRender router(callbackLock, legacy);
    PreviewTestDevice device;
    auto document = projectWith({{{1, 0, 480, 1, 40, 100}}}, 960);
    keys::CompositionPreview preview(legacy, track, first, 48000, 120, 960, true);
    juce::String error;
    CHECK(preview.prepare(document, first, Instrument::bass, error));

    constexpr auto maxFrames = static_cast<int>(engine::maxFrames);
    std::array<float, maxFrames + 3> left{}, right{}, extra{};
    float* outputs[] = {left.data(), right.data(), extra.data()};
    const auto render = [&](int frames, bool expectedAudio)
    {
        left.fill(42);
        right.fill(42);
        extra.fill(42);
        const auto before = heapOperations;
        {
            const juce::ScopedLock guard(callbackLock); // JUCE holds this around its callback.
            inCallback = true;
            router.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 3, frames, {});
            inCallback = false;
        }
        const auto hasAudio = [&](const auto& channel)
        {
            return std::any_of(channel.begin(), channel.begin() + frames, [](float value) { return value != 0; });
        };
        CHECK(heapOperations == before);
        CHECK(hasAudio(left) == expectedAudio && hasAudio(right) == expectedAudio && !hasAudio(extra));
        CHECK(left[frames] == 42 && right[frames] == 42 && extra[frames] == 42);
    };

    router.setPreview(&preview);
    CHECK(!preview.playing());
    render(64, false);
    router.audioDeviceAboutToStart(&device);
    CHECK(router.sampleRate() == 48000 && preview.playing());
    for (const auto frames : {64, maxFrames - 1, maxFrames, maxFrames + 1})
        render(frames, true);

    // Recording takes precedence and interrupts preview without allowing a resume.
    legacy.recording.store(1);
    render(64, false);
    CHECK(!preview.playing());
    legacy.recording.store(0);
    render(64, false);

    for (const auto frames : {64, 512, 2048})
    {
        router.audioDeviceStopped();
        CHECK(router.sampleRate() == 0 && !preview.playing());
        render(64, false);
        device.frames = frames;
        router.audioDeviceAboutToStart(&device);
        CHECK(preview.playing() && preview.position() == 0);
        render(64, true);
    }

    router.audioDeviceStopped();
    device.rate = 44100;
    router.audioDeviceAboutToStart(&device);
    CHECK(router.sampleRate() == 44100 && !preview.playing());
    render(64, false);
    router.setPreview(nullptr);
    router.audioDeviceStopped();
    device.frames = 0;
    router.audioDeviceAboutToStart(&device);
    CHECK(router.sampleRate() == 0);
    render(64, false);

    device.rate = 48000;
    device.frames = 512;
    router.audioDeviceAboutToStart(&device);
    auto ownedPreview = std::make_unique<keys::CompositionPreview>(legacy, track, first, 48000, 120, 960, true);
    CHECK(ownedPreview->prepare(document, first, Instrument::bass, error));
    router.setPreview(ownedPreview.get());

    std::atomic<bool> rendered {false}, detached {false};
    std::thread audio([&]
    {
        {
            const juce::ScopedLock guard(callbackLock);
            router.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 3, 64, {});
        }
        rendered.store(true, std::memory_order_release);
        for (int block = 0; block < 128 && !detached.load(std::memory_order_acquire); ++block)
        {
            const juce::ScopedLock guard(callbackLock);
            router.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 3, 64, {});
        }
        while (!detached.load(std::memory_order_acquire))
            std::this_thread::yield();
        render(64, false);
    });
    while (!rendered.load(std::memory_order_acquire))
        std::this_thread::yield();
    router.setPreview(nullptr);
    ownedPreview.reset();
    detached.store(true, std::memory_order_release);
    audio.join();
    router.audioDeviceStopped();
}

void rapidEdits()
{
    MidiSource source;
    for (std::uint32_t id = 1; id <= 4096; ++id)
        source.notes.push_back({id, (id - 1) * 12, 8, 1, 60, 100});
    auto document = projectWith(std::move(source), 61440);
    MidiEditService service(document);
    const auto saved = service.view(first)->revision;
    const auto stale = target(service);
    for (unsigned i = 0; i < 160; ++i)
        CHECK(apply(service, AdjustNotes{{1, 100, 3000}, 0, 0, 0, 80 + static_cast<int>(i % 2)}).status
                   == MidiEditStatus::applied);
    const auto compiled = PreparedMidiClip::prepare(document, first);
    CHECK(compiled && compiled->eventCount() == 8192);
    CHECK(std::get<MidiSource>(*saved->data).notes[0].velocity == 100);
    const MidiEdit invalidated = DeleteNotes{{4096}};
    CHECK(service.commit(stale, std::span(&invalidated, 1)).status == MidiEditStatus::staleRevision);
    for (std::size_t i = 0; i < MidiEditService::undoLimit; ++i)
        CHECK(service.undo().status == MidiEditStatus::applied);
    CHECK(service.undo().status == MidiEditStatus::noChange);
    for (std::size_t i = 0; i < MidiEditService::undoLimit; ++i)
        CHECK(service.redo().status == MidiEditStatus::applied);

    auto tiny = projectWith({{{1, 0, 4, 1, 40, 110}}}, 4);
    MidiRevisionPlayer player(track, first, 48000, 120);
    auto pending = PreparedMidiClip::prepare(tiny, first);
    CHECK(player.publish(pending) && player.start());
    std::atomic<bool> done{false};
    std::atomic<unsigned> count{0};
    std::jthread rendering([&]
    {
        MidiBlock output;
        while (!done.load(std::memory_order_acquire))
        {
            guardRender(player, 64, output);
            count.fetch_add(1, std::memory_order_relaxed);
            std::this_thread::yield();
        }
    });
    MidiEditService edits(tiny);
    for (unsigned i = 0; i < 300; ++i)
    {
        CHECK(apply(edits, AdjustNotes{{1}, 0, 0, 0, 70 + static_cast<int>(i % 2)}).status == MidiEditStatus::applied);
        pending = PreparedMidiClip::prepare(tiny, first);
        while (!player.publish(pending))
        {
            player.collectRetired();
            std::this_thread::yield();
        }
        player.collectRetired();
    }
    done.store(true, std::memory_order_release);
    rendering.join();
    CHECK(count.load() > 0);
    MidiBlock block;
    for (int i = 0; i < 3; ++i)
        guardRender(player, 64, block);
    CHECK(player.activeRevision() == target(edits).revision);
}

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

template <std::size_t N>
void printTimes(const char* label, std::array<double, N>& times)
{
    double total = 0;
    for (const auto t : times)
        total += t;
    std::sort(times.begin(), times.end());
    std::printf("%s,%.3f,%.3f,%.3f\n", label, total / N, times[(N * 95 + 99) / 100 - 1], times.back());
}

void benchmarkQuantize(const char* label, std::vector<NoteId> ids, unsigned swing = 0)
{
    using Clock = std::chrono::steady_clock;
    using Micros = std::chrono::duration<double, std::micro>;
    constexpr unsigned count = 4096, warmup = 16, samples = 64;
    MidiSource source;
    for (NoteId id = 1; id <= count; ++id)
        source.notes.push_back({id, (id - 1) * 12 + 5, 8, 1, 60, 100});
    auto document = projectWith(std::move(source), 61440);
    MidiEditService service(document);
    const MidiEdit operation = QuantizeNotes{std::move(ids), 240, 100, false, swing};
    std::array<double, samples> editTimes{}, prepareTimes{};

    for (unsigned i = 0; i < warmup + samples; ++i)
    {
        const auto expected = target(service);
        const auto start = Clock::now();
        const auto edited = service.commit(expected, std::span(&operation, 1));
        const auto afterEdit = Clock::now();
        const auto prepared = PreparedMidiClip::prepare(document, first);
        const auto afterPrepare = Clock::now();
        CHECK(edited.status == MidiEditStatus::applied && prepared && prepared->eventCount() == count * 2);
        if (i >= warmup)
        {
            editTimes[i - warmup] = Micros(afterEdit - start).count();
            prepareTimes[i - warmup] = Micros(afterPrepare - afterEdit).count();
        }
        CHECK(service.undo().status == MidiEditStatus::applied);
    }

    const auto expected = target(service);
    heapOperations = 0;
    inCallback = true; // Reuse the fixture's C++ heap counter for one untimed control-side sample.
    const auto edited = service.commit(expected, std::span(&operation, 1));
    const auto editHeap = heapOperations;
    const auto prepared = PreparedMidiClip::prepare(document, first);
    inCallback = false;
    CHECK(edited.status == MidiEditStatus::applied && prepared);
    std::printf("%s\n", label);
    printTimes("quantize validation/commit", editTimes);
    printTimes("prepare MIDI playback snapshot", prepareTimes);
    std::printf("C++ heap operations edit/prepare,%u,%u\n", editHeap, heapOperations - editHeap);
    std::printf("peak RSS MiB,%.2f\n", peakRam());
}

void benchmark()
{
    using Clock = std::chrono::steady_clock;
    using Micros = std::chrono::duration<double, std::micro>;
    constexpr unsigned count = 4096, edits = 64, frames = 256, blocks = 2048;
    const auto baselineRam = peakRam();
    MidiSource source;
    for (std::uint32_t id = 1; id <= count; ++id)
        source.notes.push_back({id, (id - 1) * 12, 8, 1, 60, 100});
    auto document = projectWith(std::move(source), 61440);
    MidiEditService service(document);

    std::array<double, edits> editTimes{}, prepareTimes{};
    for (unsigned i = 0; i < edits; ++i)
    {
        const auto start = Clock::now();
        CHECK(apply(service, AdjustNotes{{1, 400, 4000}, 0, 0, 0, 70 + static_cast<int>(i % 2)}).status
              == MidiEditStatus::applied);
        const auto edited = Clock::now();
        const auto compiled = PreparedMidiClip::prepare(document, first);
        const auto finished = Clock::now();
        CHECK(compiled && compiled->eventCount() == count * 2);
        editTimes[i] = Micros(edited - start).count();
        prepareTimes[i] = Micros(finished - edited).count();
    }
    const auto beforeFreeze = Clock::now();
    const auto frozen = document.snapshot();
    const auto freeze = Micros(Clock::now() - beforeFreeze).count();
    CHECK(frozen && frozen->clips.current(content)->data == document.clips.current(content)->data);
    const auto peakEditRam = peakRam();

    // Feed identical event blocks to the engine in each run. In the baseline,
    // events are prepared in advance outside the timed section.
    MidiRevisionPlayer precomputed(track, first, 48000, 120), livePlayer(track, first, 48000, 120);
    auto compiled = PreparedMidiClip::prepare(document, first);
    CHECK(precomputed.publish(compiled) && precomputed.start());
    compiled = PreparedMidiClip::prepare(document, first);
    CHECK(livePlayer.publish(compiled) && livePlayer.start());
    std::vector<std::vector<engine::TimedEvent>> offline;
    offline.reserve(blocks);
    MidiBlock block;
    for (unsigned i = 0; i < blocks; ++i)
    {
        precomputed.render(frames, block);
        CHECK(!block.overflow);
        const auto events = block.events();
        offline.emplace_back(events.begin(), events.end());
    }

    engine::AudioEngine baseline(48000), combined(48000);
    auto basePlan = engine::RenderPlan::prepare(document);
    auto livePlan = engine::RenderPlan::prepare(document);
    CHECK(baseline.publish(basePlan.plan) == engine::PublishResult::accepted);
    CHECK(combined.publish(livePlan.plan) == engine::PublishResult::accepted);
    std::array<float, frames> baseLeft{}, baseRight{}, liveLeft{}, liveRight{};
    engine::MeterFrame meter;
    std::array<double, blocks - 32> baseTimes{}, combinedTimes{};
    for (unsigned i = 0; i < blocks; ++i)
    {
        auto start = Clock::now();
        CHECK(baseline.process({baseLeft.data(), baseRight.data(), frames}, offline[i]) == engine::ProcessResult::ok);
        const auto baseElapsed = Micros(Clock::now() - start).count();
        baseline.readMeter(meter);

        start = Clock::now();
        livePlayer.render(frames, block);
        CHECK(combined.process({liveLeft.data(), liveRight.data(), frames}, block.events()) == engine::ProcessResult::ok);
        const auto combinedElapsed = Micros(Clock::now() - start).count();
        combined.readMeter(meter);
        CHECK(baseLeft == liveLeft && baseRight == liveRight);
        if (i >= 32)
        {
            baseTimes[i - 32] = baseElapsed;
            combinedTimes[i - 32] = combinedElapsed;
        }
    }
    std::puts("measurement,mean_us,p95_us,worst_us");
    printTimes("three-note gesture on 4096-note clip", editTimes);
    printTimes("prepare MIDI playback snapshot", prepareTimes);
    printTimes("engine only", baseTimes);
    printTimes("engine plus clip player", combinedTimes);
    std::printf("validated project snapshot,%.3f us\n", freeze);
    std::printf("retained MIDI note payload,%.2f MiB\n", count * (edits + 1) * sizeof(MidiNote) / (1024.0 * 1024.0));
    std::printf("peak RSS baseline,%.2f MiB\npeak RSS after edits and freeze,%.2f MiB\n", baselineRam, peakEditRam);
}
ProjectDocument arrangementFixture()
{
    auto project = projectWith({{{1, 0, 240, 1, 60, 100}, {2, 240, 720, 1, 60, 110}}, {}});
    project.clips.instances[0].offset = 120;
    project.clips.instances[0].length = 840;
    auto second = project.tracks.front();
    second.id = TrackId{101};
    project.tracks.push_back(second);
    project.arrangement.push_back({PlacementId{2}, second.id, linked, 480});
    project.arrangement.push_back({PlacementId{3}, track, linked, 840});
    return project;
}

std::uint64_t arrangementSample(std::uint64_t tick, unsigned rate, unsigned bpm)
{
    return (tick * rate * 60 + 960 * bpm - 1) / (960 * bpm);
}

using TraceEvent = std::tuple<std::uint64_t, engine::EventKind, unsigned, std::uint64_t>;
using ArrangementTrace = std::array<std::vector<TraceEvent>, 2>;

ProjectTimeline::RenderResult renderTimeline(ProjectTimeline& timeline, unsigned frames,
                                              std::span<ProjectTimeline::TrackBlock> output)
{
    heapOperations = 0;
    inCallback = true;
    const auto result = timeline.render(frames, output);
    inCallback = false;
    CHECK(heapOperations == 0);
    return result;
}

ArrangementTrace traceArrangement(ProjectTimeline& timeline, unsigned frames, std::uint64_t until)
{
    std::array<ProjectTimeline::TrackBlock, 2> storage;
    ArrangementTrace trace;
    while (timeline.playing() && timeline.samplePosition() < until)
    {
        const auto start = timeline.samplePosition();
        CHECK(renderTimeline(timeline, frames, storage) == ProjectTimeline::RenderResult::ok);
        for (std::size_t i = 0; i < storage.size(); ++i)
        {
            CHECK(storage[i].track == TrackId{100u + static_cast<unsigned>(i)});
            for (const auto& timed : storage[i].midi.events())
            {
                CHECK(timed.frame < frames && timed.event.track == storage[i].track);
                if (start + timed.frame < until)
                    trace[i].emplace_back(start + timed.frame, timed.event.kind, timed.event.note, timed.event.generation);
            }
        }
    }
    return trace;
}

void arrangementTiming()
{
    using Kind = engine::EventKind;
    for (const unsigned rate : {44100u, 48000u})
    {
        ArrangementTrace reference;
        for (const unsigned frames : {128u, 256u, 512u})
        {
            auto prepared = ProjectTimeline::prepare(arrangementFixture(), rate, 137);
            CHECK(prepared.timeline && prepared.timeline->trackCount() == 2 && prepared.timeline->endTick() == 1800);
            auto& timeline = *prepared.timeline;
            CHECK(timeline.start() && !timeline.seek(60) && !timeline.setLoop(0, 900));
            const auto trace = traceArrangement(timeline, frames, 100000);
            const auto sample = [&](std::uint64_t tick) { return arrangementSample(tick, rate, 137); };
            const auto& top = trace[0];
            const auto& other = trace[1];
            CHECK(top.size() == 10 && other.size() == 5 && !timeline.playing());
            CHECK((top[1] == TraceEvent{0, Kind::clipOn, 1, 1}));
            CHECK(std::get<0>(top[2]) == sample(120) && std::get<1>(top[2]) == Kind::clipOff);
            CHECK(std::get<0>(top[3]) == sample(120) && std::get<1>(top[3]) == Kind::clipOn);
            CHECK(std::get<0>(top[4]) == sample(840) && std::get<3>(top[4]) == 0);
            CHECK(std::get<0>(top[9]) == sample(1800) && std::get<3>(top[9]) == 0);
            CHECK(std::get<0>(other[1]) == sample(480) && std::get<1>(other[1]) == Kind::clipOn && std::get<2>(other[1]) == 1);
            if (frames == 128)
                reference = trace;
            else
                CHECK(reference == trace);

            CHECK(timeline.seek(60) && timeline.start());
            const auto sought = traceArrangement(timeline, frames, 100000);
            CHECK(std::get<0>(sought[0][0]) == sample(120) && std::get<1>(sought[0][0]) == Kind::replaceClip);
            CHECK(std::get<2>(sought[0][1]) == 2 && std::get<1>(sought[0][1]) == Kind::clipOn);

            CHECK(timeline.seek(0) && timeline.setLoop(0, 961) && timeline.start());
            const auto looped = traceArrangement(timeline, frames, sample(961ull * 400));
            std::size_t cycles = 0;
            for (const auto& [at, kind, note, generation] : looped[0])
                if (kind == Kind::clipOn && note == 1 && at == sample(961ull * cycles))
                    ++cycles;
            CHECK(cycles == 400);
            timeline.stop();
            CHECK(timeline.needsCleanup() && !timeline.start());
            std::array<ProjectTimeline::TrackBlock, 2> output;
            CHECK(renderTimeline(timeline, frames, output) == ProjectTimeline::RenderResult::ok);
            CHECK(!timeline.needsCleanup());
            for (const auto& route : output)
                for (const auto& event : route.midi.events())
                    CHECK(event.frame == 0 && event.event.kind == Kind::replaceClip && event.event.generation == 0);
        }
    }
}

void arrangementExactBoundary()
{
    using Kind = engine::EventKind;
    auto project = projectWith({{{1, 0, 128, 2, 60, 100}}, {}}, 128);
    auto prepared = ProjectTimeline::prepare(project, 48000, 125); // Exactly 24 frames/tick.
    CHECK(prepared.timeline && prepared.timeline->start());
    auto& timeline = *prepared.timeline;
    std::array<ProjectTimeline::TrackBlock, 1> output;
    for (int block = 0; block < 6; ++block)
    {
        CHECK(renderTimeline(timeline, 512, output) == ProjectTimeline::RenderResult::ok);
        CHECK(output[0].midi.count == (block == 0 ? 2u : 0u));
    }
    CHECK(timeline.samplePosition() == 3072);
    CHECK(renderTimeline(timeline, 512, output) == ProjectTimeline::RenderResult::ok);
    CHECK(!timeline.playing() && output[0].midi.count == 1);
    const auto cleanup = output[0].midi.events().front();
    CHECK(cleanup.frame == 0 && cleanup.event.kind == Kind::replaceClip && cleanup.event.generation == 0);

    const auto far = std::numeric_limits<std::uint32_t>::max() - 128;
    project.arrangement.front().start = far;
    prepared = ProjectTimeline::prepare(project, 48000, 125);
    CHECK(prepared.timeline && prepared.timeline->seek(far) && prepared.timeline->start());
    CHECK(prepared.timeline->samplePosition() == std::uint64_t{far} * 24);
    CHECK(renderTimeline(*prepared.timeline, 512, output) == ProjectTimeline::RenderResult::ok);
    CHECK(output[0].midi.count == 2 && output[0].midi.storage[1].frame == 0);
}

void arrangementErrors()
{
    auto project = arrangementFixture();
    project.arrangement.back().start = 839;
    CHECK(ProjectTimeline::prepare(project, 48000, 120).error.contains("Overlapping"));
    project.arrangement.back().start = std::numeric_limits<std::uint32_t>::max();
    CHECK(ProjectTimeline::prepare(project, 48000, 120).error.contains("tick range"));
    CHECK(!ProjectTimeline::prepare(project, 0, 120).timeline);
    CHECK(!ProjectTimeline::prepare(project, 48000, 0).timeline);

    MidiSource dense;
    for (unsigned i = 1; i <= 1024; ++i)
        dense.notes.push_back({i, 0, 120, 1, 60, 100});
    project = projectWith(std::move(dense));
    auto independent = project.tracks.front();
    independent.id = TrackId{101};
    project.tracks.push_back(independent);
    project.clips.contents.push_back({fork, "Independent", initial,
        {std::make_shared<const ClipRevision>(initial, 960, MidiSource{{{1, 0, 120, 1, 60, 100}}, {}})}});
    project.clips.instances[1].content = fork;
    project.arrangement.push_back({PlacementId{2}, independent.id, linked, 0});
    auto prepared = ProjectTimeline::prepare(project, 48000, 120);
    CHECK(prepared.timeline && prepared.timeline->start());
    std::array<ProjectTimeline::TrackBlock, 2> output;
    CHECK(renderTimeline(*prepared.timeline, 0, output) == ProjectTimeline::RenderResult::invalidBlock);
    CHECK(renderTimeline(*prepared.timeline, 1025, output) == ProjectTimeline::RenderResult::invalidBlock);
    CHECK(renderTimeline(*prepared.timeline, 128, {}) == ProjectTimeline::RenderResult::invalidBlock);
    CHECK(renderTimeline(*prepared.timeline, 128, output) == ProjectTimeline::RenderResult::eventOverflow);
    CHECK(output[0].midi.overflow && output[0].midi.count == 1
          && output[0].midi.storage[0].event.kind == engine::EventKind::replaceClip);
    CHECK(!output[1].midi.overflow && output[1].midi.count == 2
          && output[1].midi.storage[1].event.kind == engine::EventKind::clipOn);
    CHECK(renderTimeline(*prepared.timeline, 128, output) == ProjectTimeline::RenderResult::ok);
    CHECK(!output[0].midi.overflow && output[0].midi.count == 0);
}

void arrangementBenchmark()
{
    MidiSource source;
    for (unsigned tick = 0; tick < 3840; tick += 30)
        source.notes.push_back({tick + 1, tick, 15, 1, 60, 100});
    auto project = projectWith(std::move(source), 3840);
    for (unsigned i = 1; i < 8; ++i)
    {
        auto next = project.tracks.front();
        next.id = TrackId{100 + i};
        project.tracks.push_back(next);
        project.arrangement.push_back({PlacementId{i + 1}, next.id, first, i});
    }
    std::vector<ProjectTimeline::TrackBlock> output(8);
    for (const unsigned rate : {44100u, 48000u})
        for (const unsigned frames : {128u, 256u, 512u})
        {
            auto prepared = ProjectTimeline::prepare(project, rate, 137);
            CHECK(prepared.timeline && prepared.timeline->setLoop(0, 3840) && prepared.timeline->start());
            std::array<double, 20000> times;
            for (auto& time : times)
            {
                const auto start = std::chrono::steady_clock::now();
                CHECK(renderTimeline(*prepared.timeline, frames, output) == ProjectTimeline::RenderResult::ok);
                time = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            }
            std::sort(times.begin(), times.end());
            std::printf("%u Hz/%u frames p50 %.3f p95 %.3f p99 %.3f max %.3f us\n",
                rate, frames, times[9999], times[18999], times[19799], times.back());
        }
}

}

int main(int argc, char** argv)
{
    if (argc == 2 && juce::String(argv[1]) == "--bench-quantize")
    {
        std::puts("measurement,mean_us,p95_us,worst_us");
        benchmarkQuantize("straight three-note", {2, 401, 4001});
        benchmarkQuantize("swung three-note", {2, 401, 4001}, 100);
        std::vector<NoteId> all(4096);
        std::iota(all.begin(), all.end(), NoteId{1});
        benchmarkQuantize("swung 4096-note", std::move(all), 100);
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--bench")
    {
        benchmark();
        return 0;
    }
    if (argc == 2 && juce::String(argv[1]) == "--bench-arrangement")
    {
        arrangementBenchmark();
        return 0;
    }
    arrangementTiming();
    arrangementExactBoundary();
    arrangementErrors();
    gesturesAndValidation();
    adjustUnorderedIds();
    quantizeSwingArithmetic();
    quantizeSwingTransaction();
    linkedAndIndependent();
    recordedTake();
    playbackHandoff();
    deletionReleasesLoopNote();
    oneShotAndTrim();
    boundedHandoff();
    rapidEdits();
    projectQuit();
    desktopRenderLifecycle();
    std::puts("PASS: grouped MIDI edits, quantization, clipboard, stale revisions, undo/redo, linked and independent clips, save/reopen, take conversion");
    std::puts("PASS: sample-offset loop adoption, one-shot retention, note cleanup with chords, bounded rapid handoffs and zero callback heap operations");
}
