#pragma once

#include "ProjectDocument.h"
#include <span>

namespace keys::project
{
using NoteId = std::uint32_t;

struct MidiEditTarget
{
    InstanceId instance {};
    ContentId content {};
    RevisionId revision {};
};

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
};

struct MidiClipboard
{
    std::vector<InsertNote> notes; // Relative to the earliest copied note.
};

struct PasteNotes { MidiClipboard clipboard; std::uint32_t tick; };
using MidiEdit = std::variant<InsertNote, DeleteNotes, AdjustNotes, QuantizeNotes, PasteNotes>;

enum class MidiEditStatus { applied, noChange, missingClip, notMidi, staleRevision, invalidEdit, historyConflict };

struct MidiEditResult
{
    MidiEditStatus status;
    std::optional<MidiEditTarget> target;
    juce::String error;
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
    MidiEditResult makeIndependent(MidiEditTarget target, ContentId newContent);
    MidiEditResult undo();
    MidiEditResult redo();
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
    using Transaction = std::variant<Change, Fork>;

    MidiEditResult checkTarget(MidiEditTarget target) const;
    MidiEditResult restore(const Transaction& transaction, bool forward);
    void remember(Transaction transaction);

    ProjectDocument& document;
    std::vector<Transaction> past, future;
};
}
