#include "Replay.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>

using namespace keys::viewport;

namespace
{
#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << __LINE__ << ": " << #condition << '\n'; std::exit(1); } } while (false)

bool close(double a, double b)
{
    return std::abs(a - b) < 0.00001;
}

void transforms()
{
    Viewport view{5000, 30, 0.08, 12, 1000, 660};
    const Point mouse{321.5, 280.25};
    const auto music = view.toMusic(mouse);
    CHECK(close(view.toScreen(music.x, music.y).x, mouse.x));
    CHECK(close(view.toScreen(music.x, music.y).y, mouse.y));
    view.zoom(mouse, 1.7, 1.4, 100000);
    CHECK(close(view.toScreen(music.x, music.y).x, mouse.x));
    CHECK(close(view.toScreen(music.x, music.y).y, mouse.y));
    view.scroll({-1e9, -1e9}, 100000);
    CHECK(view.leftTick == 0 && view.topLane == 0);
    view.scroll({1e9, 1e9}, 100000);
    CHECK(close(view.toMusic({view.width, view.height}).x, 100000));
    CHECK(close(view.toMusic({view.width, view.height}).y, -1));

    std::vector<GridLine> grid;
    view = {180, 0, 0.1, 10, 1200, 500};
    projectGrid(view, grid);
    CHECK(!grid.empty() && grid.front().tick == 240 && grid[1].tick == 480);
    for (auto line : grid)
        CHECK(line.x >= 0 && line.x < view.width && close(line.x, view.toScreen(line.tick, 0).x));
}

void boundariesAndSelection()
{
    const std::array notes{
        Note{4, 100, 200, 60}, Note{1, 0, 1000, 60}, Note{3, 100, 200, 60},
        Note{5, 0, 100, 60}, Note{6, 350, 80, 60}, Note{7, 101, 20, 61},
        Note{8, 101, 20, 59}};
    NoteIndex index(notes);
    const Viewport view{100, 67, 1, 10, 250, 10};
    std::vector<VisibleNote> output;
    index.project(view, output);
    CHECK(output.size() == 3 && output[0].id == 1 && output[1].id == 3 && output[2].id == 4);
    CHECK(output[0].bounds.left == 0 && output[0].bounds.right == 250);
    CHECK(hitTest(output, {0, 0}) == 4 && hitTest(output, {199, 9.99}) == 4);
    CHECK(hitTest(output, {200, 5}) == 1);
    CHECK(!hitTest(output, {250, 5}) && !hitTest(output, {1, 10}));

    Selection selection;
    CHECK(selection.click(hitTest(output, {20, 5}), false));
    CHECK(!selection.click(NoteId{4}, false));
    CHECK(selection.click(hitTest(output, {220, 5}), true));
    CHECK(selection.size() == 2 && selection.contains(1) && selection.contains(4));
    CHECK(!selection.click({}, true));
    CHECK(selection.click(NoteId{4}, true) && !selection.contains(4));
    CHECK(selection.click({}, false) && selection.size() == 0);
    CHECK(selection.marquee(output, between({249, 8}, {200, 1}), false));
    CHECK(selection.size() == 1 && selection.contains(1));
    CHECK(selection.marquee(output, between({20, 8}, {0, 1}), true));
    CHECK(selection.size() == 3 && selection.contains(3) && selection.contains(4));
    CHECK(!selection.marquee(output, between({20, 20}, {40, 30}), true));
    CHECK(selection.marquee(output, between({20, 20}, {40, 30}), false) && selection.size() == 0);
}

void replayAndResize()
{
    const std::array<std::string_view, 4> args{"--notes=dense", "--replay", "--frames=120", "--fence"};
    CHECK(!parseOptions(args, false));
    const auto options = parseOptions(args, true);
    CHECK(options && options->dense && options->count == 8192 && options->frames == 120 && options->fence);
    CHECK(!parseOptions(std::array<std::string_view, 1>{"--frames=0"}, true));
    CHECK(!parseOptions(std::array<std::string_view, 2>{"--replay", "--idle-seconds=1"}, true));
    const NoteIndex empty(std::span<const Note>{});
    std::vector<VisibleNote> projected;
    Viewport view{0, 32, 0.08, 11, 1226, 695};
    empty.project(view, projected);
    CHECK(projected.empty() && !hitTest(projected, replayInput(ReplayPhase::select, 5, 120, view, projected).point));

    const NoteIndex index(makeFixture(8192, true));
    index.project(view, projected);
    const auto count = projected.size();
    CHECK(count > 0);
    const auto action = replayInput(ReplayPhase::select, 9, 120, view, projected);
    const auto duplicate = replayInput(ReplayPhase::select, 9, 120, view, projected);
    CHECK(action.point.x == duplicate.point.x && action.point.y == duplicate.point.y && action.extend == duplicate.extend);
    const auto hit = hitTest(projected, action.point);
    CHECK(hit.has_value());
    for (const double density : {1.0, 1.5, 2.0})
    {
        const Point pixel{action.point.x * density, action.point.y * density};
        CHECK(hitTest(projected, {pixel.x / density, pixel.y / density}) == hit);
    }
    view.width = 400;
    view.height = 270;
    view.constrain(index.endTick());
    index.project(view, projected);
    CHECK(!projected.empty() && projected.size() < count);
    for (const auto note : projected)
        CHECK(note.bounds.right <= view.width && note.bounds.bottom <= view.height);
}

void invalidNotes()
{
    for (const auto note : {Note{0, 0, 1, 0}, Note{1, 0, 0, 0}, Note{1, 0, 1, 128},
                            Note{1, -1, 1, 32}, Note{1, 1, std::numeric_limits<Tick>::max(), 32}})
    {
        bool rejected = false;
        try { const NoteIndex index(std::span(&note, 1)); }
        catch (const std::invalid_argument&) { rejected = true; }
        CHECK(rejected);
    }
    const std::array duplicates{Note{2, 0, 1, 0}, Note{2, 91, 1, 127}};
    bool rejected = false;
    try { const NoteIndex index(duplicates); }
    catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
}

void compareToScan(std::size_t count, bool dense)
{
    auto notes = makeFixture(count, dense);
    notes.push_back({static_cast<NoteId>(count + 1), 0, 2'000'000, 63});
    NoteIndex index(notes);
    std::vector<VisibleNote> projection;
    for (const auto origin : {0.0, 120.25, 4000.5, 52938.75, 900000.5})
        for (const auto zoom : {0.023, 0.081, 0.6})
        {
            const Viewport view{origin, 32.125, zoom, 10.25, 1203, 706};
            index.project(view, projection);
            std::vector<Note> expected;
            const Rect screen{0, 0, view.width, view.height};
            for (const Note note : notes)
            {
                const auto start = view.toScreen(note.start, note.pitch);
                const auto end = view.toScreen(note.start + note.duration, note.pitch - 1);
                if (Rect{start.x, start.y, end.x, end.y}.overlaps(screen))
                    expected.push_back(note);
            }
            std::sort(expected.begin(), expected.end(), [](const Note& a, const Note& b)
            {
                return std::tuple{-a.pitch, a.start, a.id} < std::tuple{-b.pitch, b.start, b.id};
            });
            CHECK(projection.size() == expected.size());
            for (std::size_t i = 0; i < expected.size(); ++i)
                CHECK(projection[i].id == expected[i].id);

            for (const double x : {0.0, 110.0, 821.5, 1202.99})
                for (const double y : {0.0, 20.0, 180.3, 330.0, 706.0})
                {
                    std::optional<NoteId> expectedHit;
                    for (const Note note : expected)
                    {
                        const auto start = view.toScreen(note.start, note.pitch);
                        const auto end = view.toScreen(note.start + note.duration, note.pitch - 1);
                        if (screen.contains({x, y}) && Rect{start.x, start.y, end.x, end.y}.contains({x, y}))
                            expectedHit = note.id;
                    }
                    CHECK(hitTest(projection, {x, y}) == expectedHit);
                }
        }
}
}

int main()
{
    transforms();
    boundariesAndSelection();
    invalidNotes();
    replayAndResize();
    compareToScan(4096, false);
    compareToScan(65536, false);
    compareToScan(262144, false);
    compareToScan(8192, true);
    std::cout << "Viewport transforms, boundaries, selection and full-scan comparisons passed\n";
}
