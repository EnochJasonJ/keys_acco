#include "GpuScene.h"
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <memory>
#include <stdexcept>
#include <type_traits>

namespace keys::viewport
{
TextAtlas makeTextAtlas(int scale)
{
    TextAtlas atlas{};
    atlas.scale = scale;
    atlas.width = static_cast<int>(TextAtlas::cell) * TextAtlas::columns * scale;
    atlas.height = static_cast<int>(TextAtlas::cell) * TextAtlas::rows * scale;
    atlas.rgba.resize(static_cast<std::size_t>(atlas.width) * atlas.height * 4);

    const std::unique_ptr<std::remove_pointer_t<CGColorSpaceRef>, decltype(&CGColorSpaceRelease)> colourSpace(
        CGColorSpaceCreateDeviceRGB(), CGColorSpaceRelease);
    const std::unique_ptr<std::remove_pointer_t<CGContextRef>, decltype(&CGContextRelease)> context(
        CGBitmapContextCreate(atlas.rgba.data(), atlas.width, atlas.height, 8, atlas.width * 4, colourSpace.get(),
                             kCGImageAlphaPremultipliedLast), CGContextRelease);
    const auto fontRelease = [](CTFontRef value) { CFRelease(value); };
    const std::unique_ptr<std::remove_pointer_t<CTFontRef>, decltype(fontRelease)> font(
        CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 12, nullptr), fontRelease);
    if (!context || !font)
        throw std::runtime_error("Could not create CoreText system font atlas");
    CGContextScaleCTM(context.get(), scale, scale);
    CGContextSetRGBFillColor(context.get(), 1, 1, 1, 1);
    CGContextSetShouldSmoothFonts(context.get(), false);
    for (std::size_t i = 0; i < atlas.glyphs.size(); ++i)
    {
        const auto x = static_cast<float>(i % TextAtlas::columns) * TextAtlas::cell;
        const auto y = static_cast<float>(i / TextAtlas::columns) * TextAtlas::cell;
        const UniChar character = static_cast<UniChar>(i + 32);
        CGGlyph glyph{};
        CGSize advance{};
        CTFontGetGlyphsForCharacters(font.get(), &character, &glyph, 1);
        CTFontGetAdvancesForGlyphs(font.get(), kCTFontOrientationHorizontal, &glyph, &advance, 1);
        const CGPoint baseline{x + 3, atlas.height / scale - y - 16};
        CTFontDrawGlyphs(font.get(), &glyph, &baseline, 1, context.get());
        atlas.glyphs[i] = {x * scale / atlas.width, y * scale / atlas.height, static_cast<float>(advance.width)};
    }
    for (int channel = 0; channel < 4; ++channel)
        atlas.rgba[static_cast<std::size_t>(channel)] = 255;
    return atlas;
}
}
