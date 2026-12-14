#include "GpuScene.h"

#include <algorithm>

namespace keys::viewport
{
namespace
{
Quad quad(Rect r, std::uint32_t rgb, float alpha)
{
    return {{static_cast<float>(r.left), static_cast<float>(r.top),
             static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top)},
            {}, {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha}};
}
}

void appendRect(const TextAtlas& atlas, std::vector<Quad>& out, Rect bounds, std::uint32_t rgb, float alpha)
{
    if (bounds.left >= bounds.right || bounds.top >= bounds.bottom)
        return;
    auto item = quad(bounds, rgb, alpha);
    item.uv[0] = 0.5f / atlas.width;
    item.uv[1] = 0.5f / atlas.height;
    out.push_back(item);
}

void appendText(const TextAtlas& atlas, std::vector<Quad>& out, Point origin, std::string_view label, std::uint32_t rgb)
{
    const float w = TextAtlas::cell * atlas.scale / atlas.width;
    const float h = TextAtlas::cell * atlas.scale / atlas.height;
    for (const unsigned char ch : label)
    {
        const auto glyph = atlas.glyphs[ch >= 32 && ch <= 126 ? ch - 32 : '?' - 32];
        if (ch != ' ')
        {
            auto item = quad({origin.x - 3, origin.y, origin.x - 3 + TextAtlas::cell, origin.y + TextAtlas::cell}, rgb, 1);
            item.uv[0] = glyph.u;
            item.uv[1] = glyph.v;
            item.uv[2] = w;
            item.uv[3] = h;
            out.push_back(item);
        }
        origin.x += glyph.advance;
    }
}

Rect gridToWindow(Rect area) noexcept
{
    return {area.left + pitchWidth, area.top + gridTop, area.right + pitchWidth, area.bottom + gridTop};
}

void buildGrid(const TextAtlas& atlas, std::vector<Quad>& background, const Viewport& viewport,
               std::span<const GridLine> grid, std::span<const VisibleNote> visible, int width, int height, bool experimentLabels)
{
    background.clear();
    appendRect(atlas, background, {0, 0, static_cast<double>(width), static_cast<double>(toolbarHeight)}, panel);
    appendRect(atlas, background, {0, toolbarHeight, static_cast<double>(width), gridTop}, panel);
    appendRect(atlas, background, {0, gridTop, pitchWidth, height - static_cast<double>(footerHeight)}, panel);
    appendRect(atlas, background, {0, height - static_cast<double>(footerHeight),
                          static_cast<double>(width), static_cast<double>(height)}, panel);

    appendText(atlas, background, {9, toolbarHeight + 1}, "Pitch", secondary);
    for (int pitch = 0; pitch < 128; ++pitch)
    {
        const auto y = viewport.toScreen(0, pitch).y;
        const auto top = std::max(0.0, y) + gridTop;
        const auto bottom = std::min(viewport.height, y + viewport.pixelsPerLane) + gridTop;
        if (top >= bottom)
            continue;
        const auto key = pitch % 12;
        const bool black = isBlackKey(pitch);
        if (black)
            appendRect(atlas, background, {pitchWidth, top, static_cast<double>(width), bottom}, 0x272b31);
        appendRect(atlas, background, {pitchWidth, top, static_cast<double>(width), top + 1}, key == 0 ? 0x515b69 : line);
        appendRect(atlas, background, {0, top, black ? 37.0 : static_cast<double>(pitchWidth), bottom - 1},
                 black ? 0x282d35 : 0xbec5d0);
        if (key == 0 && y >= 0 && top + 12 <= gridTop + viewport.height)
            appendText(atlas, background, {9, top - 5}, "C" + std::to_string(pitch / 12 - 1), canvas);
    }
    for (const auto mark : grid)
    {
        const auto x = pitchWidth + mark.x;
        const auto beat = mark.tick % ticksPerBeat == 0;
        appendRect(atlas, background, {x, gridTop, x + 1, gridTop + viewport.height}, beat ? 0x515b69 : line);
        if (beat)
        {
            const auto label = mark.tick % ticksPerBar == 0 ? std::to_string(1 + mark.tick / ticksPerBar) + ".1"
                                                          : std::to_string(1 + (mark.tick / ticksPerBeat) % 4);
            appendText(atlas, background, {x + 5, toolbarHeight + 1}, label, secondary);
        }
    }
    for (const auto& note : visible)
        appendRect(atlas, background, gridToWindow(noteInk(note.bounds)), 0x7776a7);
    appendRect(atlas, background, {0, gridTop - 1, static_cast<double>(width), gridTop}, line);
    appendRect(atlas, background, {pitchWidth - 1, gridTop, pitchWidth, gridTop + viewport.height}, line);
    if (experimentLabels)
    {
        appendText(atlas, background, {315, 13}, "BPM", secondary);
        appendText(atlas, background, {std::max(174.0, width - 444.0), height - 27.0},
                   "Wheel scrolls  |  Ctrl-wheel time zoom  |  Option-wheel pitch zoom", secondary);
    }
}

void buildHighlights(const TextAtlas& atlas, std::vector<Quad>& highlights, const Selection& selection,
                     std::span<const VisibleNote> visible)
{
    highlights.clear();
    if (selection.size() != 0)
        for (const auto& note : visible)
            if (selection.contains(note.id))
                appendRect(atlas, highlights, gridToWindow(noteInk(note.bounds)), accent);
}
}
