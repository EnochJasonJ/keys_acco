#pragma once

#include "application/ArrangementWorkspace.h"
#include "ViewportModel.h"

namespace keys::ui
{
class ArrangementView
{
public:
    static constexpr double headerWidth = 174, laneHeader = 10, strip = 24;
    static constexpr std::uint64_t ticksPerBar = 3840, ticksPerBeat = 960;
    struct LaneVisual { std::size_t lane; double top, bottom; };
    struct ClipVisual
    {
        std::size_t lane, clip;
        viewport::Rect bounds;
        bool hasStart;
    };

    void bind(application::ArrangementWorkspaceSnapshot snapshot);
    void resize(double width, double height);
    void scroll(double x, double y);
    void zoom(double anchorX, double factor);
    bool click(viewport::Point);
    bool adjacent(int direction);
    bool focus(project::PlacementId id);
    const ClipVisual* hit(viewport::Point) const noexcept;
    project::TrackId trackAt(double y) const noexcept;
    project::TrackId selectedTrack() const noexcept { return cursorTrack; }
    project::TrackId adjacentMidiTrack(int direction) const noexcept;
    void clearSelection() { selected.reset(); }

    const auto& version() const { return source.version; }
    const auto& lanes() const { return source.lanes; }
    const auto& contents() const { return source.contents; }
    const auto& visibleLanes() const { return laneVisuals; }
    const auto& visibleClips() const { return clipVisuals; }
    const application::ArrangementPlacement* selection() const noexcept;
    std::uint64_t cursor() const noexcept { return cursorTick; }
    double toX(std::uint64_t tick) const noexcept { return headerWidth + (double(tick) - left) * scale; }
    std::uint64_t toTick(double x) const noexcept;
    double pixelsPerTick() const noexcept { return scale; }
    double width() const noexcept { return viewWidth; }
    double height() const noexcept { return viewHeight; }
    std::size_t unavailableCount() const noexcept { return unavailable; }

private:
    struct IndexedClip { std::uint64_t maxEnd = 0; std::size_t strip = 0; };
    struct IndexedLane
    {
        double top = 0, bottom = 0;
        std::vector<IndexedClip> clips;
    };
    struct Location { std::size_t lane, clip; };

    std::uint64_t index(std::size_t lane, std::size_t begin, std::size_t end);
    void collect(std::size_t lane, std::size_t begin, std::size_t end, double right);
    void project();
    void reveal(Location);
    void select(Location);
    void clampScroll();

    application::ArrangementWorkspaceSnapshot source;
    std::vector<IndexedLane> indexes;
    std::vector<LaneVisual> laneVisuals;
    std::vector<ClipVisual> clipVisuals;
    std::optional<Location> selected;
    std::uint64_t extent = ticksPerBar * 4, cursorTick = 0;
    std::size_t unavailable = 0;
    project::TrackId cursorTrack {};
    double viewWidth = headerWidth + 1, viewHeight = 1, left = 0, top = 0, scale = 1.0 / 24;
};
}
