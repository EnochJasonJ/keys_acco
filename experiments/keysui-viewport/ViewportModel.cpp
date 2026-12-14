#include "ViewportModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace keys::viewport
{
bool Rect::contains(Point point) const noexcept
{
    return left <= point.x && point.x < right && top <= point.y && point.y < bottom;
}

bool Rect::overlaps(Rect other) const noexcept
{
    return left < other.right && other.left < right && top < other.bottom && other.top < bottom;
}

Rect between(Point a, Point b) noexcept
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

Rect noteInk(Rect bounds) noexcept
{
    const auto inset = std::min(0.75, (bounds.bottom - bounds.top) * 0.2);
    bounds.top += inset;
    bounds.bottom -= inset;
    return bounds;
}

Point Viewport::toScreen(double tick, double pitch) const noexcept
{
    return {(tick - leftTick) * pixelsPerTick, (127 - pitch - topLane) * pixelsPerLane};
}

Point Viewport::toMusic(Point point) const noexcept
{
    return {leftTick + point.x / pixelsPerTick, 127 - topLane - point.y / pixelsPerLane};
}

void Viewport::constrain(Tick endTick) noexcept
{
    leftTick = std::clamp(leftTick, 0.0, std::max(0.0, static_cast<double>(endTick) - width / pixelsPerTick));
    topLane = std::clamp(topLane, 0.0, std::max(0.0, 128.0 - height / pixelsPerLane));
}

void Viewport::scroll(Point pixels, Tick endTick) noexcept
{
    leftTick += pixels.x / pixelsPerTick;
    topLane += pixels.y / pixelsPerLane;
    constrain(endTick);
}

void Viewport::zoom(Point anchor, double horizontalFactor, double verticalFactor, Tick endTick) noexcept
{
    const auto music = toMusic(anchor);
    pixelsPerTick = std::clamp(pixelsPerTick * horizontalFactor, 0.003, 1.5);
    pixelsPerLane = std::clamp(pixelsPerLane * verticalFactor, 7.0, 36.0);
    leftTick = music.x - anchor.x / pixelsPerTick;
    topLane = 127 - music.y - anchor.y / pixelsPerLane;
    constrain(endTick);
}

NoteIndex::NoteIndex(std::span<const Note> notes)
{
    // This cap keeps integer ticks exact in the floating-point display transform.
    constexpr Tick maxTick = Tick{1} << 48;
    std::vector<NoteId> ids;
    ids.reserve(notes.size());
    for (const auto note : notes)
    {
        if (note.id == 0 || note.pitch < 0 || note.pitch >= static_cast<int>(pitches.size())
            || note.start < 0 || note.start >= maxTick || note.duration <= 0 || note.duration > maxTick - note.start)
            throw std::invalid_argument("Invalid viewport note");
        const auto end = note.start + note.duration;
        pitches[static_cast<std::size_t>(note.pitch)].push_back({note, end});
        lastTick = std::max(lastTick, end);
        ids.push_back(note.id);
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end())
        throw std::invalid_argument("Duplicate viewport note ID");

    for (auto& lane : pitches)
    {
        std::sort(lane.begin(), lane.end(), [](const Entry& a, const Entry& b)
        {
            return std::tie(a.note.start, a.note.id) < std::tie(b.note.start, b.note.id);
        });
        prepare(lane);
    }
}

Tick NoteIndex::prepare(std::span<Entry> lane)
{
    if (lane.empty())
        return 0;
    const auto middle = lane.size() / 2;
    auto& entry = lane[middle];
    entry.subtreeEnd = std::max({entry.subtreeEnd, prepare(lane.first(middle)), prepare(lane.subspan(middle + 1))});
    return entry.subtreeEnd;
}

void NoteIndex::projectLane(std::span<const Entry> lane, const Viewport& viewport,
                            double left, double right, std::vector<VisibleNote>& result)
{
    if (lane.empty() || static_cast<double>(lane.front().note.start) >= right)
        return;
    const auto middle = lane.size() / 2;
    const auto& entry = lane[middle];
    if (static_cast<double>(entry.subtreeEnd) <= left)
        return;
    projectLane(lane.first(middle), viewport, left, right, result);
    const auto& note = entry.note;
    const auto end = note.start + note.duration;
    if (static_cast<double>(note.start) < right && static_cast<double>(end) > left)
    {
        const auto start = viewport.toScreen(static_cast<double>(note.start), note.pitch);
        const auto finish = viewport.toScreen(static_cast<double>(end), note.pitch - 1);
        result.push_back({note.id, {std::max(0.0, start.x), std::max(0.0, start.y),
                                    std::min(viewport.width, finish.x), std::min(viewport.height, finish.y)}});
    }
    projectLane(lane.subspan(middle + 1), viewport, left, right, result);
}

void NoteIndex::project(const Viewport& viewport, std::vector<VisibleNote>& result) const
{
    result.clear();
    if (viewport.width <= 0 || viewport.height <= 0)
        return;
    const auto right = viewport.toMusic({viewport.width, 0}).x;
    const auto firstLane = std::max(0, static_cast<int>(std::floor(viewport.topLane)));
    const auto lastLane = std::min(128, static_cast<int>(std::ceil(viewport.topLane + viewport.height / viewport.pixelsPerLane)));
    for (int lane = firstLane; lane < lastLane; ++lane)
        projectLane(pitches[static_cast<std::size_t>(127 - lane)], viewport, viewport.leftTick, right, result);
}

void projectGrid(const Viewport& viewport, std::vector<GridLine>& result)
{
    result.clear();
    const auto right = viewport.toMusic({viewport.width, 0}).x;
    Tick spacing = 120;
    while (static_cast<double>(spacing) * viewport.pixelsPerTick < 14)
        spacing *= 2;
    auto tick = static_cast<Tick>(std::ceil(viewport.leftTick / static_cast<double>(spacing))) * spacing;
    for (; static_cast<double>(tick) < right; tick += spacing)
        result.push_back({tick, viewport.toScreen(static_cast<double>(tick), 0).x});
}

std::optional<NoteId> hitTest(std::span<const VisibleNote> notes, Point point) noexcept
{
    for (auto i = notes.rbegin(); i != notes.rend(); ++i)
        if (i->bounds.contains(point))
            return i->id;
    return {};
}

bool Selection::click(std::optional<NoteId> id, bool extend)
{
    if (extend)
    {
        if (!id)
            return false;
        if (ids.erase(*id) == 0)
            ids.insert(*id);
        return true;
    }
    if (id && ids.size() == 1 && ids.contains(*id))
        return false;
    const bool changed = !ids.empty() || id.has_value();
    ids.clear();
    if (id)
        ids.insert(*id);
    return changed;
}

bool Selection::marquee(std::span<const VisibleNote> visible, Rect area, bool extend)
{
    auto next = extend ? ids : std::set<NoteId>{};
    if (area.left < area.right && area.top < area.bottom)
        for (const auto& note : visible)
            if (note.bounds.overlaps(area))
                next.insert(note.id);
    if (next == ids)
        return false;
    ids.swap(next);
    return true;
}

std::vector<Note> makeFixture(std::size_t count, bool dense)
{
    // The documented comparison workloads fit comfortably inside NoteId and Tick.
    if (count > 262144)
        throw std::invalid_argument("Viewport fixture exceeds 262144 notes");
    std::vector<Note> notes;
    notes.reserve(count);
    for (std::size_t i = 1; i <= count; ++i)
    {
        const auto start = dense ? (i - 1) * (16 * ticksPerBeat) / count : (i / 8) * 120;
        notes.push_back({static_cast<NoteId>(i), static_cast<Tick>(start),
                         60 + static_cast<Tick>(i % 16) * 30, 36 + static_cast<int>((37 * i) % 60)});
    }
    return notes;
}
}
