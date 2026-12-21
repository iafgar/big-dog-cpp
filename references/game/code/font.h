#pragma once

// Font loading + measurement (stb_truetype). This layer has no D3D dependency;
// uploading the atlas to the GPU lives in main.cpp.
//
// NOTE: Font.info holds pointers into the raw font blob, so the arena that
// owns that blob must outlive the Font. TT_FontLoad intentionally keeps the
// temp arena open for that reason.

#include "base.h"

// NOTE: this vendored stb_truetype.h has no "already implemented" guard, so it
// must not be included again after the implementation was compiled in main.cpp.
#ifndef STB_TRUETYPE_IMPLEMENTATION
#include "deps/stb/stb_truetype.h"
#endif

struct Font_Glyph
{
    Codepoint_Decoded codepoint;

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

    U8 *bitmap;

    USize atlas_width, atlas_height;

    F32 pixel_height;
    F32 scale;

    F32 ascent;
    F32 descent;
    F32 line_gap;
    F32 line_height;

    stbtt_fontinfo info;
};

// rows at the bottom of the atlas that are kept free of glyphs and filled with
// solid white, so UI code can draw solid rectangles through the text pipeline.
#define FONT_ATLAS_WHITE_ROWS 4

// character set
global_var U32 font_codepoints[] =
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

function Codepoint_Decoded
TT_UTF8CodepointDecode(char **cursor)
{
    U8 *s = (U8 *)*cursor;

    Codepoint_Decoded cp = 0;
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
    (length == 4 && cp < 0x1000) ||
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
TT_FontGetGlyph(Font *font, Codepoint_Decoded codepoint)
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

function B8
TT_FontLoad(Arena *arena, char *filepath, F32 pixel_height, Font *out_font)
{
    // Tele_PushFunc();

    if(!arena || !filepath || !out_font || pixel_height < 0.0f)
    {
        return false;
    }

    *out_font = {};

    Arena_Temp temp = Arena_TempBegin(arena);

    File font_file = {};
    if(!Platform_FileLoad(arena, filepath, &font_file))
    {
        Arena_TempEnd(&temp);
        return false;
    }

    if(!stbtt_InitFont(&out_font->info, font_file.content, 0))
    {
        Arena_TempEnd(&temp);
        *out_font = {};
        return false;
    }

    USize ascii_count = 95;
    USize unicode_count = ArrayCount(font_codepoints);
    USize glyph_count = ascii_count + unicode_count;

    out_font->atlas_width = 1024;
    out_font->atlas_height = 1024;
    out_font->pixel_height = pixel_height;
    out_font->glyph_count = glyph_count;

    out_font->scale = stbtt_ScaleForPixelHeight(&out_font->info, pixel_height);
    out_font->bitmap = PushArrayZero(arena, U8, out_font->atlas_width * out_font->atlas_height);
    out_font->glyphs = PushArrayZero(arena, Font_Glyph, glyph_count);

    stbtt_packedchar *ascii_glyphs = PushArrayZero(arena, stbtt_packedchar, ascii_count);
    stbtt_packedchar *unicode_glyphs = PushArrayZero(arena, stbtt_packedchar, unicode_count);

    stbtt_pack_context pack = {};

    // keep the bottom rows glyph-free: they become a solid white block used to
    // draw solid-geometry through the textured pipeline.
    if(!stbtt_PackBegin(
        &pack,
        out_font->bitmap,
        (S32)out_font->atlas_width,
        (S32)(out_font->atlas_height - FONT_ATLAS_WHITE_ROWS),
        0,
        1,
        null))
    {
        Arena_TempEnd(&temp);
        *out_font = {};
        return false;
    }

    stbtt_PackSetOversampling(&pack, 2, 2);

    stbtt_pack_range ascii_range = {};
    ascii_range.font_size = pixel_height;
    ascii_range.first_unicode_codepoint_in_range = 32;
    ascii_range.num_chars = (S32)ascii_count;
    ascii_range.chardata_for_range = ascii_glyphs;

    B8 ascii_ok = (B8)stbtt_PackFontRanges(
        &pack,
        font_file.content,
        0,
        &ascii_range,
        1
    );

    stbtt_pack_range unicode_range = {};
    unicode_range.font_size = pixel_height;
    unicode_range.array_of_unicode_codepoints = (S32 *)font_codepoints;
    unicode_range.num_chars = (S32)unicode_count;
    unicode_range.chardata_for_range = unicode_glyphs;

    B8 unicode_ok = (B8)stbtt_PackFontRanges(
        &pack,
        font_file.content,
        0,
        &unicode_range,
        1
    );

    stbtt_PackEnd(&pack);

    if(!ascii_ok || !unicode_ok)
    {
        Arena_TempEnd(&temp);
        *out_font = {};
        return false;
    }

    // the white block
    Platform_MemSet(
        out_font->bitmap + out_font->atlas_width * (out_font->atlas_height - FONT_ATLAS_WHITE_ROWS),
        0xFF,
        out_font->atlas_width * FONT_ATLAS_WHITE_ROWS);

    // copy packed glyphs
    for(USize i = 0; i < ascii_count; ++i)
    {
        out_font->glyphs[i].codepoint = (Codepoint_Decoded)(32 + i);
        out_font->glyphs[i].packed = ascii_glyphs[i];
    }

    for(USize i = 0; i < unicode_count; ++i)
    {
        USize index = ascii_count + i;

        out_font->glyphs[index].codepoint = font_codepoints[i];
        out_font->glyphs[index].packed = unicode_glyphs[i];
    }

    // font vertical metrics
    S32 ascent, descent, line_gap;
    stbtt_GetFontVMetrics(
        &out_font->info,
        &ascent,
        &descent,
        &line_gap
    );

    out_font->ascent = ascent * out_font->scale;
    out_font->descent = descent * out_font->scale;
    out_font->line_gap = line_gap * out_font->scale;

    out_font->line_height = out_font->ascent - out_font->descent + out_font->line_gap;

    // individual glyphs metrics
    for(USize i = 0; i < glyph_count; ++i)
    {
        Font_Glyph *glyph = &out_font->glyphs[i];

        stbtt_GetCodepointHMetrics(
            &out_font->info,
            (S32)glyph->codepoint,
            &glyph->advance_width,
            &glyph->left_side_bearing
        );

        glyph->advance = glyph->advance_width * out_font->scale;
        glyph->left_bearing = glyph->left_side_bearing * out_font->scale;
    }

    // NOTE: the temp arena is intentionally NOT closed. Font.info points into
    // font_file.content, which lives in this arena.

    // Tele_PopFunc();
    return true;
}

// uv range (degenerate, a single texel) sampling the atlas' white block.
function Rng2F32
TT_FontWhiteUV(Font *font)
{
    Vec2F32 p = V2(0.5f / (F32)font->atlas_width,
                   ((F32)(font->atlas_height - 2) + 0.5f) / (F32)font->atlas_height);
    return Rng2F32Make(p, p);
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

    return kern * font->scale;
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
TT_FontMeasureText(Font *font, String8_View text)
{
    Vec2F32 result = {};

    if(!font || text.length == 0)
    {
        return result;
    }

    F32 current_width = 0.0f;
    F32 max_width = 0.0f;
    U32 line_count = 1;
    U32 previous = 0;

    USize i = 0;
    while(i < text.length)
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

        char *cursor = (char *)text.data + i;
        char *cursor_before = cursor;
        Codepoint_Decoded cp = TT_UTF8CodepointDecode(&cursor);
        i += (USize)(cursor - cursor_before);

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
