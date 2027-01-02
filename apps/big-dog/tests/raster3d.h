#pragma once

// Deterministic CPU software rasterizer mirroring the 3D pipeline semantics:
// R3D_Vertex layout, column-major Mat4F32 (mul(M, v)), NDC depth 0..1,
// D3D winding/backface culling, top-left fill rule, LESS_EQUAL depth test,
// perspective-correct attributes, nearest texture sampling and linear-light
// alpha blending. Intended for tests and offline PNG artifacts; no window,
// GPU, clocks or global state.
//
// Conventions:
// - Raster3D_Target stores linear RGBA F32 pixels and F32 NDC depth (1 = far).
//   Raster3D_SavePng encodes RGB to sRGB and alpha as a linear byte.
// - Vertex colors are linear RGBA (matches R3D_MaterialFlag_LinearColor).
// - Texture pixels are sRGB RGBA8; sampling decodes them to linear.
// - Normals are transformed by the model normal matrix and interpolated
//   perspective-correct. State ambient/light colors are linear RGB; light
//   dir is normalized internally and light_color.a scales intensity.
// - State zero-init is valid: unlit vertex color, no culling, no blending.
// - Front faces are CCW in NDC (R3D geometry convention); the y-down viewport
//   gives them a negative screen-space signed area. cull_back drops positive
//   area triangles (same as FrontCounterClockwise=TRUE + CullMode=BACK).
// - Texture UV origin is top-left (v=0 top), nearest sampling with clamp.
// - No clipping: triangles with w <= 1e-6 or any NDC z outside [0,1] are
//   skipped; feed geometry inside the frustum.
// - Depth test is LESS_EQUAL and writes depth on pass (also when blending).
// - Shared triangle edges use the top-left fill rule so opaque coverage is
//   not doubled; blending at shared edges still depends on geometry order.
// - Raster3D_DrawLinesIndexed mirrors LINELIST with a deterministic 1 px
//   coverage approximation (pixel center within 0.5 px of the segment): depth
//   LESS_EQUAL/write, perspective-correct vertex color, optional blend, and
//   no backface culling. It ignores texture/lighting state (lines are unlit).

#include "../code/big-dog-fw/base.h"
#include "../code/big-dog-fw/math3d.h"
#include "../code/big-dog-fw/render3d.h"
#include "../code/big-dog-fw/deps/stb/stb_image_write.h"

typedef struct Raster3D_Target
{
    U32 width, height;
    F32 *rgba;  // width*height*4 linear RGBA
    F32 *depth; // width*height NDC depth, 1.0 = far
} Raster3D_Target;

typedef struct Raster3D_Texture
{
    const U8 *rgba; // sRGB RGBA8, row-major, top-left origin (v=0 top)
    U32 width, height;
} Raster3D_Texture;

typedef struct Raster3D_State
{
    B8 cull_back;
    B8 lit;
    B8 blend;
    Raster3D_Texture *texture; // null = no texture
    Vec4F32 ambient_color;     // linear rgb
    Vec3F32 light_dir;         // world-space direction toward light
    Vec4F32 light_color;       // linear rgb, a = intensity

    // Material extensions (zero-init off). Colors are linear RGB, like the
    // existing light/ambient state; the GPU path converts sRGB inputs.
    B8 specular;               // add Blinn-Phong highlight when lit
    Vec3F32 specular_color;    // linear rgb
    F32 shininess;             // <= 0 means 32 when specular
    B8 emissive;               // add emissive when lit
    Vec3F32 emissive_color;    // linear rgb
    F32 emissive_intensity;    // <= 0 means 1 when emissive
    B8 normal_debug;           // output view-space encoded normal, no lighting/fog
    Mat4F32 view;              // world -> view (used when has_view)
    B8 has_view;
    Vec3F32 camera_pos;        // world-space eye for specular/fog
    B8 has_camera_pos;
    B8 has_fog;
    U8 fog_mode;               // 1 linear, 2 exp2 (0 = off)
    Vec4F32 fog_color;         // linear rgb, a unused
    F32 fog_start;
    F32 fog_end;
    F32 fog_density;
} Raster3D_State;

typedef struct Raster3D_ScreenVert
{
    F32 sx, sy; // viewport pixels, top-left origin
    F32 z;      // NDC depth 0..1
    F32 inv_w;
    F32 u, v;
    F32 r, g, b, a;
    Vec3F32 normal;
    Vec3F32 world_pos;
} Raster3D_ScreenVert;

function B8
Raster3D_TargetInit(Arena *arena, Raster3D_Target *target, U32 width, U32 height)
{
    B8 valid = arena && target && width > 0 && height > 0;
    if(!valid)
    {
        return false;
    }

    USize pixel_count = (USize)width * (USize)height;
    target->width = width;
    target->height = height;
    target->rgba = PushArrayZero(arena, F32, pixel_count * 4);
    target->depth = PushArray(arena, F32, pixel_count);
    for(USize i = 0; i < pixel_count; i += 1)
    {
        target->depth[i] = 1.0f;
    }
    return true;
}

function void
Raster3D_Clear(Raster3D_Target *target, Vec4F32 color, F32 depth)
{
    B8 valid = target && target->rgba && target->depth && target->width > 0 && target->height > 0;
    if(!valid)
    {
        return;
    }

    USize pixel_count = (USize)target->width * (USize)target->height;
    for(USize i = 0; i < pixel_count; i += 1)
    {
        F32 *p = target->rgba + i * 4;
        p[0] = color.r;
        p[1] = color.g;
        p[2] = color.b;
        p[3] = color.a;
        target->depth[i] = depth;
    }
}

function F32
Raster3D_SrgbToLinear(F32 c)
{
    F32 x = Clamp(0.0f, c, 1.0f);
    B8 low = x <= 0.04045f;
    if(low)
    {
        return x / 12.92f;
    }
    return powf((x + 0.055f) / 1.055f, 2.4f);
}

function U8
Raster3D_LinearToSrgb8(F32 c)
{
    F32 x = Clamp(0.0f, c, 1.0f);
    B8 low = x <= 0.0031308f;
    F32 s = low ? x * 12.92f : 1.055f * powf(x, 1.0f / 2.4f) - 0.055f;
    S32 v = (S32)(s * 255.0f + 0.5f);
    if(v < 0) v = 0;
    if(v > 255) v = 255;
    return (U8)v;
}

function U8
Raster3D_LinearToByte(F32 c)
{
    F32 x = Clamp(0.0f, c, 1.0f);
    S32 v = (S32)(x * 255.0f + 0.5f);
    if(v < 0) v = 0;
    if(v > 255) v = 255;
    return (U8)v;
}

function Vec4F32
Raster3D_SampleTexture(const Raster3D_Texture *texture, F32 u, F32 v)
{
    Vec4F32 result = V4(1.0f, 1.0f, 1.0f, 1.0f);
    B8 valid = texture && texture->rgba && texture->width > 0 && texture->height > 0;
    if(!valid)
    {
        return result;
    }

    F32 cu = Clamp(0.0f, u, 1.0f);
    F32 cv = Clamp(0.0f, v, 1.0f);
    S32 tx = (S32)Floor(cu * (F32)texture->width);
    S32 ty = (S32)Floor(cv * (F32)texture->height);
    S32 max_x = (S32)texture->width - 1;
    S32 max_y = (S32)texture->height - 1;
    if(tx < 0) tx = 0;
    if(ty < 0) ty = 0;
    if(tx > max_x) tx = max_x;
    if(ty > max_y) ty = max_y;

    const U8 *p = texture->rgba + ((USize)ty * (USize)texture->width + (USize)tx) * 4;
    result.r = Raster3D_SrgbToLinear((F32)p[0] / 255.0f);
    result.g = Raster3D_SrgbToLinear((F32)p[1] / 255.0f);
    result.b = Raster3D_SrgbToLinear((F32)p[2] / 255.0f);
    result.a = (F32)p[3] / 255.0f;
    return result;
}

function B8
Raster3D_ProjectVertex(const R3D_Vertex *v, Mat4F32 mvp, Mat4F32 model, Mat3F32 normal_mat,
                       U32 width, U32 height, Raster3D_ScreenVert *out)
{
    F32 cx = mvp.m[0] * v->x + mvp.m[4] * v->y + mvp.m[8] * v->z + mvp.m[12];
    F32 cy = mvp.m[1] * v->x + mvp.m[5] * v->y + mvp.m[9] * v->z + mvp.m[13];
    F32 cz = mvp.m[2] * v->x + mvp.m[6] * v->y + mvp.m[10] * v->z + mvp.m[14];
    F32 cw = mvp.m[3] * v->x + mvp.m[7] * v->y + mvp.m[11] * v->z + mvp.m[15];

    B8 in_front = cw > 0.000001f;
    if(!in_front)
    {
        return false;
    }

    F32 inv_w = 1.0f / cw;
    F32 ndc_x = cx * inv_w;
    F32 ndc_y = cy * inv_w;
    F32 ndc_z = cz * inv_w;
    B8 inside_depth = ndc_z >= 0.0f && ndc_z <= 1.0f;
    if(!inside_depth)
    {
        return false;
    }

    out->sx = (ndc_x * 0.5f + 0.5f) * (F32)width;
    out->sy = (0.5f - ndc_y * 0.5f) * (F32)height;
    out->z = ndc_z;
    out->inv_w = inv_w;
    out->u = v->u;
    out->v = v->v;
    out->r = v->r;
    out->g = v->g;
    out->b = v->b;
    out->a = v->a;

    Vec3F32 n = V3(v->nx, v->ny, v->nz);
    Vec3F32 wn = Mat3F32_TransformDirection(normal_mat, n);
    out->normal = Vec3F32_Normalize(wn);
    out->world_pos = Mat4F32_TransformPoint(model, V3(v->x, v->y, v->z));
    return true;
}

function F32
Raster3D_Edge(F32 ax, F32 ay, F32 bx, F32 by, F32 px, F32 py)
{
    F32 dx = bx - ax;
    F32 dy = by - ay;
    F32 qx = px - ax;
    F32 qy = py - ay;
    return dx * qy - dy * qx;
}

function B8
Raster3D_IsTopLeft(const Raster3D_ScreenVert *a, const Raster3D_ScreenVert *b)
{
    F32 dx = b->sx - a->sx;
    F32 dy = b->sy - a->sy;
    // Canonical triangles have positive screen area (y down, visually CW):
    // top edges go right, left edges go up.
    B8 rises = dy < 0.0f;
    B8 top_horizontal = dy == 0.0f && dx > 0.0f;
    return rises || top_horizontal;
}

function B8
Raster3D_EdgeInside(F32 edge, B8 top_left)
{
    B8 positive = edge > 0.0f;
    B8 on_top_left = edge == 0.0f && top_left;
    return positive || on_top_left;
}

function void
Raster3D_RasterTriangle(Raster3D_Target *target, Raster3D_ScreenVert a, Raster3D_ScreenVert b,
                        Raster3D_ScreenVert c, const Raster3D_State *state, Vec3F32 light_dir)
{
    F32 area = Raster3D_Edge(a.sx, a.sy, b.sx, b.sy, c.sx, c.sy);
    B8 degenerate = area == 0.0f;
    if(degenerate)
    {
        return;
    }

    B8 is_back_face = area > 0.0f;
    if(state->cull_back && is_back_face)
    {
        return;
    }

    if(area < 0.0f)
    {
        Raster3D_ScreenVert tmp = b;
        b = c;
        c = tmp;
        area = -area;
    }

    F32 min_x = Min(a.sx, Min(b.sx, c.sx));
    F32 max_x = Max(a.sx, Max(b.sx, c.sx));
    F32 min_y = Min(a.sy, Min(b.sy, c.sy));
    F32 max_y = Max(a.sy, Max(b.sy, c.sy));

    S32 x0 = (S32)Floor(min_x);
    S32 y0 = (S32)Floor(min_y);
    S32 x1 = (S32)Floor(max_x);
    S32 y1 = (S32)Floor(max_y);
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 > (S32)target->width - 1) x1 = (S32)target->width - 1;
    if(y1 > (S32)target->height - 1) y1 = (S32)target->height - 1;
    B8 empty_bounds = x0 > x1 || y0 > y1;
    if(empty_bounds)
    {
        return;
    }

    B8 tl_bc = Raster3D_IsTopLeft(&b, &c);
    B8 tl_ca = Raster3D_IsTopLeft(&c, &a);
    B8 tl_ab = Raster3D_IsTopLeft(&a, &b);
    F32 inv_area = 1.0f / area;

    for(S32 py = y0; py <= y1; py += 1)
    {
        F32 sample_y = (F32)py + 0.5f;
        for(S32 px = x0; px <= x1; px += 1)
        {
            F32 sample_x = (F32)px + 0.5f;
            F32 e0 = Raster3D_Edge(b.sx, b.sy, c.sx, c.sy, sample_x, sample_y);
            F32 e1 = Raster3D_Edge(c.sx, c.sy, a.sx, a.sy, sample_x, sample_y);
            F32 e2 = Raster3D_Edge(a.sx, a.sy, b.sx, b.sy, sample_x, sample_y);
            B8 inside = Raster3D_EdgeInside(e0, tl_bc) &&
                        Raster3D_EdgeInside(e1, tl_ca) &&
                        Raster3D_EdgeInside(e2, tl_ab);
            if(!inside)
            {
                continue;
            }

            F32 w0 = e0 * inv_area;
            F32 w1 = e1 * inv_area;
            F32 w2 = e2 * inv_area;
            F32 z = w0 * a.z + w1 * b.z + w2 * c.z;

            USize pixel_index = (USize)py * (USize)target->width + (USize)px;
            B8 depth_pass = z <= target->depth[pixel_index];
            if(!depth_pass)
            {
                continue;
            }

            // Perspective-correct attribute weights (screen barycentric / w).
            F32 inv_w = w0 * a.inv_w + w1 * b.inv_w + w2 * c.inv_w;
            F32 inv_w_safe = inv_w > 0.000001f ? inv_w : 0.000001f;
            F32 pc0 = w0 * a.inv_w / inv_w_safe;
            F32 pc1 = w1 * b.inv_w / inv_w_safe;
            F32 pc2 = w2 * c.inv_w / inv_w_safe;

            F32 u = pc0 * a.u + pc1 * b.u + pc2 * c.u;
            F32 v = pc0 * a.v + pc1 * b.v + pc2 * c.v;
            Vec4F32 src = V4(pc0 * a.r + pc1 * b.r + pc2 * c.r,
                             pc0 * a.g + pc1 * b.g + pc2 * c.g,
                             pc0 * a.b + pc1 * b.b + pc2 * c.b,
                             pc0 * a.a + pc1 * b.a + pc2 * c.a);
            Vec3F32 world_pos = V3(pc0 * a.world_pos.x + pc1 * b.world_pos.x + pc2 * c.world_pos.x,
                                   pc0 * a.world_pos.y + pc1 * b.world_pos.y + pc2 * c.world_pos.y,
                                   pc0 * a.world_pos.z + pc1 * b.world_pos.z + pc2 * c.world_pos.z);

            if(state->texture)
            {
                Vec4F32 texel = Raster3D_SampleTexture(state->texture, u, v);
                src.r *= texel.r;
                src.g *= texel.g;
                src.b *= texel.b;
                src.a *= texel.a;
            }

            B8 skip_material = state->normal_debug != 0;
            if(skip_material)
            {
                // Encoded view-space normal in linear target space so PNG
                // output bytes match 0.5 + 0.5*n (sRGB encode round-trips).
                Vec3F32 n = V3(pc0 * a.normal.x + pc1 * b.normal.x + pc2 * c.normal.x,
                               pc0 * a.normal.y + pc1 * b.normal.y + pc2 * c.normal.y,
                               pc0 * a.normal.z + pc1 * b.normal.z + pc2 * c.normal.z);
                n = Vec3F32_Normalize(n);
                if(is_back_face)
                {
                    n = Vec3F32_Scale(n, -1.0f);
                }
                Vec3F32 vn = n;
                if(state->has_view)
                {
                    Mat4F32 vm = state->view;
                    vn = V3(vm.m[0] * n.x + vm.m[4] * n.y + vm.m[8] * n.z,
                            vm.m[1] * n.x + vm.m[5] * n.y + vm.m[9] * n.z,
                            vm.m[2] * n.x + vm.m[6] * n.y + vm.m[10] * n.z);
                }
                F32 dbg_r = Clamp(0.0f, vn.x * 0.5f + 0.5f, 1.0f);
                F32 dbg_g = Clamp(0.0f, vn.y * 0.5f + 0.5f, 1.0f);
                F32 dbg_b = Clamp(0.0f, vn.z * 0.5f + 0.5f, 1.0f);
                src.r = Raster3D_SrgbToLinear(dbg_r);
                src.g = Raster3D_SrgbToLinear(dbg_g);
                src.b = Raster3D_SrgbToLinear(dbg_b);
            }

            Vec3F32 camera = state->has_camera_pos ? state->camera_pos : V3(0.0f, 0.0f, 0.0f);

            if(!skip_material && state->lit)
            {
                Vec3F32 n = V3(pc0 * a.normal.x + pc1 * b.normal.x + pc2 * c.normal.x,
                               pc0 * a.normal.y + pc1 * b.normal.y + pc2 * c.normal.y,
                               pc0 * a.normal.z + pc1 * b.normal.z + pc2 * c.normal.z);
                n = Vec3F32_Normalize(n);
                F32 ndl = Max(0.0f, Vec3F32_Dot(n, light_dir));
                F32 intensity = state->light_color.a;
                F32 accum_r = state->ambient_color.r + state->light_color.r * intensity * ndl;
                F32 accum_g = state->ambient_color.g + state->light_color.g * intensity * ndl;
                F32 accum_b = state->ambient_color.b + state->light_color.b * intensity * ndl;
                src.r *= accum_r;
                src.g *= accum_g;
                src.b *= accum_b;

                if(state->specular)
                {
                    Vec3F32 to_eye = Vec3F32_Sub(camera, world_pos);
                    F32 eye_dist = Vec3F32_Length(to_eye);
                    Vec3F32 view_dir = eye_dist > 0.000001f
                                           ? Vec3F32_Scale(to_eye, 1.0f / eye_dist)
                                           : V3(0.0f, 0.0f, 1.0f);
                    Vec3F32 half_vec = Vec3F32_Add(light_dir, view_dir);
                    F32 half_len = Vec3F32_Length(half_vec);
                    half_vec = half_len > 0.000001f
                                   ? Vec3F32_Scale(half_vec, 1.0f / half_len)
                                   : light_dir;
                    F32 shininess = state->shininess > 0.0f ? state->shininess : 32.0f;
                    F32 ndh = Max(0.0f, Vec3F32_Dot(n, half_vec));
                    F32 spec = powf(ndh, shininess);
                    F32 spec_scale = spec * intensity * ndl;
                    src.r += state->specular_color.x * state->light_color.r * spec_scale;
                    src.g += state->specular_color.y * state->light_color.g * spec_scale;
                    src.b += state->specular_color.z * state->light_color.b * spec_scale;
                }

                if(state->emissive)
                {
                    F32 emissive_intensity = state->emissive_intensity > 0.0f
                                                 ? state->emissive_intensity
                                                 : 1.0f;
                    src.r += state->emissive_color.x * emissive_intensity;
                    src.g += state->emissive_color.y * emissive_intensity;
                    src.b += state->emissive_color.z * emissive_intensity;
                }
            }

            if(!skip_material && state->has_fog)
            {
                F32 fog_dist = Vec3F32_Length(Vec3F32_Sub(camera, world_pos));
                B8 linear_fog = state->fog_mode == 1;
                B8 exp2_fog = state->fog_mode == 2;
                if(linear_fog || exp2_fog)
                {
                    F32 fog_f = linear_fog
                                    ? R3D_FogFactorLinear(fog_dist, state->fog_start, state->fog_end)
                                    : R3D_FogFactorExp2(fog_dist, state->fog_density);
                    F32 inv_f = 1.0f - fog_f;
                    src.r = state->fog_color.r * inv_f + src.r * fog_f;
                    src.g = state->fog_color.g * inv_f + src.g * fog_f;
                    src.b = state->fog_color.b * inv_f + src.b * fog_f;
                }
            }

            F32 sr = Clamp(0.0f, src.r, 1.0f);
            F32 sg = Clamp(0.0f, src.g, 1.0f);
            F32 sb = Clamp(0.0f, src.b, 1.0f);
            F32 sa = Clamp(0.0f, src.a, 1.0f);
            F32 *dst = target->rgba + pixel_index * 4;
            if(state->blend)
            {
                // SRC_ALPHA / INV_SRC_ALPHA for rgb, ONE / INV_SRC_ALPHA for alpha.
                F32 inv_alpha = 1.0f - sa;
                dst[0] = sr * sa + dst[0] * inv_alpha;
                dst[1] = sg * sa + dst[1] * inv_alpha;
                dst[2] = sb * sa + dst[2] * inv_alpha;
                dst[3] = sa + dst[3] * inv_alpha;
            }
            else
            {
                dst[0] = sr;
                dst[1] = sg;
                dst[2] = sb;
                dst[3] = sa;
            }
            target->depth[pixel_index] = z;
        }
    }
}

function void
Raster3D_DrawIndexed(Raster3D_Target *target, const R3D_Vertex *verts, U32 vert_count,
                     const U16 *indices, U32 index_count, Mat4F32 view_proj, Mat4F32 model,
                     Raster3D_State state)
{
    B8 target_valid = target && target->rgba && target->depth && target->width > 0 && target->height > 0;
    B8 arrays_valid = verts && indices && vert_count > 0 && index_count >= 3;
    if(!target_valid || !arrays_valid)
    {
        return;
    }

    Mat4F32 mvp = Mat4F32_Multiply(view_proj, model);
    Mat3F32 normal_mat = Mat3F32_NormalFromMat4(model);
    Vec3F32 light_dir = Vec3F32_Normalize(state.light_dir);

    U32 tri_count = index_count / 3;
    for(U32 t = 0; t < tri_count; t += 1)
    {
        U16 ia = indices[t * 3 + 0];
        U16 ib = indices[t * 3 + 1];
        U16 ic = indices[t * 3 + 2];
        B8 indices_valid = (U32)ia < vert_count && (U32)ib < vert_count && (U32)ic < vert_count;
        if(!indices_valid)
        {
            continue;
        }

        Raster3D_ScreenVert a = {};
        Raster3D_ScreenVert b = {};
        Raster3D_ScreenVert c = {};
        B8 ok_a = Raster3D_ProjectVertex(&verts[ia], mvp, model, normal_mat, target->width, target->height, &a);
        B8 ok_b = Raster3D_ProjectVertex(&verts[ib], mvp, model, normal_mat, target->width, target->height, &b);
        B8 ok_c = Raster3D_ProjectVertex(&verts[ic], mvp, model, normal_mat, target->width, target->height, &c);
        B8 triangle_ok = ok_a && ok_b && ok_c;
        if(!triangle_ok)
        {
            continue;
        }

        Raster3D_RasterTriangle(target, a, b, c, &state, light_dir);
    }
}

// Draws indexed line segments (LINELIST): indices are consumed in pairs and
// both endpoints must project inside the frustum, like triangles. Coverage is
// a deterministic 1-pixel approximation of D3D11 line rasterization: a pixel
// is hit when its center is within 0.5 px of the segment. Lines ignore
// cull_back, interpolate depth linearly in screen space and vertex color
// perspective-correct, use LESS_EQUAL depth test/write and optional alpha
// blending. Texture and lighting state are ignored (lines are unlit, matching
// R3D_MaterialLine).
function void
Raster3D_DrawLinesIndexed(Raster3D_Target *target, const R3D_Vertex *verts, U32 vert_count,
                          const U16 *indices, U32 index_count, Mat4F32 view_proj, Mat4F32 model,
                          Raster3D_State state)
{
    B8 target_valid = target && target->rgba && target->depth && target->width > 0 && target->height > 0;
    B8 arrays_valid = verts && indices && vert_count > 0 && index_count >= 2;
    if(!target_valid || !arrays_valid)
    {
        return;
    }

    Mat4F32 mvp = Mat4F32_Multiply(view_proj, model);
    Mat3F32 normal_mat = Mat3F32_NormalFromMat4(model);
    U32 line_count = index_count / 2u;
    for(U32 line = 0; line < line_count; line += 1)
    {
        U16 ia = indices[line * 2u + 0u];
        U16 ib = indices[line * 2u + 1u];
        B8 indices_valid = (U32)ia < vert_count && (U32)ib < vert_count;
        if(!indices_valid)
        {
            continue;
        }

        Raster3D_ScreenVert a = {};
        Raster3D_ScreenVert b = {};
        B8 ok_a = Raster3D_ProjectVertex(&verts[ia], mvp, model, normal_mat, target->width, target->height, &a);
        B8 ok_b = Raster3D_ProjectVertex(&verts[ib], mvp, model, normal_mat, target->width, target->height, &b);
        B8 segment_ok = ok_a && ok_b;
        if(!segment_ok)
        {
            continue;
        }

        F32 dx = b.sx - a.sx;
        F32 dy = b.sy - a.sy;
        F32 seg_len_sq = dx * dx + dy * dy;
        F32 min_x = Min(a.sx, b.sx);
        F32 max_x = Max(a.sx, b.sx);
        F32 min_y = Min(a.sy, b.sy);
        F32 max_y = Max(a.sy, b.sy);

        S32 x0 = (S32)Floor(min_x) - 1;
        S32 y0 = (S32)Floor(min_y) - 1;
        S32 x1 = (S32)Floor(max_x) + 1;
        S32 y1 = (S32)Floor(max_y) + 1;
        if(x0 < 0) x0 = 0;
        if(y0 < 0) y0 = 0;
        if(x1 > (S32)target->width - 1) x1 = (S32)target->width - 1;
        if(y1 > (S32)target->height - 1) y1 = (S32)target->height - 1;
        B8 empty_bounds = x0 > x1 || y0 > y1;
        if(empty_bounds)
        {
            continue;
        }

        for(S32 py = y0; py <= y1; py += 1)
        {
            F32 sample_y = (F32)py + 0.5f;
            for(S32 px = x0; px <= x1; px += 1)
            {
                F32 sample_x = (F32)px + 0.5f;
                F32 qx = sample_x - a.sx;
                F32 qy = sample_y - a.sy;
                F32 t = 0.0f;
                if(seg_len_sq > 0.0000001f)
                {
                    t = (qx * dx + qy * dy) / seg_len_sq;
                    t = Clamp(0.0f, t, 1.0f);
                }
                F32 closest_x = a.sx + dx * t;
                F32 closest_y = a.sy + dy * t;
                F32 ex = sample_x - closest_x;
                F32 ey = sample_y - closest_y;
                F32 dist_sq = ex * ex + ey * ey;
                B8 covered = dist_sq <= 0.25f;
                if(!covered)
                {
                    continue;
                }

                F32 z = a.z + (b.z - a.z) * t;
                USize pixel_index = (USize)py * (USize)target->width + (USize)px;
                B8 depth_pass = z <= target->depth[pixel_index];
                if(!depth_pass)
                {
                    continue;
                }

                F32 inv_w = a.inv_w + (b.inv_w - a.inv_w) * t;
                F32 inv_w_safe = inv_w > 0.000001f ? inv_w : 0.000001f;
                F32 pc_a = (1.0f - t) * a.inv_w / inv_w_safe;
                F32 pc_b = t * b.inv_w / inv_w_safe;
                F32 src_r = pc_a * a.r + pc_b * b.r;
                F32 src_g = pc_a * a.g + pc_b * b.g;
                F32 src_b = pc_a * a.b + pc_b * b.b;
                F32 src_a = pc_a * a.a + pc_b * b.a;

                if(state.has_fog)
                {
                    Vec3F32 world_pos = V3(pc_a * a.world_pos.x + pc_b * b.world_pos.x,
                                           pc_a * a.world_pos.y + pc_b * b.world_pos.y,
                                           pc_a * a.world_pos.z + pc_b * b.world_pos.z);
                    Vec3F32 camera = state.has_camera_pos
                                         ? state.camera_pos
                                         : V3(0.0f, 0.0f, 0.0f);
                    F32 fog_dist = Vec3F32_Length(Vec3F32_Sub(camera, world_pos));
                    B8 linear_fog = state.fog_mode == 1;
                    B8 exp2_fog = state.fog_mode == 2;
                    if(linear_fog || exp2_fog)
                    {
                        F32 fog_f = linear_fog
                                        ? R3D_FogFactorLinear(fog_dist, state.fog_start, state.fog_end)
                                        : R3D_FogFactorExp2(fog_dist, state.fog_density);
                        F32 inv_f = 1.0f - fog_f;
                        src_r = state.fog_color.r * inv_f + src_r * fog_f;
                        src_g = state.fog_color.g * inv_f + src_g * fog_f;
                        src_b = state.fog_color.b * inv_f + src_b * fog_f;
                    }
                }

                F32 sr = Clamp(0.0f, src_r, 1.0f);
                F32 sg = Clamp(0.0f, src_g, 1.0f);
                F32 sb = Clamp(0.0f, src_b, 1.0f);
                F32 sa = Clamp(0.0f, src_a, 1.0f);
                F32 *dst = target->rgba + pixel_index * 4u;
                if(state.blend)
                {
                    F32 inv_alpha = 1.0f - sa;
                    dst[0] = sr * sa + dst[0] * inv_alpha;
                    dst[1] = sg * sa + dst[1] * inv_alpha;
                    dst[2] = sb * sa + dst[2] * inv_alpha;
                    dst[3] = sa + dst[3] * inv_alpha;
                }
                else
                {
                    dst[0] = sr;
                    dst[1] = sg;
                    dst[2] = sb;
                    dst[3] = sa;
                }
                target->depth[pixel_index] = z;
            }
        }
    }
}

function B8
Raster3D_SavePng(const char *path, const Raster3D_Target *target)
{
    B8 valid = path && target && target->rgba && target->width > 0 && target->height > 0;
    if(!valid)
    {
        return false;
    }

    USize pixel_count = (USize)target->width * (USize)target->height;
    U8 *rgba8 = (U8 *)malloc(pixel_count * 4);
    B8 allocated = rgba8 != null;
    if(!allocated)
    {
        return false;
    }

    for(USize i = 0; i < pixel_count; i += 1)
    {
        const F32 *p = target->rgba + i * 4;
        rgba8[i * 4 + 0] = Raster3D_LinearToSrgb8(p[0]);
        rgba8[i * 4 + 1] = Raster3D_LinearToSrgb8(p[1]);
        rgba8[i * 4 + 2] = Raster3D_LinearToSrgb8(p[2]);
        rgba8[i * 4 + 3] = Raster3D_LinearToByte(p[3]);
    }

    int ok = stbi_write_png(path, (int)target->width, (int)target->height, 4, rgba8,
                            (int)(target->width * 4u));
    free(rgba8);
    return ok != 0;
}
