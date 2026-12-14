#pragma once

#include "Replay.h"

namespace keys::viewport
{
inline constexpr double gridTop = toolbarHeight + rulerHeight;
inline constexpr std::uint32_t ink = 0xe3e6ec, secondary = 0xaeb7c6, panel = 0x2c3036,
                              canvas = 0x22252a, line = 0x363c44, accent = 0xa6bcf6;

struct Quad
{
    float bounds[4];
    float uv[4];
    float colour[4];
};

struct Glyph
{
    float u, v, advance;
};

struct TextAtlas
{
    static constexpr float cell = 24;
    static constexpr int columns = 16, rows = 6;
    int width, height, scale;
    std::array<Glyph, 96> glyphs{};
    std::vector<std::uint8_t> rgba;
};

TextAtlas makeTextAtlas(int scale);

void appendRect(const TextAtlas&, std::vector<Quad>&, Rect, std::uint32_t rgb, float alpha = 1);
void appendText(const TextAtlas&, std::vector<Quad>&, Point, std::string_view, std::uint32_t rgb);
Rect gridToWindow(Rect) noexcept;
void buildGrid(const TextAtlas&, std::vector<Quad>&, const Viewport&, std::span<const GridLine>,
               std::span<const VisibleNote>, int width, int height, bool experimentLabels = true);
void buildHighlights(const TextAtlas&, std::vector<Quad>&, const Selection&, std::span<const VisibleNote>);
}
