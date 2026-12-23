#pragma once

// Font loading + measurement (stb_truetype). This layer has no D3D dependency;
// uploading the atlas to the GPU lives in main.cpp.
//
// NOTE: Font.info holds pointers into the raw font blob, so the arena that
// owns that blob must outlive the Font. TT_FontAtlasLoad intentionally keeps
// the temp arena open for that reason.

#include "base.h"

// NOTE: this vendored stb_truetype.h has no "already implemented" guard, so it
// must not be included again after the implementation was compiled in main.cpp.
#ifndef STB_TRUETYPE_IMPLEMENTATION
#include "deps/stb/stb_truetype.h"
#endif

struct Font_Glyph
{
    Codepoint codepoint;

    stbtt_packedchar packed;

    S32 advance_width;
    S32 left_side_bearing;

    F32 advance;
    F32 left_bearing;
};

struct Font
{
    Font_Glyph *glyphs;
    USize glyph_count;

    USize atlas_width, atlas_height;

    F32 size;   // em size in pixels (10..26)
    F32 scale;

    F32 ascent;
    F32 descent;
    F32 line_gap;
    F32 line_height;

    stbtt_fontinfo info;
};

// Every supported size is rasterized into one shared atlas. The per-size Font
// records only carry metrics + glyph rectangles; the bitmap is uploaded once.
#define FONT_SIZE_MIN 10u
#define FONT_SIZE_MAX 26u
#define FONT_SIZE_COUNT (FONT_SIZE_MAX - FONT_SIZE_MIN + 1u)

#define FONT_ATLAS_WIDTH  1024u
#define FONT_ATLAS_HEIGHT 2048u

// Edge contrast on the grayscale AA coverage. Steepens transitions around
// 0.5 while anchoring black/white coverage so stroke weight is preserved.
// Same factor for every size: tested at 11, 16 and 22 px on dark/light.
#define FONT_ALPHA_CONTRAST 1.3f

struct Font_Atlas
{
    U8 *bitmap;
    USize width, height;
    Font fonts[FONT_SIZE_COUNT];
};

// rows at the bottom of the atlas that are kept free of glyphs and filled with
// solid white, so UI code can draw solid rectangles through the text pipeline.
#define FONT_ATLAS_WHITE_ROWS 4

// character set
global_var U32 g_font_codepoints[] =
{
    // Latin-1 Supplement
    0x00A0, 0x00A1, 0x00A2, 0x00A3,
    0x00A4, 0x00A5, 0x00A7, 0x00A8,
    0x00A9, 0x00AB, 0x00AC, 0x00AE,
    0x00AF, 0x00B0, 0x00B1, 0x00B2,
    0x00B3, 0x00B4, 0x00B5, 0x00B6,
    0x00B7, 0x00B8, 0x00B9, 0x00BB,
    0x00BC, 0x00BD, 0x00BE, 0x00BF,

    0x00C0, 0x00C1, 0x00C2, 0x00C3,
    0x00C4, 0x00C5, 0x00C6, 0x00C7,
    0x00C8, 0x00C9, 0x00CA, 0x00CB,
    0x00CC, 0x00CD, 0x00CE, 0x00CF,
    0x00D0, 0x00D1, 0x00D2, 0x00D3,
    0x00D4, 0x00D5, 0x00D6, 0x00D8,
    0x00D9, 0x00DA, 0x00DB, 0x00DC,
    0x00DD, 0x00DE,

    0x00DF, 0x00E0, 0x00E1, 0x00E2,
    0x00E3, 0x00E4, 0x00E5, 0x00E6,
    0x00E7, 0x00E8, 0x00E9, 0x00EA,
    0x00EB, 0x00EC, 0x00ED, 0x00EE,
    0x00EF, 0x00F0, 0x00F1, 0x00F2,
    0x00F3, 0x00F4, 0x00F5, 0x00F6,
    0x00F8, 0x00F9, 0x00FA, 0x00FB,
    0x00FC, 0x00FD, 0x00FE, 0x00FF,

    // Latin Extended-A
    0x0100, 0x0101, 0x0102, 0x0103,
    0x0104, 0x0105, 0x0106, 0x0107,
    0x010C, 0x010D, 0x0110, 0x0111,
    0x0112, 0x0113, 0x0118, 0x0119,
    0x011A, 0x011B, 0x0128, 0x0129,
    0x012A, 0x012B, 0x0131, 0x0139,
    0x013A, 0x0141, 0x0142, 0x0143,
    0x0144, 0x0147, 0x0148, 0x0150,
    0x0151, 0x0154, 0x0155, 0x0158,
    0x0159, 0x015A, 0x015B, 0x0160,
    0x0161, 0x0164, 0x0165, 0x016A,
    0x016B, 0x0179, 0x017A, 0x017D,
    0x017E
};

function Codepoint
TT_UTF8CodepointDecode(char **cursor)
{
    U8 *s = (U8 *)*cursor;

    Codepoint cp = 0;
    U32 length = 0;

    if(s[0] < 0x80)
    {
        cp = s[0];
        length = 1;
    }
    else if((s[0] & 0xE0) == 0xC0)
    {
         cp = s[0] & 0x1F;
         length = 2;
    }
    else if ((s[0] & 0xF0) == 0xE0)
    {
        cp = s[0] & 0x0F;
        length = 3;
    }
    else if((s[0] & 0xF8) == 0xF0)
    {
        cp = s[0] & 0x07;
        length = 4;
    }
    else
    {
        ++(*cursor);
        return 0xFFFD;
    }

    for(U32 i = 1; i < length; ++i)
    {
        if ((s[i] & 0xC0) != 0x80)
        {
            ++(*cursor);
            return 0xFFFD;
        }

        cp = (cp << 6) | (s[i] & 0x3F);
    }

    // reject overlong sequences, surrogates and invalid Unicode.
    if ((length == 2 && cp < 0x80) ||
    (length == 3 && cp < 0x800) || 
    (length == 4 && cp < 0x10000) ||
    (cp > 0x10FFFF) ||
    (cp >= 0xD800 && cp <= 0xDFFF))
    {
        ++(*cursor);
        return 0xFFFD;
    }

    *cursor += length;
    return cp;
}

function Font_Glyph *
TT_FontGetGlyph(Font *font, Codepoint codepoint)
{
    if(!font)
    {
        return null;
    }

    // fast path: printable ASCII is stored contiguously starting at index 0.
    if(codepoint >= 32 && codepoint < 32 + 95)
    {
        Font_Glyph *glyph = &font->glyphs[codepoint - 32];
        if(glyph->codepoint == codepoint)
        {
            return glyph;
        }
    }

    for(USize i = 0; i < font->glyph_count; ++i)
    {
        if(font->glyphs[i].codepoint == codepoint)
        {
            return &font->glyphs[i];
        }
    }

    return null;
}

function Font *
TT_FontAtSize(Font_Atlas *atlas, U32 size)
{
    if(!atlas || size < FONT_SIZE_MIN || size > FONT_SIZE_MAX)
    {
        return null;
    }

    return &atlas->fonts[size - FONT_SIZE_MIN];
}

function B8
TT_FontAtlasLoad(Arena *arena, String8 filepath, Font_Atlas *out, ErrorStatus *err)
{
    // Tele_PushFunc();

    if(!arena || !filepath.data || !out)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "TT_FontAtlasLoad: invalid argument");
        return false;
    }

    *out = {};

    // NOTE: the temp arena that owns the TTF blob is intentionally left open
    // on success: Font.info points into font_file.content.
    ArenaTemp blob_temp = ArenaTemp_Begin(arena);

    File font_file = {};
    if(!Platform_FileLoad(arena, filepath, &font_file, err))
    {
        ArenaTemp_End(&blob_temp);
        return false;
    }

    stbtt_fontinfo base_info = {};
    if(!stbtt_InitFont(&base_info, font_file.content, 0))
    {
        ArenaTemp_End(&blob_temp);
        *out = {};
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Could not parse font '%.*s'",
                        (int)filepath.len, (char *)filepath.data);
        return false;
    }

    USize ascii_count = 95;
    USize unicode_count = ArrayCount(g_font_codepoints);
    USize glyph_count = ascii_count + unicode_count;
    USize size_count = FONT_SIZE_COUNT;

    out->width = FONT_ATLAS_WIDTH;
    out->height = FONT_ATLAS_HEIGHT;
    out->bitmap = PushArrayZero(arena, U8, out->width * out->height);

    for(USize size_index = 0; size_index < size_count; size_index += 1)
    {
        Font *font = &out->fonts[size_index];
        font->glyphs = PushArrayZero(arena, Font_Glyph, glyph_count);
        font->glyph_count = glyph_count;
        font->atlas_width = out->width;
        font->atlas_height = out->height;
        font->size = (F32)(FONT_SIZE_MIN + size_index);
    }

    // Rasterize every size in one pass so all glyphs land in the same atlas.
    // scratch holds only the temporary pack ranges/packedchar lists.
    ArenaTemp scratch = ArenaTemp_Begin(arena);
    stbtt_packedchar *packed = PushArrayZero(arena, stbtt_packedchar, size_count * glyph_count);
    stbtt_pack_range *ranges = PushArrayZero(arena, stbtt_pack_range, size_count * 2);

    USize range_count = 0;
    for(USize size_index = 0; size_index < size_count; size_index += 1)
    {
        // negative font_size selects ScaleForMappingEmToPixels: the size is the
        // em height in pixels, matching CSS font-size semantics.
        F32 font_size = -(F32)(FONT_SIZE_MIN + size_index);
        stbtt_packedchar *chars = packed + size_index * glyph_count;

        stbtt_pack_range *ascii_range = &ranges[range_count++];
        ascii_range->font_size = font_size;
        ascii_range->first_unicode_codepoint_in_range = 32;
        ascii_range->num_chars = (S32)ascii_count;
        ascii_range->chardata_for_range = chars;

        stbtt_pack_range *unicode_range = &ranges[range_count++];
        unicode_range->font_size = font_size;
        unicode_range->array_of_unicode_codepoints = (S32 *)g_font_codepoints;
        unicode_range->num_chars = (S32)unicode_count;
        unicode_range->chardata_for_range = chars + ascii_count;
    }

    stbtt_pack_context pack = {};
    B8 pack_ok = false;
    if(stbtt_PackBegin(
        &pack,
        out->bitmap,
        (S32)out->width,
        (S32)(out->height - FONT_ATLAS_WHITE_ROWS),
        0,
        1,
        null))
    {
        stbtt_PackSetOversampling(&pack, 1, 1);
        pack_ok = (B8)stbtt_PackFontRanges(&pack, font_file.content, 0, ranges, (S32)range_count);
        stbtt_PackEnd(&pack);
    }

    if(!pack_ok)
    {
        ArenaTemp_End(&scratch);
        ArenaTemp_End(&blob_temp);
        *out = {};
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Could not rasterize font '%.*s'",
                        (int)filepath.len, (char *)filepath.data);
        return false;
    }

    // sharpen the AA coverage before upload. The solid white block below is
    // painted after this, so it stays at 255.
    {
        U8 coverage_lut[256];
        for(U32 i = 0; i < 256; i += 1)
        {
            F32 x = (F32)i / 255.0f;
            x = Clamp(0.0f, 0.5f + (x - 0.5f) * FONT_ALPHA_CONTRAST, 1.0f);
            coverage_lut[i] = (U8)Floor(x * 255.0f + 0.5f);
        }

        USize pack_pixels = out->width * (out->height - FONT_ATLAS_WHITE_ROWS);
        for(USize i = 0; i < pack_pixels; i += 1)
        {
            out->bitmap[i] = coverage_lut[out->bitmap[i]];
        }
    }

    // the white block at the bottom
    Platform_MemSet(
        out->bitmap + out->width * (out->height - FONT_ATLAS_WHITE_ROWS),
        0xFF,
        out->width * FONT_ATLAS_WHITE_ROWS);

    // font vertical metrics (in font units) are shared by every size
    S32 ascent_units, descent_units, line_gap_units;
    stbtt_GetFontVMetrics(&base_info, &ascent_units, &descent_units, &line_gap_units);

    for(USize size_index = 0; size_index < size_count; size_index += 1)
    {
        Font *font = &out->fonts[size_index];
        font->info = base_info;
        font->scale = stbtt_ScaleForMappingEmToPixels(&font->info, font->size);

        // Integer metrics keep baselines and advances on the pixel grid. That
        // is what makes 1x1 rasterization render crisp at every baked size.
        font->ascent = Floor((F32)ascent_units * font->scale + 0.5f);
        font->descent = -Floor((F32)(-descent_units) * font->scale + 0.5f);
        F32 line_gap_px = (F32)line_gap_units * font->scale;
        font->line_gap = line_gap_px >= 0.0f ? Floor(line_gap_px + 0.5f) : -Floor(-line_gap_px + 0.5f);
        font->line_height = font->ascent - font->descent + font->line_gap;

        stbtt_packedchar *chars = packed + size_index * glyph_count;

        for(USize i = 0; i < ascii_count; i += 1)
        {
            font->glyphs[i].codepoint = (Codepoint)(32 + i);
            font->glyphs[i].packed = chars[i];
        }

        for(USize i = 0; i < unicode_count; i += 1)
        {
            USize index = ascii_count + i;
            font->glyphs[index].codepoint = g_font_codepoints[i];
            font->glyphs[index].packed = chars[index];
        }

        for(USize i = 0; i < glyph_count; i += 1)
        {
            Font_Glyph *glyph = &font->glyphs[i];

            stbtt_GetCodepointHMetrics(
                &font->info,
                (S32)glyph->codepoint,
                &glyph->advance_width,
                &glyph->left_side_bearing);

            glyph->advance = Floor((F32)glyph->advance_width * font->scale + 0.5f);
            glyph->left_bearing = (F32)glyph->left_side_bearing * font->scale;
        }
    }

    ArenaTemp_End(&scratch);

    // NOTE: blob_temp is intentionally NOT closed here (see top of function).

    // Tele_PopFunc();
    return true;
}

function F32
TT_FontGetKerning(Font *font, U32 left, U32 right)
{
    if(!font)
    {
        return 0.0f;
    }

    S32 kern = stbtt_GetCodepointKernAdvance(
        &font->info,
        (S32)left,
        (S32)right
    );

    // keep advances on the pixel grid; JetBrains Mono has no kerning anyway,
    // and any future proportional face gets rounded pair adjustments.
    F32 kern_px = (F32)kern * font->scale;
    return kern_px < 0.0f ? -Floor(-kern_px + 0.5f) : Floor(kern_px + 0.5f);
}

function F32
TT_FontGetStringWidth(Font *font, char *string)
{
    if(!font || !string)
    {
        return 0.0f;
    }

    F32 width = 0.0f;
    U32 previous = 0;

    while(*string)
    {
        U32 cp = TT_UTF8CodepointDecode(&string);

        if(cp == '\n' || cp == '\r')
        {
            break;
        }

        Font_Glyph *glyph = TT_FontGetGlyph(font, cp);

        if(!glyph)
        {
            cp = '?';
            glyph = TT_FontGetGlyph(font, cp);
        }

        if(!glyph)
        {
            previous = 0;
            continue;
        }

        if(previous)
        {
            width += TT_FontGetKerning(font, previous, cp);
        }

        width += glyph->advance;
        previous = cp;
    }

    return width;
}

// multi-line text
function F32
TT_FontGetTextWidth(Font *font, char *string)
{
    if(!font || !string)
    {
        return 0.0f;
    }

    F32 current_width = 0.0f;
    F32 max_width = 0.0f;

    U32 previous = 0;

    while(*string)
    {
        U32 cp = TT_UTF8CodepointDecode(&string);

        if(cp == '\n' || cp == '\r')
        {
            if(current_width > max_width)
            {
                max_width = current_width;
            }

            current_width = 0.0f;
            previous = 0;
            continue;
        }

        Font_Glyph *glyph = TT_FontGetGlyph(font, cp);

        if(!glyph)
        {
            cp = '?';
            glyph = TT_FontGetGlyph(font, cp);
        }

        if(!glyph)
        {
            previous = 0;
            continue;
        }

        if(previous)
        {
            current_width += TT_FontGetKerning(font, previous, cp);
        }

        current_width += glyph->advance;
        previous = cp;
    }

    if (current_width > max_width)
    {
        max_width = current_width;
    }

    return max_width;
}

// same as TT_FontMeasureString, but length-bounded (no null terminator needed).
function Vec2F32
TT_FontMeasureText(Font *font, String8 text)
{
    Vec2F32 result = {};

    if(!font || text.len == 0)
    {
        return result;
    }

    F32 current_width = 0.0f;
    F32 max_width = 0.0f;
    U32 line_count = 1;
    U32 previous = 0;

    USize i = 0;
    while(i < text.len)
    {
        if(text.data[i] == '\n')
        {
            if(current_width > max_width) max_width = current_width;
            current_width = 0.0f;
            previous = 0;
            line_count += 1;
            i += 1;
            continue;
        }

        if(text.data[i] == '\r')
        {
            i += 1;
            continue;
        }

        USize size = 0;
        Codepoint cp = String8_DecodeAt(text, i, &size);
        i += size;

        Font_Glyph *glyph = TT_FontGetGlyph(font, cp);
        if(!glyph)
        {
            cp = '?';
            glyph = TT_FontGetGlyph(font, cp);
        }

        if(!glyph)
        {
            previous = 0;
            continue;
        }

        if(previous)
        {
            current_width += TT_FontGetKerning(font, previous, cp);
        }

        current_width += glyph->advance;
        previous = cp;
    }

    if(current_width > max_width)
    {
        max_width = current_width;
    }

    result.x = max_width;
    result.y = font->line_height * (F32)line_count;
    return result;
}
