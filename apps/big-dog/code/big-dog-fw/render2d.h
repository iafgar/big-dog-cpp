#pragma once

// Batched 2D geometry for the UI: solid rectangles, glyph quads and textured
// images go into one vertex list, split into commands when the scissor
// rectangle or the texture changes. Solid geometry uses tex_weight=0 and does
// not sample the bound texture, so borders/rects can be interleaved with images
// freely. Everything is emitted in pixel space (top-left origin) and converted
// to clip space here.

#include "base.h"
#include "font.h"

// An opaque GPU texture. The renderer never touches the backend types; `srv`
// and `sampler` are owned by the app (D3D11) and only passed through.
typedef struct R_Texture
{
    void *srv;
    void *sampler;
    U32 width, height;
} R_Texture;

// Backend boundary: the graphics backend (main.cpp in this repo) implements
// texture creation/destruction; callers stay independent of the backend API.
function void R_TextureRelease(R_Texture *texture);
function B8 R_TextureFromPixels(const void *pixels, U32 width, U32 height, B8 nearest, R_Texture *out, ErrorStatus *err);
function B8 R_TextureFromImageMemory(const void *bytes, USize size, B8 nearest, R_Texture *out, ErrorStatus *err);

struct R_Vertex
{
    F32 x, y, z;
    F32 u, v;
    F32 r, g, b, a;
    F32 tex_weight; // 0 = solid color, 1 = sample the bound texture

    // Rounded shape / soft shadow data. All zero for plain geometry.
    // local_x/local_y are vertex positions relative to the shape rect center;
    // shape_hw/shape_hh are the shape half extents; shape_param is the border
    // width (kind 1) or blur distance (kind 2).
    F32 local_x, local_y;
    F32 shape_hw, shape_hh;
    F32 shape_radius;
    F32 shape_param;
    F32 shape_kind; // 0 = plain, 1 = rounded fill/stroke, 2 = soft shadow
};

struct R_Cmd
{
    U64 first_vertex;
    U64 vertex_count;
    S32 x0, y0, x1, y1; // scissor, in pixels
    R_Texture *texture;
};

#define R_CMDS_INITIAL 64

struct R_DrawList
{
    Arena *arena;
    R_Vertex *v;
    U64 vertex_count;
    U64 vertex_cap;

    R_Cmd *cmds;
    U64 cmd_count;
    U64 cmd_cap;

    F32 width, height;
    S32 clip[4];
    R_Texture *font_texture; // default texture for text
    R_Texture *texture;      // texture of the command being filled
    Rng2F32 white_uv;        // kept for callers that still want a white texel
};

typedef struct R_Metrics
{
    U64 draw_calls;
    U64 vertices;
    U64 commands;
    F32 build_ms;
    F32 layout_ms;
    F32 draw_ms;
    F32 fps;
} R_Metrics;

function void
R_CmdBegin(R_DrawList *dl)
{
    if(dl->cmd_count == dl->cmd_cap)
    {
        U64 new_cap = dl->cmd_cap ? dl->cmd_cap * 2 : R_CMDS_INITIAL;
        R_Cmd *new_cmds = PushArray(dl->arena, R_Cmd, new_cap);
        if(dl->cmd_count)
        {
            Platform_MemCopy(new_cmds, dl->cmds, dl->cmd_count * sizeof(R_Cmd));
        }
        dl->cmds = new_cmds;
        dl->cmd_cap = new_cap;
    }

    R_Cmd *cmd = &dl->cmds[dl->cmd_count++];
    Platform_MemZero(cmd, sizeof(*cmd));
    cmd->first_vertex = dl->vertex_count;
    cmd->x0 = dl->clip[0];
    cmd->y0 = dl->clip[1];
    cmd->x1 = dl->clip[2];
    cmd->y1 = dl->clip[3];
    cmd->texture = dl->texture;
}

function void
R_Begin(R_DrawList *dl, Arena *arena, F32 width, F32 height, R_Texture *font_texture)
{
    Platform_MemZero(dl, sizeof(*dl));
    dl->arena = arena;
    dl->width = width;
    dl->height = height;
    dl->font_texture = font_texture;
    dl->texture = font_texture;
    dl->white_uv = Rng2F32_Make(V2(0.0f, 0.0f), V2(0.0f, 0.0f));
    dl->clip[0] = 0;
    dl->clip[1] = 0;
    dl->clip[2] = (S32)width;
    dl->clip[3] = (S32)height;
    R_CmdBegin(dl);
}

// sets the scissor rectangle used by every vertex pushed from now on. starts a
// new command only when the (integer) rectangle actually changes.
function void
R_SetClip(R_DrawList *dl, Rng2F32 clip)
{
    S32 x0 = (S32)Floor(clip.p0.x);
    S32 y0 = (S32)Floor(clip.p0.y);
    S32 x1 = (S32)Floor(clip.p1.x + 0.999f);
    S32 y1 = (S32)Floor(clip.p1.y + 0.999f);

    x0 = MaxS32(x0, 0);
    y0 = MaxS32(y0, 0);
    x1 = MinS32(x1, (S32)dl->width);
    y1 = MinS32(y1, (S32)dl->height);

    if(x1 < x0) x1 = x0;
    if(y1 < y0) y1 = y0;

    if(dl->cmd_count > 0 &&
       dl->clip[0] == x0 && dl->clip[1] == y0 &&
       dl->clip[2] == x1 && dl->clip[3] == y1)
    {
        return;
    }

    dl->clip[0] = x0;
    dl->clip[1] = y0;
    dl->clip[2] = x1;
    dl->clip[3] = y1;
    R_CmdBegin(dl);
}

// changes the texture used by every textured vertex pushed from now on. Solid
// geometry (tex_weight 0) ignores it. Starts a new command only when the
// texture actually changes, so text and solid rects can be interleaved freely.
function void
R_SetTexture(R_DrawList *dl, R_Texture *texture)
{
    if(dl->texture == texture)
    {
        return;
    }

    dl->texture = texture;
    R_CmdBegin(dl);
}

function R_Vertex *
R_PushVertices(R_DrawList *dl, U64 count)
{
    if(dl->vertex_count + count > dl->vertex_cap)
    {
        U64 new_cap = dl->vertex_cap ? dl->vertex_cap : 4096;
        while(new_cap < dl->vertex_count + count)
        {
            new_cap *= 2;
        }

        R_Vertex *new_v = PushArray(dl->arena, R_Vertex, new_cap);
        if(dl->vertex_count)
        {
            Platform_MemCopy(new_v, dl->v, dl->vertex_count * sizeof(R_Vertex));
        }

        dl->v = new_v;
        dl->vertex_cap = new_cap;
    }

    R_Vertex *result = dl->v + dl->vertex_count;
    dl->vertex_count += count;

    if(dl->cmd_count > 0)
    {
        dl->cmds[dl->cmd_count - 1].vertex_count += count;
    }

    return result;
}

function void
R_PushQuadUV(R_DrawList *dl, Rng2F32 rect, Rng2F32 uv, Vec4F32 color, F32 tex_weight)
{
    if(Rng2F32_IsEmpty(rect))
    {
        return;
    }

    F32 x0 = 2.0f * rect.p0.x / dl->width - 1.0f;
    F32 x1 = 2.0f * rect.p1.x / dl->width - 1.0f;
    F32 y0 = 1.0f - 2.0f * rect.p0.y / dl->height;
    F32 y1 = 1.0f - 2.0f * rect.p1.y / dl->height;

    R_Vertex *v = R_PushVertices(dl, 6);

    v[0] = {x0, y0, 0.0f, uv.p0.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight};
    v[1] = {x1, y0, 0.0f, uv.p1.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight};
    v[2] = {x1, y1, 0.0f, uv.p1.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight};
    v[3] = {x0, y0, 0.0f, uv.p0.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight};
    v[4] = {x1, y1, 0.0f, uv.p1.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight};
    v[5] = {x0, y1, 0.0f, uv.p0.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight};
}

function void
R_PushRect(R_DrawList *dl, Rng2F32 rect, Vec4F32 color)
{
    if(color.a <= 0.0f || Rng2F32_IsEmpty(rect))
    {
        return;
    }

    R_PushQuadUV(dl, rect, dl->white_uv, color, 0.0f);
}

// Internal: quad with SDF shape data. Plain quads use shape_kind = 0; the
// rounded fill/stroke path uses kind 1 and shadows use kind 2.
function void
R_PushShapeQuad(R_DrawList *dl, Rng2F32 rect, Rng2F32 uv, Vec4F32 color, F32 tex_weight,
                Rng2F32 shape_rect, F32 radius, F32 param, F32 shape_kind)
{
    if(Rng2F32_IsEmpty(rect))
    {
        return;
    }

    F32 x0 = 2.0f * rect.p0.x / dl->width - 1.0f;
    F32 x1 = 2.0f * rect.p1.x / dl->width - 1.0f;
    F32 y0 = 1.0f - 2.0f * rect.p0.y / dl->height;
    F32 y1 = 1.0f - 2.0f * rect.p1.y / dl->height;

    F32 cx = (shape_rect.p0.x + shape_rect.p1.x) * 0.5f;
    F32 cy = (shape_rect.p0.y + shape_rect.p1.y) * 0.5f;
    F32 hw = Rng2F32_Width(shape_rect) * 0.5f;
    F32 hh = Rng2F32_Height(shape_rect) * 0.5f;
    F32 lx0 = rect.p0.x - cx;
    F32 lx1 = rect.p1.x - cx;
    F32 ly0 = rect.p0.y - cy;
    F32 ly1 = rect.p1.y - cy;

    R_Vertex *v = R_PushVertices(dl, 6);

    v[0] = {x0, y0, 0.0f, uv.p0.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight,
            lx0, ly0, hw, hh, radius, param, shape_kind};
    v[1] = {x1, y0, 0.0f, uv.p1.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight,
            lx1, ly0, hw, hh, radius, param, shape_kind};
    v[2] = {x1, y1, 0.0f, uv.p1.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight,
            lx1, ly1, hw, hh, radius, param, shape_kind};
    v[3] = {x0, y0, 0.0f, uv.p0.x, uv.p0.y, color.r, color.g, color.b, color.a, tex_weight,
            lx0, ly0, hw, hh, radius, param, shape_kind};
    v[4] = {x1, y1, 0.0f, uv.p1.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight,
            lx1, ly1, hw, hh, radius, param, shape_kind};
    v[5] = {x0, y1, 0.0f, uv.p0.x, uv.p1.y, color.r, color.g, color.b, color.a, tex_weight,
            lx0, ly1, hw, hh, radius, param, shape_kind};
}

// Antialiased rounded rectangle fill.
function void
R_PushRoundRect(R_DrawList *dl, Rng2F32 rect, F32 radius, Vec4F32 color)
{
    if(Rng2F32_IsEmpty(rect) || color.a <= 0.0f)
    {
        return;
    }
    radius = Clamp(0.0f, radius, Min(Rng2F32_Width(rect), Rng2F32_Height(rect)) * 0.5f);
    if(radius <= 0.0f)
    {
        R_PushRect(dl, rect, color);
        return;
    }
    R_PushShapeQuad(dl, rect, dl->white_uv, color, 0.0f, rect, radius, 0.0f, 1.0f);
}

// Antialiased rounded rectangle border drawn inside the rect.
function void
R_PushRoundRectOutline(R_DrawList *dl, Rng2F32 rect, F32 radius, F32 thickness, Vec4F32 color)
{
    if(Rng2F32_IsEmpty(rect) || thickness <= 0.0f || color.a <= 0.0f)
    {
        return;
    }
    radius = Clamp(0.0f, radius, Min(Rng2F32_Width(rect), Rng2F32_Height(rect)) * 0.5f);
    if(radius <= 0.0f)
    {
        Rng2F32 top = Rng2F32_FromXYWH(rect.p0.x, rect.p0.y, Rng2F32_Width(rect), thickness);
        Rng2F32 bottom = Rng2F32_FromXYWH(rect.p0.x, rect.p1.y - thickness,
                                          Rng2F32_Width(rect), thickness);
        Rng2F32 left = Rng2F32_FromXYWH(rect.p0.x, rect.p0.y, thickness, Rng2F32_Height(rect));
        Rng2F32 right = Rng2F32_FromXYWH(rect.p1.x - thickness, rect.p0.y, thickness,
                                         Rng2F32_Height(rect));
        R_PushRect(dl, top, color);
        R_PushRect(dl, bottom, color);
        R_PushRect(dl, left, color);
        R_PushRect(dl, right, color);
        return;
    }
    R_PushShapeQuad(dl, rect, dl->white_uv, color, 0.0f, rect, radius, thickness, 1.0f);
}

// Soft SDF shadow behind a rounded rect. The quad expands by `blur` around the
// offset shape so the falloff is not clipped; the caller still controls the
// scissor clip it is drawn under.
function void
R_PushSoftShadow(R_DrawList *dl, Rng2F32 rect, F32 radius, F32 offset_y, F32 blur, Vec4F32 color)
{
    if(Rng2F32_IsEmpty(rect) || color.a <= 0.0f)
    {
        return;
    }
    blur = Max(0.0f, blur);
    F32 w = Rng2F32_Width(rect);
    F32 h = Rng2F32_Height(rect);
    Rng2F32 shape = Rng2F32_FromXYWH(rect.p0.x, rect.p0.y + offset_y, w, h);
    radius = Clamp(0.0f, radius, Min(w, h) * 0.5f);
    if(blur <= 0.0f)
    {
        R_PushRoundRect(dl, shape, radius, color);
        return;
    }
    Rng2F32 geom = Rng2F32_FromXYWH(shape.p0.x - blur, shape.p0.y - blur,
                                    w + blur * 2.0f, h + blur * 2.0f);
    R_PushShapeQuad(dl, geom, dl->white_uv, color, 0.0f, shape, radius, blur, 2.0f);
}

// Textured quad masked by a rounded rect (for thumbnails/framed images).
function void
R_PushImageRounded(R_DrawList *dl, R_Texture *texture, Rng2F32 rect, Rng2F32 uv, Vec4F32 tint,
                   F32 radius)
{
    if(!texture || tint.a <= 0.0f || Rng2F32_IsEmpty(rect))
    {
        return;
    }
    R_SetTexture(dl, texture);
    radius = Clamp(0.0f, radius, Min(Rng2F32_Width(rect), Rng2F32_Height(rect)) * 0.5f);
    if(radius <= 0.0f)
    {
        R_PushQuadUV(dl, rect, uv, tint, 1.0f);
        return;
    }
    R_PushShapeQuad(dl, rect, uv, tint, 1.0f, rect, radius, 0.0f, 1.0f);
}

// solid quad with a different color per corner. the renderer already
// interpolates vertex colors, so gradients need no texture or shader change.
// colors are top-left, top-right, bottom-left, bottom-right.
function void
R_PushRectGradient(R_DrawList *dl, Rng2F32 rect,
                   Vec4F32 top_left, Vec4F32 top_right,
                   Vec4F32 bottom_left, Vec4F32 bottom_right)
{
    if(Rng2F32_IsEmpty(rect))
    {
        return;
    }

    if(top_left.a <= 0.0f && top_right.a <= 0.0f &&
       bottom_left.a <= 0.0f && bottom_right.a <= 0.0f)
    {
        return;
    }

    F32 x0 = 2.0f * rect.p0.x / dl->width - 1.0f;
    F32 x1 = 2.0f * rect.p1.x / dl->width - 1.0f;
    F32 y0 = 1.0f - 2.0f * rect.p0.y / dl->height;
    F32 y1 = 1.0f - 2.0f * rect.p1.y / dl->height;

    R_Vertex *v = R_PushVertices(dl, 6);
    v[0] = {x0, y0, 0.0f, 0.0f, 0.0f, top_left.r, top_left.g, top_left.b, top_left.a, 0.0f};
    v[1] = {x1, y0, 0.0f, 0.0f, 0.0f, top_right.r, top_right.g, top_right.b, top_right.a, 0.0f};
    v[2] = {x1, y1, 0.0f, 0.0f, 0.0f, bottom_right.r, bottom_right.g, bottom_right.b, bottom_right.a, 0.0f};
    v[3] = {x0, y0, 0.0f, 0.0f, 0.0f, top_left.r, top_left.g, top_left.b, top_left.a, 0.0f};
    v[4] = {x1, y1, 0.0f, 0.0f, 0.0f, bottom_right.r, bottom_right.g, bottom_right.b, bottom_right.a, 0.0f};
    v[5] = {x0, y1, 0.0f, 0.0f, 0.0f, bottom_left.r, bottom_left.g, bottom_left.b, bottom_left.a, 0.0f};
}

// draws a texture with normalized UVs. The caller is responsible for choosing
// the sampler stored in R_Texture (linear for UI, nearest for pixel art).
function void
R_PushImage(R_DrawList *dl, R_Texture *texture, Rng2F32 rect, Rng2F32 uv, Vec4F32 tint)
{
    if(!texture || tint.a <= 0.0f || Rng2F32_IsEmpty(rect))
    {
        return;
    }

    R_SetTexture(dl, texture);
    R_PushQuadUV(dl, rect, uv, tint, 1.0f);
}

typedef struct R_NineSlice
{
    F32 l, t, r, b; // source insets, in texels
} R_NineSlice;

function R_NineSlice
R_NineSliceMake(F32 l, F32 t, F32 r, F32 b)
{
    R_NineSlice result = {l, t, r, b};
    return result;
}

// Nine-slice: corners keep their size, edges stretch along one axis and the
// center stretches along both. `slice` is in source texels (not normalized).
function void
R_PushNineSlice(R_DrawList *dl, R_Texture *texture, Rng2F32 rect, Rng2F32 uv, R_NineSlice slice, Vec4F32 tint)
{
    if(!texture || texture->width == 0 || texture->height == 0 ||
       tint.a <= 0.0f || Rng2F32_IsEmpty(rect))
    {
        return;
    }

    F32 src_w = (uv.p1.x - uv.p0.x) * (F32)texture->width;
    F32 src_h = (uv.p1.y - uv.p0.y) * (F32)texture->height;

    F32 sl = Clamp(0.0f, slice.l, src_w);
    F32 sr = Clamp(0.0f, slice.r, src_w - sl);
    F32 st = Clamp(0.0f, slice.t, src_h);
    F32 sb = Clamp(0.0f, slice.b, src_h - st);

    F32 du0 = sl / (F32)texture->width;
    F32 du1 = sr / (F32)texture->width;
    F32 dv0 = st / (F32)texture->height;
    F32 dv1 = sb / (F32)texture->height;

    F32 u[4] = {uv.p0.x, uv.p0.x + du0, uv.p1.x - du1, uv.p1.x};
    F32 v[4] = {uv.p0.y, uv.p0.y + dv0, uv.p1.y - dv1, uv.p1.y};

    F32 dst_l = Min(sl, Rng2F32_Width(rect) * 0.5f);
    F32 dst_r = Min(sr, Rng2F32_Width(rect) * 0.5f);
    F32 dst_t = Min(st, Rng2F32_Height(rect) * 0.5f);
    F32 dst_b = Min(sb, Rng2F32_Height(rect) * 0.5f);

    F32 x[4] = {rect.p0.x, rect.p0.x + dst_l, rect.p1.x - dst_r, rect.p1.x};
    F32 y[4] = {rect.p0.y, rect.p0.y + dst_t, rect.p1.y - dst_b, rect.p1.y};

    R_SetTexture(dl, texture);

    for(S32 row = 0; row < 3; row += 1)
    {
        for(S32 col = 0; col < 3; col += 1)
        {
            Rng2F32 cell = Rng2F32_Make(V2(x[col], y[row]), V2(x[col + 1], y[row + 1]));
            Rng2F32 cell_uv = Rng2F32_Make(V2(u[col], v[row]), V2(u[col + 1], v[row + 1]));

            if(!Rng2F32_IsEmpty(cell))
            {
                R_PushQuadUV(dl, cell, cell_uv, tint, 1.0f);
            }
        }
    }
}

// solid triangle in pixel space. Used by the game for unit bodies.
function void
R_PushTri(R_DrawList *dl, Vec2F32 a, Vec2F32 b, Vec2F32 c, Vec4F32 color)
{
    if(color.a <= 0.0f)
    {
        return;
    }

    F32 ax = 2.0f * a.x / dl->width - 1.0f;
    F32 ay = 1.0f - 2.0f * a.y / dl->height;
    F32 bx = 2.0f * b.x / dl->width - 1.0f;
    F32 by = 1.0f - 2.0f * b.y / dl->height;
    F32 cx = 2.0f * c.x / dl->width - 1.0f;
    F32 cy = 1.0f - 2.0f * c.y / dl->height;

    R_Vertex *v = R_PushVertices(dl, 3);
    v[0] = {ax, ay, 0.0f, 0.0f, 0.0f, color.r, color.g, color.b, color.a, 0.0f};
    v[1] = {bx, by, 0.0f, 0.0f, 0.0f, color.r, color.g, color.b, color.a, 0.0f};
    v[2] = {cx, cy, 0.0f, 0.0f, 0.0f, color.r, color.g, color.b, color.a, 0.0f};
}

// thick line segment as a quad with square caps (extended by half a thickness
// on both ends so consecutive segments overlap at the joints).
function void
R_PushLine(R_DrawList *dl, Vec2F32 a, Vec2F32 b, F32 thickness, Vec4F32 color)
{
    if(color.a <= 0.0f || thickness <= 0.0f)
    {
        return;
    }

    F32 dx = b.x - a.x;
    F32 dy = b.y - a.y;
    F32 len = sqrtf(dx * dx + dy * dy);
    if(len <= 0.0001f)
    {
        return;
    }

    F32 dir_x = dx / len;
    F32 dir_y = dy / len;
    F32 half = thickness * 0.5f;

    F32 ext_x = dir_x * half;
    F32 ext_y = dir_y * half;
    F32 nrm_x = -dir_y * half;
    F32 nrm_y = dir_x * half;

    Vec2F32 p0 = V2(a.x - ext_x + nrm_x, a.y - ext_y + nrm_y);
    Vec2F32 p1 = V2(a.x - ext_x - nrm_x, a.y - ext_y - nrm_y);
    Vec2F32 p2 = V2(b.x + ext_x - nrm_x, b.y + ext_y - nrm_y);
    Vec2F32 p3 = V2(b.x + ext_x + nrm_x, b.y + ext_y + nrm_y);

    R_PushTri(dl, p0, p1, p2, color);
    R_PushTri(dl, p0, p2, p3, color);
}

function void
R_PushPolyline(R_DrawList *dl, Vec2F32 *points, U32 count, B8 closed, F32 thickness, Vec4F32 color)
{
    if(!points || count < 2 || color.a <= 0.0f)
    {
        return;
    }

    for(U32 i = 0; i + 1 < count; i += 1)
    {
        R_PushLine(dl, points[i], points[i + 1], thickness, color);
    }

    if(closed && count >= 3)
    {
        R_PushLine(dl, points[count - 1], points[0], thickness, color);
    }
}

//
// POLYGON FILL (simple polygons, concave allowed)
//

#define R_POLYGON_MAX_POINTS 256

function F32
R_Cross2(Vec2F32 a, Vec2F32 b, Vec2F32 c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

function B8
R_PointsNear(Vec2F32 a, Vec2F32 b, F32 eps)
{
    F32 dx = a.x - b.x;
    F32 dy = a.y - b.y;
    return dx * dx + dy * dy <= eps * eps;
}

function B8
R_PointInTri(Vec2F32 p, Vec2F32 a, Vec2F32 b, Vec2F32 c)
{
    F32 c1 = R_Cross2(a, b, p);
    F32 c2 = R_Cross2(b, c, p);
    F32 c3 = R_Cross2(c, a, p);
    return c1 >= -0.0001f && c2 >= -0.0001f && c3 >= -0.0001f;
}

// ear clipping. accepts either winding and concave simple polygons; returns
// false if the input is degenerate or no ear can be found (e.g. self-crossing).
function B8
R_PushPolygonFill(R_DrawList *dl, Vec2F32 *points, U32 count, Vec4F32 color)
{
    if(!points || count < 3 || color.a <= 0.0f || count > R_POLYGON_MAX_POINTS)
    {
        return false;
    }

    Vec2F32 pts[R_POLYGON_MAX_POINTS];
    U32 n = 0;

    // drop consecutive duplicates (and a repeated closing point)
    for(U32 i = 0; i < count; i += 1)
    {
        if(n == 0 || !R_PointsNear(points[i], pts[n - 1], 0.0001f))
        {
            pts[n++] = points[i];
        }
    }
    if(n > 1 && R_PointsNear(pts[0], pts[n - 1], 0.0001f))
    {
        n -= 1;
    }
    if(n < 3)
    {
        return false;
    }

    F32 area2 = 0.0f;
    for(U32 i = 0; i < n; i += 1)
    {
        U32 j = (i + 1) % n;
        area2 += pts[i].x * pts[j].y - pts[j].x * pts[i].y;
    }
    if(Abs(area2) < 0.0001f)
    {
        return false;
    }

    S32 idx[R_POLYGON_MAX_POINTS];
    for(U32 i = 0; i < n; i += 1)
    {
        // work in CCW order regardless of the input winding
        idx[i] = area2 > 0.0f ? (S32)i : (S32)(n - 1 - i);
    }

    U32 remaining = n;
    U32 guard = 0;

    while(remaining > 3 && guard < n * n + n)
    {
        guard += 1;
        B8 clipped = false;

        for(U32 k = 0; k < remaining; k += 1)
        {
            U32 k_prev = (k + remaining - 1) % remaining;
            U32 k_next = (k + 1) % remaining;
            Vec2F32 a = pts[idx[k_prev]];
            Vec2F32 b = pts[idx[k]];
            Vec2F32 c = pts[idx[k_next]];

            if(R_Cross2(a, b, c) <= 0.00001f)
            {
                continue;
            }

            B8 contains = false;
            for(U32 m = 0; m < remaining; m += 1)
            {
                if(m == k || m == k_prev || m == k_next) continue;

                Vec2F32 p = pts[idx[m]];
                if(R_PointsNear(p, a, 0.0001f) ||
                   R_PointsNear(p, b, 0.0001f) ||
                   R_PointsNear(p, c, 0.0001f))
                {
                    continue;
                }
                if(R_PointInTri(p, a, b, c))
                {
                    contains = true;
                    break;
                }
            }

            if(contains)
            {
                continue;
            }

            R_PushTri(dl, a, b, c, color);
            for(U32 m = k; m + 1 < remaining; m += 1)
            {
                idx[m] = idx[m + 1];
            }
            remaining -= 1;
            clipped = true;
            break;
        }

        if(!clipped)
        {
            // collinear vertices can block every ear; remove one without
            // emitting a degenerate triangle.
            B8 removed = false;
            for(U32 k = 0; k < remaining; k += 1)
            {
                U32 k_prev = (k + remaining - 1) % remaining;
                U32 k_next = (k + 1) % remaining;
                Vec2F32 a = pts[idx[k_prev]];
                Vec2F32 b = pts[idx[k]];
                Vec2F32 c = pts[idx[k_next]];
                if(Abs(R_Cross2(a, b, c)) <= 0.0001f)
                {
                    for(U32 m = k; m + 1 < remaining; m += 1)
                    {
                        idx[m] = idx[m + 1];
                    }
                    remaining -= 1;
                    removed = true;
                    break;
                }
            }

            if(!removed)
            {
                return false;
            }
        }
    }

    if(remaining == 3)
    {
        Vec2F32 a = pts[idx[0]];
        Vec2F32 b = pts[idx[1]];
        Vec2F32 c = pts[idx[2]];
        if(Abs(R_Cross2(a, b, c)) > 0.00001f)
        {
            R_PushTri(dl, a, b, c, color);
        }
    }

    return true;
}

// draws text[0..max_bytes) and returns the final pen x. '\n' starts a new line.
function F32
R_PushTextRange(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 text, USize max_bytes, Vec4F32 color)
{
    if(!font || text.len == 0 || color.a <= 0.0f || max_bytes == 0)
    {
        return x;
    }

    if(max_bytes > text.len)
    {
        max_bytes = text.len;
    }

    R_SetTexture(dl, dl->font_texture);

    F32 pen_x = x;
    F32 pen_y = baseline_y;
    U32 previous = 0;

    USize i = 0;
    while(i < max_bytes)
    {
        if(text.data[i] == '\n')
        {
            i += 1;
            pen_x = x;
            pen_y += font->line_height;
            previous = 0;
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
            pen_x += TT_FontGetKerning(font, previous, cp);
        }

        F32 draw_x = pen_x;
        F32 draw_y = pen_y;
        stbtt_aligned_quad q = {};

        stbtt_GetPackedQuad(
            &glyph->packed,
            (int)font->atlas_width,
            (int)font->atlas_height,
            0,
            &draw_x,
            &draw_y,
            &q,
            1);

        // advance deterministically (same math as TT_FontMeasureText and
        // R_TextXFromIndex) so carets and selections line up with the glyphs.
        pen_x += glyph->advance;
        previous = cp;

        // empty glyphs (e.g. spaces) still advance the pen, but need no quad.
        if(glyph->packed.x1 == glyph->packed.x0 ||
           glyph->packed.y1 == glyph->packed.y0)
        {
            continue;
        }

        Rng2F32 rect = Rng2F32_Make(V2(q.x0, q.y0), V2(q.x1, q.y1));
        Rng2F32 uv = Rng2F32_Make(V2(q.s0, q.t0), V2(q.s1, q.t1));
        R_PushQuadUV(dl, rect, uv, color, 1.0f);
    }

    return pen_x;
}

// x is the left edge, baseline_y is the text baseline. '\n' starts a new line.
function void
R_PushText(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 text, Vec4F32 color)
{
    R_PushTextRange(dl, font, x, baseline_y, text, text.len, color);
}

// Same as R_PushText but scales the glyph quads around the pen/baseline. Used
// for world text (building labels) that must follow the camera zoom. The atlas
// stays at its native size; only the emitted geometry changes.
function F32
R_PushTextScaled(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 text, F32 scale, Vec4F32 color)
{
    if(!font || text.len == 0 || color.a <= 0.0f || scale <= 0.0f)
    {
        return x;
    }

    R_SetTexture(dl, dl->font_texture);

    F32 pen_x = x;
    F32 pen_y = baseline_y;
    U32 previous = 0;

    USize i = 0;
    while(i < text.len)
    {
        if(text.data[i] == '\n')
        {
            i += 1;
            pen_x = x;
            pen_y += font->line_height * scale;
            previous = 0;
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
            pen_x += TT_FontGetKerning(font, previous, cp) * scale;
        }

        F32 draw_x = pen_x;
        F32 draw_y = pen_y;
        stbtt_aligned_quad q = {};

        // align_to_integer = 0: with a scale the rounding would add jitter.
        stbtt_GetPackedQuad(
            &glyph->packed,
            (int)font->atlas_width,
            (int)font->atlas_height,
            0,
            &draw_x,
            &draw_y,
            &q,
            0);

        F32 qx0 = pen_x + (q.x0 - pen_x) * scale;
        F32 qx1 = pen_x + (q.x1 - pen_x) * scale;
        F32 qy0 = pen_y + (q.y0 - pen_y) * scale;
        F32 qy1 = pen_y + (q.y1 - pen_y) * scale;

        pen_x += glyph->advance * scale;
        previous = cp;

        if(glyph->packed.x1 == glyph->packed.x0 ||
           glyph->packed.y1 == glyph->packed.y0)
        {
            continue;
        }

        Rng2F32 rect = Rng2F32_Make(V2(qx0, qy0), V2(qx1, qy1));
        Rng2F32 uv = Rng2F32_Make(V2(q.s0, q.t0), V2(q.s1, q.t1));
        R_PushQuadUV(dl, rect, uv, color, 1.0f);
    }

    return pen_x;
}

// x position reached after laying out text[0..byte_index). stops at '\n'.
function F32
R_TextXFromIndex(Font *font, F32 x, String8 text, USize byte_index)
{
    F32 pen_x = x;
    U32 previous = 0;

    if(byte_index > text.len) byte_index = text.len;

    USize i = 0;
    while(i < byte_index)
    {
        if(text.data[i] == '\n' || text.data[i] == '\r') break;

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
            pen_x += TT_FontGetKerning(font, previous, cp);
        }

        pen_x += glyph->advance;
        previous = cp;
    }

    return pen_x;
}

// draws one line (no '\n') with "..." when it exceeds max_width. scale is the
// text scale (1 = native glyph size, rounded like R_PushTextRange).
function void
R_PushTextLineClipped(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 line, F32 max_width, F32 scale, Vec4F32 color)
{
    F32 line_width = TT_FontMeasureText(font, line).x * scale;
    if(line_width <= max_width)
    {
        if(scale == 1.0f)
        {
            R_PushTextRange(dl, font, x, baseline_y, line, line.len, color);
        }
        else
        {
            R_PushTextScaled(dl, font, x, baseline_y, line, scale, color);
        }
        return;
    }

    F32 ellipsis_width = TT_FontGetStringWidth(font, "...") * scale;

    if(max_width <= ellipsis_width)
    {
        if(scale == 1.0f)
        {
            R_PushTextRange(dl, font, x, baseline_y, S("..."), 3, color);
        }
        else
        {
            R_PushTextScaled(dl, font, x, baseline_y, S("..."), scale, color);
        }
        return;
    }

    F32 limit = max_width - ellipsis_width;
    F32 pen = 0.0f;
    USize cut = 0;
    U32 previous = 0;

    while(cut < line.len)
    {
        if(line.data[cut] == '\n' || line.data[cut] == '\r')
        {
            break;
        }

        USize size = 0;
        Codepoint cp = String8_DecodeAt(line, cut, &size);
        USize next = cut + size;

        Font_Glyph *glyph = TT_FontGetGlyph(font, cp);
        if(!glyph)
        {
            cp = '?';
            glyph = TT_FontGetGlyph(font, cp);
        }

        if(!glyph)
        {
            cut = next;
            previous = 0;
            continue;
        }

        F32 advance = (glyph->advance + (previous ? TT_FontGetKerning(font, previous, cp) : 0.0f)) * scale;

        if(pen + advance > limit)
        {
            break;
        }

        pen += advance;
        previous = cp;
        cut = next;
    }

    F32 end_x;
    if(scale == 1.0f)
    {
        end_x = R_PushTextRange(dl, font, x, baseline_y, line, cut, color);
        R_PushTextRange(dl, font, end_x, baseline_y, S("..."), 3, color);
    }
    else
    {
        end_x = R_PushTextScaled(dl, font, x, baseline_y, String8_Prefix(line, cut), scale, color);
        R_PushTextScaled(dl, font, end_x, baseline_y, S("..."), scale, color);
    }
}

// same as R_PushText, but cuts each line with "..." when it does not fit in
// max_width and applies an optional scale around the pen/baseline.
function void
R_PushTextClippedScaled(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 text, F32 max_width, F32 scale, Vec4F32 color)
{
    if(!font || text.len == 0 || color.a <= 0.0f || scale <= 0.0f)
    {
        return;
    }

    if(TT_FontMeasureText(font, text).x * scale <= max_width)
    {
        if(scale == 1.0f)
        {
            R_PushTextRange(dl, font, x, baseline_y, text, text.len, color);
        }
        else
        {
            R_PushTextScaled(dl, font, x, baseline_y, text, scale, color);
        }
        return;
    }

    F32 pen_y = baseline_y;
    USize start = 0;
    while(start <= text.len)
    {
        USize end = String8_LineEnd(text, start);

        String8 line = {};
        line.data = text.data + start;
        line.len = end - start;
        R_PushTextLineClipped(dl, font, x, pen_y, line, max_width, scale, color);

        if(end >= text.len)
        {
            break;
        }
        start = end + 1;
        pen_y += font->line_height * scale;
    }
}

function void
R_PushTextClipped(R_DrawList *dl, Font *font, F32 x, F32 baseline_y, String8 text, F32 max_width, Vec4F32 color)
{
    R_PushTextClippedScaled(dl, font, x, baseline_y, text, max_width, 1.0f, color);
}
