#include "MidiEditService.h"
#include <limits>

namespace keys::project
{
namespace
{
MidiEditResult invalid(MidiEditStatus status, const char* detail)
{
    return {status, {}, detail};
}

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

// Sort IDs once per selection, then visit each note exactly once. Duplicate
// selection IDs are invalid, so a multi-note delta can never be applied twice.
std::optional<std::vector<NoteId>> selection(std::span<const NoteId> ids, const MidiSource& midi)
{
    if (ids.empty() || ids.size() > midi.notes.size())
        return {};
    std::vector<NoteId> sorted(ids.begin(), ids.end());
    std::sort(sorted.begin(), sorted.end());
    if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        return {};
    const auto matches = std::count_if(midi.notes.begin(), midi.notes.end(),
        [&](const MidiNote& note) { return std::binary_search(sorted.begin(), sorted.end(), note.id); });
    return static_cast<std::size_t>(matches) == ids.size() ? std::optional{std::move(sorted)} : std::nullopt;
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

std::int64_t snap(std::uint32_t value, std::uint32_t grid, unsigned strength)
{
    const auto nearest = ((static_cast<std::int64_t>(value) + grid / 2) / grid) * grid;
    const auto delta = (nearest - value) * strength;
    return value + (delta + (delta < 0 ? -50 : 50)) / 100;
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
        const auto chosen = selection(remove->ids, midi);
        if (!chosen)
            return false;
        std::erase_if(midi.notes, [&](const auto& note) { return std::binary_search(chosen->begin(), chosen->end(), note.id); });
        changed = true;
        return true;
    }

    if (const auto* adjust = std::get_if<AdjustNotes>(&request))
    {
        const auto chosen = selection(adjust->ids, midi);
        if (!chosen)
            return false;
        for (auto& note : midi.notes)
            if (std::binary_search(chosen->begin(), chosen->end(), note.id) && !editNote(note, *adjust, length, changed))
                return false;
        return true;
    }

    const auto& quantize = std::get<QuantizeNotes>(request);
    if (quantize.gridTicks == 0 || quantize.strength > 100)
        return false;
    const auto chosen = selection(quantize.ids, midi);
    if (!chosen)
        return false;
    for (auto& note : midi.notes)
        if (std::binary_search(chosen->begin(), chosen->end(), note.id))
        {
            const auto duration = quantize.quantizeLength
                ? std::clamp<std::int64_t>(snap(note.length, quantize.gridTicks, quantize.strength), 1, length)
                : note.length;
            const auto start = std::clamp<std::int64_t>(snap(note.tick, quantize.gridTicks, quantize.strength), 0, length - duration);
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
    future.clear();
    if (past.size() == undoLimit)
        past.erase(past.begin());
    past.push_back(std::move(transaction));
}

MidiEditResult MidiEditService::commit(MidiEditTarget target, std::span<const MidiEdit> gesture)
{
    const auto checked = checkTarget(target);
    if (!checked.target || checked.status == MidiEditStatus::staleRevision || gesture.empty())
        return checked;

    const auto before = document.clips.current(target.content);
    auto midi = std::get<MidiSource>(*before->data);
    auto nextId = document.clips.midiIdHighWater(target.content);
    bool changed = false;
    for (const auto& operation : gesture)
        if (!apply(midi, operation, before->length, nextId, changed))
            return invalid(MidiEditStatus::invalidEdit, "Gesture contains an invalid note, selection or range");
    if (!changed)
        return checked;
    const auto revision = nextRevision(*document.clips.find(target.content));
    if (!revision)
        return invalid(MidiEditStatus::invalidEdit, "Clip revision ID space exhausted");

    const auto after = std::make_shared<const ClipRevision>(*revision, before->length, std::move(midi));
    if (const auto appended = document.clips.appendRevision(target.content, after); appended.failed())
        return {MidiEditStatus::invalidEdit, {}, appended.getErrorMessage()};
    remember(Change{target.instance, target.content, before, after});
    target.revision = *revision;
    return {MidiEditStatus::applied, target, {}};
}

std::optional<MidiClipboard> MidiEditService::copy(MidiEditTarget target, std::span<const NoteId> ids) const
{
    if (checkTarget(target).status != MidiEditStatus::noChange)
        return {};
    const auto revision = document.clips.current(target.content);
    const auto& midi = std::get<MidiSource>(*revision->data);
    const auto chosen = selection(ids, midi);
    if (!chosen)
        return {};

    MidiClipboard clipboard;
    auto first = revision->length;
    for (const auto& note : midi.notes)
        if (std::binary_search(chosen->begin(), chosen->end(), note.id))
        {
            first = std::min(first, note.tick);
            clipboard.notes.push_back({note.tick, note.length, note.channel, note.pitch, note.velocity});
        }
    for (auto& note : clipboard.notes)
        note.tick -= first;
    return clipboard;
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
