#include "Composition.h"
#include "engine/TrackEdits.h"
#include <limits>

namespace keys
{
namespace
{
using namespace project;
using juce::String;
using juce::var;
using juce::Result;

var object(std::initializer_list<std::pair<const char*, var>> fields)
{
    var result(new juce::DynamicObject());
    for (const auto& [key, value] : fields)
        result.getDynamicObject()->setProperty(key, value);
    return result;
}

template <typename Id>
var num(Id value) { return static_cast<juce::int64>(value); }

std::optional<std::uint32_t> number(const var& value)
{
    if (!value.isInt() && !value.isInt64())
        return {};
    const auto integer = static_cast<juce::int64>(value);
    if (integer < 0 || integer > std::numeric_limits<std::uint32_t>::max())
        return {};
    return static_cast<std::uint32_t>(integer);
}

template <typename Id>
Id id(const var& value) { return static_cast<Id>(number(value).value_or(0)); }

std::optional<int> delta(const var& value)
{
    if (!value.isInt() && !value.isInt64())
        return {};
    const auto n = static_cast<juce::int64>(value);
    if (n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max())
        return {};
    return static_cast<int>(n);
}

template <typename Entries>
std::uint32_t nextId(const Entries& entries, std::uint32_t highest = 0)
{
    for (const auto& entry : entries)
        highest = std::max(highest, static_cast<std::uint32_t>(entry.id));
    return highest == std::numeric_limits<std::uint32_t>::max() ? 0 : highest + 1;
}

std::vector<NoteId> selection(const var& value)
{
    const auto* entries = value.getArray();
    if (!entries || entries->size() > 32000)
        return {};
    std::vector<NoteId> result;
    result.reserve(static_cast<std::size_t>(entries->size()));
    for (const auto& entry : *entries)
    {
        const auto parsed = number(entry);
        if (!parsed || *parsed == 0)
            return {};
        result.push_back(*parsed);
    }
    return result;
}
}

Composition::Composition(DeviceRender& manager, LiveControls& controls,
                         std::function<bool()> wake, Publish send)
    : audio(manager), legacy(controls), ensureAudio(std::move(wake)), publish(std::move(send))
{
    newProject();
}

Composition::~Composition()
{
    stopTimer();
    alive.reset();
    chooser.reset();
    if (preview)
        stop();
#if KEYS_PLUGIN_HOSTING
    instruments.clear();
#endif
}

void Composition::replace(ProjectDocument next, juce::File file)
{
    stop();
#if KEYS_PLUGIN_HOSTING
    instruments.clear();
#endif
    document = std::move(next);
    service = std::make_unique<MidiEditService>(document);
    path = std::move(file);
    selectedTrack = {};
    selectedClip = {};
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi)
        {
            selectedTrack = track.id;
            break;
        }
    for (const auto& placement : document.arrangement)
        if (placement.track == selectedTrack && service->view(placement.instance))
        {
            selectedClip = placement.instance;
            break;
        }
    ++epoch;
    quitRequest.markClean();
    fileError.clear();
#if KEYS_PLUGIN_HOSTING
    restoreInstruments();
#endif
    changed();
}

void Composition::newProject()
{
    ProjectDocument empty;
    empty.master = BusId{1};
    Bus master;
    master.id = empty.master;
    master.name = "Master";
    empty.buses.push_back(master);
    replace(std::move(empty), {});
}

Result Composition::openFrom(const juce::File& file)
{
    auto opened = loadProject(file);
    if (!opened.document)
        return Result::fail(opened.error);
    replace(std::move(*opened.document), file);
    return Result::ok();
}

Result Composition::saveTo(const juce::File& file)
{
#if KEYS_PLUGIN_HOSTING
    auto candidate = document;
    bool modified = false;
    if (const auto captured = captureInstrumentState(candidate, modified); captured.failed())
        return captured;
    const auto result = saveProject(file, candidate);
#else
    const auto result = saveProject(file, document);
#endif
    if (result.wasOk())
    {
#if KEYS_PLUGIN_HOSTING
        if (modified)
            document = std::move(candidate);
#endif
        path = file;
        quitRequest.markClean();
        fileError.clear();
        changed();
    }
    return result;
}

void Composition::requestQuit(juce::Component& parent, std::function<void(bool)> completion)
{
    using Action = ProjectQuit::Action;
    using Choice = ProjectQuit::Choice;
#if KEYS_PLUGIN_HOSTING
    if (const auto captured = captureInstrumentState(); captured.failed())
        quitRequest.modified();
#endif
    const auto action = quitRequest.request(choosing);
    if (action == Action::quit)
    {
        quitRequest.resetRequest();
        completion(true);
        return;
    }
    if (action != Action::confirm)
    {
        completion(false);
        return;
    }

    juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::WarningIcon,
        "Save changes to MIDI Project?", "Unsaved changes will be lost if you discard them.",
        "Save", "Discard", "Cancel", &parent, juce::ModalCallbackFunction::create(
        [this, life = std::weak_ptr<bool>(alive), parent = juce::Component::SafePointer(&parent),
         completion = std::move(completion)](int button)
        {
            if (life.expired())
                return;
            const auto choice = button == 1 ? Choice::save : button == 2 ? Choice::discard : Choice::cancel;
            const auto next = quitRequest.choose(choice);
            if (next != Action::save)
            {
                quitRequest.resetRequest();
                completion(next == Action::quit);
                return;
            }

            const auto complete = [this, parent, completion](bool success)
            {
                const bool approved = quitRequest.saved(success) == Action::quit;
                quitRequest.resetRequest();
                if (!approved && fileError.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Could not save MIDI project", fileError, "OK", parent.getComponent());
                completion(approved);
            };

            if (path == juce::File{})
            {
                const auto result = chooseFile(true, complete);
                if (result.failed())
                {
                    fileError = result.getErrorMessage();
                    complete(false);
                }
                return;
            }
            const auto result = saveTo(path);
            if (result.failed())
            {
                fileError = result.getErrorMessage();
                changed();
            }
            complete(result.wasOk());
        }));
}

Result Composition::chooseFile(bool saving, FileCompletion completion)
{
    if (choosing)
        return Result::fail("A project dialog is already open");
    const auto initial = path == juce::File{} ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory) : path;
    chooser = std::make_unique<juce::FileChooser>(saving ? "Save MIDI project" : "Open MIDI project", initial, "*.keysproject");
    choosing = true;
    fileError.clear();
    const auto flags = juce::FileBrowserComponent::canSelectFiles | (saving
        ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
        : juce::FileBrowserComponent::openMode);
    chooser->launchAsync(flags, [this, saving, completion = std::move(completion),
                                 life = std::weak_ptr<bool>(alive)](const juce::FileChooser& completed)
    {
        if (life.expired())
            return;
        choosing = false;
        bool succeeded = false;
        auto resultFile = completed.getResult();
        if (resultFile != juce::File{})
        {
            if (saving && resultFile.getFileExtension().isEmpty())
                resultFile = resultFile.withFileExtension(".keysproject");
            const auto result = saving ? saveTo(resultFile) : openFrom(resultFile);
            succeeded = result.wasOk();
            if (!succeeded)
                fileError = result.getErrorMessage();
        }
        changed();
        if (completion)
            completion(succeeded);
    });
    changed();
    return Result::ok();
}

Result Composition::createTrack(const var& value)
{
    const auto kind = value["instrument"].toString();
    if (kind != "drums" && kind != "bass")
        return Result::fail("Choose Drums or Bass");
    Track track;
    track.instrument = kind == "drums" ? Instrument::drums : Instrument::bass;
    const auto supplied = value["name"].toString().trim().substring(0, 64);
    track.name = supplied.isEmpty() ? (kind == "drums" ? "Drums" : "Bass") : supplied;
    track.output = document.master;
    const auto added = engine::TrackEdits::create(document, std::move(track), document.tracks.size());
    if (added.result.wasOk())
    {
        stop();
        selectedTrack = added.id;
        selectedClip = {};
        quitRequest.modified();
        changed();
    }
    return added.result;
}

Result Composition::createClip(const var& value, bool addLinked)
{
    const auto* track = findById(document.tracks, selectedTrack);
    if (!track || track->kind != TrackKind::midi)
        return Result::fail("Select a MIDI track");
    const auto bars = number(value["bars"]);
    const auto* original = addLinked ? document.clips.find(selectedClip) : nullptr;
    if (addLinked ? !original : (!bars || *bars == 0 || *bars > 16))
        return Result::fail("Choose an editable clip or a length from 1 to 16 bars");

    auto next = document;
    const InstanceId instance{nextId(next.clips.instances)};
    const PlacementId placement{nextId(next.arrangement, next.placementIdHighWater)};
    const auto length = addLinked ? original->length : *bars * StyleTimeline::ticksPerBar;
    const ContentId content = addLinked ? original->content : ContentId{nextId(next.clips.contents)};
    std::uint64_t start = 0;
    for (const auto& entry : next.arrangement)
        if (entry.track == selectedTrack)
            if (const auto* clip = next.clips.find(entry.instance))
                start = std::max(start, static_cast<std::uint64_t>(entry.start) + clip->length);
    if (start > std::numeric_limits<std::uint32_t>::max() - length)
        return Result::fail("Track timeline is full");

    if (!addLinked)
    {
        constexpr RevisionId first{1};
        const auto name = value["name"].toString().trim().substring(0, 64);
        next.clips.contents.push_back({content, name.isEmpty() ? String("Clip ") + num(content).toString() : name,
            first, {std::make_shared<const ClipRevision>(first, length, MidiSource{})}});
    }
    next.clips.instances.push_back({instance, content, addLinked ? original->offset : 0, length, addLinked ? original->loop : true});
    next.arrangement.push_back({placement, selectedTrack, instance, static_cast<std::uint32_t>(start)});
    next.placementIdHighWater = static_cast<std::uint32_t>(placement);
    if (const auto valid = next.validate(); valid.failed())
        return valid;
    stop();
    document = std::move(next);
    selectedClip = instance;
    quitRequest.modified();
    changed();
    return Result::ok();
}

Result Composition::play()
{
    if (legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire) != 0)
        return Result::fail("Stop the live arranger before previewing a project clip");
    const auto* track = findById(document.tracks, selectedTrack);
    const auto* instance = document.clips.find(selectedClip);
    if (!track || !instance || !service->view(selectedClip))
        return Result::fail("Select an editable MIDI clip");
    if (track->instrument != Instrument::bass && track->instrument != Instrument::drums
        && track->instrument != Instrument::plugin)
        return Result::fail("This preview supports the built-in Bass and Drums instruments");
    if (!ensureAudio())
        return Result::fail("Audio output is unavailable");
    const auto rate = audio.sampleRate();
    if (rate == 0)
        return Result::fail("Audio output is unavailable");
    stop();
#if KEYS_PLUGIN_HOSTING
    const auto found = instruments.find(selectedTrack);
    auto* entry = found != instruments.end() ? &found->second : nullptr;
    const auto* slot = track->instrumentSlot ? &*track->instrumentSlot : nullptr;
    const bool wantsHosted = slot && !slot->bypass;
    if (entry && entry->loading && (wantsHosted || !slot))
        return Result::fail("The selected instrument is still loading");
    auto* hosted = wantsHosted && entry ? entry->processor.get() : nullptr;
    const auto config = audio.configuration();
    if (hosted && (entry->device != config || !hosted->layoutMatches() || hosted->playbackFailed()))
    {
        const auto captured = captureInstrumentState();
        if (captured.failed())
            return captured;
        // Capturing can replace document storage, so reacquire the slot.
        const auto& saved = *findById(document.tracks, selectedTrack)->instrumentSlot;
        const auto result = enqueueInstrument(selectedTrack, saved.format, saved.identifier, true);
        changed();
        return result.failed() ? result : Result::fail("Preparing instrument for the current device. Press Play when ready.");
    }
#endif
    auto candidate = std::make_unique<CompositionPreview>(legacy, selectedTrack, selectedClip,
        rate, static_cast<unsigned>(legacy.bpm()), instance->length, instance->loop);
#if KEYS_PLUGIN_HOSTING
    if (hosted)
        candidate->useHostedInstrument(*hosted, track->mixer.mute ? 0.0f : static_cast<float>(track->mixer.gain * 0.5));
#endif
    String error;
    const auto instrument = track->instrumentSlot && track->instrumentSlot->previewDrums
        ? Instrument::drums : track->instrument;
    if (!candidate->prepare(document, selectedClip, instrument, error))
        return Result::fail(error.isNotEmpty() ? error : "Could not prepare preview");
    preview = std::move(candidate);
#if KEYS_PLUGIN_HOSTING
    previewInstrument = hosted;
#endif
    audio.setPreview(preview.get());
    if (!preview->playing())
    {
        stop();
        return Result::fail("Audio preview could not start");
    }
    startTimerHz(30);
    changed();
    return Result::ok();
}

void Composition::stop()
{
    stopTimer();
    if (!preview)
        return;
    audio.setPreview(nullptr);
    preview.reset();
#if KEYS_PLUGIN_HOSTING
    if (auto* hosted = std::exchange(previewInstrument, nullptr))
    {
        hosted->flushAfterDetach();
        if (hosted->playbackFailed())
            if (const auto entry = instruments.find(selectedTrack); entry != instruments.end())
                entry->second.error = "Instrument processing failed. Stop and reload the instrument.";
    }
    scheduleInstrumentLoads();
#endif
    lastPosition = 0;
    cachedState = juce::var{};
    publish(compositionPlayEvent, object({{"version", 1}, {"playing", false}, {"tick", 0}}));
}

void Composition::tick()
{
    if (!preview)
        return;
    if (!preview->playing() || legacy.isPlaying() || legacy.recording.load(std::memory_order_relaxed) != 0)
    {
        stop();
#if KEYS_PLUGIN_HOSTING
        changed();
#endif
        return;
    }
    preview->reclaim();
    const auto* instance = document.clips.find(selectedClip);
    const auto at = preview->position() + (instance ? instance->offset : 0);
    if (at != lastPosition)
    {
        lastPosition = at;
        publish(compositionPlayEvent, object({{"version", 1}, {"playing", true}, {"tick", num(at)}}));
    }
}

void Composition::changed(bool refreshPreview)
{
    if (preview && refreshPreview && !preview->update(document, selectedClip))
        stop();
    ++revision;
    cachedState = juce::var{};
    publish(compositionEvent, state());
}

var Composition::state() const
{
#if KEYS_PLUGIN_HOSTING
    const auto deviceEpoch = audio.configuration().epoch;
    if (!cachedState.isVoid() && cachedDeviceEpoch == deviceEpoch)
        return cachedState;
    cachedDeviceEpoch = deviceEpoch;
#else
    if (!cachedState.isVoid())
        return cachedState;
#endif
    juce::Array<var> tracks, clips, notes;
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi)
            tracks.add(object({{"id", num(track.id)}, {"name", track.name},
                {"instrument", track.instrument == Instrument::drums ? "Drums" : track.instrument == Instrument::bass ? "Bass" : "MIDI"}}));
    for (const auto& placement : document.arrangement)
        if (placement.track == selectedTrack)
            if (const auto view = service->view(placement.instance))
            {
                const auto copies = std::count_if(document.clips.instances.begin(), document.clips.instances.end(),
                    [&](const auto& instance) { return instance.content == view->target.content; });
                clips.add(object({{"id", num(placement.instance)}, {"placement", num(placement.id)}, {"start", num(placement.start)},
                    {"name", document.clips.find(view->target.content)->name}, {"linked", copies > 1}}));
            }

    var clip;
    if (const auto view = service->view(selectedClip))
    {
        const auto& source = std::get<MidiSource>(*view->revision->data);
        notes.ensureStorageAllocated(static_cast<int>(source.notes.size()));
        for (const auto& note : source.notes)
            notes.add(juce::Array<var>{num(note.id), num(note.tick), num(note.length), note.channel, note.pitch, note.velocity});
        const auto* instance = document.clips.find(selectedClip);
        clip = object({{"id", num(selectedClip)}, {"content", num(view->target.content)}, {"revision", num(view->target.revision)},
                       {"length", num(view->revision->length)}, {"offset", num(instance->offset)}, {"playLength", num(instance->length)}, {"notes", notes}});
    }
    cachedState = object({{"version", 1}, {"epoch", epoch}, {"revision", revision},
        {"title", path == juce::File{} ? String("Untitled") : path.getFileNameWithoutExtension()},
        {"dirty", quitRequest.hasChanges()}, {"busy", choosing}, {"fileError", fileError}, {"tracks", tracks}, {"clips", clips},
        {"track", num(selectedTrack)}, {"clip", clip}, {"clipboard", clipboard.has_value()},
        {"canUndo", service->canUndo()}, {"canRedo", service->canRedo()}, {"playing", preview && preview->playing()}});
#if KEYS_PLUGIN_HOSTING
    cachedState.getDynamicObject()->setProperty("hostedInstrument", instrumentState(selectedTrack));
    juce::Array<var> statuses;
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi && (track.instrumentSlot || instruments.contains(track.id)))
            statuses.add(object({{"track", num(track.id)}, {"instrument", instrumentState(track.id)}}));
    cachedState.getDynamicObject()->setProperty("hostedInstruments", statuses);
    cachedState.getDynamicObject()->setProperty("pendingInstruments", static_cast<int>(pendingInstrumentCount()));
#endif
    return cachedState;
}

var Composition::reply(const String& error, bool conflict) const
{
    return object({{"ok", error.isEmpty()}, {"error", error}, {"conflict", conflict}, {"state", state()}});
}

var Composition::edit(const var& value, const String& action)
{
    const auto view = service->view(selectedClip);
    if (!view)
        return reply("Select an editable MIDI clip");
    const auto targetFields = value["target"];
    const MidiEditTarget expected{id<InstanceId>(targetFields["id"]), id<ContentId>(targetFields["content"]),
                                  id<RevisionId>(targetFields["revision"])};
    if (expected.instance != view->target.instance || expected.content != view->target.content
        || expected.revision != view->target.revision)
        return reply("This clip changed. Review the current revision and retry the edit.", true);
    const auto ids = selection(value["ids"]);
    std::optional<MidiEdit> operation;
    std::optional<MidiClipboard> cut;
    if (action == "insert")
    {
        const auto tick = number(value["tick"]), length = number(value["length"]);
        const auto pitch = delta(value["pitch"]), velocity = delta(value["velocity"]);
        if (tick && length && pitch && velocity)
            operation = InsertNote{*tick, *length, 1, *pitch, *velocity};
    }
    else if (action == "delete")
        operation = DeleteNotes{ids};
    else if (action == "adjust")
    {
        const auto start = delta(value["start"]), end = delta(value["end"]), pitch = delta(value["pitch"]);
        const auto velocity = delta(value["velocity"]);
        if (start && end && pitch && (value["velocity"].isVoid() || velocity))
            operation = AdjustNotes{ids, *start, *end, *pitch, velocity};
    }
    else if (action == "quantize")
    {
        if (const auto grid = number(value["grid"]))
            operation = QuantizeNotes{ids, *grid};
    }
    else if (action == "copy" || action == "cut" || action == "duplicate")
    {
        auto copied = service->copy(expected, ids);
        if (!copied)
            return reply("Select notes to " + action);
        if (action == "copy")
        {
            clipboard = std::move(copied);
            changed();
            return reply();
        }
        if (action == "cut")
        {
            operation = DeleteNotes{ids};
            cut = std::move(copied);
        }
        else
        {
            std::uint64_t end = 0;
            const auto& source = std::get<MidiSource>(*view->revision->data);
            auto sorted = ids;
            std::sort(sorted.begin(), sorted.end());
            for (const auto& note : source.notes)
                if (std::binary_search(sorted.begin(), sorted.end(), note.id))
                    end = std::max(end, static_cast<std::uint64_t>(note.tick) + note.length);
            const auto grid = number(value["grid"]).value_or(1);
            if (grid > 0)
            {
                const auto start = (end + grid - 1) / grid * grid;
                if (start < view->revision->length)
                    operation = PasteNotes{std::move(*copied), static_cast<std::uint32_t>(start)};
            }
        }
    }
    else if (action == "paste")
    {
        if (const auto tick = number(value["tick"]); clipboard && tick)
            operation = PasteNotes{*clipboard, *tick};
    }

    MidiEditResult result{MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};
    if (action == "independent")
        result = service->makeIndependent(expected, ContentId{nextId(document.clips.contents)});
    else if (operation)
        result = service->commit(expected, std::span(&*operation, 1));
    if (result.status == MidiEditStatus::applied)
    {
        if (cut)
            clipboard = std::move(cut);
        quitRequest.modified();
        changed(true);
    }
    return reply(result.error, result.status == MidiEditStatus::staleRevision || result.status == MidiEditStatus::historyConflict);
}

var Composition::request(const var& value)
{
    if (!value["version"].isInt() || static_cast<int>(value["version"]) != 1)
        return reply("Unsupported composition bridge version");
    const auto action = value["action"].toString();
    if (action == "get")
        return reply();
    if (action == "stop")
    {
        stop();
        return reply();
    }
    if (number(value["epoch"]) != static_cast<unsigned>(epoch))
        return reply("This project changed. Retry in the current project.", true);
    if (choosing || quitRequest.pending())
        return reply("Finish the current project dialog first");

    if (assignStyle && action.startsWith("styleAssignment"))
    {
        if (action == "styleAssignmentStatus" || action == "styleAssignmentUndo" || action == "styleAssignmentRedo")
            return assignStyle(value, nullptr);
        if (action == "styleAssignmentInspect" || action == "styleAssignmentCommit")
        {
            const auto view = service->view(selectedClip);
            const auto* track = findById(document.tracks, selectedTrack);
            if (!track || !view)
                return reply("Select a MIDI clip");
            const auto fields = value["target"];
            if (id<InstanceId>(fields["id"]) != view->target.instance
                || id<ContentId>(fields["content"]) != view->target.content
                || id<RevisionId>(fields["revision"]) != view->target.revision)
                return reply("The selected clip changed. Inspect the assignment again.", true);
            if (id<TrackId>(value["sourceTrack"]) != selectedTrack)
                return reply("The selected track changed. Inspect the assignment again.", true);
            const auto sourceRevision = value["sourceRevision"];
            if (action == "styleAssignmentCommit" && (!(sourceRevision.isInt() || sourceRevision.isInt64())
                || juce::int64(sourceRevision) != revision))
                return reply("The project changed. Review the assignment again.", true);
            std::optional<PartInstrument> localSound;
            const auto sound = value["sound"].toString();
            if (sound == "drums") localSound = PartInstrument::drums;
            if (sound == "bass") localSound = PartInstrument::bass;
            if (sound.isNotEmpty() && !localSound)
                return reply("Choose a supported local instrument");
            auto source = document;
#if KEYS_PLUGIN_HOSTING
            if (action == "styleAssignmentCommit" && track->instrumentSlot && !localSound)
            {
                bool modified = false;
                if (const auto result = captureInstrumentState(source, modified, selectedTrack); result.failed())
                    return reply(result.getErrorMessage());
            }
#endif
            PartSnapshot snapshot;
            if (const auto result = snapshotArrangerPart(snapshot, source, selectedTrack, selectedClip,
                     view->target.revision, localSound); result.failed())
                return reply(result.getErrorMessage());
            auto result = assignStyle(value, &snapshot);
            result.getDynamicObject()->setProperty("sourceRevision", revision);
            return result;
        }
    }

    auto result = Result::ok();
#if KEYS_PLUGIN_HOSTING
    if (action == "deleteTrack")
        return reply(deleteHostedTrack(id<TrackId>(value["track"])).getErrorMessage());
    if (action == "loadInstrument" || action == "instrumentEditor" || action == "instrumentBypass"
        || action == "retryInstrument")
    {
        const auto target = id<TrackId>(value["track"]);
        const auto* track = findById(document.tracks, target);
        const auto entry = instruments.find(target);
        const auto generation = entry != instruments.end() ? entry->second.generation : 0;
        if (!track || track->kind != TrackKind::midi || number(value["generation"]) != generation)
            return reply("The instrument slot changed. Select the track again.", true);
        if (action == "instrumentEditor")
            return reply(showInstrumentEditor(target).getErrorMessage());
        if (preview || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
            return reply("Stop playback before changing an instrument");
        if (action == "loadInstrument")
        {
            if (!value["format"].isString() || !value["identifier"].isString())
                return reply("Choose an instrument");
            const auto queued = enqueueInstrument(target, value["format"].toString(), value["identifier"].toString(), false);
            if (queued.wasOk())
                changed();
            return reply(queued.getErrorMessage());
        }
        if (!track->instrumentSlot)
            return reply("Select a hosted track");
        if (action == "retryInstrument")
        {
            if (entry != instruments.end() && entry->second.loading)
                return reply("The instrument is still loading");
            if (const auto saved = captureInstrumentState(); saved.failed())
                return reply(saved.getErrorMessage());
            const auto& slot = *findById(document.tracks, target)->instrumentSlot;
            const auto queued = enqueueInstrument(target, slot.format, slot.identifier, true);
            if (queued.wasOk())
                changed();
            return reply(queued.getErrorMessage());
        }
        if (!value["bypass"].isBool() || (entry != instruments.end() && entry->second.loading))
            return reply("Wait for the instrument before changing preview");
        auto& slot = *std::find_if(document.tracks.begin(), document.tracks.end(),
            [target](const auto& item) { return item.id == target; })->instrumentSlot;
        slot.bypass = static_cast<bool>(value["bypass"]);
        if (entry != instruments.end())
            entry->second.generation = ++instrumentGeneration;
        quitRequest.modified();
        if (!slot.bypass && (entry == instruments.end() || !entry->second.processor))
            enqueueInstrument(target, slot.format, slot.identifier, true);
        changed();
        return reply();
    }
#endif
    if (action == "new" || action == "open")
    {
#if KEYS_PLUGIN_HOSTING
        if (!static_cast<bool>(value["discard"]))
            if (const auto captured = captureInstrumentState(); captured.failed())
                return reply(captured.getErrorMessage());
#endif
        if (quitRequest.hasChanges() && (!value["discard"].isBool() || !static_cast<bool>(value["discard"])))
            return reply("Save or discard this project's changes first");
        if (action == "new")
            newProject();
        else
            result = chooseFile(false);
    }
    else if (action == "save" || action == "saveAs")
        result = action == "save" && path != juce::File{} ? saveTo(path) : chooseFile(true);
    else if (action == "track")
        result = createTrack(value);
    else if (action == "clip" || action == "link")
        result = createClip(value, action == "link");
    else if (action == "select")
    {
        const auto trackId = id<TrackId>(value["track"]);
        const auto instanceId = id<InstanceId>(value["clip"]);
        const auto* track = findById(document.tracks, trackId);
        if (!track || track->kind != TrackKind::midi || (instanceId != InstanceId{}
            && (!service->view(instanceId) || std::none_of(document.arrangement.begin(), document.arrangement.end(),
                [&](const Placement& item) { return item.track == trackId && item.instance == instanceId; }))))
            return reply("The track or MIDI clip is unavailable");
        stop();
        selectedTrack = trackId;
        selectedClip = instanceId;
        changed();
    }
    else if (action == "play")
        result = play();
    else if (action == "undo" || action == "redo")
    {
        const auto applied = action == "undo" ? service->undo() : service->redo();
        if (applied.status == MidiEditStatus::applied)
        {
            quitRequest.modified();
            changed(true);
        }
        return reply(applied.error, applied.status == MidiEditStatus::historyConflict);
    }
    else
        return edit(value, action);
    return reply(result.getErrorMessage());
}
}
