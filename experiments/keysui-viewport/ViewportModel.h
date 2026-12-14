#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <vector>

namespace keys::viewport
{
using Tick = std::int64_t;
using NoteId = std::uint32_t;
inline constexpr Tick ticksPerBeat = 960;
inline constexpr Tick ticksPerBar = 4 * ticksPerBeat;

constexpr bool isBlackKey(int pitch) noexcept
{
    const auto pitchClass = pitch % 12;
    return pitchClass == 1 || pitchClass == 3 || pitchClass == 6 || pitchClass == 8 || pitchClass == 10;
}

struct Note
{
    NoteId id;
    Tick start, duration;
    int pitch;
};

struct Point { double x, y; };

struct Rect
{
    double left, top, right, bottom;
    bool contains(Point point) const noexcept;
    bool overlaps(Rect other) const noexcept;
};

Rect between(Point a, Point b) noexcept;
Rect noteInk(Rect hitBounds) noexcept;

struct Viewport
{
    double leftTick = 0;
    double topLane = 32;
    double pixelsPerTick = 0.08;
    double pixelsPerLane = 11;
    double width = 0, height = 0;

    Point toScreen(double tick, double pitch) const noexcept;
    Point toMusic(Point point) const noexcept; // Fractional tick and pitch.
    void constrain(Tick endTick) noexcept;
    void scroll(Point pixels, Tick endTick) noexcept;
    void zoom(Point anchor, double horizontalFactor, double verticalFactor, Tick endTick) noexcept;
};

struct VisibleNote { NoteId id; Rect bounds; };

class NoteIndex
{
public:
    explicit NoteIndex(std::span<const Note> notes);
    Tick endTick() const noexcept { return lastTick; }
    void project(const Viewport& viewport, std::vector<VisibleNote>& result) const;

private:
    struct Entry { Note note; Tick subtreeEnd; };
    static Tick prepare(std::span<Entry> lane);
    static void projectLane(std::span<const Entry> lane, const Viewport& viewport,
                            double left, double right, std::vector<VisibleNote>& result);

    std::array<std::vector<Entry>, 128> pitches;
    Tick lastTick = 0;
};

struct GridLine { Tick tick; double x; };
void projectGrid(const Viewport& viewport, std::vector<GridLine>& result);
std::optional<NoteId> hitTest(std::span<const VisibleNote> notes, Point point) noexcept;

class Selection
{
public:
    bool click(std::optional<NoteId> id, bool extend);
    bool marquee(std::span<const VisibleNote> visible, Rect area, bool extend);
    bool contains(NoteId id) const { return ids.contains(id); }
    std::size_t size() const noexcept { return ids.size(); }
    const std::set<NoteId>& identities() const noexcept { return ids; }

private:
    std::set<NoteId> ids;
};

std::vector<Note> makeFixture(std::size_t count, bool dense);
}
