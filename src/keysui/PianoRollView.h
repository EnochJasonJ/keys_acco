#pragma once

#include "application/AdjustSelectedMidiNotes.h"
#include "application/EditMidiNotes.h"
#include "application/MidiWorkspace.h"
#include "ViewportModel.h"

namespace keys::ui
{
class PianoRollView
{
public:
    // The immutable revision controls the interval index. Selection belongs to
    // this UI session and can survive edits only for IDs still in the clip.
    bool bind(const application::MidiWorkspaceSnapshot&, std::optional<project::AllocatedMidiNoteIds> allocated = {});
    void resize(double width, double height);
    void scroll(viewport::Point delta);
    void zoom(viewport::Point anchor, double horizontal, double vertical);
    void click(viewport::Point point, bool extend);
    void clear();
    void marquee(viewport::Rect area, bool extend);
    void adjacent(int direction, bool extend);
    std::uint32_t pasteTick() const noexcept;
    void setPasteTick(double x, std::uint32_t step);
    static constexpr int velocityHeight = 58;
    struct VelocityNote { project::NoteId id; std::uint32_t tick; int velocity; };
    std::span<const VelocityNote> visibleVelocities() const;
    bool pressVelocity(viewport::Point point, bool extend);
    bool hasVelocityDrag() const noexcept { return velocityDrag.has_value(); }
    std::optional<int> draftVelocity() const noexcept;
    static double velocityY(int velocity) noexcept;
    // Returns true for a note hit or an armed Pencil gesture. The Pencil
    // click length is the configured grid even when snap (gridStep) is off.
    bool pressNote(viewport::Point point, bool extend, std::uint32_t gridStep,
                   std::optional<std::uint32_t> pencilLength = {});
    bool updateNoteDrag(viewport::Point point);
    std::optional<application::AdjustSelectedMidiNotes> finishNoteDrag(viewport::Point point);
    std::optional<application::EditMidiNotes> finishNoteCreation(viewport::Point point);
    bool cancelNoteDrag() noexcept;
    bool hasNoteDrag() const noexcept { return drag.has_value() || velocityDrag.has_value(); }
    bool hasNoteCreation() const noexcept { return creation.has_value(); }
    void draftNotes(std::vector<viewport::Rect>& result) const;

    const viewport::Viewport& transform() const noexcept { return view; }
    const auto& notes() const noexcept { return visible; }
    const auto& lines() const noexcept { return grid; }
    const auto& selection() const noexcept { return selected; }

private:
    enum class DragMode { move, left, right };
    struct NoteDrag
    {
        application::ProjectEpoch epoch;
        project::MidiEditTarget target;
        viewport::Point origin;
        viewport::Tick anchorTick;
        std::uint32_t step;
        DragMode mode;
        viewport::Tick minTick, maxTick;
        int minPitch = -127, maxPitch = 127;
        bool started = false;
        application::NoteAdjustment delta;
        std::vector<project::MidiNote> notes;
    };
    struct NoteCreation
    {
        viewport::Point origin;
        std::uint32_t tick, end, step;
        int pitch;
        bool started = false;
    };
    struct VelocityDrag
    {
        viewport::Point origin;
        application::AdjustSelectedMidiNotes command;
        bool started = false;
    };

    void project();
    viewport::Tick endTick() const noexcept;
    void appendDraft(std::vector<viewport::Rect>&, viewport::Tick start, viewport::Tick end, int pitch) const;

    application::ProjectEpoch epoch {};
    project::TrackId track {};
    project::InstanceId instance {};
    project::ContentId content {};
    std::shared_ptr<const project::ClipRevision> revision;
    std::optional<viewport::NoteIndex> index;
    viewport::Viewport view;
    std::vector<viewport::VisibleNote> visible;
    std::vector<viewport::GridLine> grid;
    viewport::Selection selected;
    std::optional<viewport::NoteId> keyboardNote;
    std::optional<NoteDrag> drag;
    std::optional<NoteCreation> creation;
    std::optional<VelocityDrag> velocityDrag;
    std::vector<VelocityNote> velocities;
    std::uint32_t cursorTick = 0;
    std::uint32_t offset = 0, playLength = 0;
    bool fitted = false;
};
}
