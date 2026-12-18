#include "Overlay.h"

#import <CoreText/CoreText.h>
#include <stdexcept>

namespace gp
{
std::vector<uint8_t> Overlay::buildAtlas()
{
    std::vector<uint8_t> pixels(atlasSize*atlasSize);
    auto space = CGColorSpaceCreateDeviceGray();
    auto ctx = CGBitmapContextCreate(pixels.data(),atlasSize,atlasSize,8,atlasSize,space,kCGImageAlphaNone);
    CGColorSpaceRelease(space);
    if (!ctx) throw std::runtime_error("Could not prepare the HUD font atlas");
    CGContextSetGrayFillColor(ctx,1,1);
    CGContextSetShouldSmoothFonts(ctx,false);
    CGContextSetShouldAntialias(ctx,true);
    int x = 0, y = 0;
    for (int face = 0; face < 2; ++face)
    {
        const float size = sizes[face];
        auto font = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem,size,nullptr);
        if (!font) { CGContextRelease(ctx); throw std::runtime_error("System font unavailable"); }
        for (UniChar code = 32; code <= 127; ++code)
        {
            CGGlyph glyph = 0;
            const UniChar ch = code==127 ? 0x00a9 : code;
            CTFontGetGlyphsForCharacters(font,&ch,&glyph,1);
            CGSize advance;
            CTFontGetAdvancesForGlyphs(font,kCTFontOrientationHorizontal,&glyph,&advance,1);
            int width = int(std::ceil(advance.width))+14;
            if (x+width > atlasSize) { x = 0; y += int(std::ceil(rowHeight(size))); }
            if (y+rowHeight(size) > atlasSize || !glyph)
            {
                CFRelease(font);
                CGContextRelease(ctx);
                throw std::runtime_error("Incomplete system font atlas");
            }
            CGPoint origin = CGPointMake(x+7,atlasSize-y-size);
            CTFontDrawGlyphs(font,&glyph,&origin,1,ctx);
            glyphs[face][code-32] = {float(x),float(y),float(width),float(advance.width)};
            x += width;
        }
        CFRelease(font);
        x = 0;
        y += int(std::ceil(rowHeight(size)));
    }
    CGContextRelease(ctx);
    return pixels;
}
}
