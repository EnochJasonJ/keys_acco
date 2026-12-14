#include <unordered_map>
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

std::optional<std::uint32_t> optionalPercent(const var& request, const char* field, std::uint32_t fallback)
{
    const auto* object = request.getDynamicObject();
    return object->hasProperty(field) ? number(request[field]) : std::optional{fallback};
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

MidiEditTarget editTarget(const var& fields)
{
    return {id<InstanceId>(fields["id"]), id<ContentId>(fields["content"]), id<RevisionId>(fields["revision"])};
}

std::optional<MidiEditResult> selectedEditError(const std::optional<MidiEditView>& view, MidiEditTarget expected)
{
    if (!view)
        return MidiEditResult{MidiEditStatus::missingClip, {}, "Select an editable MIDI clip"};
    if (expected.instance != view->target.instance || expected.content != view->target.content
        || expected.revision != view->target.revision)
        return MidiEditResult{MidiEditStatus::staleRevision, view->target,
                              "This clip changed. Review the current revision and retry the edit."};
    return {};
}

template <typename Entry>
using Positioned = std::pair<std::size_t, Entry>;

template <typename Entry>
void restorePositions(std::vector<Entry>& entries, const std::vector<Positioned<Entry>>& saved)
{
    for (const auto& [index, entry] : saved)
        entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(std::min(index, entries.size())), entry);
}

template <typename Entry>
auto trackEntries(const std::vector<Entry>& entries, TrackId track)
{
    std::vector<Positioned<Entry>> result;
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (entries[i].track == track)
            result.emplace_back(i, entries[i]);
    return result;
}

struct RemovedTrack
{
    Track track;
    std::size_t index = 0;
    std::vector<Positioned<Placement>> placements;
    std::vector<std::pair<SceneId, std::vector<Positioned<SceneSlot>>>> slots;
    std::vector<PluginState> states;
    std::optional<InstanceId> selection;
    PlacementId placedSelection {};
};

bool usesState(const Track& track, PluginStateId id)
{
    return (track.instrumentSlot && track.instrumentSlot->state == id)
        || std::ranges::any_of(track.inserts, [id](const auto& slot) { return slot.state == id; });
}

Result restoreTrack(ProjectDocument& candidate, const RemovedTrack& saved)
{
    if (findById(candidate.tracks, saved.track.id))
        return Result::fail("The track identity is already in use");
    auto track = saved.track;
    std::uint32_t highestSaved = 0;
    for (const auto& state : saved.states)
        highestSaved = std::max(highestSaved, static_cast<std::uint32_t>(state.id));
    for (const auto& state : saved.states)
    {
        const auto* existing = findById(candidate.pluginStates, state.id);
        if (!existing)
            candidate.pluginStates.push_back(state);
        else if (existing->bytes != state.bytes)
        {
            const auto fresh = PluginStateId{nextId(candidate.pluginStates, highestSaved)};
            if (fresh == PluginStateId{})
                return Result::fail("Instrument state identity space exhausted");
            candidate.pluginStates.push_back({fresh, state.bytes});
            if (track.instrumentSlot && track.instrumentSlot->state == state.id)
                track.instrumentSlot->state = fresh;
            for (auto& insert : track.inserts)
                if (insert.state == state.id)
                    insert.state = fresh;
        }
    }
    restorePositions(candidate.tracks, {{saved.index, std::move(track)}});
    restorePositions(candidate.arrangement, saved.placements);
    for (const auto& [id, slots] : saved.slots)
    {
        const auto scene = std::ranges::find(candidate.scenes, id, &Scene::id);
        if (scene == candidate.scenes.end())
            return Result::fail("The track's scene changed");
        restorePositions(scene->slots, slots);
    }
    return candidate.validate();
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
    stop();
#if KEYS_PLUGIN_HOSTING
    instruments.clear();
    effects.clear();
    effectAdds.clear();
    effectError.clear();
#endif
}

void Composition::replace(ProjectDocument next, juce::File file)
{
    stop();
#if KEYS_PLUGIN_HOSTING
    instruments.clear();
    effects.clear();
    effectAdds.clear();
    effectError.clear();
#endif
    document = std::move(next);
    service = std::make_unique<MidiEditService>(document);
    path = std::move(file);
    selectedTrack = {};
    selectedClip = {};
    selectedPlacement = {};
#if KEYS_BUILD_KEYSUI
    arrangementTransport = {};
#endif
    std::map<TrackId, std::size_t> midiOrder;
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi)
        {
            if (midiOrder.empty())
                selectedTrack = track.id;
            midiOrder.emplace(track.id, midiOrder.size());
        }

    // Open on saved musical material when available. Empty projects retain
    // their first MIDI track and first editable clip as the authoring target.
    const auto firstTrack = selectedTrack;
    InstanceId firstEditable {};
    PlacementId firstPlaced {};
    auto bestOrder = midiOrder.size();
    for (const auto& placement : document.arrangement)
    {
        const auto order = midiOrder.find(placement.track);
        if (order == midiOrder.end() || order->second >= bestOrder)
            continue;
        const auto view = service->view(placement.instance);
        if (!view)
            continue;
        if (placement.track == firstTrack && firstEditable == InstanceId{})
        {
            firstEditable = placement.instance;
            firstPlaced = placement.id;
        }
        const auto* instance = document.clips.find(placement.instance);
        const auto end = static_cast<std::uint64_t>(instance->offset) + instance->length;
        const auto& notes = std::get<MidiSource>(*view->revision->data).notes;
        if (std::ranges::none_of(notes, [&](const MidiNote& note) {
            return note.tick < end && static_cast<std::uint64_t>(note.tick) + note.length > instance->offset;
        }))
            continue;
        selectedTrack = placement.track;
        selectedClip = placement.instance;
        selectedPlacement = placement.id;
        bestOrder = order->second;
        if (bestOrder == 0)
            break;
    }
    if (selectedClip == InstanceId{})
    {
        selectedClip = firstEditable;
        selectedPlacement = firstPlaced;
    }
    ++epoch;
    quitRequest.markClean();
    fileError.clear();
#if KEYS_PLUGIN_HOSTING
    restoreInstruments();
    restoreEffects();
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
    stopArrangement();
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
    requestSaveOrDiscard(&parent, std::move(completion));
}

#if KEYS_BUILD_KEYSUI
Result Composition::requestProjectChange(application::ProjectEpoch expected, ProjectChange change)
{
    if (const auto error = requestError(expected))
        return Result::fail(error->error);
    requestSaveOrDiscard(nullptr, [this, change](bool approved)
    {
        if (!approved)
            return;
        if (change == ProjectChange::create)
            newProject();
        else if (const auto result = chooseFile(false); result.failed())
        {
            fileError = result.getErrorMessage();
            changed();
        }
    });
    return Result::ok();
}
#endif

void Composition::requestSaveOrDiscard(juce::Component* parent, FileCompletion completion)
{
    stopArrangement();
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
        "Save", "Discard", "Cancel", parent, juce::ModalCallbackFunction::create(
        [this, life = std::weak_ptr<bool>(alive), parent = juce::Component::SafePointer(parent),
         completion = std::move(completion)](int button)
        {
            if (life.expired())
                return;
            const auto choice = button == 1 ? Choice::save : button == 2 ? Choice::discard : Choice::cancel;
            const auto next = quitRequest.choose(choice);
            if (next != Action::save)
            {
                quitRequest.resetRequest();
                changed();
                completion(next == Action::quit);
                return;
            }

            const auto complete = [this, parent, completion](bool success)
            {
                const bool approved = quitRequest.saved(success) == Action::quit;
                quitRequest.resetRequest();
                changed();
                if (!approved && fileError.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Could not save MIDI project", fileError, "OK", parent.getComponent());
                completion(approved);
            };

            fileError.clear();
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
    changed();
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

Result Composition::execute(const application::CreateMidiTrack& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    const auto kind = command.instrument;
    Track track;
    String defaultName;
    if (kind == Instrument::drums || kind == Instrument::bass)
    {
        track.instrument = kind;
        defaultName = kind == Instrument::drums ? "Drums" : "Bass";
    }
#if KEYS_PLUGIN_HOSTING
    else if (kind == Instrument::plugin)
    {
        const auto& format = command.format;
        const auto& identifier = command.identifier;
        const auto description = lookupInstrument(format, identifier);
        if (!description)
            return Result::fail("The selected instrument is unavailable");
        track.instrument = Instrument::plugin;
        track.chord = ChordMode::fixed;
        track.instrumentSlot = PluginSlot{{}, format, identifier, description->version, {}, false,
                                         description->name, description->manufacturerName};
        defaultName = description->name;
    }
#endif
    else
        return Result::fail("Choose an instrument");
    const auto supplied = command.name.trim().substring(0, 64);
    track.name = supplied.isEmpty() ? defaultName.substring(0, 64) : supplied;
    track.output = document.master;
    stopArrangement();
    const auto added = engine::TrackEdits::create(document, std::move(track), document.tracks.size());
    if (added.result.wasOk())
    {
        stop();
        service->discardRedo();
        focusClip(added.id, {}, {});
#if KEYS_PLUGIN_HOSTING
        if (const auto& slot = findById(document.tracks, added.id)->instrumentSlot)
            enqueueInstrument(added.id, slot->format, slot->identifier, true);
#endif
        quitRequest.modified();
        ++arrangementRevision;
        changed();
    }
    return added.result;
}

void Composition::focusClip(TrackId track, InstanceId clip, PlacementId placement)
{
    if (selectedTrack != track || selectedClip != clip)
        stopPreview();
    selectedTrack = track;
    selectedClip = clip;
    selectedPlacement = placement;
}

Result Composition::execute(const application::SelectMidiTrackClip& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    const auto* track = findById(document.tracks, command.track);
    if (!track || track->kind != TrackKind::midi)
        return Result::fail("The track or MIDI clip is unavailable");

    auto exact = command.placement;
    if (command.clip != InstanceId{})
    {
        const auto matches = [&](const Placement& item) {
            return item.track == command.track && item.instance == command.clip;
        };
        if (!service->view(command.clip))
            return Result::fail("The track or MIDI clip is unavailable");
        const auto* requested = findById(document.arrangement, exact != PlacementId{} ? exact : selectedPlacement);
        if (requested && matches(*requested))
            exact = requested->id;
        else if (exact != PlacementId{})
            return Result::fail("The placement no longer belongs to that clip");
        else if (const auto found = std::ranges::find_if(document.arrangement, matches); found != document.arrangement.end())
            exact = found->id;
        else
            return Result::fail("The track or MIDI clip is unavailable");
    }
    else if (exact != PlacementId{})
        return Result::fail("Select a MIDI clip");

    if (command.track == selectedTrack && command.clip == selectedClip && exact == selectedPlacement)
        return Result::ok();
    focusClip(command.track, command.clip, exact);
    changed();
    return Result::ok();
}

Result Composition::execute(const application::CreateMidiClip& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    if (command.track != selectedTrack)
        return Result::fail("The selected track changed. Choose the clip destination again.");
    return createClip(command.bars, command.name, false);
}

Result Composition::execute(const application::EditMidiTrack& command)
{
    if (const auto error = requestError(command.version.epoch))
        return Result::fail(error->error);
    if (command.version != workspaceVersion())
        return Result::fail("The project changed. Review the track and try again.");
    const auto id = command.track;
    const auto found = std::ranges::find(document.tracks, id, &Track::id);
    if (found == document.tracks.end() || found->kind != TrackKind::midi)
        return Result::fail("Unknown MIDI track");

    MidiEditService::StructuralEdit edit;
    if (const auto* rename = std::get_if<application::EditMidiTrack::Rename>(&command.operation))
    {
        const auto name = rename->name.trim().substring(0, 64);
        if (name.isEmpty())
            return Result::fail("Enter a track name");
        if (found->name == name)
            return Result::ok();
        edit = [this, id, old = found->name, name](bool forward)
        {
            const auto target = std::ranges::find(document.tracks, id, &Track::id);
            if (target == document.tracks.end() || target->name != (forward ? old : name))
                return Result::fail("The track name changed");
            target->name = forward ? name : old;
            return Result::ok();
        };
    }
    else if (const auto* move = std::get_if<application::EditMidiTrack::Move>(&command.operation))
    {
        const auto peer = std::ranges::find(document.tracks, move->neighbour, &Track::id);
        if (peer == document.tracks.end() || peer == found || peer->kind != TrackKind::midi
            || std::any_of(std::min(found, peer) + 1, std::max(found, peer),
                           [](const Track& track) { return track.kind == TrackKind::midi; }))
            return Result::fail("Choose an adjacent MIDI track");
        const auto from = static_cast<std::size_t>(found - document.tracks.begin());
        const auto to = static_cast<std::size_t>(peer - document.tracks.begin());
        edit = [this, id, from, to](bool forward) {
            return engine::TrackEdits::reorder(document, id, forward ? to : from);
        };
    }
    else
        edit = [this, id, saved = RemovedTrack{}](bool forward) mutable
        {
            if (preview || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
                return Result::fail("Stop playback before changing track deletion");
            auto candidate = document;
            if (!forward)
            {
                if (const auto result = restoreTrack(candidate, saved); result.failed())
                    return result;
                document = std::move(candidate);
                if (saved.selection)
                {
                    focusClip(id, *saved.selection, saved.placedSelection);
                }
#if KEYS_PLUGIN_HOSTING
                if (const auto& slot = saved.track.instrumentSlot; slot && !slot->bypass)
                    enqueueInstrument(id, slot->format, slot->identifier, true);
                restoreEffects(id);
#endif
                return Result::ok();
            }

#if KEYS_PLUGIN_HOSTING
            if (const auto result = captureTrackForRemoval(candidate, id); result.failed())
                return result;
#endif
            const auto target = std::ranges::find(candidate.tracks, id, &Track::id);
            if (target == candidate.tracks.end())
                return Result::fail("Unknown MIDI track");
            RemovedTrack removed;
            removed.track = *target;
            removed.index = static_cast<std::size_t>(target - candidate.tracks.begin());
            removed.placements = trackEntries(candidate.arrangement, id);
            for (const auto& scene : candidate.scenes)
                if (auto slots = trackEntries(scene.slots, id); !slots.empty())
                    removed.slots.emplace_back(scene.id, std::move(slots));
            for (const auto& state : candidate.pluginStates)
                if (usesState(removed.track, state.id))
                    removed.states.push_back(state);
            if (const auto result = engine::TrackEdits::erase(candidate, id); result.failed())
                return result;
            std::erase_if(candidate.pluginStates, [&](const auto& state) {
                return usesState(removed.track, state.id)
                    && !std::ranges::any_of(candidate.tracks, [&](const auto& track) { return usesState(track, state.id); })
                    && !std::ranges::any_of(candidate.buses, [&](const auto& bus) {
                        return std::ranges::any_of(bus.inserts, [&](const auto& slot) { return slot.state == state.id; });
                    });
            });
            if (selectedTrack == id)
            {
                removed.selection = selectedClip;
                removed.placedSelection = selectedPlacement;
                const auto first = std::ranges::find(candidate.tracks, TrackKind::midi, &Track::kind);
                focusClip(first == candidate.tracks.end() ? TrackId{} : first->id, {}, {});
            }
            document = std::move(candidate);
#if KEYS_PLUGIN_HOSTING
            instruments.erase(id);
            clearTrackEffects(id);
#endif
            saved = std::move(removed);
            return Result::ok();
        };

    stopArrangement();
    const auto result = edit(true);
    if (result.wasOk())
    {
        service->rememberStructuralEdit(std::move(edit));
        quitRequest.modified();
        ++arrangementRevision;
        changed();
    }
    return result;
}

Result Composition::createClip(std::uint32_t bars, const String& supplied, bool addLinked)
{
    if (!addLinked)
        return createArrangementClip({workspaceVersion().epoch, selectedTrack, {}, bars, 0, supplied});
    const auto placed = std::ranges::find_if(document.arrangement, [&](const Placement& entry) {
        return entry.id == selectedPlacement && entry.track == selectedTrack && entry.instance == selectedClip;
    });
    if (placed != document.arrangement.end())
        if (const auto target = arrangementTarget(placed->id))
            return editArrangementClip({workspaceVersion().epoch, *target, 0,
                application::EditArrangementClip::Duplicate{false, true}});
    return Result::fail("Choose an editable clip");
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
    juce::StringArray dryEffects;
    candidate->useEffects(preparedEffects(*track, config, dryEffects), config.frames);
    effectError = dryEffects.isEmpty() ? String{} : "Preview effects skipped: " + dryEffects.joinIntoString(", ");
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

bool Composition::arrangementActive() const noexcept
{
#if KEYS_BUILD_KEYSUI
    return projectPlayback != nullptr;
#else
    return false;
#endif
}

void Composition::stopArrangement()
{
#if KEYS_BUILD_KEYSUI
    if (!projectPlayback)
        return;
    stopTimer();
    audio.setPreview(nullptr);
    arrangementTransport = {projectPlayback->transport().tick, false, "Arrangement stopped"};
    projectPlayback.reset();
#endif
}

void Composition::stop()
{
    stopArrangement();
    stopPreview();
}

void Composition::stopPreview()
{
    if (!preview)
        return;
    stopTimer();
    audio.setPreview(nullptr);
#if KEYS_PLUGIN_HOSTING
    if (preview->effectFailed())
        effectError = "Preview stopped after an effect processing failure";
#endif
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
    if (publishBridgeState)
        publish(compositionPlayEvent, object({{"version", 1}, {"playing", false}, {"tick", 0}}));
}

void Composition::tick()
{
#if KEYS_BUILD_KEYSUI
    if (projectPlayback)
    {
        pollArrangement();
        return;
    }
#endif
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
        if (publishBridgeState)
            publish(compositionPlayEvent, object({{"version", 1}, {"playing", true}, {"tick", num(at)}}));
    }
}

void Composition::changed(bool refreshPreview)
{
    if (preview && refreshPreview && !preview->update(document, selectedClip))
        stop();
    ++revision;
    cachedState = juce::var{};
    if (publishBridgeState)
        publish(compositionEvent, state());
}

bool Composition::instrumentEditBlocked() const
{
    return preview || arrangementActive() || choosing || quitRequest.pending() || legacy.isPlaying()
        || legacy.recording.load(std::memory_order_acquire);
}

#if !KEYS_PLUGIN_HOSTING
Result Composition::execute(const application::AssignMidiInstrument& command)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    if (instrumentEditBlocked())
        return Result::fail("Stop playback before changing an instrument");
    const auto track = std::ranges::find(document.tracks, command.track, &Track::id);
    if (track == document.tracks.end() || track->kind != TrackKind::midi)
        return Result::fail("Select a MIDI track");
    if (command.cancel || (command.instrument != Instrument::bass && command.instrument != Instrument::drums))
        return Result::fail("Hosted instruments are unavailable in this build");
    if (track->instrumentSlot)
        return Result::fail("Use a hosting-enabled build to change this instrument");
    if (track->instrument == command.instrument)
        return Result::ok();
    auto apply = [this, id = command.track, before = track->instrument, chord = track->chord,
                  after = command.instrument](bool forward)
    {
        if (instrumentEditBlocked())
            return Result::fail("Stop playback before changing an instrument");
        const auto target = std::ranges::find(document.tracks, id, &Track::id);
        if (target == document.tracks.end())
            return Result::fail("The track changed");
        target->instrument = forward ? after : before;
        target->chord = forward && after == Instrument::drums ? ChordMode::fixed : chord;
        return Result::ok();
    };
    const auto result = apply(true);
    if (result.wasOk())
    {
        service->rememberStructuralEdit(std::move(apply));
        quitRequest.modified();
        changed();
    }
    return result;
}
#endif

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
    const editing::EditTimer timing(editing::EditStage::reactSnapshot);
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
        {"track", num(selectedTrack)}, {"placement", num(selectedPlacement)}, {"clip", clip}, {"clipboard", clipboard.has_value()},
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

#if KEYS_BUILD_KEYSUI
application::ArrangementWorkspaceVersion Composition::arrangementVersion() const noexcept
{
    return {static_cast<application::ProjectEpoch>(epoch), arrangementRevision};
}

application::ArrangementWorkspaceSnapshot Composition::arrangementSnapshot() const
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    application::ArrangementWorkspaceSnapshot result{arrangementVersion(), {}, {},
        selectedPlacement};

    std::unordered_map<TrackId, std::size_t> lanes;
    lanes.reserve(document.tracks.size());
    result.lanes.reserve(document.tracks.size());
    for (const auto& track : document.tracks)
    {
        lanes.emplace(track.id, result.lanes.size());
        result.lanes.push_back({track.id, track.name.toStdString(), track.kind == TrackKind::midi, {}, 0});
    }

    std::unordered_map<ContentId, std::size_t> contents;
    contents.reserve(document.clips.contents.size());
    result.contents.reserve(document.clips.contents.size());
    for (const auto& content : document.clips.contents)
    {
        const auto rev = std::ranges::find(content.revisions, content.current,
                                           [](const auto& revision) { return revision->id; });
        if (rev == content.revisions.end())
            continue;
        if (const auto* midi = std::get_if<MidiSource>((*rev)->data.get()))
        {
            contents.emplace(content.id, result.contents.size());
            result.contents.push_back({content.id, content.name.toStdString(), midi->notes.empty() && midi->events.empty()});
        }
    }

    struct InstanceInfo { const ClipInstance* instance; std::size_t content; };
    std::unordered_map<InstanceId, InstanceInfo> instances;
    instances.reserve(document.clips.instances.size());
    std::vector<std::size_t> links(result.contents.size());
    for (const auto& instance : document.clips.instances)
        if (const auto content = contents.find(instance.content); content != contents.end())
        {
            instances.emplace(instance.id, InstanceInfo{&instance, content->second});
            ++links[content->second];
        }

    for (const auto& placement : document.arrangement)
    {
        auto& lane = result.lanes[lanes.at(placement.track)]; // ProjectDocument validated every reference.
        const auto found = instances.find(placement.instance);
        if (placement.timebase != Timebase::ticks || found == instances.end())
        {
            ++lane.unavailable;
            continue;
        }
        const auto [instance, content] = found->second;
        lane.placements.push_back({placement.id, placement.instance, placement.start, instance->offset,
                                   instance->length, content, false});
    }
    // Older files may place the same instance more than once.
    std::vector<std::size_t> placed(result.contents.size());
    for (const auto& lane : result.lanes)
        for (const auto& placement : lane.placements)
            ++placed[placement.content];
    for (auto& lane : result.lanes)
        for (auto& placement : lane.placements)
            placement.linked = links[placement.content] > 1 || placed[placement.content] > 1;

    return result;
}
#endif

application::MidiWorkspaceVersion Composition::workspaceVersion() const noexcept
{
    return {static_cast<application::ProjectEpoch>(epoch), revision};
}

application::MidiWorkspaceSnapshot Composition::workspaceSnapshot() const
{
    const editing::EditTimer timing(editing::EditStage::nativeSnapshot);
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    application::MidiWorkspaceSnapshot snapshot;
    snapshot.version = workspaceVersion();
    snapshot.title = path == juce::File{} ? String("Untitled") : path.getFileNameWithoutExtension();
    snapshot.fileError = fileError;
    snapshot.track = selectedTrack;
    snapshot.placement = selectedPlacement;
    snapshot.dirty = quitRequest.hasChanges();
    snapshot.busy = choosing || quitRequest.pending();
    snapshot.canUndo = service->canUndo();
    snapshot.canRedo = service->canRedo();
    snapshot.hasClipboard = clipboard.has_value();
    for (const auto& track : document.tracks)
        if (track.kind == TrackKind::midi)
            snapshot.tracks.push_back({track.id, track.name, track.instrumentSlot
                ? (track.instrumentSlot->name.isNotEmpty() ? track.instrumentSlot->name : String("Plug-in"))
                : track.instrument == Instrument::bass ? "Bass" : track.instrument == Instrument::drums ? "Drums"
                : track.instrument == Instrument::externalMidi ? "External MIDI" : "MIDI"});
    for (const auto& placement : document.arrangement)
        if (placement.track == selectedTrack)
            if (const auto view = service->view(placement.instance))
                snapshot.clips.push_back({placement.instance, document.clips.find(view->target.content)->name, placement.id});
    snapshot.clip = service->view(selectedClip);
    if (auto* instance = document.clips.find(selectedClip); instance && snapshot.clip)
    {
        snapshot.offset = instance->offset;
        snapshot.playLength = instance->length;
    }
#if KEYS_PLUGIN_HOSTING
    if (const auto* track = findById(document.tracks, selectedTrack);
        track && (track->instrumentSlot || instruments.contains(selectedTrack)))
    {
        const auto hosted = instrumentState(selectedTrack);
        snapshot.instrumentGeneration = static_cast<std::uint32_t>(static_cast<juce::int64>(hosted["generation"]));
        snapshot.instrumentLoading = bool(hosted["loading"]);
        snapshot.hasInstrument = bool(hosted["ready"]) && !snapshot.instrumentLoading;
        snapshot.instrumentError = hosted["error"].toString();
        snapshot.requestedInstrument = hosted["requested"].toString();
        snapshot.canRetryInstrument = !snapshot.instrumentLoading && !bool(hosted["bypass"])
            && hosted["name"].toString().isNotEmpty() && !snapshot.hasInstrument;
        snapshot.canCancelInstrument = snapshot.instrumentLoading && snapshot.requestedInstrument.isNotEmpty();
    }
#endif
    return snapshot;
}

application::MidiWorkspacePlayback Composition::workspacePlayback() const noexcept
{
    if (!preview || !preview->playing())
        return {};
    const auto* instance = document.clips.find(selectedClip);
    return {selectedClip, preview->position() + (instance ? instance->offset : 0), true};
}

var Composition::reply(const String& error, bool conflict, bool includeState) const
{
    return object({{"ok", error.isEmpty()}, {"error", error}, {"conflict", conflict}, {"state", includeState ? state() : var{}}});
}

std::optional<MidiEditResult> Composition::requestError(application::ProjectEpoch expected) const
{
    if (expected != static_cast<application::ProjectEpoch>(epoch))
        return MidiEditResult{MidiEditStatus::staleProject, {}, "This project changed. Retry in the current project."};
    if (choosing || quitRequest.pending())
        return MidiEditResult{MidiEditStatus::busy, {}, "Finish the current project dialog first"};
    return {};
}

void Composition::publishEdit(const MidiEditResult& result)
{
    if (result.status == MidiEditStatus::applied)
    {
        quitRequest.modified();
        ++arrangementRevision;
        changed(true);
    }
}

var Composition::editReply(const MidiEditResult& result, bool includeState) const
{
    return reply(result.error, result.status == MidiEditStatus::staleProject
                 || result.status == MidiEditStatus::staleRevision || result.status == MidiEditStatus::historyConflict, includeState);
}

MidiEditResult Composition::execute(application::QuantizeSelectedMidiNotes command)
{
    if (const auto error = requestError(command.epoch))
        return *error;
    if (const auto error = selectedEditError(service->view(selectedClip), command.target))
        return *error;
    if (!command.gridTicks || !command.strengthPercent || !command.swingPercent)
        return {MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};

    stopArrangement();
    const MidiEdit operation = QuantizeNotes{std::move(command.ids), *command.gridTicks, *command.strengthPercent,
                                            false, *command.swingPercent};
    auto result = service->commit(command.target, std::span(&operation, 1));
    publishEdit(result);
    return result;
}

MidiEditResult Composition::execute(application::AdjustSelectedMidiNotes command)
{
    {
        const editing::EditTimer timing(editing::EditStage::admission);
        if (const auto error = requestError(command.epoch))
            return *error;
        if (const auto error = selectedEditError(service->view(selectedClip), command.target))
            return *error;
        if (!command.adjustment)
            return {MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};
    }

    const auto& delta = *command.adjustment;
    stopArrangement();
    const MidiEdit operation = AdjustNotes{std::move(command.ids), delta.start, delta.end, delta.pitch, delta.velocity};
    auto result = [&]
    {
        const editing::EditTimer timing(editing::EditStage::transaction);
        return service->commit(command.target, std::span(&operation, 1));
    }();
    publishEdit(result);
    return result;
}

MidiEditResult Composition::execute(application::EditMidiNotes command)
{
    {
        const editing::EditTimer timing(editing::EditStage::admission);
        if (const auto error = requestError(command.epoch))
            return *error;
        if (const auto error = selectedEditError(service->view(selectedClip), command.target))
            return *error;
    }
    if (!std::holds_alternative<application::CopyMidiNotes>(command.operation))
        stopArrangement();
    auto result = [&]
    {
        const editing::EditTimer timing(editing::EditStage::transaction);
        return std::visit([&](auto& operation) -> MidiEditResult
        {
            using Operation = std::decay_t<decltype(operation)>;
            if constexpr (std::is_same_v<Operation, std::monostate>)
                return {MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};
            else if constexpr (std::is_same_v<Operation, application::DuplicateMidiNotes>)
                return service->duplicate(command.target, operation.ids, operation.grid);
            else if constexpr (std::is_same_v<Operation, application::CopyMidiNotes>
                               || std::is_same_v<Operation, application::CutMidiNotes>)
            {
                auto captured = service->copy(command.target, operation.ids);
                if (!captured)
                    return {MidiEditStatus::invalidEdit, {}, std::is_same_v<Operation, application::CopyMidiNotes>
                        ? "Select notes to copy" : "Select notes to cut"};
                if constexpr (std::is_same_v<Operation, application::CopyMidiNotes>)
                {
                    clipboard = std::move(captured);
                    changed();
                    return {MidiEditStatus::noChange, command.target, {}};
                }
                else
                {
                    const MidiEdit edit = DeleteNotes{std::move(operation.ids)};
                    auto cut = service->commit(command.target, std::span(&edit, 1));
                    if (cut.status == MidiEditStatus::applied)
                        clipboard = std::move(captured);
                    return cut;
                }
            }
            else if constexpr (std::is_same_v<Operation, application::PasteMidiNotes>)
            {
                if (!clipboard)
                    return {MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};
                const MidiEdit edit = PasteNotes{*clipboard, operation.tick};
                return service->commit(command.target, std::span(&edit, 1));
            }
            else
            {
                const MidiEdit edit = std::move(operation);
                return service->commit(command.target, std::span(&edit, 1));
            }
        }, command.operation);
    }();
    publishEdit(result);
    return result;
}

var Composition::edit(const var& value, const String& action, bool includeState)
{
    const auto view = service->view(selectedClip);
    const auto expected = editTarget(value["target"]);
    if (const auto error = selectedEditError(view, expected))
        return editReply(*error, includeState);
    MidiEditResult result{MidiEditStatus::invalidEdit, {}, "Invalid edit or notes do not fit"};
    if (action == "independent")
        stopArrangement();
        result = service->makeIndependent(expected, ContentId{nextId(document.clips.contents)});
    publishEdit(result);
    return editReply(result, includeState);
}

var Composition::request(const var& value, bool includeState)
{
    const auto respond = [&](const String& message = {}, bool conflict = false)
    {
        return reply(message, conflict, includeState);
    };
    const auto respondEdit = [&](const MidiEditResult& result) { return editReply(result, includeState); };
    if (!value["version"].isInt() || static_cast<int>(value["version"]) != 1)
        return respond("Unsupported composition bridge version");
    const auto action = value["action"].toString();
    if (action == "get")
        return respond();
    if (action == "stop")
    {
        stop();
        return respond();
    }
    const auto expectedEpoch = static_cast<application::ProjectEpoch>(number(value["epoch"]).value_or(0));
    if (action == "quantize")
        return respondEdit(execute(application::QuantizeSelectedMidiNotes{
            expectedEpoch, editTarget(value["target"]), selection(value["ids"]), number(value["grid"]),
            optionalPercent(value, "strength", 100), optionalPercent(value, "swing", 0)}));
    if (action == "adjust")
    {
        const auto start = delta(value["start"]), end = delta(value["end"]), pitch = delta(value["pitch"]);
        const auto velocity = delta(value["velocity"]);
        std::optional<application::NoteAdjustment> adjustment;
        if (start && end && pitch && (value["velocity"].isVoid() || velocity))
            adjustment = application::NoteAdjustment{*start, *end, *pitch, velocity};
        return respondEdit(execute(application::AdjustSelectedMidiNotes{
            expectedEpoch, editTarget(value["target"]), selection(value["ids"]), adjustment}));
    }
    if (action == "insert" || action == "delete" || action == "duplicate"
        || action == "copy" || action == "cut" || action == "paste")
    {
        application::EditMidiNotes command{expectedEpoch, editTarget(value["target"]), {}};
        if (action == "insert")
        {
            const auto tick = number(value["tick"]), length = number(value["length"]);
            const auto pitch = delta(value["pitch"]), velocity = delta(value["velocity"]);
            if (tick && length && pitch && velocity)
                command.operation = InsertNote{*tick, *length, 1, *pitch, *velocity};
        }
        else if (action == "delete")
            command.operation = DeleteNotes{selection(value["ids"])};
        else if (action == "duplicate")
            command.operation = application::DuplicateMidiNotes{selection(value["ids"]), number(value["grid"]).value_or(1)};
        else if (action == "copy")
            command.operation = application::CopyMidiNotes{selection(value["ids"])};
        else if (action == "cut")
            command.operation = application::CutMidiNotes{selection(value["ids"])};
        else if (const auto tick = number(value["tick"]))
            command.operation = application::PasteMidiNotes{*tick};
        return respondEdit(execute(std::move(command)));
    }
    if (const auto error = requestError(expectedEpoch))
        return respondEdit(*error);

    if (assignStyle && action.startsWith("styleAssignment"))
    {
        if (action == "styleAssignmentStatus" || action == "styleAssignmentUndo" || action == "styleAssignmentRedo")
            return assignStyle(value, nullptr);
        if (action == "styleAssignmentInspect" || action == "styleAssignmentCommit")
        {
            const auto view = service->view(selectedClip);
            const auto* track = findById(document.tracks, selectedTrack);
            if (!track || !view)
                return respond("Select a MIDI clip");
            const auto fields = value["target"];
            if (id<InstanceId>(fields["id"]) != view->target.instance
                || id<ContentId>(fields["content"]) != view->target.content
                || id<RevisionId>(fields["revision"]) != view->target.revision)
                return respond("The selected clip changed. Inspect the assignment again.", true);
            if (id<TrackId>(value["sourceTrack"]) != selectedTrack)
                return respond("The selected track changed. Inspect the assignment again.", true);
            const auto sourceRevision = value["sourceRevision"];
            if (action == "styleAssignmentCommit" && (!(sourceRevision.isInt() || sourceRevision.isInt64())
                || juce::int64(sourceRevision) != revision))
                return respond("The project changed. Review the assignment again.", true);
            std::optional<PartInstrument> localSound;
            const auto sound = value["sound"].toString();
            if (sound == "drums") localSound = PartInstrument::drums;
            if (sound == "bass") localSound = PartInstrument::bass;
            if (sound.isNotEmpty() && !localSound)
                return respond("Choose a supported local instrument");
            auto source = document;
#if KEYS_PLUGIN_HOSTING
            if (action == "styleAssignmentCommit" && track->instrumentSlot && !localSound)
            {
                bool modified = false;
                if (const auto result = captureInstrumentState(source, modified, selectedTrack); result.failed())
                    return respond(result.getErrorMessage());
            }
#endif
            PartSnapshot snapshot;
            if (const auto result = snapshotArrangerPart(snapshot, source, selectedTrack, selectedClip,
                     view->target.revision, localSound); result.failed())
                return respond(result.getErrorMessage());
            auto result = assignStyle(value, &snapshot);
            result.getDynamicObject()->setProperty("sourceRevision", revision);
            return result;
        }
    }

    auto result = Result::ok();
    if (action == "deleteTrack")
        return respond(execute(application::EditMidiTrack{workspaceVersion(), id<TrackId>(value["track"]),
                               application::EditMidiTrack::Delete{}}).getErrorMessage());
#if KEYS_PLUGIN_HOSTING
    if (action == "effectState")
    {
        auto response = respond();
        response.getDynamicObject()->setProperty("effects", effectState(id<TrackId>(value["track"])));
        response.getDynamicObject()->setProperty("effectError", effectError);
        response.getDynamicObject()->setProperty("effectPending", effectAdds.contains(id<TrackId>(value["track"])));
        return response;
    }
    if (action == "addEffect" || action == "removeEffect" || action == "moveEffect" || action == "bypassEffect"
        || action == "retryEffect" || action == "effectEditor")
        return respond(editEffect(action, value).getErrorMessage());
    if (action == "loadInstrument" || action == "instrumentEditor" || action == "instrumentBypass"
        || action == "retryInstrument")
    {
        const auto target = id<TrackId>(value["track"]);
        const auto* track = findById(document.tracks, target);
        const auto entry = instruments.find(target);
        const auto generation = entry != instruments.end() ? entry->second.generation : 0;
        if (!track || track->kind != TrackKind::midi || number(value["generation"]) != generation)
            return respond("The instrument slot changed. Select the track again.", true);
        if (action == "instrumentEditor")
            return respond(showInstrumentEditor(target).getErrorMessage());
        if (preview || legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
            return respond("Stop playback before changing an instrument");
        if (action == "loadInstrument")
        {
            if (!value["format"].isString() || !value["identifier"].isString())
                return respond("Choose an instrument");
            return respond(execute(application::AssignMidiInstrument{expectedEpoch, target, generation,
                Instrument::plugin, value["format"].toString(), value["identifier"].toString()}).getErrorMessage());
        }
        if (!track->instrumentSlot)
            return respond("Select a hosted track");
        if (action == "retryInstrument")
        {
            if (entry != instruments.end() && entry->second.loading)
                return respond("The instrument is still loading");
            if (const auto saved = captureInstrumentState(); saved.failed())
                return respond(saved.getErrorMessage());
            const auto& slot = *findById(document.tracks, target)->instrumentSlot;
            const auto queued = enqueueInstrument(target, slot.format, slot.identifier, true);
            if (queued.wasOk())
                changed();
            return respond(queued.getErrorMessage());
        }
        if (!value["bypass"].isBool() || (entry != instruments.end() && entry->second.loading))
            return respond("Wait for the instrument before changing preview");
        stopArrangement();
        auto& slot = *std::find_if(document.tracks.begin(), document.tracks.end(),
            [target](const auto& item) { return item.id == target; })->instrumentSlot;
        slot.bypass = static_cast<bool>(value["bypass"]);
        if (entry != instruments.end())
            entry->second.generation = ++instrumentGeneration;
        quitRequest.modified();
        if (!slot.bypass && (entry == instruments.end() || !entry->second.processor))
            enqueueInstrument(target, slot.format, slot.identifier, true);
        changed();
        return respond();
    }
#endif
    if (action == "new" || action == "open")
    {
#if KEYS_PLUGIN_HOSTING
        if (!static_cast<bool>(value["discard"]))
            if (const auto captured = captureInstrumentState(); captured.failed())
                return respond(captured.getErrorMessage());
#endif
        if (quitRequest.hasChanges() && (!value["discard"].isBool() || !static_cast<bool>(value["discard"])))
            return respond("Save or discard this project's changes first");
        if (action == "new")
            newProject();
        else
            result = chooseFile(false);
    }
    else if (action == "save" || action == "saveAs")
        result = action == "save" && path != juce::File{} ? saveTo(path) : chooseFile(true);
    else if (action == "track")
    {
        const auto kind = value["instrument"].toString();
        auto instrument = Instrument::none;
        if (kind == "bass") instrument = Instrument::bass;
        if (kind == "drums") instrument = Instrument::drums;
#if KEYS_PLUGIN_HOSTING
        if (kind == "plugin")
        {
            if (!value["format"].isString() || !value["identifier"].isString())
                return respond("Choose an installed instrument");
            instrument = Instrument::plugin;
        }
#endif
        result = execute(application::CreateMidiTrack{expectedEpoch, instrument, value["name"].toString(),
                         value["format"].toString(), value["identifier"].toString()});
    }
    else if (action == "clip")
        result = execute(application::CreateMidiClip{expectedEpoch, selectedTrack, number(value["bars"]).value_or(0),
                         value["name"].toString()});
    else if (action == "link")
        result = createClip(0, {}, true);
    else if (action == "select")
        result = execute(application::SelectMidiTrackClip{expectedEpoch, id<TrackId>(value["track"]),
                         id<InstanceId>(value["clip"]), id<PlacementId>(value["placement"])});
    else if (action == "play")
        result = play();
    else if (action == "undo" || action == "redo")
    {
        stopArrangement();
        const auto applied = action == "undo" ? service->undo() : service->redo();
        if (applied.status == MidiEditStatus::applied)
        {
            quitRequest.modified();
            ++arrangementRevision;
            changed(applied.refreshPreview);
        }
        return respond(applied.error, applied.status == MidiEditStatus::historyConflict);
    }
    else
        return edit(value, action, includeState);
    return respond(result.getErrorMessage());
}
}
