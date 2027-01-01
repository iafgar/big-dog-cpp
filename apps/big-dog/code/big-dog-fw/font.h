#pragma once

// Font loading, layout and glyph rasterization (FreeType).
//
// This layer has no D3D dependency: it rasterizes 8-bit coverage glyphs into a
// single-channel page in CPU memory. The backend uploads dirty regions before
// drawing (D3D11_FontSync in render_d3d11.h).
//
// Design:
// - One FT_Library per Font_Atlas, backed by a project arena (no malloc in the
//   frame loop). Fonts are loaded from memory (Platform_FileLoad -> the blob
//   lives in the atlas arena for the life of the atlas).
// - Faces form a fallback chain: face 0 is the primary font, extra faces loaded
//   with TT_FontAtlasAddFace are tried when a codepoint is missing.
// - Glyph sizes are arbitrary F32 pixel sizes; rasterization is cached per
//   (face, stepped pixel size, glyph, horizontal subpixel bucket) and packed
//   into the atlas page on demand. Layout and drawing share one iterator
//   (Font_TextIter) so measurement, drawing, carets and truncation agree.
// - Advances and kerning are unhinted F32 values queried at the device raster
//   size and converted to logical px (1 / ui_scale); glyph bitmaps are placed
//   1:1 on the device pixel grid.

#include "base.h"

#include <ft2build.h>
#include FT_FREETYPE_H
// FT_New_Library/FT_Add_Default_Modules and FT_Get_Advance live in these
// headers; FT_FREETYPE_H does not pull them in.
#include FT_MODULE_H
#include FT_ADVANCES_H

//
// Limits / configuration
//


// Atlas page is a single R8 texture (4 MiB at 2048). Overflow resets the
// cache at the next frame boundary.
#define FONT_ATLAS_PAGE_SIZE 2048u

#define FONT_MAX_FACES 16
#define FONT_MAX_RECORDS 512

#define FONT_METRIC_CAP 16384
#define FONT_RASTER_CAP 32768
#define FONT_KERN_CAP 8192
#define FONT_CODEPOINT_CAP 4096

// Arena reserved for FreeType's internal allocations (face structs, glyph
// loader buffers). Recycled through a coalescing free list.
#define FONT_FT_POOL_SIZE (4u * 1024u * 1024u)

//
// Types
//

typedef struct Font_Atlas Font_Atlas;

typedef struct Font
{
    Font_Atlas *atlas;
    U32 face_index;  // primary face (missing codepoints fall back to the other faces)
    F32 size;        // requested em size in logical pixels
    F32 ascent;      // positive, logical px
    F32 descent;     // negative, logical px
    F32 line_gap;
    F32 line_height;
    U32 px64;        // device raster size in 26.6 px (device px * 64)
} Font;

// One cached bitmap, positioned relative to the pen/baseline in raster pixels.
typedef struct Font_RasterEntry
{
    U64 key; // 0 = empty
    U16 x, y, w, h;      // bitmap rect inside the atlas page (no padding)
    S16 offset_x, offset_y; // FT bitmap_left / bitmap_top
} Font_RasterEntry;

typedef struct Font_MetricEntry
{
    U64 key; // 0 = empty
    F32 advance;
} Font_MetricEntry;

typedef struct Font_KernEntry
{
    U32 left, right;
    U32 px64;
    U16 face_index;
    F32 value;
    U8 used;
} Font_KernEntry;

typedef struct Font_CodepointEntry
{
    U32 codepoint;
    U32 glyph_id;
    U16 primary_face;
    U16 face_index;
    U8 used;
} Font_CodepointEntry;

typedef struct Font_MemBlock
{
    struct Font_MemBlock *prev, *next;
    USize size; // payload bytes
    B8 free;
    U8 pad[7];
} Font_MemBlock;

typedef struct Font_MemPool
{
    U8 *base;
    USize cap;
    USize used;
    Font_MemBlock *head;
    Font_MemBlock *tail;
} Font_MemPool;

typedef struct Font_Face
{
    U8 *blob;
    USize blob_size;
    FT_Face ft;
    U32 px64; // 0 = char size not set yet (device px * 64)
} Font_Face;

struct Font_Atlas
{
    Arena *arena;

    // Device pixels per logical pixel (window DPI / 96). All logical layout
    // queries (TT_FontAtSize, advances, line metrics) are expressed in logical
    // px while glyphs rasterize at size * ui_scale device px.
    F32 ui_scale;

    FT_Library library;
    struct FT_MemoryRec_ memory;
    Font_MemPool mem_pool;

    Font_Face faces[FONT_MAX_FACES];
    U32 face_count;

    Font records[FONT_MAX_RECORDS];
    U32 record_count;

    // CPU copy of the atlas page (R8 coverage) and shelf packer state.
    U8 *bitmap;
    U32 width, height;
    U32 shelf_x, shelf_y, shelf_h;

    Font_MetricEntry *metrics;
    U32 metric_count;
    Font_RasterEntry *rasters;
    U32 raster_count;
    Font_KernEntry *kerns;
    U32 kern_count;
    Font_CodepointEntry *codepoints;
    U32 codepoint_count;

    // Pixel space ran out: reset page + glyph caches at the next frame start.
    B8 overflow;

    // Dirty bbox (half-open) to upload before drawing.
    B8 dirty_any;
    U32 dirty_x0, dirty_y0, dirty_x1, dirty_y1;

    // Stats (telemetry / tests).
    U64 raster_count_total;
    U64 raster_resets;
};

//
// Small helpers
//

function U64
Font_HashU64(U64 x)
{
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

function U32
Font_Px64FromPx(F32 px)
{
    // Exact 26.6 device pixel size: FreeType scales outlines to fractional
    // pixel sizes directly, so glyphs rasterize 1:1 at the device pixel grid
    // with no post-scaling blur.
    F32 fixed = Floor(px * 64.0f + 0.5f);
    if(fixed < 64.0f) fixed = 64.0f;
    if(fixed > 65535.0f) fixed = 65535.0f;
    return (U32)fixed;
}

function U64
Font_MetricKey(U16 face_index, U32 px64, U32 glyph_id)
{
    return (U64)glyph_id |
           ((U64)(px64 & 0xFFFFu) << 32) |
           ((U64)(face_index & 0x0F) << 48);
}

function U64
Font_RasterKey(U16 face_index, U32 px64, U32 glyph_id, U8 subpx)
{
    return (U64)glyph_id |
           ((U64)(px64 & 0xFFFFu) << 32) |
           ((U64)(face_index & 0x0F) << 48) |
           ((U64)(subpx & 3) << 52);
}

//
// FreeType memory arena (arena-backed, coalescing free list)
//

function void *
Font_FtAlloc(FT_Memory memory, long size)
{
    Font_MemPool *pool = (Font_MemPool *)memory->user;
    if(!pool || size <= 0)
    {
        return null;
    }

    USize need = ((USize)size + 15u) & ~(USize)15u;

    for(Font_MemBlock *block = pool->head; block; block = block->next)
    {
        if(block->free && block->size >= need)
        {
            block->free = false;
            return (void *)(block + 1);
        }
    }

    if(pool->cap - pool->used < sizeof(Font_MemBlock) + need)
    {
        return null;
    }

    Font_MemBlock *block = (Font_MemBlock *)(pool->base + pool->used);
    Platform_MemZero(block, sizeof(*block));
    block->size = need;
    block->free = false;
    block->prev = pool->tail;
    if(pool->tail)
    {
        pool->tail->next = block;
    }
    else
    {
        pool->head = block;
    }
    pool->tail = block;
    pool->used += sizeof(Font_MemBlock) + need;

    return (void *)(block + 1);
}

function void
Font_FtFree(FT_Memory memory, void *block_mem)
{
    Font_MemPool *pool = (Font_MemPool *)memory->user;
    if(!pool || !block_mem)
    {
        return;
    }

    Font_MemBlock *block = ((Font_MemBlock *)block_mem) - 1;
    block->free = true;

    // coalesce with the next physical block
    if(block->next && block->next->free)
    {
        Font_MemBlock *next = block->next;
        block->size += sizeof(Font_MemBlock) + next->size;
        block->next = next->next;
        if(next->next)
        {
            next->next->prev = block;
        }
        else
        {
            pool->tail = block;
        }
    }

    // coalesce with the previous physical block
    if(block->prev && block->prev->free)
    {
        Font_MemBlock *prev = block->prev;
        prev->size += sizeof(Font_MemBlock) + block->size;
        prev->next = block->next;
        if(block->next)
        {
            block->next->prev = prev;
        }
        else
        {
            pool->tail = prev;
        }
    }
}

function void *
Font_FtRealloc(FT_Memory memory, long cur_size, long new_size, void *block_mem)
{
    (void)cur_size;
    if(!block_mem)
    {
        return Font_FtAlloc(memory, new_size);
    }
    if(new_size <= 0)
    {
        Font_FtFree(memory, block_mem);
        return null;
    }

    Font_MemBlock *old_block = ((Font_MemBlock *)block_mem) - 1;
    if(old_block->size >= (USize)new_size)
    {
        return block_mem;
    }

    void *new_mem = Font_FtAlloc(memory, new_size);
    if(!new_mem)
    {
        return null;
    }
    Platform_MemCopy(new_mem, block_mem, old_block->size);
    Font_FtFree(memory, block_mem);
    return new_mem;
}

//
// Atlas lifecycle
//

function void
Font_AtlasClearCaches(Font_Atlas *atlas)
{
    Platform_MemZero(atlas->metrics, sizeof(Font_MetricEntry) * FONT_METRIC_CAP);
    atlas->metric_count = 0;
    Platform_MemZero(atlas->rasters, sizeof(Font_RasterEntry) * FONT_RASTER_CAP);
    atlas->raster_count = 0;
    Platform_MemZero(atlas->kerns, sizeof(Font_KernEntry) * FONT_KERN_CAP);
    atlas->kern_count = 0;
    Platform_MemZero(atlas->codepoints, sizeof(Font_CodepointEntry) * FONT_CODEPOINT_CAP);
    atlas->codepoint_count = 0;
}

function void
Font_AtlasResetPage(Font_Atlas *atlas)
{
    Platform_MemZero(atlas->bitmap, (USize)atlas->width * atlas->height);
    atlas->shelf_x = 1;
    atlas->shelf_y = 1;
    atlas->shelf_h = 0;
    atlas->dirty_any = false;
    atlas->overflow = false;
    atlas->raster_resets += 1;
    Font_AtlasClearCaches(atlas);
}

// Call once per frame before building layout/drawing text. If the atlas ran out
// of pixel space last frame, the page and glyph caches are rebuilt here so UVs
// emitted during the previous frame are never invalidated mid-flight.
function void
TT_FontAtlasBeginFrame(Font_Atlas *atlas)
{
    if(!atlas || !atlas->library)
    {
        return;
    }
    if(atlas->overflow)
    {
        Font_AtlasResetPage(atlas);
    }
}

// Sets the device-pixels-per-logical-pixel factor used for glyph rasterization.
// Must be called between frames: resets the glyph cache and drops cached Font
// records because their metrics change with the scale.
function void
TT_FontAtlasSetScale(Font_Atlas *atlas, F32 ui_scale)
{
    if(!atlas || !atlas->library)
    {
        return;
    }
    if(ui_scale < 0.5f) ui_scale = 0.5f;
    if(ui_scale > 4.0f) ui_scale = 4.0f;
    if(Abs(atlas->ui_scale - ui_scale) < 0.0005f)
    {
        return;
    }
    atlas->ui_scale = ui_scale;
    atlas->record_count = 0;
    Font_AtlasResetPage(atlas);
}

function void
Font_AtlasMarkDirty(Font_Atlas *atlas, U32 x0, U32 y0, U32 x1, U32 y1)
{
    if(x1 <= x0 || y1 <= y0)
    {
        return;
    }
    if(!atlas->dirty_any)
    {
        atlas->dirty_any = true;
        atlas->dirty_x0 = x0;
        atlas->dirty_y0 = y0;
        atlas->dirty_x1 = x1;
        atlas->dirty_y1 = y1;
        return;
    }
    if(x0 < atlas->dirty_x0) atlas->dirty_x0 = x0;
    if(y0 < atlas->dirty_y0) atlas->dirty_y0 = y0;
    if(x1 > atlas->dirty_x1) atlas->dirty_x1 = x1;
    if(y1 > atlas->dirty_y1) atlas->dirty_y1 = y1;
}

// Returns the dirty region (half-open [x0,x1) x [y0,y1)) and clears it.
function B8
TT_FontAtlasTakeDirty(Font_Atlas *atlas, U32 *x0, U32 *y0, U32 *x1, U32 *y1)
{
    if(!atlas || !atlas->dirty_any)
    {
        return false;
    }
    if(x0) *x0 = atlas->dirty_x0;
    if(y0) *y0 = atlas->dirty_y0;
    if(x1) *x1 = atlas->dirty_x1;
    if(y1) *y1 = atlas->dirty_y1;
    atlas->dirty_any = false;
    return true;
}

function B8
TT_FontAtlasAddFace(Font_Atlas *atlas, String8 filepath, ErrorStatus *err);

function B8
TT_FontAtlasLoad(Arena *arena, String8 filepath, Font_Atlas *out, ErrorStatus *err)
{
    if(!arena || !filepath.data || !out)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "TT_FontAtlasLoad: invalid argument");
        return false;
    }

    *out = {};
    out->arena = arena;
    out->ui_scale = 1.0f;
    out->width = FONT_ATLAS_PAGE_SIZE;
    out->height = FONT_ATLAS_PAGE_SIZE;
    out->bitmap = PushArrayZero(arena, U8, (USize)out->width * out->height);

    out->metrics = PushArrayZero(arena, Font_MetricEntry, FONT_METRIC_CAP);
    out->rasters = PushArrayZero(arena, Font_RasterEntry, FONT_RASTER_CAP);
    out->kerns = PushArrayZero(arena, Font_KernEntry, FONT_KERN_CAP);
    out->codepoints = PushArrayZero(arena, Font_CodepointEntry, FONT_CODEPOINT_CAP);

    out->mem_pool.cap = FONT_FT_POOL_SIZE;
    out->mem_pool.base = (U8 *)Arena_Push(arena, FONT_FT_POOL_SIZE, 16);

    out->memory.user = &out->mem_pool;
    out->memory.alloc = Font_FtAlloc;
    out->memory.free = Font_FtFree;
    out->memory.realloc = Font_FtRealloc;

    if(FT_New_Library(&out->memory, &out->library) != 0 || !out->library)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Could not initialize FreeType");
        *out = {};
        return false;
    }
    FT_Add_Default_Modules(out->library);

    out->shelf_x = 1;
    out->shelf_y = 1;

    if(!TT_FontAtlasAddFace(out, filepath, err))
    {
        FT_Done_Library(out->library);
        *out = {};
        return false;
    }

    return true;
}

function B8
TT_FontAtlasAddFace(Font_Atlas *atlas, String8 filepath, ErrorStatus *err)
{
    if(!atlas || !atlas->library || !filepath.data)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "TT_FontAtlasAddFace: invalid argument");
        return false;
    }

    if(atlas->face_count >= FONT_MAX_FACES)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Too many font faces loaded (max %d)", (int)FONT_MAX_FACES);
        return false;
    }

    // The blob is allocated in the atlas arena and must outlive the FT_Face.
    File font_file = {};
    if(!Platform_FileLoad(atlas->arena, filepath, &font_file, err))
    {
        return false;
    }

    FT_Face ft_face = null;
    FT_Error ft_err = FT_New_Memory_Face(atlas->library,
                                         font_file.content,
                                         (FT_Long)font_file.size,
                                         0,
                                         &ft_face);
    if(ft_err != 0 || !ft_face)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Could not parse font '%.*s' (FreeType error %d)",
                        (int)filepath.len, (char *)filepath.data, (int)ft_err);
        return false;
    }

    // Select the Unicode charmap when present; keep the default otherwise.
    FT_Select_Charmap(ft_face, FT_ENCODING_UNICODE);

    if(!FT_IS_SCALABLE(ft_face))
    {
        FT_Done_Face(ft_face);
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Font '%.*s' is not scalable",
                        (int)filepath.len, (char *)filepath.data);
        return false;
    }

    Font_Face *face = &atlas->faces[atlas->face_count];
    *face = {};
    face->blob = font_file.content;
    face->blob_size = font_file.size;
    face->ft = ft_face;
    atlas->face_count += 1;
    return true;
}

function void
TT_FontAtlasShutdown(Font_Atlas *atlas)
{
    if(!atlas)
    {
        return;
    }

    for(U32 i = 0; i < atlas->face_count; i += 1)
    {
        if(atlas->faces[i].ft)
        {
            FT_Done_Face(atlas->faces[i].ft);
            atlas->faces[i].ft = null;
        }
    }
    atlas->face_count = 0;

    if(atlas->library)
    {
        FT_Done_Library(atlas->library);
        atlas->library = null;
    }
}

//
// Face helpers
//

function B8
Font_FaceSetPx(Font_Face *face, U32 px64)
{
    if(!face || !face->ft)
    {
        return false;
    }
    if(face->px64 == px64)
    {
        return true;
    }

    // 72 dpi: char height in 26.6 points == device pixels * 64. px64 is already
    // exact 26.6 device pixels, so outlines rasterize 1:1 on the device grid.
    FT_Error ft_err = FT_Set_Char_Size(face->ft, 0, (FT_F26Dot6)px64, 72, 72);
    if(ft_err != 0)
    {
        return false;
    }
    face->px64 = px64;
    return true;
}

//
// Font records (one per requested em size; primary face metrics)
//

function Font *
TT_FontAtSizeFace(Font_Atlas *atlas, U32 face_index, F32 size)
{
    if(!atlas || !atlas->library || atlas->face_count == 0)
    {
        return null;
    }

    if(face_index >= atlas->face_count) face_index = 0;
    if(size < APP_CONF_FONT_SIZE_MIN) size = APP_CONF_FONT_SIZE_MIN;
    if(size > APP_CONF_FONT_SIZE_MAX) size = APP_CONF_FONT_SIZE_MAX;

    for(U32 i = 0; i < atlas->record_count; i += 1)
    {
        if(atlas->records[i].face_index == face_index &&
           Abs(atlas->records[i].size - size) < 0.0005f)
        {
            return &atlas->records[i];
        }
    }

    if(atlas->record_count >= FONT_MAX_RECORDS)
    {
        return null;
    }

    Font *font = &atlas->records[atlas->record_count++];
    *font = {};
    font->atlas = atlas;
    font->face_index = face_index;
    font->size = size;
    font->px64 = Font_Px64FromPx(size * atlas->ui_scale);

    Font_Face *face = &atlas->faces[face_index];
    if(Font_FaceSetPx(face, font->px64) && face->ft->size)
    {
        const FT_Size_Metrics *m = &face->ft->size->metrics;
        F32 to_logical = 1.0f / (64.0f * atlas->ui_scale);
        font->ascent = (F32)m->ascender * to_logical;
        font->descent = (F32)m->descender * to_logical; // negative
        font->line_height = (F32)m->height * to_logical;
        font->line_gap = font->line_height - (font->ascent - font->descent);
    }
    return font;
}

function Font *
TT_FontAtSize(Font_Atlas *atlas, F32 size)
{
    return TT_FontAtSizeFace(atlas, 0, size);
}

//
// Glyph lookup / metrics
//

function void
Font_ResolveCodepoint(Font_Atlas *atlas, U16 primary_face, Codepoint cp, U16 *out_face, U32 *out_glyph)
{
    if(primary_face >= atlas->face_count)
    {
        primary_face = 0;
    }

    U32 mask = FONT_CODEPOINT_CAP - 1u;
    U64 hash = ((U64)cp << 4) ^ (U64)primary_face;
    U32 idx = (U32)Font_HashU64(hash) & mask;

    for(;;)
    {
        Font_CodepointEntry *entry = &atlas->codepoints[idx];
        if(!entry->used)
        {
            break;
        }
        if(entry->codepoint == cp && entry->primary_face == primary_face)
        {
            *out_face = entry->face_index;
            *out_glyph = entry->glyph_id;
            return;
        }
        idx = (idx + 1u) & mask;
    }

    // Resolve: primary face first, then the remaining faces as fallbacks.
    // A missing codepoint uses .notdef (glyph 0) of the primary face.
    U16 face_index = primary_face;
    U32 glyph_id = 0;

    for(U32 pass = 0; pass < atlas->face_count; pass += 1)
    {
        U32 candidate = primary_face;
        if(pass > 0)
        {
            U32 k = pass - 1u;
            candidate = (k >= primary_face) ? k + 1u : k;
        }
        if(candidate >= atlas->face_count)
        {
            continue;
        }
        FT_Face ft = atlas->faces[candidate].ft;
        if(!ft)
        {
            continue;
        }
        FT_UInt gid = FT_Get_Char_Index(ft, (FT_ULong)cp);
        if(gid != 0)
        {
            face_index = (U16)candidate;
            glyph_id = (U32)gid;
            break;
        }
    }

    if(atlas->codepoint_count >= (FONT_CODEPOINT_CAP * 3u) / 4u)
    {
        Platform_MemZero(atlas->codepoints, sizeof(Font_CodepointEntry) * FONT_CODEPOINT_CAP);
        atlas->codepoint_count = 0;
        idx = (U32)Font_HashU64(hash) & mask;
    }

    Font_CodepointEntry *entry = &atlas->codepoints[idx];
    entry->codepoint = cp;
    entry->glyph_id = glyph_id;
    entry->primary_face = primary_face;
    entry->face_index = face_index;
    entry->used = 1;
    atlas->codepoint_count += 1;

    *out_face = face_index;
    *out_glyph = glyph_id;
}

// Unhinted linear advance in device pixels at the raster size.
function F32
Font_GetAdvance(Font_Atlas *atlas, U16 face_index, U32 glyph_id, U32 px64)
{
    U64 key = Font_MetricKey(face_index, px64, glyph_id);
    U32 mask = FONT_METRIC_CAP - 1u;
    U32 idx = (U32)Font_HashU64(key) & mask;

    for(;;)
    {
        Font_MetricEntry *entry = &atlas->metrics[idx];
        if(entry->key == 0)
        {
            break;
        }
        if(entry->key == key)
        {
            return entry->advance;
        }
        idx = (idx + 1u) & mask;
    }

    Font_Face *face = &atlas->faces[face_index];
    F32 advance = 0.0f;
    if(Font_FaceSetPx(face, px64))
    {
        FT_Fixed fixed_advance = 0;
        if(FT_Get_Advance(face->ft, (FT_UInt)glyph_id, FT_LOAD_NO_HINTING, &fixed_advance) == 0)
        {
            advance = (F32)fixed_advance / 65536.0f;
        }
    }

    if(atlas->metric_count >= (FONT_METRIC_CAP * 3u) / 4u)
    {
        Platform_MemZero(atlas->metrics, sizeof(Font_MetricEntry) * FONT_METRIC_CAP);
        atlas->metric_count = 0;
        idx = (U32)Font_HashU64(key) & mask;
    }

    Font_MetricEntry *entry = &atlas->metrics[idx];
    entry->key = key;
    entry->advance = advance;
    atlas->metric_count += 1;
    return advance;
}

// Kerning value in device pixels at the raster size (UNFITTED fractional).
function F32
Font_GetKerning(Font_Atlas *atlas, U16 face_index, U32 px64, U32 left_glyph, U32 right_glyph)
{
    if(left_glyph == 0 || right_glyph == 0)
    {
        return 0.0f;
    }

    Font_Face *face = &atlas->faces[face_index];
    if(!face->ft || !(face->ft->face_flags & FT_FACE_FLAG_KERNING))
    {
        return 0.0f;
    }

    U64 hash = ((U64)left_glyph * 0x9E3779B97F4A7C15ULL) ^
               ((U64)right_glyph * 0xC2B2AE3D27D4EB4FULL) ^
               ((U64)face_index << 48) ^ ((U64)px64 << 16);
    U32 mask = FONT_KERN_CAP - 1u;
    U32 idx = (U32)Font_HashU64(hash) & mask;

    for(;;)
    {
        Font_KernEntry *entry = &atlas->kerns[idx];
        if(!entry->used)
        {
            break;
        }
        if(entry->left == left_glyph && entry->right == right_glyph &&
           entry->face_index == face_index && entry->px64 == px64)
        {
            return entry->value;
        }
        idx = (idx + 1u) & mask;
    }

    F32 value = 0.0f;
    if(Font_FaceSetPx(face, px64))
    {
        FT_Vector delta = {};
        if(FT_Get_Kerning(face->ft, (FT_UInt)left_glyph, (FT_UInt)right_glyph,
                          FT_KERNING_UNFITTED, &delta) == 0)
        {
            value = (F32)delta.x / 64.0f;
        }
    }

    if(atlas->kern_count >= (FONT_KERN_CAP * 3u) / 4u)
    {
        Platform_MemZero(atlas->kerns, sizeof(Font_KernEntry) * FONT_KERN_CAP);
        atlas->kern_count = 0;
        idx = (U32)Font_HashU64(hash) & mask;
    }

    Font_KernEntry *entry = &atlas->kerns[idx];
    entry->left = left_glyph;
    entry->right = right_glyph;
    entry->face_index = face_index;
    entry->px64 = px64;
    entry->value = value;
    entry->used = 1;
    atlas->kern_count += 1;
    return value;
}

//
// Glyph rasterization
//

// Rasterizes (or fetches) a glyph bitmap at (face, px64, subpixel bucket).
// Returns null when the atlas could not fit it this frame (overflow is reset
// at the next TT_FontAtlasBeginFrame).
function Font_RasterEntry *
Font_GetRaster(Font_Atlas *atlas, U16 face_index, U32 glyph_id, U32 px64, U8 subpx)
{
    U64 key = Font_RasterKey(face_index, px64, glyph_id, (U8)(subpx & 3u));
    U32 mask = FONT_RASTER_CAP - 1u;
    U32 idx = (U32)Font_HashU64(key) & mask;

    for(;;)
    {
        Font_RasterEntry *entry = &atlas->rasters[idx];
        if(entry->key == 0)
        {
            break;
        }
        if(entry->key == key)
        {
            return entry;
        }
        idx = (idx + 1u) & mask;
    }

    Font_Face *face = &atlas->faces[face_index];
    if(!face->ft || !Font_FaceSetPx(face, px64))
    {
        return null;
    }

    // Quarter-pixel horizontal subpixel offset (26.6: 1px = 64).
    FT_Vector delta = {};
    delta.x = (FT_Pos)((FT_Int)(subpx & 3u) * 16);
    FT_Set_Transform(face->ft, NULL, &delta);

    Font_RasterEntry result = {};
    FT_Error ft_err = FT_Load_Glyph(face->ft, (FT_UInt)glyph_id,
                                    FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT | FT_LOAD_NO_BITMAP);
    if(ft_err == 0)
    {
        ft_err = FT_Render_Glyph(face->ft->glyph, FT_RENDER_MODE_NORMAL);
    }

    if(ft_err == 0)
    {
        FT_GlyphSlot slot = face->ft->glyph;
        FT_Bitmap *bmp = &slot->bitmap;
        if(bmp->pixel_mode == FT_PIXEL_MODE_GRAY && bmp->width > 0 && bmp->rows > 0)
        {
            U32 w = (U32)bmp->width;
            U32 h = (U32)bmp->rows;
            U32 aw = w + 2u;
            U32 ah = h + 2u;

            if(aw <= atlas->width && ah <= atlas->height)
            {
                if(atlas->shelf_x + aw > atlas->width)
                {
                    atlas->shelf_x = 1;
                    atlas->shelf_y += atlas->shelf_h;
                    atlas->shelf_h = 0;
                }
                if(atlas->shelf_y + ah <= atlas->height)
                {
                    U32 ax = atlas->shelf_x;
                    U32 ay = atlas->shelf_y;
                    U32 bx = ax + 1u;
                    U32 by = ay + 1u;

                    S64 pitch = (S64)bmp->pitch;
                    for(U32 row = 0; row < h; row += 1)
                    {
                        U8 *src = (U8 *)(bmp->buffer + (S64)row * pitch);
                        Platform_MemCopy(atlas->bitmap + (USize)(by + row) * atlas->width + bx,
                                         src, w);
                    }

                    atlas->shelf_x = ax + aw;
                    if(ah > atlas->shelf_h) atlas->shelf_h = ah;

                    result.x = (U16)bx;
                    result.y = (U16)by;
                    result.w = (U16)w;
                    result.h = (U16)h;
                    result.offset_x = (S16)slot->bitmap_left;
                    result.offset_y = (S16)slot->bitmap_top;

                    Font_AtlasMarkDirty(atlas, ax, ay, ax + aw, ay + ah);
                }
                else if(!atlas->overflow)
                {
                    // Page exhausted: retry after the reset at the next frame.
                    atlas->overflow = true;
                }
            }
            // A glyph larger than the whole page is skipped without forcing
            // a reset every frame (empty entry cached).
        }
    }

    if(atlas->raster_count >= (FONT_RASTER_CAP * 3u) / 4u)
    {
        Platform_MemZero(atlas->rasters, sizeof(Font_RasterEntry) * FONT_RASTER_CAP);
        atlas->raster_count = 0;
        idx = (U32)Font_HashU64(key) & mask;
    }

    Font_RasterEntry *entry = &atlas->rasters[idx];
    *entry = result;
    entry->key = key;
    atlas->raster_count += 1;
    atlas->raster_count_total += 1;
    return entry;
}

//
// Layout iterator (single source of truth for advances/kerning/fallbacks)
//

#define FONT_ITEM_NEWLINE 1u

typedef struct Font_TextItem
{
    U32 codepoint;
    U32 glyph_id;
    U16 face_index;
    U16 flags;
    USize byte_start;
    USize byte_len;
    F32 advance; // target px, includes kerning
    F32 kern;    // target px kerning subset
} Font_TextItem;

typedef struct Font_TextIter
{
    Font *font;
    String8 text;
    USize pos;
    F32 scale;
    F32 target_px; // logical target size (font->size * scale)
    U32 px64;      // device raster size in 26.6 px
    F32 inv_scale; // logical px per device px
    U32 prev_glyph;
    U16 prev_face;
    B8 has_prev;
} Font_TextIter;

function void
Font_TextIterInit(Font_TextIter *it, Font *font, String8 text, F32 scale)
{
    *it = {};
    it->font = font;
    it->text = text;
    it->scale = scale > 0.0f ? scale : 1.0f;

    if(!font || !font->atlas)
    {
        return;
    }

    it->target_px = font->size * it->scale;
    it->inv_scale = 1.0f / font->atlas->ui_scale;
    it->px64 = Font_Px64FromPx(it->target_px * font->atlas->ui_scale);
}

// Produces one item per codepoint (including newline items). Returns false at
// the end of text.
function B8
Font_TextIterNext(Font_TextIter *it, Font_TextItem *out)
{
    *out = {};

    if(!it->font || !it->font->atlas || !it->text.data)
    {
        return false;
    }

    Font_Atlas *atlas = it->font->atlas;

    while(it->pos < it->text.len)
    {
        USize u = it->pos;

        if(it->text.data[u] == '\r')
        {
            it->pos += 1;
            continue;
        }

        if(it->text.data[u] == '\n')
        {
            out->codepoint = '\n';
            out->flags = FONT_ITEM_NEWLINE;
            out->byte_start = u;
            out->byte_len = 1;
            it->pos += 1;
            it->has_prev = false;
            return true;
        }

        USize size = 0;
        Codepoint cp = String8_DecodeAt(it->text, u, &size);
        if(size == 0)
        {
            it->pos = it->text.len;
            break;
        }

        U16 face_index = 0;
        U32 glyph_id = 0;
        Font_ResolveCodepoint(atlas, (U16)it->font->face_index, cp, &face_index, &glyph_id);

        F32 advance = Font_GetAdvance(atlas, face_index, glyph_id, it->px64);
        F32 kern = 0.0f;
        if(it->has_prev && it->prev_face == face_index)
        {
            kern = Font_GetKerning(atlas, face_index, it->px64, it->prev_glyph, glyph_id);
        }

        out->codepoint = cp;
        out->glyph_id = glyph_id;
        out->face_index = face_index;
        out->byte_start = u;
        out->byte_len = size;
        out->kern = kern * it->inv_scale;
        out->advance = (advance + kern) * it->inv_scale;

        it->prev_glyph = glyph_id;
        it->prev_face = face_index;
        it->has_prev = true;
        it->pos = u + size;
        return true;
    }

    return false;
}

//
// Measurement
//

// multi-line, length-bounded (no null terminator needed).
function Vec2F32
TT_FontMeasureText(Font *font, String8 text)
{
    Vec2F32 result = {};
    if(!font || text.len == 0)
    {
        return result;
    }

    Font_TextIter it;
    Font_TextIterInit(&it, font, text, 1.0f);

    Font_TextItem item;
    F32 current_width = 0.0f;
    F32 max_width = 0.0f;
    U32 line_count = 1;

    while(Font_TextIterNext(&it, &item))
    {
        if(item.flags & FONT_ITEM_NEWLINE)
        {
            if(current_width > max_width) max_width = current_width;
            current_width = 0.0f;
            line_count += 1;
            continue;
        }
        current_width += item.advance;
    }

    if(current_width > max_width)
    {
        max_width = current_width;
    }

    result.x = max_width;
    result.y = font->line_height * (F32)line_count;
    return result;
}

// single-line width, legacy null-terminated signature.
function F32
TT_FontGetStringWidth(Font *font, char *string)
{
    if(!font || !string)
    {
        return 0.0f;
    }

    String8 text = String8_FromCString(string);
    Font_TextIter it;
    Font_TextIterInit(&it, font, text, 1.0f);

    Font_TextItem item;
    F32 width = 0.0f;
    while(Font_TextIterNext(&it, &item))
    {
        if(item.flags & FONT_ITEM_NEWLINE)
        {
            break;
        }
        width += item.advance;
    }
    return width;
}

// multi-line max width, legacy null-terminated signature.
function F32
TT_FontGetTextWidth(Font *font, char *string)
{
    if(!font || !string)
    {
        return 0.0f;
    }
    return TT_FontMeasureText(font, String8_FromCString(string)).x;
}
