#include "PianoRollView.h"
#include "diagnostics/MidiEditTiming.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace keys::ui
{
namespace
{
double snapTick(double tick, std::uint32_t step)
{
    return std::floor(tick / step + 0.5) * step;
}
}

bool PianoRollView::bind(const application::MidiWorkspaceSnapshot& snapshot,
                         std::optional<project::AllocatedMidiNoteIds> allocated)
{
    const auto nextInstance = snapshot.clip ? snapshot.clip->target.instance : project::InstanceId{};
    const auto nextContent = snapshot.clip ? snapshot.clip->target.content : project::ContentId{};
    const auto next = snapshot.clip ? snapshot.clip->revision : nullptr;
    const bool replaced = epoch != snapshot.version.epoch || track != snapshot.track
        || instance != nextInstance || content != nextContent;
    if (!replaced && revision == next)
    {
        if (offset == snapshot.offset && playLength == snapshot.playLength)
            return false;
        cancelNoteDrag();
        if (offset != snapshot.offset)
            view.leftTick = snapshot.offset;
        offset = snapshot.offset;
        playLength = snapshot.playLength;
        resize(view.width, view.height);
        return true;
    }

    const editing::EditTimer timing(editing::EditStage::nativeIndex);
    cancelNoteDrag();
    epoch = snapshot.version.epoch;
    track = snapshot.track;
    instance = nextInstance;
    content = nextContent;
    revision = next;
    offset = snapshot.offset;
    playLength = snapshot.playLength;
    const auto previous = replaced ? viewport::Selection{} : std::move(selected);
    selected = {};
    keyboardNote.reset();
    if (replaced)
    {
        cursorTick = 0;
        fitted = false;
        view.leftTick = offset;
        view.topLane = 32;
        view.pixelsPerLane = 11;
    }

    velocities.clear();
    if (revision)
    {
        const auto& midi = std::get<project::MidiSource>(*revision->data);
        std::vector<viewport::Note> notes;
        notes.reserve(midi.notes.size());
        velocities.reserve(midi.notes.size());
        for (const auto& note : midi.notes)
        {
            notes.push_back({note.id, note.tick, note.length, note.pitch});
            velocities.push_back({note.id, note.tick, note.velocity});
            if (allocated ? note.id >= allocated->first && note.id <= allocated->last : previous.contains(note.id))
                selected.click(note.id, true);
        }
        index.emplace(notes);
        const auto byTick = [](const auto& a, const auto& b) { return a.tick < b.tick; };
        if (!std::is_sorted(velocities.begin(), velocities.end(), byTick))
            std::stable_sort(velocities.begin(), velocities.end(), byTick);
        if (replaced && !notes.empty())
        {
            const auto pitches = std::minmax_element(notes.begin(), notes.end(),
                [](const auto& a, const auto& b) { return a.pitch < b.pitch; });
            const auto centre = (pitches.first->pitch + pitches.second->pitch) / 2.0;
            view.topLane = std::max(0.0, 127.0 - centre - view.height / view.pixelsPerLane / 2.0);
        }
    }
    else
        index.reset();
    resize(view.width, view.height);
    return true;
}

viewport::Tick PianoRollView::endTick() const noexcept
{
    return revision ? revision->length : 4 * viewport::ticksPerBar;
}

void PianoRollView::resize(double width, double height)
{
    cancelNoteDrag();
    view.width = width;
    view.height = height;
    if (!fitted && width > 0)
    {
        const auto ticks = std::max<viewport::Tick>(viewport::ticksPerBar,
            std::min<viewport::Tick>(4 * viewport::ticksPerBar, endTick()));
        view.pixelsPerTick = std::clamp(width / ticks, 0.003, 1.5);
        fitted = true;
    }
    view.constrain(endTick());
    project();
}

void PianoRollView::project()
{
    if (index)
        index->project(view, visible);
    else
        visible.clear();
    viewport::projectGrid(view, grid);
}

void PianoRollView::scroll(viewport::Point delta)
{
    cancelNoteDrag();
    view.scroll(delta, endTick());
    project();
}

void PianoRollView::zoom(viewport::Point anchor, double horizontal, double vertical)
{
    cancelNoteDrag();
    view.zoom(anchor, horizontal, vertical, endTick());
    project();
}

void PianoRollView::click(viewport::Point point, bool extend)
{
    keyboardNote = viewport::hitTest(visible, point);
    selected.click(keyboardNote, extend);
}

void PianoRollView::clear()
{
    cancelNoteDrag();
    selected.click({}, false);
    keyboardNote.reset();
}

void PianoRollView::marquee(viewport::Rect area, bool extend)
{
    selected.marquee(visible, area, extend);
    keyboardNote.reset();
}

void PianoRollView::adjacent(int direction, bool extend)
{
    if (visible.empty())
        return;
    auto note = std::find_if(visible.begin(), visible.end(), [this](const auto& item) { return item.id == keyboardNote; });
    if (note == visible.end())
        note = direction > 0 ? visible.begin() : std::prev(visible.end());
    else if (direction > 0 && std::next(note) != visible.end())
        ++note;
    else if (direction < 0 && note != visible.begin())
        --note;
    if (!extend || !selected.contains(note->id))
        selected.click(note->id, extend);
    keyboardNote = note->id;
}

std::uint32_t PianoRollView::pasteTick() const noexcept
{
    return cursorTick;
}

void PianoRollView::setPasteTick(double x, std::uint32_t step)
{
    cursorTick = static_cast<std::uint32_t>(std::clamp(snapTick(view.toMusic({x, 0}).x, std::max(1u, step)),
        0.0, static_cast<double>(endTick() - 1)));
}

std::span<const PianoRollView::VelocityNote> PianoRollView::visibleVelocities() const
{
    const auto at = [&](double x)
    {
        const auto tick = view.toMusic({x, 0}).x;
        return std::lower_bound(velocities.begin(), velocities.end(), tick,
            [](const VelocityNote& note, double boundary) { return note.tick < boundary; });
    };
    return {at(0), at(view.width)};
}

bool PianoRollView::pressVelocity(viewport::Point point, bool extend)
{
    cancelNoteDrag();
    const auto visible = visibleVelocities();
    const auto latest = view.toMusic({point.x + 5, 0}).x;
    const auto after = std::upper_bound(visible.begin(), visible.end(), latest,
        [](double tick, const VelocityNote& note) { return tick < note.tick; });
    if (after == visible.begin())
        return false;
    const auto hit = std::prev(after);
    if (std::abs(view.toScreen(hit->tick, 0).x - point.x) > 5)
        return false;
    const auto id = hit->id;
    keyboardNote = id;
    if (!selected.contains(id) || extend)
        selected.click(id, extend);
    if (selected.contains(id))
    {
        const auto& ids = selected.identities();
        velocityDrag = VelocityDrag{point, {epoch, {instance, content, revision->id},
                                            {ids.begin(), ids.end()}, {}}};
    }
    return true;
}

std::optional<int> PianoRollView::draftVelocity() const noexcept
{
    if (velocityDrag && velocityDrag->command.adjustment)
        return velocityDrag->command.adjustment->velocity;
    return {};
}

double PianoRollView::velocityY(int velocity) noexcept
{
    return velocityHeight - 6.0 - velocity * (velocityHeight - 14.0) / 127.0;
}

bool PianoRollView::pressNote(viewport::Point point, bool extend, std::uint32_t gridStep,
                              std::optional<std::uint32_t> pencilLength)
{
    cancelNoteDrag();
    if (!revision || !viewport::Rect{0, 0, view.width, view.height}.contains(point))
        return false;
    const auto step = std::max(1u, gridStep);
    const auto id = viewport::hitTest(visible, point);
    if (!id)
    {
        if (!pencilLength || revision->length == 0)
            return false;
        const auto at = view.toMusic(point);
        const auto tick = static_cast<std::uint32_t>(std::clamp(snapTick(at.x, step), 0.0, double(revision->length - 1)));
        const auto length = std::clamp(*pencilLength, 1u, revision->length - tick);
        const auto pitch = static_cast<int>(std::clamp(std::ceil(at.y), 0.0, 127.0));
        creation = NoteCreation{point, tick, tick + length, step, pitch};
        return true;
    }
    keyboardNote = id;
    if (extend && selected.contains(*id))
    {
        selected.click(id, true);
        return true;
    }
    if (!selected.contains(*id))
        selected.click(id, extend);

    const auto& source = std::get<project::MidiSource>(*revision->data).notes;
    const auto hit = std::find_if(source.begin(), source.end(), [id](const auto& note) { return note.id == *id; });
    if (hit == source.end())
        return true;

    const auto end = static_cast<viewport::Tick>(hit->tick) + hit->length;
    const auto left = view.toScreen(hit->tick, hit->pitch).x;
    const auto right = view.toScreen(static_cast<double>(end), hit->pitch).x;
    const auto grip = std::min(6.0, (right - left) / 3);
    auto mode = DragMode::move;
    if (left >= 0 && point.x - left <= grip)
        mode = DragMode::left;
    else if (right <= view.width && right - point.x <= grip)
        mode = DragMode::right;

    auto& active = drag.emplace(NoteDrag{epoch, {instance, content, revision->id}, point,
        mode == DragMode::right ? end : hit->tick, step, mode,
        std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max()});
    active.notes.reserve(selected.size());
    for (const auto& note : source)
    {
        if (!selected.contains(note.id))
            continue;
        active.notes.push_back(note);
        const auto start = static_cast<viewport::Tick>(note.tick);
        const auto duration = static_cast<viewport::Tick>(note.length);
        active.minTick = std::max(active.minTick, mode == DragMode::right ? 1 - duration : -start);
        active.maxTick = std::min(active.maxTick, mode == DragMode::left ? duration - 1 : endTick() - start - duration);
        active.minPitch = std::max(active.minPitch, -note.pitch);
        active.maxPitch = std::min(active.maxPitch, 127 - note.pitch);
    }
    return true;
}

bool PianoRollView::updateNoteDrag(viewport::Point point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
        return false;
    if (velocityDrag)
    {
        auto& active = *velocityDrag;
        if (!active.started && std::abs(point.x - active.origin.x) + std::abs(point.y - active.origin.y) < 3)
            return false;
        active.started = true;
        const auto velocity = static_cast<int>(std::clamp(std::round((velocityHeight - 6.0 - (point.y - view.height))
            * 127.0 / (velocityHeight - 14.0)), 1.0, 127.0));
        const auto changed = draftVelocity() != velocity;
        active.command.adjustment = application::NoteAdjustment{0, 0, 0, velocity};
        return changed;
    }
    if (creation)
    {
        auto& note = *creation;
        if (!note.started && std::abs(point.x - note.origin.x) + std::abs(point.y - note.origin.y) < 3)
            return false;
        note.started = true;
        const auto end = static_cast<std::uint32_t>(std::clamp(snapTick(view.toMusic(point).x, note.step),
            double(note.tick + 1), double(revision->length)));
        return end != std::exchange(note.end, end);
    }
    if (!drag)
        return false;
    auto& active = *drag;
    const auto dx = point.x - active.origin.x;
    const auto dy = point.y - active.origin.y;
    if (!active.started && std::abs(dx) + std::abs(dy) < 3)
        return false;

    active.started = true;
    // Snap the grabbed edge with the same midpoint rule as React's Math.round.
    const auto snapped = snapTick(active.anchorTick + dx / view.pixelsPerTick, active.step);
    const auto tick = static_cast<std::int32_t>(std::clamp(snapped - active.anchorTick,
        static_cast<double>(active.minTick), static_cast<double>(active.maxTick)));
    const auto pitch = static_cast<std::int32_t>(std::clamp(std::floor(-dy / view.pixelsPerLane + 0.5),
        static_cast<double>(active.minPitch), static_cast<double>(active.maxPitch)));
    const auto delta = application::NoteAdjustment{active.mode == DragMode::right ? 0 : tick,
        active.mode == DragMode::left ? 0 : tick, active.mode == DragMode::move ? pitch : 0, {}};
    const auto changed = active.delta.start != delta.start || active.delta.end != delta.end || active.delta.pitch != delta.pitch;
    active.delta = delta;
    return changed;
}

std::optional<application::AdjustSelectedMidiNotes> PianoRollView::finishNoteDrag(viewport::Point point)
{
    if (velocityDrag)
    {
        updateNoteDrag(point);
        auto command = std::move(velocityDrag->command);
        velocityDrag.reset();
        return command.adjustment ? std::optional{std::move(command)} : std::nullopt;
    }
    if (!drag)
        return {};
    updateNoteDrag(point);
    auto active = std::move(*drag);
    drag.reset();
    if (active.delta.start == 0 && active.delta.end == 0 && active.delta.pitch == 0)
        return {};
    application::AdjustSelectedMidiNotes command{active.epoch, active.target, {}, active.delta};
    command.ids.reserve(active.notes.size());
    for (const auto& note : active.notes)
        command.ids.push_back(note.id);
    return command;
}

std::optional<application::EditMidiNotes> PianoRollView::finishNoteCreation(viewport::Point point)
{
    if (!creation)
        return {};
    updateNoteDrag(point);
    const auto note = *creation;
    creation.reset();
    return application::EditMidiNotes{epoch, {instance, content, revision->id},
        project::InsertNote{note.tick, note.end - note.tick, 1, note.pitch, 100}};
}

bool PianoRollView::cancelNoteDrag() noexcept
{
    const auto existed = hasNoteDrag() || creation.has_value();
    drag.reset();
    creation.reset();
    velocityDrag.reset();
    return existed;
}

void PianoRollView::draftNotes(std::vector<viewport::Rect>& result) const
{
    result.clear();
    if (creation)
        appendDraft(result, creation->tick, creation->end, creation->pitch);
    if (!drag || (drag->delta.start == 0 && drag->delta.end == 0 && drag->delta.pitch == 0))
        return;
    for (const auto& note : drag->notes)
    {
        const auto start = static_cast<viewport::Tick>(note.tick) + drag->delta.start;
        const auto end = static_cast<viewport::Tick>(note.tick) + note.length + drag->delta.end;
        const auto pitch = note.pitch + drag->delta.pitch;
        appendDraft(result, start, end, pitch);
    }
}

void PianoRollView::appendDraft(std::vector<viewport::Rect>& result, viewport::Tick start, viewport::Tick end, int pitch) const
{
    const auto a = view.toScreen(static_cast<double>(start), pitch);
    const auto b = view.toScreen(static_cast<double>(end), pitch - 1);
    const viewport::Rect clipped{std::max(0.0, a.x), std::max(0.0, a.y),
                                 std::min(view.width, b.x), std::min(view.height, b.y)};
    if (clipped.left < clipped.right && clipped.top < clipped.bottom)
        result.push_back(viewport::noteInk(clipped));
}
}
