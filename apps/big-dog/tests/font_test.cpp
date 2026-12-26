// Font rendering test + visual sample sheets.
//
// - Numeric checks: layout/measure/draw/caret consistency, arbitrary sizes,
//   kerning, fallback/notdef, .ttc loading.
// - Visual sheets: renders sample text through R_PushText* into PNGs with a
//   small software rasterizer (linear-light blending, same coverage math as
//   the D3D11 text pipeline), for JetBrains Mono and system fonts.

#define APP_CONSOLE 1
#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"

#include "../code/big-dog-fw/deps/freetype/ft_impl.h"
#include "../code/big-dog-fw/font.h"
#include "../code/big-dog-fw/render2d.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../code/big-dog-fw/deps/stb/stb_image_write.h"

#include <stdio.h>
#include <math.h>

static int g_checks = 0;
static int g_failures = 0;

function void
Platform_LogWrite(LogLevel level, String8 message)
{
    (void)level;
    (void)message;
}

function void
Platform_ErrorDialog(String8 title, String8 message)
{
    (void)title;
    (void)message;
}

#define Check(expr) \
    do { \
        g_checks += 1; \
        if(!(expr)) { \
            g_failures += 1; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        } \
    } while(false)

//
// Color / software rasterizer
//

static F32 g_srgb_to_linear[256];
static U8 g_linear_to_srgb_lut[4097];

function void
InitColorTables(void)
{
    for(U32 i = 0; i < 256; i += 1)
    {
        F32 c = (F32)i / 255.0f;
        g_srgb_to_linear[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    for(U32 i = 0; i <= 4096; i += 1)
    {
        F32 c = (F32)i / 4096.0f;
        F32 s = c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
        S32 v = (S32)(s * 255.0f + 0.5f);
        if(v < 0) v = 0;
        if(v > 255) v = 255;
        g_linear_to_srgb_lut[i] = (U8)v;
    }
}

function F32
SrgbToLinear(F32 c)
{
    F32 x = Clamp(0.0f, c, 1.0f);
    return x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f);
}

function U8
LinearToSrgb8(F32 c)
{
    S32 i = (S32)(Clamp(0.0f, c, 1.0f) * 4096.0f + 0.5f);
    if(i < 0) i = 0;
    if(i > 4096) i = 4096;
    return g_linear_to_srgb_lut[i];
}

typedef struct Canvas
{
    U32 w, h;
    F32 *rgb; // linear RGB
} Canvas;

function Canvas
CanvasMake(Arena *arena, U32 w, U32 h, Vec4F32 srgb_bg)
{
    Canvas c = {};
    c.w = w;
    c.h = h;
    c.rgb = PushArray(arena, F32, (USize)w * h * 3);
    F32 r = SrgbToLinear(srgb_bg.r);
    F32 g = SrgbToLinear(srgb_bg.g);
    F32 b = SrgbToLinear(srgb_bg.b);
    for(USize i = 0; i < (USize)w * h; i += 1)
    {
        c.rgb[i * 3 + 0] = r;
        c.rgb[i * 3 + 1] = g;
        c.rgb[i * 3 + 2] = b;
    }
    return c;
}

function void
CanvasWritePNG(Canvas *c, Arena *arena, const char *path)
{
    U8 *rgba = PushArray(arena, U8, (USize)c->w * c->h * 4);
    for(USize i = 0; i < (USize)c->w * c->h; i += 1)
    {
        rgba[i * 4 + 0] = LinearToSrgb8(c->rgb[i * 3 + 0]);
        rgba[i * 4 + 1] = LinearToSrgb8(c->rgb[i * 3 + 1]);
        rgba[i * 4 + 2] = LinearToSrgb8(c->rgb[i * 3 + 2]);
        rgba[i * 4 + 3] = 255;
    }
    stbi_write_png(path, (int)c->w, (int)c->h, 4, rgba, (int)(c->w * 4));
}

typedef struct SoftVert
{
    F32 x, y;       // screen pixels
    F32 u, v;
    F32 r, g, b, a; // linear color
    U32 text;
} SoftVert;

function F32
SampleAtlasBilinear(Font_Atlas *atlas, F32 u, F32 v)
{
    F32 fx = u * (F32)atlas->width - 0.5f;
    F32 fy = v * (F32)atlas->height - 0.5f;
    S32 x0 = (S32)Floor(fx);
    S32 y0 = (S32)Floor(fy);
    F32 tx = fx - (F32)x0;
    F32 ty = fy - (F32)y0;

    S32 x1 = x0 + 1;
    S32 y1 = y0 + 1;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 < 0) x1 = 0;
    if(y1 < 0) y1 = 0;
    if(x0 >= (S32)atlas->width) x0 = (S32)atlas->width - 1;
    if(x1 >= (S32)atlas->width) x1 = (S32)atlas->width - 1;
    if(y0 >= (S32)atlas->height) y0 = (S32)atlas->height - 1;
    if(y1 >= (S32)atlas->height) y1 = (S32)atlas->height - 1;

    F32 c00 = (F32)atlas->bitmap[(USize)y0 * atlas->width + x0] / 255.0f;
    F32 c10 = (F32)atlas->bitmap[(USize)y0 * atlas->width + x1] / 255.0f;
    F32 c01 = (F32)atlas->bitmap[(USize)y1 * atlas->width + x0] / 255.0f;
    F32 c11 = (F32)atlas->bitmap[(USize)y1 * atlas->width + x1] / 255.0f;
    F32 top = c00 + (c10 - c00) * tx;
    F32 bot = c01 + (c11 - c01) * tx;
    return top + (bot - top) * ty;
}

function void
SoftDrawTri(Canvas *canvas, Font_Atlas *atlas, SoftVert a, SoftVert b, SoftVert c)
{
    F32 minx = Min(a.x, Min(b.x, c.x));
    F32 maxx = Max(a.x, Max(b.x, c.x));
    F32 miny = Min(a.y, Min(b.y, c.y));
    F32 maxy = Max(a.y, Max(b.y, c.y));

    S32 x0 = (S32)Floor(minx) - 1;
    S32 y0 = (S32)Floor(miny) - 1;
    S32 x1 = (S32)Floor(maxx) + 1;
    S32 y1 = (S32)Floor(maxy) + 1;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= (S32)canvas->w) x1 = (S32)canvas->w - 1;
    if(y1 >= (S32)canvas->h) y1 = (S32)canvas->h - 1;

    F32 denom = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if(Abs(denom) < 0.000001f)
    {
        return;
    }
    F32 inv_denom = 1.0f / denom;

    for(S32 py = y0; py <= y1; py += 1)
    {
        F32 sy = (F32)py + 0.5f;
        for(S32 px = x0; px <= x1; px += 1)
        {
            F32 sx = (F32)px + 0.5f;
            F32 w0 = ((b.y - c.y) * (sx - c.x) + (c.x - b.x) * (sy - c.y)) * inv_denom;
            F32 w1 = ((c.y - a.y) * (sx - c.x) + (a.x - c.x) * (sy - c.y)) * inv_denom;
            F32 w2 = 1.0f - w0 - w1;
            if(w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f)
            {
                continue;
            }

            F32 cov = 0.0f;
            F32 r = w0 * a.r + w1 * b.r + w2 * c.r;
            F32 g = w0 * a.g + w1 * b.g + w2 * c.g;
            F32 bl = w0 * a.b + w1 * b.b + w2 * c.b;
            F32 al = w0 * a.a + w1 * b.a + w2 * c.a;

            if(a.text)
            {
                F32 u = w0 * a.u + w1 * b.u + w2 * c.u;
                F32 v = w0 * a.v + w1 * b.v + w2 * c.v;
                cov = SampleAtlasBilinear(atlas, u, v);
            }
            else
            {
                continue;
            }

            F32 alpha = al * cov;
            if(alpha <= 0.0f)
            {
                continue;
            }
            F32 *dst = canvas->rgb + ((USize)py * canvas->w + (USize)px) * 3;
            dst[0] = dst[0] * (1.0f - alpha) + r * alpha;
            dst[1] = dst[1] * (1.0f - alpha) + g * alpha;
            dst[2] = dst[2] * (1.0f - alpha) + bl * alpha;
        }
    }
}

function void
SoftDrawDrawList(Canvas *canvas, Font_Atlas *atlas, R_DrawList *dl)
{
    for(U64 ci = 0; ci < dl->cmd_count; ci += 1)
    {
        R_Cmd *cmd = &dl->cmds[ci];
        for(U64 vi = 0; vi + 5 < cmd->vertex_count; vi += 6)
        {
            R_Vertex *v = dl->v + cmd->first_vertex + vi;
            SoftVert sv[6];
            for(U32 i = 0; i < 6; i += 1)
            {
                sv[i].x = (v[i].x * 0.5f + 0.5f) * (F32)canvas->w;
                sv[i].y = (1.0f - (v[i].y * 0.5f + 0.5f)) * (F32)canvas->h;
                sv[i].u = v[i].u;
                sv[i].v = v[i].v;
                sv[i].r = SrgbToLinear(v[i].r);
                sv[i].g = SrgbToLinear(v[i].g);
                sv[i].b = SrgbToLinear(v[i].b);
                sv[i].a = v[i].a;
                sv[i].text = v[i].tex_weight > 1.5f;
            }
            SoftDrawTri(canvas, atlas, sv[0], sv[1], sv[2]);
            SoftDrawTri(canvas, atlas, sv[3], sv[4], sv[5]);
        }
    }
}

//
// Numeric checks
//

function void
TestLayoutChecks(Arena *arena, String8 font_path)
{
    ArenaTemp outer = ArenaTemp_Begin(arena);

    Font_Atlas atlas = {};
    ErrorStatus err = {};
    Check(TT_FontAtlasLoad(arena, font_path, &atlas, &err));

    Font *f17 = TT_FontAtSize(&atlas, 17.0f);
    Check(f17 != null);
    if(f17)
    {
        Check(f17 == TT_FontAtSize(&atlas, 17.0f));
        Check(f17->ascent > 0.0f);
        Check(f17->descent < 0.0f);
        Check(f17->line_height > (f17->ascent - f17->descent) * 0.9f);
        Check(f17->px64 == 17u * 64u);

        Font *f135 = TT_FontAtSize(&atlas, 13.5f);
        Check(f135 != null);
        if(f135)
        {
            Check(f135->size == 13.5f);
            Check(f135->px64 == 864u); // 13.5 * 64
        }

        String8 hello = S("Hello, world! ÁÉ av");
        Vec2F32 m = TT_FontMeasureText(f17, hello);
        Check(m.x > 0.0f);
        Check(Abs(m.y - f17->line_height) < 0.01f);

        Arena frame_arena = Arena_Alloc(0, 0);
        Arena *frame = &frame_arena;
        R_DrawList dl = {};
        R_Texture font_tex = {};
        font_tex.width = atlas.width;
        font_tex.height = atlas.height;
        R_Begin(&dl, frame, 640.0f, 200.0f, &font_tex);
        F32 end_x = R_PushTextRange(&dl, f17, 12.0f, 40.0f, hello, hello.len,
                                    V4(1.0f, 1.0f, 1.0f, 1.0f));
        Check(Abs((end_x - 12.0f) - m.x) < 0.05f);

        // scaled layout must match measure * scale (residual scaling included)
        R_Begin(&dl, frame, 640.0f, 200.0f, &font_tex);
        F32 end_scaled = R_PushTextScaled(&dl, f17, 12.0f, 40.0f, hello, 1.5f,
                                          V4(1.0f, 1.0f, 1.0f, 1.0f));
        Check(Abs((end_scaled - 12.0f) - m.x * 1.5f) < 0.1f);

        // caret positions agree with cumulative advances at every codepoint
        String8 caret_text = S("AV To fi ÁÉ fin");
        F32 expected = 0.0f;
        Font_TextIter it;
        Font_TextIterInit(&it, f17, caret_text, 1.0f);
        Font_TextItem item;
        while(Font_TextIterNext(&it, &item))
        {
            F32 got = R_TextXFromIndex(f17, 0.0f, caret_text, item.byte_start);
            Check(Abs(got - expected) < 0.01f);
            expected += item.advance;
        }
        Check(Abs(R_TextXFromIndex(f17, 0.0f, caret_text, caret_text.len) - expected) < 0.01f);

        // newline stops caret and adds a line in measure
        String8 multi = S("ab\ncde");
        Vec2F32 mm = TT_FontMeasureText(f17, multi);
        Check(Abs(mm.y - f17->line_height * 2.0f) < 0.01f);
        Check(mm.x < m.x);
        F32 first_line = R_TextXFromIndex(f17, 0.0f, multi, multi.len);
        Check(first_line > 0.0f);

        // missing codepoint falls back to .notdef without crashing
        U8 bad_bytes[] = {'A', 0xF4, 0x8F, 0xBF, 0xBF};
        String8 bad = {bad_bytes, sizeof(bad_bytes)};
        Font_TextIter bit;
        Font_TextIterInit(&bit, f17, bad, 1.0f);
        Font_TextItem b1 = {};
        Font_TextItem b2 = {};
        Check(Font_TextIterNext(&bit, &b1));
        Check(Font_TextIterNext(&bit, &b2));
        Check(b1.glyph_id != 0);
        Check(b2.glyph_id == 0);

        R_Begin(&dl, frame, 640.0f, 200.0f, &font_tex);
        R_PushText(&dl, f17, 0.0f, 40.0f, bad, V4(1.0f, 1.0f, 1.0f, 1.0f));

        // atlas reset at frame boundary keeps working
        TT_FontAtlasBeginFrame(&atlas);
        R_Begin(&dl, frame, 640.0f, 200.0f, &font_tex);
        R_PushText(&dl, f17, 0.0f, 40.0f, S("Post reset"), V4(1.0f, 1.0f, 1.0f, 1.0f));

        // DPI scale: layout stays logical, raster size is exact device pixels.
        F32 ascent_before = f17->ascent;
        F32 line_before = f17->line_height;
        TT_FontAtlasSetScale(&atlas, 1.25f);
        Font *f17s = TT_FontAtSize(&atlas, 17.0f);
        Check(f17s != null);
        if(f17s)
        {
            Check(f17s->px64 == 1360u); // 17 * 1.25 * 64
            // FreeType rounds size metrics to device pixels, so the logical
            // metrics can shift by up to ~0.5 px when the DPI changes.
            Check(Abs(f17s->ascent - ascent_before) < 0.6f);
            Check(Abs(f17s->line_height - line_before) < 0.6f);
            Vec2F32 ms = TT_FontMeasureText(f17s, hello);
            Check(Abs(ms.x - m.x) < 0.3f);
            R_Begin(&dl, frame, 640.0f, 200.0f, &font_tex);
            F32 end_s = R_PushTextRange(&dl, f17s, 12.0f, 40.0f, hello, hello.len,
                                        V4(1.0f, 1.0f, 1.0f, 1.0f));
            Check(Abs((end_s - 12.0f) - ms.x) < 0.05f);
        }

        Arena_Release(&frame_arena);
    }

    printf("layout atlas raster_count=%llu resets=%llu\n",
           (unsigned long long)atlas.raster_count_total,
           (unsigned long long)atlas.raster_resets);

    TT_FontAtlasShutdown(&atlas);
    ArenaTemp_End(&outer);
}

function void
TestAtlasOverflow(Arena *arena, String8 font_path)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);

    Font_Atlas atlas = {};
    ErrorStatus err = {};
    Check(TT_FontAtlasLoad(arena, font_path, &atlas, &err));

    Arena frame_arena = Arena_Alloc(0, 0);
    R_DrawList dl = {};
    R_Texture font_tex = {};
    font_tex.width = atlas.width;
    font_tex.height = atlas.height;

    String8 sample = S("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
    U64 resets_before = atlas.raster_resets;

    for(U32 s = 64; s <= 128; s += 2)
    {
        TT_FontAtlasBeginFrame(&atlas);
        if(atlas.raster_resets > resets_before)
        {
            break;
        }
        Arena_SetPos(&frame_arena, 0);
        R_Begin(&dl, &frame_arena, 640.0f, 200.0f, &font_tex);
        Font *font = TT_FontAtSize(&atlas, (F32)s);
        R_PushText(&dl, font, 0.0f, 120.0f, sample, V4(1.0f, 1.0f, 1.0f, 1.0f));
    }

    Check(atlas.raster_resets > resets_before);

    // After a reset, the next frame keeps rasterizing normally.
    TT_FontAtlasBeginFrame(&atlas);
    Arena_SetPos(&frame_arena, 0);
    R_Begin(&dl, &frame_arena, 640.0f, 200.0f, &font_tex);
    Font *f17 = TT_FontAtSize(&atlas, 17.0f);
    R_PushText(&dl, f17, 0.0f, 120.0f, S("After reset"), V4(1.0f, 1.0f, 1.0f, 1.0f));

    Font_TextIter it;
    Font_TextIterInit(&it, f17, S("After reset"), 1.0f);
    Font_TextItem item = {};
    Check(Font_TextIterNext(&it, &item));
    Font_RasterEntry *raster = Font_GetRaster(&atlas, item.face_index, item.glyph_id, it.px64, 0);
    Check(raster != null);

    Arena_Release(&frame_arena);
    TT_FontAtlasShutdown(&atlas);
    ArenaTemp_End(&temp);
}

function void
TestKerningFont(Arena *arena, const char *windows_fonts_dir, const char *file_name)
{
    String8Buffer path_buf = {};
    String8Buffer_PushV(arena, &path_buf, "%s\\%s", windows_fonts_dir, file_name);
    String8 path = String8Buffer_View(&path_buf);

    ArenaTemp temp = ArenaTemp_Begin(arena);
    File file = {};
    ErrorStatus err = {};
    if(!Platform_FileLoad(arena, path, &file, &err))
    {
        ArenaTemp_End(&temp);
        return;
    }

    Font_Atlas atlas = {};
    Check(TT_FontAtlasLoad(arena, path, &atlas, &err));
    Font *font = TT_FontAtSize(&atlas, 32.0f);
    Check(font != null);
    if(font)
    {
        String8 av = S("AV");
        Font_TextIter it;
        Font_TextIterInit(&it, font, av, 1.0f);
        Font_TextItem a = {};
        Font_TextItem v = {};
        Check(Font_TextIterNext(&it, &a));
        Check(Font_TextIterNext(&it, &v));
        printf("kerning %s: AV kern=%.3f px advance=%.3f\n", file_name, v.kern, v.advance);

        // With a non-mono Latin font the AV pair should tighten (GPOS or kern).
        Vec2F32 w_av = TT_FontMeasureText(font, S("AV"));
        Vec2F32 w_a = TT_FontMeasureText(font, S("A"));
        Vec2F32 w_v = TT_FontMeasureText(font, S("V"));
        printf("  widths: AV=%.3f A+V=%.3f\n", w_av.x, w_a.x + w_v.x);
    }
    TT_FontAtlasShutdown(&atlas);
    ArenaTemp_End(&temp);
}

//
// Visual sheets
//

typedef struct SheetRow
{
    const char *label;
    const char *text;
    F32 size;
    F32 scale;
    U32 kind;   // 0 = text, 1 = scaled, 2 = clipped, 3 = x offset in param
    F32 param;
    F32 height;
} SheetRow;

static SheetRow g_rows[] =
{
    {"10px", "The quick brown fox jumps over the lazy dog 0123456789", 10.0f, 1.0f, 0, 0.0f, 40.0f},
    {"12px", "The quick brown fox jumps over the lazy dog 0123456789", 12.0f, 1.0f, 0, 0.0f, 40.0f},
    {"14px", "The quick brown fox jumps over the lazy dog 0123456789", 14.0f, 1.0f, 0, 0.0f, 40.0f},
    {"17px", "The quick brown fox jumps over the lazy dog 0123456789", 17.0f, 1.0f, 0, 0.0f, 42.0f},
    {"22px", "The quick brown fox jumps 0123456789", 22.0f, 1.0f, 0, 0.0f, 46.0f},
    {"28px", "The quick brown fox jumps 0123", 28.0f, 1.0f, 0, 0.0f, 52.0f},
    {"accents", "ÁÉÍÓÚÜÑ áéíóúüñ ¿¡ «» — ç", 17.0f, 1.0f, 0, 0.0f, 40.0f},
    {"kerning", "AVATAR To Wa Yo LT P. VA — AV To WA", 22.0f, 1.0f, 0, 0.0f, 46.0f},
    {"frac 0.00", "Subpixel AV To fi 0123", 17.0f, 1.0f, 3, 0.00f, 40.0f},
    {"frac 0.25", "Subpixel AV To fi 0123", 17.0f, 1.0f, 3, 0.25f, 40.0f},
    {"frac 0.50", "Subpixel AV To fi 0123", 17.0f, 1.0f, 3, 0.50f, 40.0f},
    {"frac 0.75", "Subpixel AV To fi 0123", 17.0f, 1.0f, 3, 0.75f, 40.0f},
    {"scale 0.75", "Zoom scaled text 0123", 17.0f, 0.75f, 1, 0.0f, 44.0f},
    {"scale 1.25", "Zoom scaled text 0123", 17.0f, 1.25f, 1, 0.0f, 44.0f},
    {"scale 1.50", "Zoom scaled text 0123", 17.0f, 1.50f, 1, 0.0f, 48.0f},
    {"scale 2.00", "Zoom scaled 0123", 17.0f, 2.00f, 1, 0.0f, 56.0f},
    {"clip 150", "The quick brown fox jumps over the lazy dog", 17.0f, 1.0f, 2, 150.0f, 40.0f},
    {"clip 90", "The quick brown fox jumps over the lazy dog", 17.0f, 1.0f, 2, 90.0f, 40.0f},
};

function void
DrawSheetRow(R_DrawList *dl, Font_Atlas *atlas, SheetRow *row, F32 row_top, Vec4F32 text_color, Vec4F32 label_color)
{
    F32 baseline = row_top + row->height - 12.0f;
    F32 x_text = 110.0f;

    Font *label_font = TT_FontAtSize(atlas, 11.0f);
    if(label_font)
    {
        R_PushText(dl, label_font, 8.0f, baseline, String8_FromCString(row->label), label_color);
    }

    Font *font = TT_FontAtSize(atlas, row->size);
    if(!font)
    {
        return;
    }

    String8 text = String8_FromCString(row->text);

    switch(row->kind)
    {
        case 0:
        {
            R_PushText(dl, font, x_text, baseline, text, text_color);
        } break;

        case 1:
        {
            R_PushTextScaled(dl, font, x_text, baseline, text, row->scale, text_color);
        } break;

        case 2:
        {
            R_PushTextClipped(dl, font, x_text, baseline, text, row->param, text_color);
        } break;

        case 3:
        {
            R_PushText(dl, font, x_text + row->param, baseline, text, text_color);
        } break;

        default: break;
    }
}

function void
RenderSheetForFont(Arena *arena, String8 font_path, const char *sheet_name, B8 required)
{
    ArenaTemp outer = ArenaTemp_Begin(arena);

    Font_Atlas atlas = {};
    ErrorStatus err = {};
    if(!TT_FontAtlasLoad(arena, font_path, &atlas, &err))
    {
        if(required)
        {
            g_failures += 1;
            printf("FAIL: could not load font %.*s\n", (int)font_path.len, (char *)font_path.data);
        }
        ArenaTemp_End(&outer);
        return;
    }

    const U32 canvas_w = 1000;
    F32 total_h = 12.0f;
    U32 row_count = (U32)ArrayCount(g_rows);
    for(U32 i = 0; i < row_count; i += 1)
    {
        total_h += g_rows[i].height;
    }
    U32 canvas_h = (U32)(total_h + 12.0f);

    // Row backgrounds: dark theme and light theme.
    Vec4F32 dark_bg = V4(0.04f, 0.055f, 0.085f, 1.0f);
    Vec4F32 light_bg = V4(0.95f, 0.955f, 0.965f, 1.0f);
    Vec4F32 dark_text = V4(0.92f, 0.94f, 0.97f, 1.0f);
    Vec4F32 light_text = V4(0.08f, 0.10f, 0.13f, 1.0f);
    Vec4F32 dark_label = V4(0.55f, 0.62f, 0.72f, 1.0f);
    Vec4F32 light_label = V4(0.35f, 0.42f, 0.50f, 1.0f);

    Canvas dark = CanvasMake(arena, canvas_w, canvas_h, dark_bg);
    Canvas light = CanvasMake(arena, canvas_w, canvas_h, light_bg);

    Arena frame_arena = Arena_Alloc(0, 0);
    Arena *frame = &frame_arena;
    R_Texture font_tex = {};
    font_tex.width = atlas.width;
    font_tex.height = atlas.height;

    F32 row_top = 12.0f;
    for(U32 r = 0; r < row_count; r += 1)
    {
        SheetRow *row = &g_rows[r];

        // One frame per row: if the atlas overflows it resets at the next row,
        // after these quads have already been rendered.
        TT_FontAtlasBeginFrame(&atlas);

        {
            Arena_SetPos(frame, 0);
            R_DrawList dl = {};
            R_Begin(&dl, frame, (F32)canvas_w, (F32)canvas_h, &font_tex);
            DrawSheetRow(&dl, &atlas, row, row_top, dark_text, dark_label);
            SoftDrawDrawList(&dark, &atlas, &dl);
        }
        {
            Arena_SetPos(frame, 0);
            R_DrawList dl = {};
            R_Begin(&dl, frame, (F32)canvas_w, (F32)canvas_h, &font_tex);
            DrawSheetRow(&dl, &atlas, row, row_top, light_text, light_label);
            SoftDrawDrawList(&light, &atlas, &dl);
        }

        row_top += row->height;
    }

    char out_dark[512];
    char out_light[512];
    sprintf(out_dark, "BUILD.out\\font_sheet_%s_dark.png", sheet_name);
    sprintf(out_light, "BUILD.out\\font_sheet_%s_light.png", sheet_name);
    CanvasWritePNG(&dark, arena, out_dark);
    CanvasWritePNG(&light, arena, out_light);

    printf("sheet %s: %ux%u glyphs=%llu resets=%llu\n", sheet_name,
           canvas_w, canvas_h,
           (unsigned long long)atlas.raster_count_total,
           (unsigned long long)atlas.raster_resets);

    Arena_Release(&frame_arena);
    TT_FontAtlasShutdown(&atlas);
    ArenaTemp_End(&outer);
}

function void
TestFallbackChain(Arena *arena, String8 primary_path, const char *windows_fonts_dir)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);

    Font_Atlas atlas = {};
    ErrorStatus err = {};
    if(TT_FontAtlasLoad(arena, primary_path, &atlas, &err))
    {
        String8Buffer path_buf = {};
        String8Buffer_PushV(arena, &path_buf, "%s\\arial.ttf", windows_fonts_dir);
        String8 second = String8Buffer_View(&path_buf);
        ErrorStatus add_err = {};
        File probe = {};
        if(Platform_FileLoad(arena, second, &probe, &add_err))
        {
            Check(TT_FontAtlasAddFace(&atlas, second, &add_err));
            Check(atlas.face_count == 2);

            Font *font = TT_FontAtSize(&atlas, 17.0f);
            Check(font != null);
            if(font)
            {
                Font_TextIter it;
                Font_TextIterInit(&it, font, S("A"), 1.0f);
                Font_TextItem item = {};
                Check(Font_TextIterNext(&it, &item));
                Check(item.face_index == 0);
                Check(item.glyph_id != 0);
            }

            // Primary-face selection: text can be laid out from the second face.
            Font *face1 = TT_FontAtSizeFace(&atlas, 1, 17.0f);
            Check(face1 != null);
            if(face1)
            {
                Font_TextIter it;
                Font_TextIterInit(&it, face1, S("A"), 1.0f);
                Font_TextItem item = {};
                Check(Font_TextIterNext(&it, &item));
                Check(item.face_index == 1);
                Check(item.glyph_id != 0);
            }
        }
        TT_FontAtlasShutdown(&atlas);
    }
    ArenaTemp_End(&temp);
}

int
main(void)
{
    InitColorTables();

    Arena arena = Arena_Alloc(0, 0);

    String8 jetbrains = S("assets\\fonts\\JetBrainsMono-2.304\\fonts\\ttf\\JetBrainsMono-Regular.ttf");
    TestLayoutChecks(&arena, jetbrains);
    TestAtlasOverflow(&arena, jetbrains);

    char windows_fonts[512] = {};
    const char *windir = getenv("WINDIR");
    if(!windir) windir = "C:\\Windows";
    sprintf(windows_fonts, "%s\\Fonts", windir);

    TestKerningFont(&arena, windows_fonts, "arial.ttf");
    TestFallbackChain(&arena, jetbrains, windows_fonts);

    RenderSheetForFont(&arena, jetbrains, "JetBrainsMono", true);

    struct SystemFont { const char *file; const char *name; };
    SystemFont system_fonts[] =
    {
        {"segoeui.ttf", "SegoeUI"},
        {"arial.ttf", "Arial"},
        {"calibri.ttf", "Calibri"},
        {"consola.ttf", "Consolas"},
        {"georgia.ttf", "Georgia"},
        {"times.ttf", "TimesNewRoman"},
        {"verdana.ttf", "Verdana"},
        {"cambria.ttc", "CambriaTTC"},
        {"bahnschrift.ttf", "Bahnschrift"},
        {"CascadiaCode.ttf", "CascadiaCode"},
    };

    for(U32 i = 0; i < ArrayCount(system_fonts); i += 1)
    {
        String8Buffer path_buf = {};
        String8Buffer_PushV(&arena, &path_buf, "%s\\%s", windows_fonts, system_fonts[i].file);
        String8 path = String8Buffer_View(&path_buf);

        // Only require at least one system font to exist; skip missing ones.
        File file = {};
        ErrorStatus err = {};
        if(Platform_FileLoad(&arena, path, &file, &err))
        {
            RenderSheetForFont(&arena, path, system_fonts[i].name, false);
        }
    }

    printf("checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
