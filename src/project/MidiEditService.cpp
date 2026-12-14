#include "MidiEditService.h"
#include "MidiQuantize.h"
#include "diagnostics/MidiEditTiming.h"
#include <limits>

namespace keys::project
{
namespace
{
MidiEditResult invalid(MidiEditStatus status, const char* detail)
{
    return {status, {}, detail};
}

using editing::EditStage;
using editing::EditTimer;

bool sameState(const std::shared_ptr<const ClipRevision>& a, const std::shared_ptr<const ClipRevision>& b) noexcept
{
    return a && b && a->data == b->data && a->length == b->length;
}

std::optional<RevisionId> nextRevision(const ClipContent& content) noexcept
{
    std::uint32_t latest = 0;
    for (const auto& revision : content.revisions)
        if (revision)
            latest = std::max(latest, static_cast<std::uint32_t>(revision->id));
    if (latest == std::numeric_limits<std::uint32_t>::max())
        return {};
    return RevisionId{latest + 1};
}

bool validNote(std::uint32_t clipLength, std::int64_t start, std::int64_t end, std::int64_t pitch, int velocity, int channel)
{
    return start >= 0 && start < end && end <= clipLength
        && pitch >= 0 && pitch <= 127 && velocity >= 1 && velocity <= 127 && channel >= 1 && channel <= 16;
}

std::optional<std::vector<NoteId>> orderedSelection(std::span<const NoteId> ids, std::size_t noteCount)
{
    if (ids.empty() || ids.size() > noteCount)
        return {};
    std::vector<NoteId> sorted(ids.begin(), ids.end());
    std::sort(sorted.begin(), sorted.end());
    if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        return {};
    return sorted;
}

std::optional<std::vector<NoteId>> selection(std::span<const NoteId> ids, const MidiSource& midi)
{
    const EditTimer timing(EditStage::selection);
    auto sorted = orderedSelection(ids, midi.notes.size());
    if (!sorted)
        return {};
    const auto matches = std::count_if(midi.notes.begin(), midi.notes.end(),
        [&](const MidiNote& note) { return std::binary_search(sorted->begin(), sorted->end(), note.id); });
    return static_cast<std::size_t>(matches) == ids.size() ? std::move(sorted) : std::nullopt;
}

struct CapturedNotes
{
    MidiClipboard clipboard;
    std::uint64_t end = 0;
};

std::optional<CapturedNotes> captureNotes(const MidiEditView& view, std::span<const NoteId> ids)
{
    const EditTimer timing(EditStage::selection);
    const auto& source = std::get<MidiSource>(*view.revision->data);
    const auto chosen = orderedSelection(ids, source.notes.size());
    if (!chosen)
        return {};

    CapturedNotes result;
    result.clipboard.notes.reserve(ids.size());
    auto first = view.revision->length;
    for (const auto& note : source.notes)
        if (std::binary_search(chosen->begin(), chosen->end(), note.id))
        {
            first = std::min(first, note.tick);
            result.end = std::max(result.end, static_cast<std::uint64_t>(note.tick) + note.length);
            result.clipboard.notes.push_back({note.tick, note.length, note.channel, note.pitch, note.velocity});
        }
    if (result.clipboard.notes.size() != chosen->size())
        return {};
    for (auto& note : result.clipboard.notes)
        note.tick -= first;
    return result;
}

bool insert(MidiSource& midi, const InsertNote& request, std::uint32_t clipLength, std::uint32_t& nextId)
{
    const auto end = static_cast<std::int64_t>(request.tick) + request.length;
    if (!validNote(clipLength, request.tick, end, request.pitch, request.velocity, request.channel)
        || nextId == std::numeric_limits<std::uint32_t>::max())
        return false;
    midi.notes.push_back({++nextId, request.tick, request.length, request.channel, request.pitch, request.velocity});
    return true;
}

bool editNote(MidiNote& note, const AdjustNotes& edit, std::uint32_t clipLength, bool& changed)
{
    const auto start = static_cast<std::int64_t>(note.tick) + edit.startDelta;
    const auto end = static_cast<std::int64_t>(note.tick) + note.length + edit.endDelta;
    const auto pitch = static_cast<std::int64_t>(note.pitch) + edit.pitchDelta;
    const auto velocity = edit.velocity.value_or(note.velocity);
    if (!validNote(clipLength, start, end, pitch, velocity, note.channel))
        return false;
    const auto length = end - start;
    changed |= start != note.tick || length != note.length || pitch != note.pitch || velocity != note.velocity;
    note.tick = static_cast<std::uint32_t>(start);
    note.length = static_cast<std::uint32_t>(length);
    note.pitch = static_cast<int>(pitch);
    note.velocity = velocity;
    return true;
}

bool adjustNotes(MidiSource& midi, const AdjustNotes& adjust, std::uint32_t length, bool& changed)
{
    const auto chosen = [&]
    {
        const EditTimer timing(EditStage::selection);
        return orderedSelection(adjust.ids, midi.notes.size());
    }();
    if (!chosen)
        return false;

    // Both paths edit only the private candidate. Reject the entire gesture
    // if any requested ID is missing or any new note value is invalid.
    const EditTimer timing(EditStage::adjust);
    if (std::adjacent_find(midi.notes.begin(), midi.notes.end(),
            [](const auto& a, const auto& b) { return a.id >= b.id; }) == midi.notes.end())
    {
        auto next = midi.notes.begin();
        for (const auto id : *chosen)
        {
            while (next != midi.notes.end() && next->id < id)
                ++next;
            if (next == midi.notes.end() || next->id != id || !editNote(*next, adjust, length, changed))
                return false;
            ++next;
        }
        return true;
    }

    std::size_t matched = 0;
    for (auto& note : midi.notes)
        if (std::binary_search(chosen->begin(), chosen->end(), note.id))
        {
            if (!editNote(note, adjust, length, changed))
                return false;
            ++matched;
        }
    return matched == chosen->size();
}

bool apply(MidiSource& midi, const MidiEdit& request, std::uint32_t length, std::uint32_t& nextId, bool& changed)
{
    if (const auto* note = std::get_if<InsertNote>(&request))
    {
        changed = true;
        return insert(midi, *note, length, nextId);
    }
    if (const auto* paste = std::get_if<PasteNotes>(&request))
    {
        if (paste->clipboard.notes.empty())
            return false;
        for (auto note : paste->clipboard.notes)
        {
            const auto start = static_cast<std::uint64_t>(note.tick) + paste->tick;
            if (start >= length)
                return false;
            note.tick = static_cast<std::uint32_t>(start);
            if (!insert(midi, note, length, nextId))
                return false;
        }
        changed = true;
        return true;
    }

    if (const auto* remove = std::get_if<DeleteNotes>(&request))
    {
        const EditTimer timing(EditStage::selection);
        const auto chosen = orderedSelection(remove->ids, midi.notes.size());
        if (!chosen)
            return false;
        const auto erased = std::erase_if(midi.notes, [&](const auto& note)
        {
            return std::binary_search(chosen->begin(), chosen->end(), note.id);
        });
        changed = true;
        return erased == chosen->size();
    }

    if (const auto* adjust = std::get_if<AdjustNotes>(&request))
        return adjustNotes(midi, *adjust, length, changed);

    const auto& quantize = std::get<QuantizeNotes>(request);
    if (quantize.gridTicks == 0 || quantize.strength > 100 || quantize.swing > 100
        || (quantize.quantizeLength && quantize.swing != 0))
        return false;
    const auto chosen = selection(quantize.ids, midi);
    if (!chosen)
        return false;
    for (auto& note : midi.notes)
        if (std::binary_search(chosen->begin(), chosen->end(), note.id))
        {
            const auto duration = quantize.quantizeLength
                ? std::clamp<std::int64_t>(quantizeMidiTick(note.length, quantize.gridTicks, quantize.strength, 0), 1, length)
                : note.length;
            const auto snapped = quantizeMidiTick(note.tick, quantize.gridTicks, quantize.strength, quantize.swing);
            const auto start = std::clamp<std::int64_t>(snapped, 0, length - duration);
            changed |= start != note.tick || duration != note.length;
            note.tick = static_cast<std::uint32_t>(start);
            note.length = static_cast<std::uint32_t>(duration);
        }
    return true;
}
}

MidiEditService::MidiEditService(ProjectDocument& owner) : document(owner)
{
    past.reserve(undoLimit);
    future.reserve(undoLimit);
}

std::optional<MidiEditView> MidiEditService::view(InstanceId id) const
{
    const auto* instance = document.clips.find(id);
    const auto revision = instance ? document.clips.current(instance->content) : nullptr;
    if (!revision || !std::holds_alternative<MidiSource>(*revision->data))
        return {};
    return MidiEditView{{id, instance->content, revision->id}, revision};
}

MidiEditResult MidiEditService::checkTarget(MidiEditTarget target) const
{
    const EditTimer timing(EditStage::target);
    const auto* instance = document.clips.find(target.instance);
    if (!instance)
        return invalid(MidiEditStatus::missingClip, "Clip instance no longer exists");
    const auto revision = document.clips.current(instance->content);
    if (!revision)
        return invalid(MidiEditStatus::missingClip, "Clip revision is missing");
    if (instance->content != target.content || revision->id != target.revision)
        return {MidiEditStatus::staleRevision, MidiEditTarget{target.instance, instance->content, revision->id},
                "Clip changed since the edit began"};
    if (!std::holds_alternative<MidiSource>(*revision->data))
        return invalid(MidiEditStatus::notMidi, "Select an editable MIDI clip");
    return {MidiEditStatus::noChange, target, {}};
}

void MidiEditService::remember(Transaction transaction)
{
    const EditTimer timing(EditStage::history);
    future.clear();
    if (past.size() == undoLimit)
        past.erase(past.begin());
    past.push_back(std::move(transaction));
}

void MidiEditService::rememberStructuralEdit(StructuralEdit edit)
{
    remember(std::move(edit));
}

MidiEditResult MidiEditService::commit(MidiEditTarget target, std::span<const MidiEdit> gesture)
{
    const auto checked = checkTarget(target);
    if (!checked.target || checked.status == MidiEditStatus::staleRevision || gesture.empty())
        return checked;

    const auto before = document.clips.current(target.content);
    auto midi = [&]
    {
        const EditTimer timing(EditStage::copy);
        const auto& source = std::get<MidiSource>(*before->data);
        std::size_t extraNotes = 0;
        if (gesture.size() == 1)
        {
            if (std::holds_alternative<InsertNote>(gesture.front()))
                extraNotes = 1;
            if (const auto* paste = std::get_if<PasteNotes>(&gesture.front()))
                extraNotes = paste->clipboard.notes.size();
        }
        if (!extraNotes)
            return source;

        MidiSource candidate;
        candidate.notes.reserve(source.notes.size() + extraNotes);
        candidate.notes.assign(source.notes.begin(), source.notes.end());
        candidate.events = source.events;
        return candidate;
    }();
    auto nextId = document.clips.midiIdHighWater(target.content);
    const auto originalHighWater = nextId;
    bool changed = false;
    for (const auto& operation : gesture)
        if (!apply(midi, operation, before->length, nextId, changed))
            return invalid(MidiEditStatus::invalidEdit, "Gesture contains an invalid note, selection or range");
    if (!changed)
        return checked;
    const auto revision = nextRevision(*document.clips.find(target.content));
    if (!revision)
        return invalid(MidiEditStatus::invalidEdit, "Clip revision ID space exhausted");

    std::shared_ptr<const ClipRevision> after;
    {
        const EditTimer timing(EditStage::revision);
        after = std::make_shared<const ClipRevision>(*revision, before->length, std::move(midi));
        if (const auto appended = document.clips.appendRevision(target.content, after); appended.failed())
            return {MidiEditStatus::invalidEdit, {}, appended.getErrorMessage()};
    }
    remember(Change{target.instance, target.content, before, after});
    target.revision = *revision;
    MidiEditResult result{MidiEditStatus::applied, target, {}};
    if (nextId > originalHighWater)
        result.allocatedNotes = AllocatedMidiNoteIds{originalHighWater + 1, nextId};
    return result;
}

std::optional<MidiClipboard> MidiEditService::copy(MidiEditTarget target, std::span<const NoteId> ids) const
{
    if (checkTarget(target).status != MidiEditStatus::noChange)
        return {};
    auto captured = captureNotes(*view(target.instance), ids);
    if (!captured)
        return {};
    return std::move(captured->clipboard);
}

MidiEditResult MidiEditService::duplicate(MidiEditTarget target, std::span<const NoteId> ids, std::uint32_t grid)
{
    const auto checked = checkTarget(target);
    if (checked.status != MidiEditStatus::noChange)
        return checked;
    const auto selected = view(target.instance);
    auto captured = captureNotes(*selected, ids);
    if (!captured)
        return invalid(MidiEditStatus::invalidEdit, "Select notes to duplicate");
    if (grid == 0)
        return invalid(MidiEditStatus::invalidEdit, "Invalid edit or notes do not fit");
    const auto start = (captured->end + grid - 1) / grid * grid;
    if (start >= selected->revision->length)
        return invalid(MidiEditStatus::invalidEdit, "Invalid edit or notes do not fit");
    const MidiEdit operation = PasteNotes{std::move(captured->clipboard), static_cast<std::uint32_t>(start)};
    return commit(target, std::span(&operation, 1));
}

MidiEditResult MidiEditService::makeIndependent(MidiEditTarget target, ContentId newContent)
{
    const auto checked = checkTarget(target);
    if (checked.status != MidiEditStatus::noChange)
        return checked;
    const auto original = document.clips.current(target.content);
    const auto created = document.clips.duplicateContent(target.content, newContent);
    if (created.failed())
        return {MidiEditStatus::invalidEdit, {}, created.getErrorMessage()};
    for (auto& instance : document.clips.instances)
        if (instance.id == target.instance)
            instance.content = newContent;
    remember(Fork{target.instance, target.content, newContent, original});
    return {MidiEditStatus::applied, view(target.instance)->target, {}};
}

MidiEditResult MidiEditService::restore(const Transaction& transaction, bool forward)
{
    if (const auto* structural = std::get_if<StructuralEdit>(&transaction))
    {
        const auto result = (*structural)(forward);
        return {result.wasOk() ? MidiEditStatus::applied : MidiEditStatus::historyConflict,
                {}, result.getErrorMessage(), {}, false};
    }
    if (const auto* change = std::get_if<Change>(&transaction))
    {
        const auto active = document.clips.current(change->content);
        if (!sameState(active, forward ? change->before : change->after))
            return invalid(MidiEditStatus::historyConflict, "Clip changed outside this edit history");
        const auto id = nextRevision(*document.clips.find(change->content));
        if (!id)
            return invalid(MidiEditStatus::invalidEdit, "Clip revision ID space exhausted");
        const auto& source = forward ? change->after : change->before;
        const auto appended = document.clips.appendRevision(change->content, std::make_shared<const ClipRevision>(*id, *source));
        if (appended.failed())
            return {MidiEditStatus::invalidEdit, {}, appended.getErrorMessage()};
        const auto currentView = view(change->instance);
        return {MidiEditStatus::applied, currentView && currentView->target.content == change->content ? std::optional{currentView->target} : std::nullopt, {}};
    }

    const auto& fork = std::get<Fork>(transaction);
    const auto source = forward ? fork.linked : fork.independent;
    const auto target = forward ? fork.independent : fork.linked;
    for (auto& instance : document.clips.instances)
        if (instance.id == fork.instance && instance.content == source)
        {
            const auto linked = document.clips.current(fork.linked);
            const auto independent = document.clips.current(fork.independent);
            if (!sameState(independent, fork.original) || !sameState(linked, fork.original)
                || linked->length < instance.offset || linked->length - instance.offset < instance.length)
                break;

            // Advance the destination revision even though its payload is the
            // same. A gesture from before the relink must not become valid again.
            const auto id = nextRevision(*document.clips.find(target));
            if (!id)
                return invalid(MidiEditStatus::invalidEdit, "Clip revision ID space exhausted");
            const auto& payload = forward ? independent : linked;
            const auto appended = document.clips.appendRevision(target, std::make_shared<const ClipRevision>(*id, *payload));
            if (appended.failed())
                return {MidiEditStatus::invalidEdit, {}, appended.getErrorMessage()};
            instance.content = target;
            return {MidiEditStatus::applied, MidiEditTarget{instance.id, target, *id}, {}};
        }
    return invalid(MidiEditStatus::historyConflict, "Linked clip or placement changed outside this edit history");
}

MidiEditResult MidiEditService::undo()
{
    if (past.empty())
        return {MidiEditStatus::noChange, {}, {}};
    const auto result = restore(past.back(), false);
    if (result.status == MidiEditStatus::applied)
    {
        future.push_back(std::move(past.back()));
        past.pop_back();
    }
    return result;
}

MidiEditResult MidiEditService::redo()
{
    if (future.empty())
        return {MidiEditStatus::noChange, {}, {}};
    const auto result = restore(future.back(), true);
    if (result.status == MidiEditStatus::applied)
    {
        past.push_back(std::move(future.back()));
        future.pop_back();
    }
    return result;
}
}
