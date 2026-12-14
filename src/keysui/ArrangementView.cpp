#include "ArrangementView.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <tuple>

namespace keys::ui
{
namespace
{
constexpr double minScale = 1.0 / 768, maxScale = 0.5;
constexpr auto maxTick = std::uint64_t{2} * UINT32_MAX;
}

void ArrangementView::bind(application::ArrangementWorkspaceSnapshot snapshot)
{
    const auto prior = selection();
    const auto oldId = prior ? prior->id : project::PlacementId{};
    const auto oldStart = prior ? prior->start : 0;
    const auto oldTrack = cursorTrack;
    const auto selectedId = snapshot.selectionHint.value_or(oldId);
    const bool sameProject = source.version.epoch == snapshot.version.epoch;
    source = std::move(snapshot);
    if (!sameProject)
    {
        left = top = 0;
        scale = 1.0 / 24;
        cursorTick = 0;
        cursorTrack = {};
    }
    selected.reset();
    extent = ticksPerBar * 4;
    unavailable = 0;
    indexes.resize(source.lanes.size());
    double y = 0;
    for (std::size_t row = 0; row < source.lanes.size(); ++row)
    {
        auto& lane = source.lanes[row];
        auto& indexed = indexes[row];
        unavailable += lane.unavailable;
        std::ranges::sort(lane.placements, [](const auto& a, const auto& b) {
            return std::tie(a.start, a.id) < std::tie(b.start, b.id);
        });
        indexed.top = y;
        indexed.clips.resize(lane.placements.size());
        using Active = std::pair<std::uint64_t, std::size_t>;
        std::priority_queue<Active, std::vector<Active>, std::greater<>> busy;
        std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> free;
        std::size_t strips = 0;
        for (std::size_t i = 0; i < lane.placements.size(); ++i)
        {
            const auto& clip = lane.placements[i];
            while (!busy.empty() && busy.top().first <= clip.start)
            {
                free.push(busy.top().second);
                busy.pop();
            }
            const auto band = free.empty() ? strips++ : free.top();
            if (!free.empty())
                free.pop();
            indexed.clips[i].strip = band;
            busy.push({clip.end(), band});
            extent = std::max(extent, clip.end());
            if ((sameProject || source.selectionHint) && clip.id == selectedId)
                selected = Location{row, i};
        }
        y += laneHeader * 2 + strip * std::max(std::size_t{1}, strips);
        indexed.bottom = y;
        index(row, 0, lane.placements.size());
    }
    if (cursorTrack != project::TrackId{}
        && std::ranges::find(source.lanes, cursorTrack, &application::ArrangementLane::id) == source.lanes.end())
    {
        const auto first = std::ranges::find(source.lanes, true, &application::ArrangementLane::midi);
        cursorTrack = first == source.lanes.end() ? project::TrackId{} : first->id;
    }
    if (selected && source.selectionHint && (!sameProject || selectedId != oldId
        || oldStart != selection()->start || oldTrack != source.lanes[selected->lane].id))
    {
        select(*selected);
        reveal(*selected);
    }
    else
        project();
}

std::uint64_t ArrangementView::index(std::size_t lane, std::size_t begin, std::size_t end)
{
    if (begin == end)
        return 0;
    const auto mid = begin + (end - begin) / 2;
    return indexes[lane].clips[mid].maxEnd = std::max({source.lanes[lane].placements[mid].end(),
        index(lane, begin, mid), index(lane, mid + 1, end)});
}

void ArrangementView::resize(double width, double height)
{
    viewWidth = std::max(headerWidth + 1, width);
    viewHeight = std::max(1.0, height);
    project();
}

void ArrangementView::clampScroll()
{
    const auto visible = (viewWidth - headerWidth) / scale;
    left = std::clamp(left, 0.0, std::max(0.0, double(extent) + ticksPerBar - visible));
    top = std::clamp(top, 0.0, std::max(0.0, (indexes.empty() ? 0.0 : indexes.back().bottom) - viewHeight));
}

void ArrangementView::scroll(double x, double y)
{
    left += x / scale;
    top += y;
    project();
}

void ArrangementView::zoom(double anchorX, double factor)
{
    const auto delta = std::clamp(anchorX, headerWidth, viewWidth) - headerWidth;
    const auto anchor = left + delta / scale;
    scale = std::clamp(scale * factor, minScale, maxScale);
    left = anchor - delta / scale;
    project();
}

std::uint64_t ArrangementView::toTick(double x) const noexcept
{
    return static_cast<std::uint64_t>(std::clamp(left + (x - headerWidth) / scale, 0.0, double(maxTick)));
}

void ArrangementView::project()
{
    clampScroll();
    laneVisuals.clear();
    clipVisuals.clear();
    const auto first = std::upper_bound(indexes.begin(), indexes.end(), top,
        [](double y, const auto& lane) { return y < lane.bottom; });
    const auto right = left + (viewWidth - headerWidth) / scale;
    for (auto it = first; it != indexes.end() && it->top < top + viewHeight; ++it)
    {
        const auto lane = static_cast<std::size_t>(it - indexes.begin());
        laneVisuals.push_back({lane, it->top - top, it->bottom - top});
        collect(lane, 0, it->clips.size(), right);
    }
}

void ArrangementView::collect(std::size_t lane, std::size_t begin, std::size_t end, double right)
{
    if (begin == end)
        return;
    const auto mid = begin + (end - begin) / 2;
    const auto& clips = source.lanes[lane].placements;
    const auto& layout = indexes[lane];
    if (double(layout.clips[mid].maxEnd) <= left || clips[begin].start >= right)
        return;
    collect(lane, begin, mid, right);
    const auto& clip = clips[mid];
    if (clip.start < right && double(clip.end()) > left)
    {
        const auto x = toX(clip.start);
        const auto y = layout.top - top + laneHeader + layout.clips[mid].strip * strip;
        const viewport::Rect bounds{std::max(headerWidth, x), std::max(0.0, y),
            std::min(viewWidth, std::max(x + 1, toX(clip.end()))), std::min(viewHeight, y + strip - 2)};
        if (bounds.left < bounds.right && bounds.top < bounds.bottom)
            clipVisuals.push_back({lane, mid, bounds, x >= headerWidth});
    }
    collect(lane, mid + 1, end, right);
}

const application::ArrangementPlacement* ArrangementView::selection() const noexcept
{
    return selected ? &source.lanes[selected->lane].placements[selected->clip] : nullptr;
}

void ArrangementView::select(Location location)
{
    selected = location;
    cursorTick = selection()->start;
    cursorTrack = source.lanes[location.lane].id;
}

const ArrangementView::ClipVisual* ArrangementView::hit(viewport::Point point) const noexcept
{
    for (auto it = clipVisuals.rbegin(); it != clipVisuals.rend(); ++it)
        if (it->bounds.contains(point))
            return &*it;
    return nullptr;
}

project::TrackId ArrangementView::trackAt(double y) const noexcept
{
    const auto found = std::ranges::find_if(laneVisuals, [y](const auto& lane) {
        return y >= lane.top && y < lane.bottom;
    });
    return found == laneVisuals.end() || y < 0 || y >= viewHeight
        ? project::TrackId{} : source.lanes[found->lane].id;
}

project::TrackId ArrangementView::adjacentMidiTrack(int direction) const noexcept
{
    const auto from = std::ranges::find(source.lanes, cursorTrack, &application::ArrangementLane::id);
    if (from != source.lanes.end())
        for (auto row = (from - source.lanes.begin()) + direction;
             row >= 0 && row < static_cast<std::ptrdiff_t>(source.lanes.size()); row += direction)
            if (source.lanes[static_cast<std::size_t>(row)].midi)
                return source.lanes[static_cast<std::size_t>(row)].id;
    return {};
}

bool ArrangementView::click(viewport::Point point)
{
    if (point.x < 0 || point.x >= viewWidth || point.y >= viewHeight)
        return false;
    if (const auto* item = hit(point))
    {
        select({item->lane, item->clip});
        return true;
    }
    if (const auto lane = trackAt(point.y); lane != project::TrackId{})
    {
        clearSelection();
        cursorTrack = lane;
    }
    if (point.x >= headerWidth)
        cursorTick = toTick(point.x);
    return true;
}

void ArrangementView::reveal(Location location)
{
    const auto& clip = *selection();
    const auto& lane = indexes[location.lane];
    const auto y = lane.top + laneHeader + lane.clips[location.clip].strip * strip;
    if (y < top || y + strip > top + viewHeight)
        top = y;
    if (clip.start < left || toX(clip.start) >= viewWidth)
        left = clip.start;
    project();
}

bool ArrangementView::focus(project::PlacementId id)
{
    const auto* active = selection();
    if (id == (active ? active->id : project::PlacementId{}))
        return false;
    if (id != project::PlacementId{})
        for (std::size_t lane = 0; lane < source.lanes.size(); ++lane)
        {
            const auto& clips = source.lanes[lane].placements;
            const auto found = std::ranges::find(clips, id, &application::ArrangementPlacement::id);
            if (found == clips.end())
                continue;
            select({lane, static_cast<std::size_t>(found - clips.begin())});
            reveal(*selected);
            return true;
        }
    clearSelection();
    return true;
}

bool ArrangementView::adjacent(int direction)
{
    if (selected)
    {
        auto next = *selected;
        const auto& placements = source.lanes[next.lane].placements;
        if (direction > 0 && next.clip + 1 < placements.size())
        {
            select({next.lane, next.clip + 1});
            reveal(*selected);
            return true;
        }
        if (direction < 0 && next.clip > 0)
        {
            select({next.lane, next.clip - 1});
            reveal(*selected);
            return true;
        }
    }
    const auto count = static_cast<std::ptrdiff_t>(source.lanes.size());
    const auto begin = selected ? static_cast<std::ptrdiff_t>(selected->lane) + direction
                                : (direction > 0 ? 0 : count - 1);
    for (std::ptrdiff_t step = 0; step < count; ++step)
    {
        const auto row = (begin + step * direction + count) % count;
        const auto lane = static_cast<std::size_t>(row);
        if (const auto size = source.lanes[lane].placements.size())
        {
            select({lane, direction > 0 ? 0 : size - 1});
            reveal(*selected);
            return true;
        }
    }
    return false;
}
}
