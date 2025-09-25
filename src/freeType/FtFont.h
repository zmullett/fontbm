#pragma once
#include <iostream>
#include <cmath>
#include <cstring>
#include "FtInclude.h"
#include "FtException.h"
#include "../utils/StringMaker.h"

/* Handy routines for converting from fixed point */
#define FT_FLOOR(X) (((X) & -64) / 64)
#define FT_CEIL(X)  ((((X) + 63) & -64) / 64)

/* Set and retrieve the font style */
#define TTF_STYLE_NORMAL        0x00
#define TTF_STYLE_BOLD          0x01
#define TTF_STYLE_ITALIC        0x02
#define TTF_STYLE_UNDERLINE     0x04
#define TTF_STYLE_STRIKETHROUGH 0x08

/* Handle a style only if the font does not already handle it */
#define TTF_HANDLE_STYLE_BOLD() ((style & TTF_STYLE_BOLD) && \
                                    !(face_style & TTF_STYLE_BOLD))
#define TTF_HANDLE_STYLE_ITALIC() ((style & TTF_STYLE_ITALIC) && \
                                      !(face_style & TTF_STYLE_ITALIC))
#define TTF_HANDLE_STYLE_UNDERLINE(font) ((font)->style & TTF_STYLE_UNDERLINE)
#define TTF_HANDLE_STYLE_STRIKETHROUGH(font) ((font)->style & TTF_STYLE_STRIKETHROUGH)

namespace ft {

class Font
{
public:

    struct GlyphMetrics
    {
        std::uint32_t width; // This is the width of the glyph image's bounding box. It is independent of the layout direction.
        std::uint32_t height; // This is the height of the glyph image's bounding box. It is independent of the layout direction.
        std::int32_t horiBearingX; // For horizontal text layouts, this is the horizontal distance from the current cursor position to the leftmost border of the glyph image's bounding box.
        std::int32_t horiBearingY; // For horizontal text layouts, this is the vertical distance from the current cursor position (on the baseline) to the topmost border of the glyph image's bounding box.
        std::int32_t horiAdvance; // For horizontal text layouts, this is the horizontal distance to increment the pen position when the glyph is drawn as part of a string of text.
        std::int32_t lsbDelta;
        std::int32_t rsbDelta;
    };

    Font(Library& library, const std::string& fontFile, int ptsize, const int faceIndex, const bool monochrome)
        : library(library), monochrome_(monochrome)
    {
        if (!library.library)
            throw std::runtime_error("Library is not initialized");

        auto error = FT_New_Face(library.library, fontFile.c_str(), faceIndex, &face);
        if (error == FT_Err_Unknown_File_Format)
            throw Exception("Unsupported font format", error);
        if (error)
            throw Exception("Couldn't load font file", error);

        if (!face->charmap)
        {
            FT_Done_Face(face);
            throw std::runtime_error("Font doesn't contain a Unicode charmap");
        }

        if (FT_IS_SCALABLE(face))
        {
            /* Set the character size and use default DPI (72) */
            error = FT_Set_Pixel_Sizes(face, ptsize, ptsize);
            if (error) {
                FT_Done_Face(face);
                throw Exception("Couldn't set font size", error);
            }

            /* Get the scalable font metrics for this font */
            const auto scale = face->size->metrics.y_scale;
            yMin = FT_FLOOR(FT_MulFix(face->bbox.yMin, scale));
            yMax  = FT_CEIL(FT_MulFix(face->bbox.yMax, scale));
            // height  = FT_CEIL(FT_MulFix(face->height, scale));
            height =  std::lround(static_cast<float>(face->size->metrics.height) / static_cast<float>(1 << 6));
            //height =  std::lround(FT_MulFix(face->height, scale) / static_cast<float>(1 << 6));
            ascent = FT_CEIL(FT_MulFix(face->ascender, scale));
            //ascent = std::lround(FT_MulFix(face->ascender, scale) / static_cast<float>(1 << 6));
            descent = FT_FLOOR(FT_MulFix(face->descender, scale));
        }
        else
        {
            /* Non-scalable font case.  ptsize determines which family
             * or series of fonts to grab from the non-scalable format.
             * It is not the point size of the font.
             * */
            if (ptsize >= face->num_fixed_sizes)
                ptsize = face->num_fixed_sizes - 1;
            font_size_family = ptsize;
            error = FT_Set_Pixel_Sizes( face,
                                    static_cast<FT_UInt>(face->available_sizes[ptsize].width),
                                    static_cast<FT_UInt>(face->available_sizes[ptsize].height ));
            //TODO: check error, free font

            /* With non-scalale fonts, Freetype2 likes to fill many of the
             * font metrics with the value of 0.  The size of the
             * non-scalable fonts must be determined differently
             * or sometimes cannot be determined.
             * */
            height = face->available_sizes[ptsize].height;
            yMax = height;
            yMin = 0;
            ascent = height;
            descent = 0;
        }

        /* Initialize the font face style */
        face_style = TTF_STYLE_NORMAL;
        if (face->style_flags & FT_STYLE_FLAG_BOLD)
            face_style |= TTF_STYLE_BOLD;

        if (face->style_flags & FT_STYLE_FLAG_ITALIC)
            face_style |= TTF_STYLE_ITALIC;

        /* Set the default font style */
        style = face_style;
        outline = 0;
        kerning = 1;
        glyph_overhang = face->size->metrics.y_ppem / 10;
        /* x offset = cos(((90.0-12)/360)*2*M_PI), or 12 degree angle */
        glyph_italics = 0.207f;
        glyph_italics *= height;

        totalHeight = yMax - yMin;


    }

    ~Font()
    {
        FT_Done_Face(face);
    }

    GlyphMetrics renderGlyph(std::uint32_t* buffer, std::uint32_t surfaceW, std::uint32_t surfaceH, int x, int y,
            std::uint32_t ch, std::uint32_t color, std::uint32_t outline) const
    {
        FT_Int32 loadFlags = FT_LOAD_RENDER | FT_LOAD_FORCE_AUTOHINT;
        if (monochrome_)
            loadFlags |= FT_LOAD_MONOCHROME;

        const int error = FT_Load_Char(face, ch, loadFlags);
        if (error)
            throw std::runtime_error(StringMaker() << "Error Load glyph " << ch << " " << error);


        auto slot = face->glyph;
        const auto metrics = &slot->metrics;

        GlyphMetrics glyphMetrics;
        glyphMetrics.width = slot->bitmap.width + (outline ? outline * 2 : 0);
        glyphMetrics.height = slot->bitmap.rows + (outline ? outline * 2 : 0);
        glyphMetrics.horiBearingX = FT_FLOOR(metrics->horiBearingX) - static_cast<int>(outline);
        glyphMetrics.horiBearingY = FT_FLOOR(metrics->horiBearingY) + static_cast<int>(outline);
        glyphMetrics.horiAdvance = FT_CEIL(metrics->horiAdvance);
        glyphMetrics.lsbDelta = slot->lsb_delta;
        glyphMetrics.rsbDelta = slot->rsb_delta;


        if (buffer)
        {
            const auto dst_check = buffer + surfaceW * surfaceH;
            color &= 0xffffffu;

            // Copy source bitmap (possibly unpacked) and apply outline via max filter
            const std::uint32_t srcW = slot->bitmap.width;
            const std::uint32_t srcH = slot->bitmap.rows;

            std::vector<std::uint8_t> srcRaster;
            srcRaster.resize(static_cast<size_t>(srcW) * srcH, 0);

            for (std::uint32_t row = 0; row < srcH; ++row)
            {
                const std::uint8_t *src = slot->bitmap.buffer + slot->bitmap.pitch * row;
                if (slot->bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
                    std::uint32_t colOut = 0;
                    for (int byte = 0; byte < slot->bitmap.pitch && colOut < srcW; ++byte) {
                        for (std::uint8_t mask = 0x80; mask && colOut < srcW; mask = mask >> 1u) {
                            srcRaster[row * srcW + colOut] = (src[byte] & mask) ? 0xff : 0x00;
                            ++colOut;
                        }
                    }
                } else {
                    std::memcpy(&srcRaster[row * srcW], src, srcW);
                }
            }

            const std::uint32_t outW = glyphMetrics.width;
            const std::uint32_t outH = glyphMetrics.height;
            std::vector<std::uint8_t> outRaster;
            outRaster.resize(static_cast<size_t>(outW) * outH, 0);

            // Place original into centered location within outRaster
            for (std::uint32_t row = 0; row < srcH; ++row) {
                for (std::uint32_t col = 0; col < srcW; ++col) {
                    outRaster[(row + outline) * outW + (col + outline)] = srcRaster[row * srcW + col];
                }
            }

            // Apply dilation (max filter) radius=outline with circular kernel
            if (outline > 0) {
                std::vector<std::uint8_t> temp(outRaster);
                const int radius = static_cast<int>(outline);
                const int r2 = radius * radius;
                for (std::uint32_t row = 0; row < outH; ++row) {
                    for (std::uint32_t col = 0; col < outW; ++col) {
                        std::uint8_t m = 0;
                        const int r0 = std::max(0, static_cast<int>(row) - radius);
                        const int r1 = std::min(static_cast<int>(outH) - 1, static_cast<int>(row) + radius);
                        const int c0 = std::max(0, static_cast<int>(col) - radius);
                        const int c1 = std::min(static_cast<int>(outW) - 1, static_cast<int>(col) + radius);
                        for (int rr = r0; rr <= r1; ++rr) {
                            const int dy = rr - static_cast<int>(row);
                            for (int cc = c0; cc <= c1; ++cc) {
                                const int dx = cc - static_cast<int>(col);
                                if (dx*dx + dy*dy <= r2) {
                                    m = std::max(m, outRaster[static_cast<size_t>(rr) * outW + static_cast<size_t>(cc)]);
                                }
                            }
                        }
                        temp[static_cast<size_t>(row) * outW + static_cast<size_t>(col)] = m;
                    }
                }
                outRaster.swap(temp);
            }

            for (std::uint32_t row = 0; row < outH; ++row)
            {
                std::uint32_t *dst = buffer + (y + row) * surfaceW + x;
                const std::uint8_t *src = &outRaster[row * outW];
                for (std::uint32_t col = 0; col < outW && dst < dst_check; ++col)
                {
                    const std::uint32_t alpha = *src++;
                    *dst++ = color | (alpha << 24u);
                }
            }
        }

        return glyphMetrics;
    }

    int isGlyphProvided(FT_ULong ch) const
    {
        return FT_Get_Char_Index(face, ch);
    }

    enum class KerningMode
    {
        Basic,
        Regular,
        Extended
    };

    int getKerning(const std::uint32_t left, const std::uint32_t right, KerningMode kerningMode) const
    {
        const auto indexLeft = FT_Get_Char_Index(face, left);
        const auto indexRight = FT_Get_Char_Index(face, right);

        FT_Vector k;
        k.x = 0;
        if (FT_HAS_KERNING(face))
        {
            const FT_UInt kernMode = kerningMode == KerningMode::Basic ? FT_KERNING_DEFAULT : FT_KERNING_UNFITTED;
            const auto error = FT_Get_Kerning(face, indexLeft, indexRight, kernMode, &k);
            if (error)
                throw std::runtime_error("Couldn't find glyphs kerning");
        }

        // X advance is already in pixels for bitmap fonts
        if (!FT_IS_SCALABLE(face))
            return static_cast<int>(k.x);

        const bool useRsbLsb = (kerningMode == KerningMode::Regular && k.x) || (kerningMode == KerningMode::Extended);

        const std::int32_t firstRsbDelta = useRsbLsb ? renderGlyph(nullptr, 0, 0, 0, 0, left, 0, 0).rsbDelta : 0;
        const std::int32_t secondLsbDelta = useRsbLsb ? renderGlyph(nullptr, 0, 0, 0, 0, right, 0, 0).lsbDelta : 0;

        return static_cast<int>(std::floor(static_cast<float>(secondLsbDelta - firstRsbDelta + k.x + 32) / 64.f));
    }

    void debugInfo() const
    {
        std::cout << "num_charmaps " << face->num_charmaps << std::endl;
        std::cout << "num_glyphs " << face->num_glyphs << std::endl;

        /*
            platform id         encoding id
            3                   1               Windows Unicode
            3                   0               Windows Symbol
            2                   1               ISO Unicode
            0                                   Apple Unicode
            Other constants can be found in file FT_TRUETYPE_IDS_H
         */

        for (auto i = 0; i < face->num_charmaps; i++) {
            const auto charmap = face->charmaps[i];
            std::cout << charmap->platform_id << ", " << charmap->encoding_id << std::endl;
        }

        const auto scale = face->size->metrics.y_scale;
        std::cout << "face->size->metrics.y_scale " << scale << " (" << face->size->metrics.y_scale / 64.0 << ")" << "\n";
        std::cout << "face->size->metrics.y_ppem " << face->size->metrics.x_ppem << "\n";
        std::cout << "face->bbox.yMax " << FT_CEIL(FT_MulFix(face->bbox.yMax, scale)) << "\n";
        std::cout << "face->bbox.yMin " << FT_FLOOR(FT_MulFix(face->bbox.yMin, scale)) << "\n";
        std::cout << "face->ascender " << FT_CEIL(FT_MulFix(face->ascender, scale)) << "\n";
        std::cout << "face->descender " << FT_FLOOR(FT_MulFix(face->descender, scale)) << "\n";
        std::cout << "face->height " << FT_CEIL(FT_MulFix(face->height, scale)) << "\n";        // distance between lines
        std::cout << "face->height f " << static_cast<float>(FT_MulFix(face->height, scale)) / static_cast<float>(1 << 6) << "\n";
        std::cout << "face->size->metrics.height " << FT_CEIL(face->size->metrics.height) << "\n";

        std::cout << "metrics.height " << static_cast<float>(face->size->metrics.height) / static_cast<float>(1 << 6) << "\n"; // as in SFML getLineSpacing
        std::cout << "metrics.ascender " << static_cast<float>(face->size->metrics.ascender) / static_cast<float>(1 << 6) << "\n";
        std::cout << "metrics.descender " << static_cast<float>(face->size->metrics.descender) / static_cast<float>(1 << 6) << "\n";
        std::cout << "a " << static_cast<float>(FT_MulFix(face->ascender, scale)) / static_cast<float>(1 << 6) << "\n";

        FT_UInt gindex;
        FT_ULong charcode = FT_Get_First_Char(face, &gindex);
        std::int32_t maxHoriBearingY = 0;
        std::uint32_t glyphCount = 0;
        std::int32_t minY = 0;
        FT_ULong charcodeMaxHoriBearingY = 0;
        FT_ULong charcodeMinY = 0;
        while (gindex)
        {
            GlyphMetrics glyphMetrics = renderGlyph(nullptr, 0, 0, 0, 0, charcode, 0, 0);
            if (glyphMetrics.horiBearingY > maxHoriBearingY) {
                maxHoriBearingY = glyphMetrics.horiBearingY;
                charcodeMaxHoriBearingY = charcode;
            }
            std::int32_t bottom = glyphMetrics.horiBearingY - glyphMetrics.height;
            if (bottom < minY) {
                charcodeMinY = charcode;
                minY = bottom;
            }
            ++glyphCount;

            charcode = FT_Get_Next_Char(face, charcode, &gindex);
        }
        std::cout << "maxHoriBearingY " << maxHoriBearingY << ", charcode " << charcodeMaxHoriBearingY << "\n";
        std::cout << "minY " << minY << ", charcode " << charcodeMinY << "\n";
        std::cout << "glyphCount " << glyphCount << "\n";
    }

    std::string getFamilyNameOr(const std::string& defaultName) const
    {
        if (!face->family_name)
            return defaultName;
        return std::string(face->family_name);
    }

    bool isBold() const
    {
        return (style & TTF_STYLE_BOLD) != 0;
    }

    bool isItalic() const
    {
        return (style & TTF_STYLE_ITALIC) != 0;
    }

    Library& library;
    FT_Face face = nullptr;
    int height;
    int yMax;
    int yMin;
    int ascent;
    int descent;
    int totalHeight = 0;

    /* For non-scalable formats, we must remember which font index size */
    int font_size_family;

    /* The font style */
    int face_style;
    int style;
    int outline;
    bool monochrome_;

    /* Whether kerning is desired */
    int kerning;

    /* Extra width in glyph bounds for text styles */
    int glyph_overhang;
    float glyph_italics;
};

}
