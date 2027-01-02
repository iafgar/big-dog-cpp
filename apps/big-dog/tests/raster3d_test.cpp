// Deterministic CPU 3D rasterizer tests: solid fill, depth ordering/LEQUAL,
// backface culling winding, nearest texture UV orientation, perspective-correct
// interpolation, linear alpha blending and directional Lambert lighting.
// Also renders a deterministic visual scene to BUILD.out\Raster3D_test.png.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/math3d.h"
#include "../code/big-dog-fw/render3d.h"

#include "raster3d.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../code/big-dog-fw/deps/stb/stb_image_write.h"

#include <stdio.h>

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

function B8
Near(F32 a, F32 b, F32 eps)
{
    return Abs(a - b) <= eps;
}

function B8
NearColor(Vec4F32 a, Vec4F32 b, F32 eps)
{
    return Near(a.r, b.r, eps) && Near(a.g, b.g, eps) &&
           Near(a.b, b.b, eps) && Near(a.a, b.a, eps);
}

function Vec4F32
TargetPixel(const Raster3D_Target *target, U32 x, U32 y)
{
    const F32 *p = target->rgba + ((USize)y * (USize)target->width + (USize)x) * 4;
    return V4(p[0], p[1], p[2], p[3]);
}

function F32
TargetDepth(const Raster3D_Target *target, U32 x, U32 y)
{
    return target->depth[(USize)y * (USize)target->width + (USize)x];
}

function R3D_Vertex
MakeVertex(F32 x, F32 y, F32 z, F32 u, F32 v, Vec4F32 color)
{
    R3D_Vertex vert = {};
    vert.x = x;
    vert.y = y;
    vert.z = z;
    vert.nx = 0.0f;
    vert.ny = 0.0f;
    vert.nz = 1.0f;
    vert.u = u;
    vert.v = v;
    vert.r = color.r;
    vert.g = color.g;
    vert.b = color.b;
    vert.a = color.a;
    return vert;
}

function R3D_Vertex
MakeScreenVertex(const Raster3D_Target *target, F32 px, F32 py, F32 z, Vec4F32 color)
{
    F32 ndc_x = (px / (F32)target->width) * 2.0f - 1.0f;
    F32 ndc_y = 1.0f - (py / (F32)target->height) * 2.0f;
    return MakeVertex(ndc_x, ndc_y, z, 0.0f, 0.0f, color);
}

function void
SetVertexNormal(R3D_Vertex *vert, Vec3F32 n)
{
    vert->nx = n.x;
    vert->ny = n.y;
    vert->nz = n.z;
}

function void
MakeFullscreenQuad(R3D_Vertex verts[4], U16 indices[6], F32 z, Vec4F32 color)
{
    // CCW in NDC (front face for the R3D pipeline convention).
    verts[0] = MakeVertex(-1.0f, -1.0f, z, 0.0f, 1.0f, color);
    verts[1] = MakeVertex( 1.0f, -1.0f, z, 1.0f, 1.0f, color);
    verts[2] = MakeVertex( 1.0f,  1.0f, z, 1.0f, 0.0f, color);
    verts[3] = MakeVertex(-1.0f,  1.0f, z, 0.0f, 0.0f, color);
    indices[0] = 0; indices[1] = 1; indices[2] = 2;
    indices[3] = 0; indices[4] = 2; indices[5] = 3;
}

function void
TestSolidFill(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 color = V4(0.25f, 0.5f, 0.75f, 1.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);

    R3D_Vertex verts[4] = {};
    U16 indices[6] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, color);
    Raster3D_State state = {};
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);

    // Full-screen quad covers every pixel center, including corners.
    Check(NearColor(TargetPixel(&target, 32, 32), color, 0.0001f));
    Check(NearColor(TargetPixel(&target, 0, 0), color, 0.0001f));
    Check(NearColor(TargetPixel(&target, 63, 0), color, 0.0001f));
    Check(NearColor(TargetPixel(&target, 0, 63), color, 0.0001f));
    Check(NearColor(TargetPixel(&target, 63, 63), color, 0.0001f));
    Check(Near(TargetDepth(&target, 32, 32), 0.5f, 0.0001f));

    ArenaTemp_End(&temp);
}

function void
TestDepth(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 red = V4(1.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 green = V4(0.0f, 1.0f, 0.0f, 1.0f);
    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    Raster3D_State state = {};

    R3D_Vertex near_verts[4] = {};
    R3D_Vertex far_verts[4] = {};
    R3D_Vertex tie_verts[4] = {};
    U16 indices[6] = {};

    // Near wins regardless of draw order.
    MakeFullscreenQuad(near_verts, indices, 0.25f, red);
    MakeFullscreenQuad(far_verts, indices, 0.75f, green);

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, far_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Raster3D_DrawIndexed(&target, near_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), red, 0.0001f));
    Check(Near(TargetDepth(&target, 32, 32), 0.25f, 0.0001f));

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, near_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Raster3D_DrawIndexed(&target, far_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), red, 0.0001f));
    Check(Near(TargetDepth(&target, 32, 32), 0.25f, 0.0001f));

    // Equal depth passes (LESS_EQUAL): later draw replaces color and depth.
    R3D_Vertex tie_red[4] = {};
    MakeFullscreenQuad(tie_red, indices, 0.5f, red);
    MakeFullscreenQuad(tie_verts, indices, 0.5f, green);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, tie_red, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Raster3D_DrawIndexed(&target, tie_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), green, 0.0001f));
    Check(Near(TargetDepth(&target, 32, 32), 0.5f, 0.0001f));

    // Farther draw fails against a nearer depth.
    MakeFullscreenQuad(tie_verts, indices, 0.6f, blue);
    Raster3D_DrawIndexed(&target, tie_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), green, 0.0001f));
    Check(Near(TargetDepth(&target, 32, 32), 0.5f, 0.0001f));

    ArenaTemp_End(&temp);
}

function void
TestBackfaceCull(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    Vec4F32 black = V4(0.0f, 0.0f, 0.0f, 1.0f);
    R3D_Vertex verts[3] = {};
    // CCW in NDC: front face for our pipeline.
    verts[0] = MakeVertex(-0.75f, -0.75f, 0.5f, 0.0f, 1.0f, white);
    verts[1] = MakeVertex( 0.75f, -0.75f, 0.5f, 1.0f, 1.0f, white);
    verts[2] = MakeVertex( 0.0f,   0.75f, 0.5f, 0.5f, 0.0f, white);
    U16 front_indices[3] = {0, 1, 2};
    U16 back_indices[3] = {0, 2, 1};

    Raster3D_State cull_state = {};
    cull_state.cull_back = true;

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 3, front_indices, 3,
                         Mat4F32_Identity(), Mat4F32_Identity(), cull_state);
    Check(NearColor(TargetPixel(&target, 32, 40), white, 0.0001f));

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 3, back_indices, 3,
                         Mat4F32_Identity(), Mat4F32_Identity(), cull_state);
    Check(NearColor(TargetPixel(&target, 32, 40), black, 0.0001f));

    Raster3D_State no_cull_state = {};
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 3, back_indices, 3,
                         Mat4F32_Identity(), Mat4F32_Identity(), no_cull_state);
    Check(NearColor(TargetPixel(&target, 32, 40), white, 0.0001f));

    ArenaTemp_End(&temp);
}

function void
TestTextureUV(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    // 2x2 RGBA8 sRGB: red green / blue white.
    U8 texels[2 * 2 * 4] =
    {
        255, 0, 0, 255,     0, 255, 0, 255,
        0, 0, 255, 255,     255, 255, 255, 255,
    };
    Raster3D_Texture texture = {};
    texture.rgba = texels;
    texture.width = 2;
    texture.height = 2;

    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    Vec4F32 black = V4(0.0f, 0.0f, 0.0f, 1.0f);
    R3D_Vertex verts[4] = {};
    // Screen top-left maps to uv (0,0), bottom-right to (1,1).
    verts[0] = MakeVertex(-0.75f, -0.75f, 0.5f, 0.0f, 1.0f, white); // bottom-left
    verts[1] = MakeVertex( 0.75f, -0.75f, 0.5f, 1.0f, 1.0f, white); // bottom-right
    verts[2] = MakeVertex( 0.75f,  0.75f, 0.5f, 1.0f, 0.0f, white); // top-right
    verts[3] = MakeVertex(-0.75f,  0.75f, 0.5f, 0.0f, 0.0f, white); // top-left
    U16 indices[6] = {0, 1, 2, 0, 2, 3};

    Raster3D_State state = {};
    state.texture = &texture;
    state.cull_back = true;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);

    Vec4F32 red = V4(1.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 green = V4(0.0f, 1.0f, 0.0f, 1.0f);
    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    // Probes sit in the interior of each projected texel quadrant (8..56 px).
    Check(NearColor(TargetPixel(&target, 20, 20), red, 0.0001f));   // top-left
    Check(NearColor(TargetPixel(&target, 44, 20), green, 0.0001f)); // top-right
    Check(NearColor(TargetPixel(&target, 20, 44), blue, 0.0001f));  // bottom-left
    Check(NearColor(TargetPixel(&target, 44, 44), white, 0.0001f)); // bottom-right
    Check(NearColor(TargetPixel(&target, 2, 2), black, 0.0001f));   // outside quad

    ArenaTemp_End(&temp);
}

function void
TestPerspective(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 100, 100));

    // Floor plane y=-1 from z=-1 (near) to z=-4 (far); red varies 0 -> 1
    // along depth. At pixel (50,70) perspective-correct red is ~0.48 while
    // screen-linear interpolation would give ~0.79.
    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(90.0f), 1.0f, 1.0f, 10.0f);
    R3D_Vertex verts[4] = {};
    verts[0] = MakeVertex(-1.0f, -1.0f, -1.0f, 0.0f, 0.0f, V4(0.0f, 0.0f, 0.0f, 1.0f));
    verts[1] = MakeVertex( 1.0f, -1.0f, -1.0f, 0.0f, 1.0f, V4(0.0f, 0.0f, 0.0f, 1.0f));
    verts[2] = MakeVertex( 1.0f, -1.0f, -4.0f, 1.0f, 1.0f, V4(1.0f, 0.0f, 0.0f, 1.0f));
    verts[3] = MakeVertex(-1.0f, -1.0f, -4.0f, 1.0f, 0.0f, V4(1.0f, 0.0f, 0.0f, 1.0f));
    U16 indices[6] = {0, 1, 2, 0, 2, 3};

    Raster3D_State state = {};
    state.cull_back = true;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6, proj, Mat4F32_Identity(), state);

    Vec4F32 p = TargetPixel(&target, 50, 70);
    F32 expected_r = 0.479675f;
    F32 screen_linear_r = 0.786667f;
    Check(Near(p.r, expected_r, 0.01f));
    Check(Abs(p.r - screen_linear_r) > 0.1f);
    Check(Near(p.a, 1.0f, 0.0001f));
    F32 depth = TargetDepth(&target, 50, 70);
    Check(Near(depth, 0.655556f, 0.01f));

    ArenaTemp_End(&temp);
}

function void
TestAlphaBlend(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    Vec4F32 red_half = V4(1.0f, 0.0f, 0.0f, 0.5f);
    R3D_Vertex verts[4] = {};
    U16 indices[6] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, red_half);

    Raster3D_State blend_state = {};
    blend_state.blend = true;
    Raster3D_Clear(&target, blue, 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), blend_state);
    F32 eps = 1.0f / 255.0f;
    // Linear 50% red over blue: rgb (0.5, 0, 0.5), alpha 1 (ONE/INV_SRC_ALPHA).
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.5f, 0.0f, 0.5f, 1.0f), eps));

    // Without blend the vertex color is written directly.
    Raster3D_State opaque_state = {};
    Raster3D_Clear(&target, blue, 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), opaque_state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(1.0f, 0.0f, 0.0f, 0.5f), 0.0001f));

    ArenaTemp_End(&temp);
}

function void
TestLighting(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    R3D_Vertex verts[4] = {};
    U16 indices[6] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, white);
    for(U32 i = 0; i < 4; i += 1)
    {
        SetVertexNormal(&verts[i], V3(0.0f, 1.0f, 0.0f));
    }

    Raster3D_State state = {};
    state.lit = true;
    state.ambient_color = V4(0.2f, 0.2f, 0.2f, 1.0f);
    state.light_dir = V3(0.0f, 2.0f, 0.0f); // normalized internally
    state.light_color = V4(0.5f, 0.5f, 0.5f, 1.0f);

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    // ambient 0.2 + 0.5 * saturate(dot(+Y, +Y)) = 0.7.
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.7f, 0.7f, 0.7f, 1.0f), 0.001f));

    // Normal perpendicular to the light leaves only ambient.
    for(U32 i = 0; i < 4; i += 1)
    {
        SetVertexNormal(&verts[i], V3(1.0f, 0.0f, 0.0f));
    }
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.2f, 0.2f, 0.2f, 1.0f), 0.001f));

    ArenaTemp_End(&temp);
}

function void
TestSpecular(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    U16 indices[6] = {};
    R3D_Vertex verts[4] = {};
    // Black albedo: the additive highlight must not be multiplied by albedo.
    Vec4F32 black = V4(0.0f, 0.0f, 0.0f, 1.0f);
    MakeFullscreenQuad(verts, indices, 0.5f, black);
    for(U32 i = 0; i < 4; i += 1)
    {
        SetVertexNormal(&verts[i], V3(0.0f, 0.0f, 1.0f));
    }

    Raster3D_State state = {};
    state.lit = true;
    state.ambient_color = V4(0.0f, 0.0f, 0.0f, 1.0f);
    state.light_dir = V3(0.0f, 0.0f, 1.0f);
    state.light_color = V4(0.5f, 0.5f, 0.5f, 1.0f);
    state.has_camera_pos = true;
    state.camera_pos = V3(0.0f, 0.0f, 5.0f);
    state.specular = true;
    state.specular_color = V3(1.0f, 1.0f, 1.0f);
    state.shininess = 8.0f;

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    // Light and view are aligned with the normal: highlight ~ light_color * spec_color.
    Vec4F32 highlight = TargetPixel(&target, 32, 32);
    Check(Near(highlight.r, 0.5f, 0.002f));
    Check(Near(highlight.g, 0.5f, 0.002f));
    Check(Near(highlight.b, 0.5f, 0.002f));
    Check(Near(highlight.a, 1.0f, 0.0001f));

    // Without the specular flag the black albedo stays black.
    Raster3D_State no_spec_state = state;
    no_spec_state.specular = false;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), no_spec_state);
    Check(NearColor(TargetPixel(&target, 32, 32), black, 0.0001f));

    // Light perpendicular to the normal: ndl = 0, no highlight.
    Raster3D_State side_light = state;
    side_light.light_dir = V3(1.0f, 0.0f, 0.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), side_light);
    Check(NearColor(TargetPixel(&target, 32, 32), black, 0.0001f));

    // Highlight scales with light color and specular color.
    Raster3D_State light_scale = state;
    light_scale.light_color = V4(0.25f, 0.25f, 0.25f, 1.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), light_scale);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.25f, 0.25f, 0.25f, 1.0f), 0.002f));

    Raster3D_State spec_color = state;
    spec_color.specular_color = V3(1.0f, 0.0f, 0.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), spec_color);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.5f, 0.0f, 0.0f, 1.0f), 0.002f));

    // Off-axis camera reduces the aligned highlight.
    Raster3D_State off_axis = state;
    off_axis.camera_pos = V3(4.0f, 0.0f, 5.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), off_axis);
    Vec4F32 off_axis_pixel = TargetPixel(&target, 32, 32);
    Check(off_axis_pixel.r > 0.0f && off_axis_pixel.r < highlight.r);

    ArenaTemp_End(&temp);
}

function void
TestEmissive(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    U16 indices[6] = {};
    R3D_Vertex verts[4] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, V4(0.0f, 0.0f, 0.0f, 0.5f));

    Raster3D_State state = {};
    state.lit = true;
    state.ambient_color = V4(0.0f, 0.0f, 0.0f, 1.0f);
    state.light_dir = V3(0.0f, 1.0f, 0.0f);
    state.light_color = V4(0.0f, 0.0f, 0.0f, 0.0f); // zero light
    state.emissive = true;
    state.emissive_color = V3(0.1f, 0.2f, 0.25f);
    state.emissive_intensity = 2.0f;

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.2f, 0.4f, 0.5f, 0.5f), 0.0005f));

    // Non-positive intensity defaults to 1.
    Raster3D_State default_intensity = state;
    default_intensity.emissive_color = V3(0.1f, 0.2f, 0.3f);
    default_intensity.emissive_intensity = 0.0f;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), default_intensity);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.1f, 0.2f, 0.3f, 0.5f), 0.0005f));

    // Unlit state skips emissive (matches R3D MaterialFlag_Unlit behavior).
    Raster3D_State unlit_state = state;
    unlit_state.lit = false;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), unlit_state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.0f, 0.0f, 0.0f, 0.5f), 0.0005f));

    ArenaTemp_End(&temp);
}

function void
TestNormalDebug(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    U16 indices[6] = {};
    R3D_Vertex verts[4] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, V4(0.0f, 0.0f, 0.0f, 0.5f));
    for(U32 i = 0; i < 4; i += 1)
    {
        SetVertexNormal(&verts[i], V3(0.0f, 0.0f, 1.0f));
    }

    Raster3D_State state = {};
    state.normal_debug = true;

    // +Z normal -> encoded (0.5, 0.5, 1.0): PNG bytes (128, 128, 255).
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Vec4F32 pz = TargetPixel(&target, 32, 32);
    Check(Near(pz.r, Raster3D_SrgbToLinear(0.5f), 0.0001f));
    Check(Near(pz.g, Raster3D_SrgbToLinear(0.5f), 0.0001f));
    Check(Near(pz.b, 1.0f, 0.0001f));
    Check(Near(pz.a, 0.5f, 0.0001f));
    Check(Raster3D_LinearToSrgb8(pz.r) == 128);
    Check(Raster3D_LinearToSrgb8(pz.g) == 128);
    Check(Raster3D_LinearToSrgb8(pz.b) == 255);

    // +X normal -> encoded (1.0, 0.5, 0.5): PNG bytes (255, 128, 128).
    R3D_Vertex x_verts[4] = {};
    MakeFullscreenQuad(x_verts, indices, 0.5f, V4(0.0f, 0.0f, 0.0f, 1.0f));
    for(U32 i = 0; i < 4; i += 1)
    {
        SetVertexNormal(&x_verts[i], V3(1.0f, 0.0f, 0.0f));
    }
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, x_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Vec4F32 px = TargetPixel(&target, 32, 32);
    Check(Raster3D_LinearToSrgb8(px.r) == 255);
    Check(Raster3D_LinearToSrgb8(px.g) == 128);
    Check(Raster3D_LinearToSrgb8(px.b) == 128);

    // View transform maps world +X to view +Z when looking from +X.
    Raster3D_State view_state = state;
    view_state.has_view = true;
    view_state.view = Mat4F32_LookAt(V3(5.0f, 0.0f, 0.0f), V3(0.0f, 0.0f, 0.0f), V3(0.0f, 1.0f, 0.0f));
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, x_verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), view_state);
    Vec4F32 pv = TargetPixel(&target, 32, 32);
    Check(Raster3D_LinearToSrgb8(pv.r) == 128);
    Check(Raster3D_LinearToSrgb8(pv.g) == 128);
    Check(Raster3D_LinearToSrgb8(pv.b) == 255);

    // Normal debug skips lighting/emissive/fog.
    Raster3D_State noisy_state = state;
    noisy_state.lit = true;
    noisy_state.ambient_color = V4(0.3f, 0.3f, 0.3f, 1.0f);
    noisy_state.light_color = V4(1.0f, 1.0f, 1.0f, 1.0f);
    noisy_state.emissive = true;
    noisy_state.emissive_color = V3(1.0f, 0.0f, 0.0f);
    noisy_state.emissive_intensity = 1.0f;
    noisy_state.has_fog = true;
    noisy_state.fog_mode = 1;
    noisy_state.fog_color = V4(0.0f, 1.0f, 0.0f, 1.0f);
    noisy_state.fog_start = 0.0f;
    noisy_state.fog_end = 0.1f;
    noisy_state.has_camera_pos = true;
    noisy_state.camera_pos = V3(0.0f, 0.0f, 0.0f);
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), noisy_state);
    Check(NearColor(TargetPixel(&target, 32, 32), pz, 0.0001f));

    ArenaTemp_End(&temp);
}

function void
TestFog(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    U16 indices[6] = {};
    R3D_Vertex verts[4] = {};
    MakeFullscreenQuad(verts, indices, 0.5f, V4(1.0f, 1.0f, 1.0f, 0.4f));

    Raster3D_State state = {};
    state.has_camera_pos = true;
    state.camera_pos = V3(0.0f, 0.0f, 0.0f);
    state.has_fog = true;
    state.fog_mode = 1;
    state.fog_color = V4(0.0f, 0.0f, 1.0f, 1.0f);
    state.fog_start = 0.25f;
    state.fog_end = 0.75f;

    // Pixel (32,32) center world pos under identity transforms.
    F32 ndc_x = ((F32)32 + 0.5f) / 64.0f * 2.0f - 1.0f;
    F32 ndc_y = 1.0f - ((F32)32 + 0.5f) / 64.0f * 2.0f;
    F32 dist = sqrtf(ndc_x * ndc_x + ndc_y * ndc_y + 0.5f * 0.5f);
    F32 expected_f = R3D_FogFactorLinear(dist, 0.25f, 0.75f);
    Vec4F32 expected = V4(expected_f, expected_f, 1.0f, 0.4f);

    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), state);
    Vec4F32 linear_pixel = TargetPixel(&target, 32, 32);
    Check(NearColor(linear_pixel, expected, 0.002f));
    Check(Near(linear_pixel.a, 0.4f, 0.0001f));

    // Before start -> factor 1 (no fog); after end -> factor 0 (full fog).
    Raster3D_State before_state = state;
    before_state.fog_start = 1.0f;
    before_state.fog_end = 2.0f;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), before_state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(1.0f, 1.0f, 1.0f, 0.4f), 0.0005f));

    Raster3D_State after_state = state;
    after_state.fog_start = 0.1f;
    after_state.fog_end = 0.2f;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), after_state);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(0.0f, 0.0f, 1.0f, 0.4f), 0.0005f));

    // Exp2: factor = exp(-(density * dist)^2), alpha unchanged.
    Raster3D_State exp2_state = state;
    exp2_state.fog_mode = 2;
    exp2_state.fog_density = 1.0f;
    F32 exp2_f = R3D_FogFactorExp2(dist, 1.0f);
    Check(Near(exp2_f, expf(-(dist * dist)), 0.00001f));
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), exp2_state);
    Check(NearColor(TargetPixel(&target, 32, 32),
                    V4(exp2_f, exp2_f, 1.0f, 0.4f), 0.002f));

    Raster3D_State exp2_zero = exp2_state;
    exp2_zero.fog_density = 0.0f;
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawIndexed(&target, verts, 4, indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), exp2_zero);
    Check(NearColor(TargetPixel(&target, 32, 32), V4(1.0f, 1.0f, 1.0f, 0.4f), 0.0005f));

    // Unlit vertex colors also receive fog (lines/triangles share the pass).
    Raster3D_State fogged_white = state;
    fogged_white.fog_start = 1.0f;
    fogged_white.fog_end = 2.0f;
    Raster3D_State fogged_far = state;
    fogged_far.fog_start = 0.1f;
    fogged_far.fog_end = 0.2f;
    R3D_Vertex line_verts[2] = {};
    U16 line_indices[2] = {0, 1};
    line_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.5f, V4(1.0f, 1.0f, 1.0f, 1.0f));
    line_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.5f, V4(1.0f, 1.0f, 1.0f, 1.0f));
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawLinesIndexed(&target, line_verts, 2, line_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), fogged_white);
    Check(NearColor(TargetPixel(&target, 30, 20), V4(1.0f, 1.0f, 1.0f, 1.0f), 0.0005f));
    Raster3D_Clear(&target, V4(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    Raster3D_DrawLinesIndexed(&target, line_verts, 2, line_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), fogged_far);
    Check(NearColor(TargetPixel(&target, 30, 20), V4(0.0f, 0.0f, 1.0f, 1.0f), 0.0005f));

    ArenaTemp_End(&temp);
}

function void
TestLines(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, 64, 64));

    Vec4F32 black = V4(0.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    Vec4F32 red = V4(1.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 green = V4(0.0f, 1.0f, 0.0f, 1.0f);
    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    Vec4F32 yellow = V4(1.0f, 1.0f, 0.0f, 1.0f);
    Raster3D_State state = {};
    U16 line_indices[2] = {0, 1};
    R3D_Vertex verts[2] = {};

    // Horizontal line on pixel-center row 20.5, gradient red -> blue.
    verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.5f, red);
    verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.5f, blue);
    Raster3D_Clear(&target, black, 1.0f);
    Raster3D_DrawLinesIndexed(&target, verts, 2, line_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), V4(0.5f, 0.0f, 0.5f, 1.0f), 0.02f));
    Check(NearColor(TargetPixel(&target, 10, 20), red, 0.001f));
    Check(NearColor(TargetPixel(&target, 50, 20), blue, 0.001f));
    Check(NearColor(TargetPixel(&target, 30, 19), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 21), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 9, 20), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 51, 20), black, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.5f, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 19), 1.0f, 0.0001f));

    // Vertical line on pixel-center column 30.5.
    verts[0] = MakeScreenVertex(&target, 30.5f, 10.5f, 0.5f, green);
    verts[1] = MakeScreenVertex(&target, 30.5f, 50.5f, 0.5f, green);
    Raster3D_Clear(&target, black, 1.0f);
    Raster3D_DrawLinesIndexed(&target, verts, 2, line_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 30), green, 0.0001f));
    Check(NearColor(TargetPixel(&target, 29, 30), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 31, 30), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 9), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 51), black, 0.0001f));

    // 45-degree diagonal: pixel centers on the line are covered, neighbors not.
    verts[0] = MakeScreenVertex(&target, 10.5f, 10.5f, 0.5f, white);
    verts[1] = MakeScreenVertex(&target, 50.5f, 50.5f, 0.5f, white);
    Raster3D_Clear(&target, black, 1.0f);
    Raster3D_DrawLinesIndexed(&target, verts, 2, line_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 10, 10), white, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 30), white, 0.0001f));
    Check(NearColor(TargetPixel(&target, 50, 50), white, 0.0001f));
    Check(NearColor(TargetPixel(&target, 11, 10), black, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 31), black, 0.0001f));

    // Lines ignore cull_back (both segment orientations draw).
    Raster3D_State cull_state = {};
    cull_state.cull_back = true;
    U16 reversed_indices[2] = {1, 0};
    Raster3D_Clear(&target, black, 1.0f);
    Raster3D_DrawLinesIndexed(&target, verts, 2, reversed_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), cull_state);
    Check(NearColor(TargetPixel(&target, 30, 30), white, 0.0001f));

    // Depth test/write and order: nearer wins, farther fails, equal passes.
    R3D_Vertex depth_verts[2] = {};
    U16 depth_indices[2] = {0, 1};
    Raster3D_Clear(&target, black, 1.0f);
    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.6f, red);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.6f, red);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), red, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.6f, 0.0001f));

    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.3f, green);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.3f, green);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), green, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.3f, 0.0001f));

    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.6f, blue);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.6f, blue);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), green, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.3f, 0.0001f));

    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.3f, yellow);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.3f, yellow);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), yellow, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.3f, 0.0001f));

    // The line wrote depth: a triangle behind it fails at the line pixel.
    R3D_Vertex quad_verts[4] = {};
    U16 quad_indices[6] = {};
    MakeFullscreenQuad(quad_verts, quad_indices, 0.5f, blue);
    Raster3D_State no_cull_state = {};
    Raster3D_DrawIndexed(&target, quad_verts, 4, quad_indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), no_cull_state);
    Check(NearColor(TargetPixel(&target, 30, 20), yellow, 0.0001f));
    Check(NearColor(TargetPixel(&target, 30, 10), blue, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.3f, 0.0001f));

    // A line behind an existing surface is occluded.
    Raster3D_Clear(&target, black, 1.0f);
    Raster3D_DrawIndexed(&target, quad_verts, 4, quad_indices, 6,
                         Mat4F32_Identity(), Mat4F32_Identity(), no_cull_state);
    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.6f, red);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.6f, red);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), state);
    Check(NearColor(TargetPixel(&target, 30, 20), blue, 0.0001f));
    Check(Near(TargetDepth(&target, 30, 20), 0.5f, 0.0001f));

    // Optional alpha blending uses the same linear SRC_ALPHA blend as triangles.
    Vec4F32 red_half = V4(1.0f, 0.0f, 0.0f, 0.5f);
    depth_verts[0] = MakeScreenVertex(&target, 10.5f, 20.5f, 0.5f, red_half);
    depth_verts[1] = MakeScreenVertex(&target, 50.5f, 20.5f, 0.5f, red_half);
    Raster3D_State blend_state = {};
    blend_state.blend = true;
    Raster3D_Clear(&target, blue, 1.0f);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), blend_state);
    F32 blend_eps = 1.0f / 255.0f;
    Check(NearColor(TargetPixel(&target, 30, 20), V4(0.5f, 0.0f, 0.5f, 1.0f), blend_eps));

    Raster3D_Clear(&target, blue, 1.0f);
    Raster3D_DrawLinesIndexed(&target, depth_verts, 2, depth_indices, 2,
                              Mat4F32_Identity(), Mat4F32_Identity(), no_cull_state);
    Check(NearColor(TargetPixel(&target, 30, 20), V4(1.0f, 0.0f, 0.0f, 0.5f), 0.0001f));

    ArenaTemp_End(&temp);
}

function void
RenderVisualArtifact(Arena *arena)
{
    ArenaTemp temp = ArenaTemp_Begin(arena);

    const U32 out_w = 320;
    const U32 out_h = 240;
    Raster3D_Target target = {};
    Check(Raster3D_TargetInit(arena, &target, out_w, out_h));

    // Deterministic 4x4 checker texture (sRGB RGBA8).
    U8 texels[4 * 4 * 4] = {};
    for(U32 y = 0; y < 4; y += 1)
    {
        for(U32 x = 0; x < 4; x += 1)
        {
            U32 i = (y * 4 + x) * 4;
            B8 warm = ((x + y) & 1u) != 0;
            texels[i + 0] = (U8)(warm ? 220 : 50);
            texels[i + 1] = (U8)(warm ? 170 : 110);
            texels[i + 2] = (U8)(warm ? 110 : 150);
            texels[i + 3] = 255;
        }
    }
    Raster3D_Texture texture = {};
    texture.rgba = texels;
    texture.width = 4;
    texture.height = 4;

    R3D_MeshData plane = R3D_MakePlane(arena, 6.0f, 6.0f);
    R3D_MeshData box = R3D_MakeBox(arena, 1.6f, 1.6f, 1.6f);
    R3D_MeshData sphere = R3D_MakeSphere(arena, 0.9f, 20, 12);
    for(U32 i = 0; i < sphere.vertex_count; i += 1)
    {
        // Linear orange tint for the sphere.
        sphere.vertices[i].r = 1.0f;
        sphere.vertices[i].g = 0.55f;
        sphere.vertices[i].b = 0.3f;
        sphere.vertices[i].a = 1.0f;
    }

    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(55.0f), (F32)out_w / (F32)out_h, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(3.2f, 2.6f, 4.2f), V3(0.0f, -0.2f, 0.0f), V3(0.0f, 1.0f, 0.0f));
    Mat4F32 view_proj = Mat4F32_Multiply(proj, view);

    Raster3D_Clear(&target, V4(0.02f, 0.03f, 0.05f, 1.0f), 1.0f);

    Raster3D_State lit_state = {};
    lit_state.cull_back = true;
    lit_state.lit = true;
    lit_state.ambient_color = V4(0.22f, 0.24f, 0.28f, 1.0f);
    lit_state.light_dir = V3(0.4f, 1.0f, 0.3f);
    lit_state.light_color = V4(0.95f, 0.9f, 0.8f, 1.0f);

    Raster3D_State plane_state = lit_state;
    plane_state.texture = &texture;
    Mat4F32 plane_model = Mat4F32_Translate(V3(0.0f, -1.0f, 0.0f));
    Raster3D_DrawIndexed(&target, plane.vertices, plane.vertex_count,
                         plane.indices, plane.index_count, view_proj, plane_model, plane_state);

    Raster3D_State box_state = lit_state;
    box_state.texture = &texture;
    Mat4F32 box_model = Mat4F32_Multiply(Mat4F32_Translate(V3(0.0f, -0.2f, 0.0f)),
                                         Mat4F32_Multiply(Mat4F32_RotateY(0.6f), Mat4F32_RotateX(0.25f)));
    Raster3D_DrawIndexed(&target, box.vertices, box.vertex_count,
                         box.indices, box.index_count, view_proj, box_model, box_state);

    // Wireframe box overlay generated from the triangle mesh (18 unique edges),
    // slightly scaled out to avoid z-fighting with the lit cube faces.
    R3D_MeshData box_wire = R3D_MakeWireframe(arena, &box);
    for(U32 i = 0; i < box_wire.vertex_count; i += 1)
    {
        box_wire.vertices[i].r = 0.95f;
        box_wire.vertices[i].g = 0.85f;
        box_wire.vertices[i].b = 0.35f;
        box_wire.vertices[i].a = 1.0f;
    }
    Raster3D_State line_state = {};
    Mat4F32 box_wire_model = Mat4F32_Multiply(box_model, Mat4F32_Scale(V3(1.002f, 1.002f, 1.002f)));
    Raster3D_DrawLinesIndexed(&target, box_wire.vertices, box_wire.vertex_count,
                              box_wire.indices, box_wire.index_count,
                              view_proj, box_wire_model, line_state);

    Mat4F32 sphere_model = Mat4F32_Translate(V3(1.45f, -0.1f, 0.35f));
    Raster3D_DrawIndexed(&target, sphere.vertices, sphere.vertex_count,
                         sphere.indices, sphere.index_count, view_proj, sphere_model, lit_state);

    const char *path = "BUILD.out\\Raster3D_test.png";
    B8 saved = Raster3D_SavePng(path, &target);
    Check(saved);
    if(saved)
    {
        printf("artifact %s (%ux%u)\n", path, out_w, out_h);
    }

    ArenaTemp_End(&temp);
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestSolidFill(&arena);
    TestDepth(&arena);
    TestBackfaceCull(&arena);
    TestTextureUV(&arena);
    TestPerspective(&arena);
    TestAlphaBlend(&arena);
    TestLighting(&arena);
    TestSpecular(&arena);
    TestEmissive(&arena);
    TestNormalDebug(&arena);
    TestFog(&arena);
    TestLines(&arena);
    RenderVisualArtifact(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
