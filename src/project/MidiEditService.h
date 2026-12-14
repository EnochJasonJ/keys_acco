#pragma once

#include <functional>

#include "ProjectDocument.h"
#include <span>

namespace keys::project
{
struct MidiEditView
{
    MidiEditTarget target;
    std::shared_ptr<const ClipRevision> revision;
};

struct InsertNote { std::uint32_t tick, length; int channel, pitch, velocity; };
struct DeleteNotes { std::vector<NoteId> ids; };

// Deltas apply to all selected notes. Move both edges to move a note, or alter
// one edge to resize. Pitch and velocity can change in the same gesture.
struct AdjustNotes
{
    std::vector<NoteId> ids;
    std::int32_t startDelta = 0, endDelta = 0, pitchDelta = 0;
    std::optional<int> velocity;
};

struct QuantizeNotes
{
    std::vector<NoteId> ids;
    std::uint32_t gridTicks;
    unsigned strength = 100;
    bool quantizeLength = false;
    unsigned swing = 0;
};

struct MidiClipboard
{
    std::vector<InsertNote> notes; // Relative to the earliest copied note.
};

struct PasteNotes { MidiClipboard clipboard; std::uint32_t tick; };
using MidiEdit = std::variant<InsertNote, DeleteNotes, AdjustNotes, QuantizeNotes, PasteNotes>;

enum class MidiEditStatus
{
    applied, noChange, missingClip, notMidi, staleRevision, invalidEdit, historyConflict,
    staleProject, busy
};

struct AllocatedMidiNoteIds
{
    NoteId first, last; // Inclusive. IDs come from the content's edit allocator.
};

struct MidiEditResult
{
    MidiEditStatus status;
    std::optional<MidiEditTarget> target;
    juce::String error;
    std::optional<AllocatedMidiNoteIds> allocatedNotes = {};
    bool refreshPreview = true;
};

// One service for the lifetime of the open document, used on its control thread.
// A request may contain several operations. Successful gestures are one undo step.
class MidiEditService
{
public:
    static constexpr std::size_t undoLimit = 128;
    explicit MidiEditService(ProjectDocument& document);

    std::optional<MidiEditView> view(InstanceId instance) const;
    MidiEditResult commit(MidiEditTarget target, std::span<const MidiEdit> gesture);
    std::optional<MidiClipboard> copy(MidiEditTarget target, std::span<const NoteId> ids) const;
    MidiEditResult duplicate(MidiEditTarget target, std::span<const NoteId> ids, std::uint32_t grid);
    MidiEditResult makeIndependent(MidiEditTarget target, ContentId newContent);
    MidiEditResult undo();
    MidiEditResult redo();
    // Structural authoring uses the same ordered history as note/clip edits.
    // The owner applies and validates the delta on the control thread.
    using StructuralEdit = std::function<juce::Result(bool forward)>;
    void rememberStructuralEdit(StructuralEdit edit);
    void discardRedo() noexcept { future.clear(); }
    bool canUndo() const noexcept { return !past.empty(); }
    bool canRedo() const noexcept { return !future.empty(); }

private:
    struct Change
    {
        InstanceId instance;
        ContentId content;
        std::shared_ptr<const ClipRevision> before, after;
    };
    struct Fork
    {
        InstanceId instance;
        ContentId linked, independent;
        std::shared_ptr<const ClipRevision> original;
    };
    using Transaction = std::variant<Change, Fork, StructuralEdit>;

    MidiEditResult checkTarget(MidiEditTarget target) const;
    MidiEditResult restore(const Transaction& transaction, bool forward);
    void remember(Transaction transaction);

    ProjectDocument& document;
    std::vector<Transaction> past, future;
};
}
