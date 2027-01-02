#pragma once

// Minimal 3D geometry and draw-list builder. Mirrors render2d.h: CPU-side
// arena arrays + command records consumed by the D3D11 backend. Fixed vertex
// layout (position/normal/uv/color) and 16-bit indices; no scene graph,
// materials beyond unlit/Lambert, or loader machinery.

#include "base.h"
#include "render2d.h"

typedef struct R3D_Vertex
{
    F32 x, y, z;
    F32 nx, ny, nz;
    F32 u, v;
    F32 r, g, b, a;
} R3D_Vertex;

typedef enum R3D_Topology
{
    R3D_Topology_Triangles = 0,
    R3D_Topology_Lines = 1,
} R3D_Topology;

function B8
R3D_TopologyIsValid(R3D_Topology topology, U32 index_count)
{
    if(topology == R3D_Topology_Triangles)
    {
        return index_count >= 3u && (index_count % 3u) == 0u;
    }
    if(topology == R3D_Topology_Lines)
    {
        return index_count >= 2u && (index_count % 2u) == 0u;
    }
    return false;
}

typedef struct R3D_MeshData
{
    R3D_Vertex *vertices;
    U32 vertex_count;
    U16 *indices;
    U32 index_count;
    R3D_Topology topology; // zero-init = triangles
} R3D_MeshData;

typedef enum R3D_MaterialFlag
{
    R3D_MaterialFlag_Unlit = 1u << 0,
    R3D_MaterialFlag_Textured = 1u << 1,
    // Vertex color and base color are already linear (e.g. glTF COLOR_0 and
    // baseColorFactor); skip the sRGB->linear conversion in the shader.
    R3D_MaterialFlag_LinearColor = 1u << 2,
    R3D_MaterialFlag_AlphaTest = 1u << 3,
    R3D_MaterialFlag_DoubleSided = 1u << 4,
    R3D_MaterialFlag_Transparent = 1u << 5,
    // Blinn-Phong specular highlight (additive, not multiplied by albedo).
    R3D_MaterialFlag_Specular = 1u << 6,
    // Additive emissive term (ignored when Unlit).
    R3D_MaterialFlag_Emissive = 1u << 7,
    // Output view-space normal encoded as 0.5 + 0.5*n (skips lighting/fog).
    R3D_MaterialFlag_NormalDebug = 1u << 8,
} R3D_MaterialFlag;

typedef struct R3D_Material
{
    Vec4F32 color;      // sRGB, multiplied with vertex color and texture
    R_Texture *texture;
    U32 flags;
    F32 alpha_cutoff;   // used with AlphaTest; <= 0 means default 0.5
    Vec3F32 specular_color; // used with Specular (same color space as color)
    F32 shininess;          // used with Specular; <= 0 means default 32
    Vec3F32 emissive;       // used with Emissive (same color space as color)
    F32 emissive_intensity; // used with Emissive; <= 0 means default 1
} R3D_Material;

function R3D_Material
R3D_MaterialPhong(Vec4F32 color, Vec3F32 specular, F32 shininess)
{
    R3D_Material m = {};
    m.color = color;
    m.flags = R3D_MaterialFlag_Specular;
    m.specular_color = specular;
    m.shininess = shininess;
    return m;
}

function R3D_Material
R3D_MaterialNormalDebug(Vec4F32 color)
{
    R3D_Material m = {};
    m.color = color;
    m.flags = R3D_MaterialFlag_NormalDebug;
    return m;
}

typedef enum R3D_MeshUsage
{
    R3D_MeshUsage_Static = 0,        // immutable VB/IB (zero-init)
    R3D_MeshUsage_DynamicVertex = 1, // dynamic WRITE_DISCARD VB, immutable IB
} R3D_MeshUsage;

// Opaque GPU mesh handle implemented by the backend. `vb`/`ib` are native
// buffer pointers (ID3D11Buffer*) owned by the backend.
typedef struct R3D_GPUMesh
{
    void *vb;
    void *ib;
    U32 vertex_count;
    U32 index_count;
    R3D_Topology topology; // zero-init = triangles
    R3D_MeshUsage usage;   // zero-init = Static
} R3D_GPUMesh;

function B8 R3D_GPUMeshCreate(const R3D_MeshData *data, R3D_GPUMesh *out, ErrorStatus *err);
function B8 R3D_GPUMeshCreateEx(const R3D_MeshData *data, R3D_MeshUsage usage,
                               R3D_GPUMesh *out, ErrorStatus *err);
function B8 R3D_GPUMeshUpdateVertices(R3D_GPUMesh *mesh, const R3D_Vertex *vertices,
                                     U32 vertex_count, ErrorStatus *err);
function void R3D_GPUMeshRelease(R3D_GPUMesh *mesh);

typedef struct R3D_Cmd
{
    const R3D_GPUMesh *mesh;
    Mat4F32 model;
    Mat3F32 normal_matrix;
    Vec4F32 color;
    R_Texture *texture;
    U32 flags;
    F32 alpha_cutoff;
    // Approximate object-origin NDC depth (model origin transformed by
    // view_proj) used to sort transparent commands back-to-front.
    F32 sort_depth;
    U32 sort_index; // push order, tie-break for a deterministic stable sort
    // Resolved material extensions (zero-init off; see R3D_PushGPUMesh).
    Vec3F32 specular_color;
    F32 shininess;          // 0 when Specular is off
    Vec3F32 emissive;
    F32 emissive_intensity; // 0 when Emissive is off or Unlit
} R3D_Cmd;

#define R3D_MAX_POINT_LIGHTS 4

typedef struct R3D_PointLight
{
    Vec3F32 position;
    F32 range;      // smooth attenuation radius; <= 0 means 1.0
    Vec4F32 color;  // rgb sRGB, a = intensity
} R3D_PointLight;

typedef struct R3D_DrawList
{
    Arena *arena;

    R3D_Cmd *cmds;
    U32 cmd_count;
    U32 cmd_cap;

    Mat4F32 view_proj;
    Mat4F32 view;       // world -> view (used by NormalDebug); identity default
    Vec3F32 camera_pos;
    Vec4F32 ambient_color;
    Vec3F32 light_dir; // world-space direction from surface toward light
    Vec4F32 light_color;

    U32 point_light_count;
    R3D_PointLight point_lights[R3D_MAX_POINT_LIGHTS];

    R_Texture *noise_texture;
    F32 noise_scale;
    F32 noise_strength; // 0 = off, ~0.5 = visible modulation

    // Optional per-scene overrides. Zero-init keeps the default behavior:
    // Theme_BgLinear clear and the full render target viewport/scissor.
    B8 has_clear_color; // sRGB background; false = Theme_BgLinear
    Vec4F32 clear_color;
    B8 has_viewport;
    Rng2F32 viewport;   // render-target pixels, top-left origin, physical pixels
    B8 has_scissor;
    Rng2F32 scissor;    // render-target pixels, top-left origin, physical pixels

    // Optional scene-wide fog. Zero-init (has_fog = false) disables fog.
    B8 has_fog;
    U8 fog_mode;        // 1 = linear (R3D_SetFogLinear), 2 = exp2 (R3D_SetFogExp2)
    Vec4F32 fog_color;  // rgb sRGB like material/lights; alpha unused
    F32 fog_start;
    F32 fog_end;
    F32 fog_density;
} R3D_DrawList;

function R3D_Material
R3D_MaterialLit(Vec4F32 color)
{
    R3D_Material m = {};
    m.color = color;
    return m;
}

function R3D_Material
R3D_MaterialUnlit(Vec4F32 color)
{
    R3D_Material m = {};
    m.color = color;
    m.flags = R3D_MaterialFlag_Unlit;
    return m;
}

function R3D_Material
R3D_MaterialLine(Vec4F32 color)
{
    return R3D_MaterialUnlit(color);
}

function R3D_Material
R3D_MaterialTexturedLit(Vec4F32 color, R_Texture *texture)
{
    R3D_Material m = {};
    m.color = color;
    m.texture = texture;
    m.flags = R3D_MaterialFlag_Textured;
    return m;
}

//
// Draw list
//

function void
R3D_Begin(R3D_DrawList *dl, Arena *arena)
{
    Platform_MemZero(dl, sizeof(*dl));
    dl->arena = arena;
    dl->view_proj = Mat4F32_Identity();
    dl->view = Mat4F32_Identity();
    dl->ambient_color = V4(1.0f, 1.0f, 1.0f, 1.0f);
    dl->light_dir = V3(0.0f, 1.0f, 0.0f);
    dl->light_color = V4(1.0f, 1.0f, 1.0f, 1.0f);
    dl->noise_scale = 1.0f;
    dl->noise_strength = 0.0f;
}

function void
R3D_SetCamera(R3D_DrawList *dl, Mat4F32 projection, Mat4F32 view, Vec3F32 eye)
{
    dl->view_proj = Mat4F32_Multiply(projection, view);
    dl->view = view;
    dl->camera_pos = eye;
}

function void
R3D_SetLighting(R3D_DrawList *dl, Vec4F32 ambient, Vec3F32 light_dir, Vec4F32 light_color)
{
    dl->ambient_color = ambient;
    dl->light_dir = Vec3F32_Normalize(light_dir);
    dl->light_color = light_color;
}

function void
R3D_AddPointLight(R3D_DrawList *dl, Vec3F32 position, Vec4F32 color, F32 range)
{
    if(dl->point_light_count >= R3D_MAX_POINT_LIGHTS)
    {
        return;
    }
    R3D_PointLight *light = &dl->point_lights[dl->point_light_count++];
    light->position = position;
    light->color = color;
    light->range = range > 0.0f ? range : 1.0f;
}

function void
R3D_SetNoise(R3D_DrawList *dl, R_Texture *noise_texture, F32 scale, F32 strength)
{
    dl->noise_texture = noise_texture;
    dl->noise_scale = scale > 0.0f ? scale : 1.0f;
    dl->noise_strength = Clamp(0.0f, strength, 1.0f);
}

// CPU copy of the shader SrgbToLinear formula (used for the internal clear
// color, since the internal target is R8G8B8A8_UNORM_SRGB).
function F32
R3D_SrgbToLinear(F32 c)
{
    if(c <= 0.04045f)
    {
        return c / 12.92f;
    }
    F32 hi = Clamp(0.0f, (c + 0.055f) / 1.055f, 1.0f);
    return powf(hi, 2.4f);
}

// sRGB clear color (same color space as material colors). The backend converts
// it to linear before clearing the internal sRGB target; alpha is passed
// through. Calling this opts the scene out of the Theme_BgLinear default.
function void
R3D_SetClearColor(R3D_DrawList *dl, Vec4F32 color)
{
    dl->has_clear_color = true;
    dl->clear_color = color;
}

// 3D viewport/scissor in render-target physical pixels, top-left origin. Zero
// init (no call) uses the full render target. The backend clamps the viewport
// to at least 1 px and rounds/clamps the scissor to integer pixels.
function void
R3D_SetViewport(R3D_DrawList *dl, Rng2F32 rect)
{
    dl->has_viewport = true;
    dl->viewport = rect;
}

function void
R3D_SetScissor(R3D_DrawList *dl, Rng2F32 rect)
{
    dl->has_scissor = true;
    dl->scissor = rect;
}

// CPU copies of the fog falloff formulas used by the shader, matching
// three.js conventions. Linear: saturate((end - dist) / (end - start)).
// Exp2: saturate(exp(-(density * dist)^2)). Negative density acts as 0.
function F32
R3D_FogFactorLinear(F32 dist, F32 start, F32 end)
{
    F32 range = end - start;
    B8 valid_range = range > 0.0f;
    if(!valid_range)
    {
        return dist < start ? 1.0f : 0.0f;
    }
    F32 factor = (end - dist) / range;
    return Clamp(0.0f, factor, 1.0f);
}

function F32
R3D_FogFactorExp2(F32 dist, F32 density)
{
    F32 d = density > 0.0f ? density : 0.0f;
    F32 x = d * dist;
    return Clamp(0.0f, expf(-(x * x)), 1.0f);
}

// Linear fog from fog_start (factor 1) to fog_end (factor 0). If end <= start
// it is clamped to start + 1e-3 so the falloff range is always valid.
function void
R3D_SetFogLinear(R3D_DrawList *dl, Vec4F32 color, F32 start, F32 end)
{
    F32 clamped_end = end;
    B8 end_valid = clamped_end > start;
    if(!end_valid)
    {
        clamped_end = start + 0.001f;
    }
    dl->has_fog = true;
    dl->fog_mode = 1;
    dl->fog_color = color;
    dl->fog_start = start;
    dl->fog_end = clamped_end;
    dl->fog_density = 0.0f;
}

// Exponential-squared fog: factor = exp(-(density * dist)^2). Negative
// density is clamped to 0 (no falloff / factor 1).
function void
R3D_SetFogExp2(R3D_DrawList *dl, Vec4F32 color, F32 density)
{
    dl->has_fog = true;
    dl->fog_mode = 2;
    dl->fog_color = color;
    dl->fog_start = 0.0f;
    dl->fog_end = 0.0f;
    dl->fog_density = density > 0.0f ? density : 0.0f;
}

function void
R3D_ClearFog(R3D_DrawList *dl)
{
    dl->has_fog = false;
    dl->fog_mode = 0;
    dl->fog_color = V4(0.0f, 0.0f, 0.0f, 0.0f);
    dl->fog_start = 0.0f;
    dl->fog_end = 0.0f;
    dl->fog_density = 0.0f;
}

function void
R3D_EnsureCmds(R3D_DrawList *dl)
{
    if(dl->cmd_count == dl->cmd_cap)
    {
        U32 new_cap = dl->cmd_cap ? dl->cmd_cap * 2u : 16u;
        R3D_Cmd *new_cmds = PushArray(dl->arena, R3D_Cmd, new_cap);
        if(dl->cmd_count)
        {
            Platform_MemCopy(new_cmds, dl->cmds, dl->cmd_count * sizeof(R3D_Cmd));
        }
        dl->cmds = new_cmds;
        dl->cmd_cap = new_cap;
    }
}

// Appends one draw command referencing a persistent GPU mesh. Geometry is
// uploaded once by R3D_GPUMeshCreate; per-frame commands only carry transform
// and material state.
function B8
R3D_PushGPUMesh(R3D_DrawList *dl, const R3D_GPUMesh *mesh, Mat4F32 model, R3D_Material material)
{
    if(!mesh || mesh->index_count == 0 || mesh->vertex_count == 0)
    {
        return true;
    }
    B8 topology_valid = R3D_TopologyIsValid(mesh->topology, mesh->index_count);
    if(!topology_valid)
    {
        return false;
    }
    R3D_EnsureCmds(dl);

    U32 cmd_index = dl->cmd_count;
    R3D_Cmd *cmd = &dl->cmds[dl->cmd_count++];
    Platform_MemZero(cmd, sizeof(*cmd));
    cmd->mesh = mesh;
    cmd->model = model;
    cmd->normal_matrix = Mat3F32_NormalFromMat4(model);
    cmd->color = material.color;
    cmd->texture = material.texture;
    cmd->flags = material.flags;
    B8 alpha_test = (material.flags & R3D_MaterialFlag_AlphaTest) != 0;
    cmd->alpha_cutoff = alpha_test ? (material.alpha_cutoff > 0.0f ? material.alpha_cutoff : 0.5f) : 0.0f;

    B8 has_specular = (material.flags & R3D_MaterialFlag_Specular) != 0;
    cmd->specular_color = has_specular ? material.specular_color : V3(0.0f, 0.0f, 0.0f);
    cmd->shininess = has_specular ? (material.shininess > 0.0f ? material.shininess : 32.0f) : 0.0f;

    B8 has_emissive_flag = (material.flags & R3D_MaterialFlag_Emissive) != 0;
    B8 is_unlit = (material.flags & R3D_MaterialFlag_Unlit) != 0;
    B8 has_emissive = has_emissive_flag && !is_unlit;
    cmd->emissive = has_emissive ? material.emissive : V3(0.0f, 0.0f, 0.0f);
    cmd->emissive_intensity = has_emissive
                                  ? (material.emissive_intensity > 0.0f
                                         ? material.emissive_intensity
                                         : 1.0f)
                                  : 0.0f;

    // Approximate per-object depth from the model origin in NDC. Objects
    // behind the camera (w <= 0) or otherwise non-finite fall back to 0.
    Vec3F32 world_origin = Mat4F32_TransformPoint(model, V3(0.0f, 0.0f, 0.0f));
    Vec3F32 clip_origin = Mat4F32_TransformPoint(dl->view_proj, world_origin);
    B8 depth_valid = clip_origin.z > -1.0e30f && clip_origin.z < 1.0e30f;
    cmd->sort_depth = depth_valid ? clip_origin.z : 0.0f;
    cmd->sort_index = cmd_index;
    return true;
}

function B8
R3D_CmdSortBefore(const R3D_Cmd *a, const R3D_Cmd *b)
{
    B8 a_transparent = (a->flags & R3D_MaterialFlag_Transparent) != 0;
    B8 b_transparent = (b->flags & R3D_MaterialFlag_Transparent) != 0;
    if(a_transparent != b_transparent)
    {
        return !a_transparent;
    }
    if(!a_transparent)
    {
        // Opaque commands keep their original push order (no front-to-back
        // sort yet).
        return a->sort_index < b->sort_index;
    }
    if(a->sort_depth != b->sort_depth)
    {
        return a->sort_depth > b->sort_depth; // back-to-front: higher NDC depth first
    }
    return a->sort_index < b->sort_index;
}

// In-place deterministic stable insertion sort, no allocation. Opaque commands
// stay first in original relative order; transparent commands follow sorted
// back-to-front by approximate object-origin NDC depth (ties keep push order).
function void
R3D_SortCommands(R3D_DrawList *dl)
{
    if(!dl || dl->cmd_count < 2u)
    {
        return;
    }
    for(U32 i = 1u; i < dl->cmd_count; i += 1u)
    {
        R3D_Cmd key = dl->cmds[i];
        U32 j = i;
        while(j > 0u && R3D_CmdSortBefore(&key, &dl->cmds[j - 1u]))
        {
            dl->cmds[j] = dl->cmds[j - 1u];
            j -= 1u;
        }
        dl->cmds[j] = key;
    }
}

// Appends an unlit line-list draw command. Requires a Lines-topology mesh;
// wrong topology or invalid line index parity returns false without emitting a
// command. Null or empty meshes are no-ops and return true, matching
// R3D_PushGPUMesh.
function B8
R3D_PushLines(R3D_DrawList *dl, const R3D_GPUMesh *mesh, Mat4F32 model, Vec4F32 color)
{
    if(!mesh || mesh->vertex_count == 0 || mesh->index_count == 0)
    {
        return true;
    }
    B8 is_lines = mesh->topology == R3D_Topology_Lines;
    if(!is_lines)
    {
        return false;
    }
    return R3D_PushGPUMesh(dl, mesh, model, R3D_MaterialLine(color));
}

//
// CPU geometry generators (CCW winding, right-handed, +Y up)
//

function void
R3D_EmitQuad(R3D_Vertex *v, U32 vertex_base, U16 *indices, U32 index_base,
             Vec3F32 normal, Vec3F32 u, Vec3F32 nv, Vec3F32 center,
             F32 hu, F32 hv, Rng2F32 uv)
{
    Vec3F32 p0 = Vec3F32_Add(center, Vec3F32_Add(Vec3F32_Scale(u, -hu), Vec3F32_Scale(nv, -hv)));
    Vec3F32 p1 = Vec3F32_Add(center, Vec3F32_Add(Vec3F32_Scale(u, hu), Vec3F32_Scale(nv, -hv)));
    Vec3F32 p2 = Vec3F32_Add(center, Vec3F32_Add(Vec3F32_Scale(u, hu), Vec3F32_Scale(nv, hv)));
    Vec3F32 p3 = Vec3F32_Add(center, Vec3F32_Add(Vec3F32_Scale(u, -hu), Vec3F32_Scale(nv, hv)));

    F32 u0 = uv.p0.x, u1 = uv.p1.x;
    F32 v0 = uv.p0.y, v1 = uv.p1.y;

    v[vertex_base + 0] = {p0.x, p0.y, p0.z, normal.x, normal.y, normal.z, u0, v1, 1, 1, 1, 1};
    v[vertex_base + 1] = {p1.x, p1.y, p1.z, normal.x, normal.y, normal.z, u1, v1, 1, 1, 1, 1};
    v[vertex_base + 2] = {p2.x, p2.y, p2.z, normal.x, normal.y, normal.z, u1, v0, 1, 1, 1, 1};
    v[vertex_base + 3] = {p3.x, p3.y, p3.z, normal.x, normal.y, normal.z, u0, v0, 1, 1, 1, 1};

    indices[index_base + 0] = (U16)(vertex_base + 0);
    indices[index_base + 1] = (U16)(vertex_base + 1);
    indices[index_base + 2] = (U16)(vertex_base + 2);
    indices[index_base + 3] = (U16)(vertex_base + 0);
    indices[index_base + 4] = (U16)(vertex_base + 2);
    indices[index_base + 5] = (U16)(vertex_base + 3);
}

function R3D_MeshData
R3D_MakeBox(Arena *arena, F32 width, F32 height, F32 depth)
{
    R3D_MeshData mesh = {};
    mesh.vertex_count = 24;
    mesh.index_count = 36;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, mesh.index_count);

    F32 hx = width * 0.5f;
    F32 hy = height * 0.5f;
    F32 hz = depth * 0.5f;
    Rng2F32 full = Rng2F32_FromXYWH(0.0f, 0.0f, 1.0f, 1.0f);

    Vec3F32 faces[6][3] = {
        {V3(1, 0, 0),  V3(0, 0, -1), V3(0, 1, 0)},
        {V3(-1, 0, 0), V3(0, 0, 1),  V3(0, 1, 0)},
        {V3(0, 1, 0),  V3(1, 0, 0),  V3(0, 0, -1)},
        {V3(0, -1, 0), V3(1, 0, 0),  V3(0, 0, 1)},
        {V3(0, 0, 1),  V3(1, 0, 0),  V3(0, 1, 0)},
        {V3(0, 0, -1), V3(-1, 0, 0), V3(0, 1, 0)},
    };

    for(U32 face = 0; face < 6; face += 1)
    {
        Vec3F32 n = faces[face][0];
        Vec3F32 u = faces[face][1];
        Vec3F32 nv = faces[face][2];
        F32 hu = Abs(u.x) * hx + Abs(u.y) * hy + Abs(u.z) * hz;
        F32 hv = Abs(nv.x) * hx + Abs(nv.y) * hy + Abs(nv.z) * hz;
        Vec3F32 center = V3(n.x * hx, n.y * hy, n.z * hz);
        R3D_EmitQuad(mesh.vertices, face * 4, mesh.indices, face * 6,
                     n, u, nv, center, hu, hv, full);
    }
    return mesh;
}

// Horizontal XZ plane centered at the origin, facing +Y.
function R3D_MeshData
R3D_MakePlane(Arena *arena, F32 width, F32 depth)
{
    R3D_MeshData mesh = {};
    mesh.vertex_count = 4;
    mesh.index_count = 6;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, mesh.index_count);

    F32 hx = width * 0.5f;
    F32 hz = depth * 0.5f;
    Vec3F32 n = V3(0.0f, 1.0f, 0.0f);
    mesh.vertices[0] = {-hx, 0,  hz, n.x, n.y, n.z, 0, 1, 1, 1, 1, 1};
    mesh.vertices[1] = { hx, 0,  hz, n.x, n.y, n.z, 1, 1, 1, 1, 1, 1};
    mesh.vertices[2] = { hx, 0, -hz, n.x, n.y, n.z, 1, 0, 1, 1, 1, 1};
    mesh.vertices[3] = {-hx, 0, -hz, n.x, n.y, n.z, 0, 0, 1, 1, 1, 1};

    mesh.indices[0] = 0; mesh.indices[1] = 1; mesh.indices[2] = 2;
    mesh.indices[3] = 0; mesh.indices[4] = 2; mesh.indices[5] = 3;
    return mesh;
}

// UV sphere centered at the origin. The poles use degenerate triangles
// skipped on emission; duplicated pole vertices keep per-vertex UVs simple.
function R3D_MeshData
R3D_MakeSphere(Arena *arena, F32 radius, U32 segments, U32 rings)
{
    R3D_MeshData mesh = {};
    if(segments < 3) segments = 3;
    if(rings < 2) rings = 2;

    U32 cols = segments + 1;
    U32 rows = rings + 1;
    mesh.vertex_count = cols * rows;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, 2u * segments * (rings - 1u) * 3u);

    F32 two_pi = 6.28318530718f;
    for(U32 iy = 0; iy < rows; iy += 1)
    {
        F32 v = (F32)iy / (F32)rings;
        F32 phi = v * 3.14159265359f;
        F32 sin_phi = sinf(phi);
        F32 cos_phi = cosf(phi);
        for(U32 ix = 0; ix < cols; ix += 1)
        {
            F32 u = (F32)ix / (F32)segments;
            F32 theta = u * two_pi;
            F32 sx = sin_phi * sinf(theta);
            F32 sy = cos_phi;
            F32 sz = sin_phi * cosf(theta);
            U32 vi = iy * cols + ix;
            mesh.vertices[vi] = {
                sx * radius, sy * radius, sz * radius,
                sx, sy, sz,
                u, v,
                1, 1, 1, 1
            };
        }
    }

    U32 out = 0;
    for(U32 iy = 0; iy < rings; iy += 1)
    {
        for(U32 ix = 0; ix < segments; ix += 1)
        {
            U32 a = iy * cols + ix;
            U32 b = (iy + 1) * cols + ix;
            U32 c = (iy + 1) * cols + ix + 1;
            U32 d = iy * cols + ix + 1;

            if(iy != 0)
            {
                mesh.indices[out++] = (U16)a;
                mesh.indices[out++] = (U16)b;
                mesh.indices[out++] = (U16)d;
            }
            if(iy != rings - 1)
            {
                mesh.indices[out++] = (U16)b;
                mesh.indices[out++] = (U16)c;
                mesh.indices[out++] = (U16)d;
            }
        }
    }
    mesh.index_count = out;
    return mesh;
}

//
// Line geometry generators (LINELIST, normals (0,1,0), uv 0, default white)
//

function R3D_Vertex
R3D_LineVertex(Vec3F32 position, Vec4F32 color)
{
    R3D_Vertex v = {};
    v.x = position.x;
    v.y = position.y;
    v.z = position.z;
    v.nx = 0.0f;
    v.ny = 1.0f;
    v.nz = 0.0f;
    v.u = 0.0f;
    v.v = 0.0f;
    v.r = color.r;
    v.g = color.g;
    v.b = color.b;
    v.a = color.a;
    return v;
}

function R3D_MeshData
R3D_EmptyLinesMesh(void)
{
    R3D_MeshData mesh = {};
    mesh.topology = R3D_Topology_Lines;
    return mesh;
}

function R3D_MeshData
R3D_MakeBoxEdges(Arena *arena, F32 width, F32 height, F32 depth)
{
    R3D_MeshData mesh = {};
    mesh.topology = R3D_Topology_Lines;
    mesh.vertex_count = 8;
    mesh.index_count = 24;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, mesh.index_count);

    F32 hx = width * 0.5f;
    F32 hy = height * 0.5f;
    F32 hz = depth * 0.5f;
    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);

    for(U32 corner = 0; corner < 8; corner += 1)
    {
        F32 x = (corner & 1u) ? hx : -hx;
        F32 y = (corner & 2u) ? hy : -hy;
        F32 z = (corner & 4u) ? hz : -hz;
        mesh.vertices[corner] = R3D_LineVertex(V3(x, y, z), white);
    }

    U32 out = 0;
    for(U32 corner = 0; corner < 8; corner += 1)
    {
        B8 has_x_edge = (corner & 1u) == 0;
        if(has_x_edge)
        {
            mesh.indices[out++] = (U16)corner;
            mesh.indices[out++] = (U16)(corner | 1u);
        }
        B8 has_y_edge = (corner & 2u) == 0;
        if(has_y_edge)
        {
            mesh.indices[out++] = (U16)corner;
            mesh.indices[out++] = (U16)(corner | 2u);
        }
        B8 has_z_edge = (corner & 4u) == 0;
        if(has_z_edge)
        {
            mesh.indices[out++] = (U16)corner;
            mesh.indices[out++] = (U16)(corner | 4u);
        }
    }
    return mesh;
}

#define R3D_WELD_EPSILON_SQ 0.00000001f // 1e-4 units

function U32
R3D_WeldMapVertex(const R3D_MeshData *mesh, U32 input_index,
                  R3D_Vertex *welded, U32 *welded_count, U32 welded_cap,
                  U32 *vertex_map)
{
    U32 mapped = vertex_map[input_index];
    if(mapped != U32_Max)
    {
        return mapped;
    }

    const R3D_Vertex *source = &mesh->vertices[input_index];
    for(U32 i = 0; i < *welded_count; i += 1)
    {
        F32 dx = welded[i].x - source->x;
        F32 dy = welded[i].y - source->y;
        F32 dz = welded[i].z - source->z;
        F32 dist_sq = dx * dx + dy * dy + dz * dz;
        B8 same_position = dist_sq <= R3D_WELD_EPSILON_SQ;
        if(same_position)
        {
            vertex_map[input_index] = i;
            return i;
        }
    }

    B8 has_capacity = *welded_count < welded_cap;
    if(!has_capacity)
    {
        return U32_Max;
    }

    U32 new_index = *welded_count;
    Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    welded[new_index] = R3D_LineVertex(V3(source->x, source->y, source->z), white);
    *welded_count += 1;
    vertex_map[input_index] = new_index;
    return new_index;
}

typedef struct R3D_EdgeRec
{
    U32 u;
    U32 v;
    Vec3F32 normal;
} R3D_EdgeRec;

function int
R3D_EdgeRecCompare(const void *a, const void *b)
{
    const R3D_EdgeRec *ea = (const R3D_EdgeRec *)a;
    const R3D_EdgeRec *eb = (const R3D_EdgeRec *)b;
    if(ea->u < eb->u) return -1;
    if(ea->u > eb->u) return 1;
    if(ea->v < eb->v) return -1;
    if(ea->v > eb->v) return 1;
    return 0;
}

function void
R3D_EdgeRecSet(R3D_EdgeRec *rec, U32 a, U32 b, Vec3F32 normal)
{
    if(a < b)
    {
        rec->u = a;
        rec->v = b;
    }
    else
    {
        rec->u = b;
        rec->v = a;
    }
    rec->normal = normal;
}

function R3D_MeshData
R3D_MakeEdges(Arena *arena, const R3D_MeshData *mesh, F32 threshold_degrees)
{
    R3D_MeshData result = R3D_EmptyLinesMesh();

    B8 has_mesh = mesh != null;
    B8 has_triangle_topology = has_mesh && mesh->topology == R3D_Topology_Triangles;
    B8 index_count_valid = has_triangle_topology && R3D_TopologyIsValid(mesh->topology, mesh->index_count);
    B8 has_data = index_count_valid && mesh->vertices != null && mesh->indices != null &&
                  mesh->vertex_count > 0;
    if(!has_data)
    {
        return result;
    }

    if(threshold_degrees < 0.0f) threshold_degrees = 0.0f;
    if(threshold_degrees > 180.0f) threshold_degrees = 180.0f;
    F32 threshold_dot = cosf(DegToRad(threshold_degrees));

    U32 tri_count = mesh->index_count / 3u;
    if(tri_count == 0 || tri_count > (U32_Max / 3u))
    {
        return result;
    }
    U32 max_vertices = mesh->vertex_count < 65536u ? mesh->vertex_count : 65536u;
    if(max_vertices == 0)
    {
        return result;
    }
    U32 max_edges = tri_count * 3u;

    U32 *vertex_map = PushArray(arena, U32, mesh->vertex_count);
    for(U32 i = 0; i < mesh->vertex_count; i += 1)
    {
        vertex_map[i] = U32_Max;
    }
    R3D_Vertex *welded = PushArrayZero(arena, R3D_Vertex, max_vertices);
    U32 welded_count = 0;
    R3D_EdgeRec *edges = PushArray(arena, R3D_EdgeRec, max_edges);
    U32 edge_rec_count = 0;
    B8 weld_overflow = false;

    for(U32 t = 0; t < tri_count; t += 1)
    {
        U16 ia = mesh->indices[t * 3u + 0u];
        U16 ib = mesh->indices[t * 3u + 1u];
        U16 ic = mesh->indices[t * 3u + 2u];
        B8 indices_valid = (U32)ia < mesh->vertex_count &&
                           (U32)ib < mesh->vertex_count &&
                           (U32)ic < mesh->vertex_count;
        if(!indices_valid)
        {
            continue;
        }

        U32 wa = R3D_WeldMapVertex(mesh, ia, welded, &welded_count, max_vertices, vertex_map);
        U32 wb = R3D_WeldMapVertex(mesh, ib, welded, &welded_count, max_vertices, vertex_map);
        U32 wc = R3D_WeldMapVertex(mesh, ic, welded, &welded_count, max_vertices, vertex_map);
        B8 weld_ok = wa != U32_Max && wb != U32_Max && wc != U32_Max;
        if(!weld_ok)
        {
            weld_overflow = true;
            break;
        }

        B8 distinct = wa != wb && wb != wc && wc != wa;
        if(!distinct)
        {
            continue;
        }

        Vec3F32 pa = V3(welded[wa].x, welded[wa].y, welded[wa].z);
        Vec3F32 pb = V3(welded[wb].x, welded[wb].y, welded[wb].z);
        Vec3F32 pc = V3(welded[wc].x, welded[wc].y, welded[wc].z);
        Vec3F32 cross = Vec3F32_Cross(Vec3F32_Sub(pb, pa), Vec3F32_Sub(pc, pa));
        F32 area2 = Vec3F32_Length(cross);
        B8 degenerate = area2 <= 0.000000001f;
        if(degenerate)
        {
            continue;
        }
        Vec3F32 normal = Vec3F32_Scale(cross, 1.0f / area2);

        R3D_EdgeRecSet(&edges[edge_rec_count++], wa, wb, normal);
        R3D_EdgeRecSet(&edges[edge_rec_count++], wb, wc, normal);
        R3D_EdgeRecSet(&edges[edge_rec_count++], wc, wa, normal);
    }

    if(weld_overflow || edge_rec_count == 0)
    {
        return result;
    }

    qsort(edges, edge_rec_count, sizeof(R3D_EdgeRec), R3D_EdgeRecCompare);

    U16 *out_indices = PushArray(arena, U16, edge_rec_count * 2u);
    U32 out_count = 0;
    U32 i = 0;
    while(i < edge_rec_count)
    {
        U32 j = i + 1u;
        while(j < edge_rec_count && edges[j].u == edges[i].u && edges[j].v == edges[i].v)
        {
            j += 1u;
        }

        U32 face_count = j - i;
        B8 emit = false;
        if(face_count == 1u || face_count > 2u)
        {
            emit = true;
        }
        else
        {
            F32 dot = Clamp(-1.0f, Vec3F32_Dot(edges[i].normal, edges[i + 1u].normal), 1.0f);
            B8 angle_exceeds_threshold = dot <= threshold_dot;
            if(angle_exceeds_threshold)
            {
                emit = true;
            }
        }

        if(emit)
        {
            out_indices[out_count++] = (U16)edges[i].u;
            out_indices[out_count++] = (U16)edges[i].v;
        }
        i = j;
    }

    if(out_count == 0)
    {
        return result;
    }

    result.vertices = welded;
    result.vertex_count = welded_count;
    result.indices = out_indices;
    result.index_count = out_count;
    return result;
}

function R3D_MeshData
R3D_MakeWireframe(Arena *arena, const R3D_MeshData *mesh)
{
    R3D_MeshData result = R3D_EmptyLinesMesh();

    B8 has_mesh = mesh != null;
    B8 has_triangle_topology = has_mesh && mesh->topology == R3D_Topology_Triangles;
    B8 index_count_valid = has_triangle_topology && R3D_TopologyIsValid(mesh->topology, mesh->index_count);
    B8 has_data = index_count_valid && mesh->vertices != null && mesh->indices != null &&
                  mesh->vertex_count > 0;
    if(!has_data)
    {
        return result;
    }

    U32 tri_count = mesh->index_count / 3u;
    if(tri_count == 0 || tri_count > (U32_Max / 3u))
    {
        return result;
    }
    U32 max_vertices = mesh->vertex_count < 65536u ? mesh->vertex_count : 65536u;
    if(max_vertices == 0)
    {
        return result;
    }
    U32 max_edges = tri_count * 3u;

    U32 *vertex_map = PushArray(arena, U32, mesh->vertex_count);
    for(U32 i = 0; i < mesh->vertex_count; i += 1)
    {
        vertex_map[i] = U32_Max;
    }
    R3D_Vertex *welded = PushArrayZero(arena, R3D_Vertex, max_vertices);
    U32 welded_count = 0;
    R3D_EdgeRec *edges = PushArray(arena, R3D_EdgeRec, max_edges);
    U32 edge_rec_count = 0;
    B8 weld_overflow = false;
    Vec3F32 unused_normal = V3(0.0f, 1.0f, 0.0f);

    for(U32 t = 0; t < tri_count; t += 1)
    {
        U16 ia = mesh->indices[t * 3u + 0u];
        U16 ib = mesh->indices[t * 3u + 1u];
        U16 ic = mesh->indices[t * 3u + 2u];
        B8 indices_valid = (U32)ia < mesh->vertex_count &&
                           (U32)ib < mesh->vertex_count &&
                           (U32)ic < mesh->vertex_count;
        if(!indices_valid)
        {
            continue;
        }

        U32 wa = R3D_WeldMapVertex(mesh, ia, welded, &welded_count, max_vertices, vertex_map);
        U32 wb = R3D_WeldMapVertex(mesh, ib, welded, &welded_count, max_vertices, vertex_map);
        U32 wc = R3D_WeldMapVertex(mesh, ic, welded, &welded_count, max_vertices, vertex_map);
        B8 weld_ok = wa != U32_Max && wb != U32_Max && wc != U32_Max;
        if(!weld_ok)
        {
            weld_overflow = true;
            break;
        }

        B8 distinct = wa != wb && wb != wc && wc != wa;
        if(!distinct)
        {
            continue;
        }

        Vec3F32 pa = V3(welded[wa].x, welded[wa].y, welded[wa].z);
        Vec3F32 pb = V3(welded[wb].x, welded[wb].y, welded[wb].z);
        Vec3F32 pc = V3(welded[wc].x, welded[wc].y, welded[wc].z);
        Vec3F32 cross = Vec3F32_Cross(Vec3F32_Sub(pb, pa), Vec3F32_Sub(pc, pa));
        F32 area2 = Vec3F32_Length(cross);
        B8 degenerate = area2 <= 0.000000001f;
        if(degenerate)
        {
            continue;
        }

        R3D_EdgeRecSet(&edges[edge_rec_count++], wa, wb, unused_normal);
        R3D_EdgeRecSet(&edges[edge_rec_count++], wb, wc, unused_normal);
        R3D_EdgeRecSet(&edges[edge_rec_count++], wc, wa, unused_normal);
    }

    if(weld_overflow || edge_rec_count == 0)
    {
        return result;
    }

    qsort(edges, edge_rec_count, sizeof(R3D_EdgeRec), R3D_EdgeRecCompare);

    U16 *out_indices = PushArray(arena, U16, edge_rec_count * 2u);
    U32 out_count = 0;
    U32 i = 0;
    while(i < edge_rec_count)
    {
        out_indices[out_count++] = (U16)edges[i].u;
        out_indices[out_count++] = (U16)edges[i].v;
        U32 j = i + 1u;
        while(j < edge_rec_count && edges[j].u == edges[i].u && edges[j].v == edges[i].v)
        {
            j += 1u;
        }
        i = j;
    }

    result.vertices = welded;
    result.vertex_count = welded_count;
    result.indices = out_indices;
    result.index_count = out_count;
    return result;
}

function R3D_MeshData
R3D_MakeGrid(Arena *arena, F32 half_extent, U32 divisions, Vec4F32 line_color, Vec4F32 axis_color)
{
    R3D_MeshData mesh = {};
    mesh.topology = R3D_Topology_Lines;
    if(divisions < 1u) divisions = 1u;
    if(divisions > 256u) divisions = 256u;

    U32 lines_per_axis = divisions + 1u;
    mesh.vertex_count = 4u * lines_per_axis;
    mesh.index_count = mesh.vertex_count;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, mesh.index_count);

    U32 v = 0;
    for(U32 i = 0; i < lines_per_axis; i += 1)
    {
        F32 t = (F32)i / (F32)divisions;
        F32 coord = -half_extent + 2.0f * half_extent * t;
        B8 even_divisions = (divisions % 2u) == 0u;
        B8 is_center = even_divisions && i == (divisions / 2u);
        Vec4F32 color = is_center ? axis_color : line_color;

        // Line along Z at x = coord.
        mesh.vertices[v] = R3D_LineVertex(V3(coord, 0.0f, -half_extent), color);
        mesh.indices[v] = (U16)v;
        v += 1u;
        mesh.vertices[v] = R3D_LineVertex(V3(coord, 0.0f, half_extent), color);
        mesh.indices[v] = (U16)v;
        v += 1u;

        // Line along X at z = coord.
        mesh.vertices[v] = R3D_LineVertex(V3(-half_extent, 0.0f, coord), color);
        mesh.indices[v] = (U16)v;
        v += 1u;
        mesh.vertices[v] = R3D_LineVertex(V3(half_extent, 0.0f, coord), color);
        mesh.indices[v] = (U16)v;
        v += 1u;
    }
    return mesh;
}

function R3D_MeshData
R3D_MakeAxes(Arena *arena, F32 length)
{
    R3D_MeshData mesh = R3D_EmptyLinesMesh();
    if(length <= 0.0f)
    {
        return mesh;
    }

    mesh.vertex_count = 6;
    mesh.index_count = 6;
    mesh.vertices = PushArrayZero(arena, R3D_Vertex, mesh.vertex_count);
    mesh.indices = PushArray(arena, U16, mesh.index_count);

    Vec4F32 red = V4(1.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 green = V4(0.0f, 1.0f, 0.0f, 1.0f);
    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    Vec3F32 origin = V3(0.0f, 0.0f, 0.0f);

    mesh.vertices[0] = R3D_LineVertex(origin, red);
    mesh.vertices[1] = R3D_LineVertex(V3(length, 0.0f, 0.0f), red);
    mesh.vertices[2] = R3D_LineVertex(origin, green);
    mesh.vertices[3] = R3D_LineVertex(V3(0.0f, length, 0.0f), green);
    mesh.vertices[4] = R3D_LineVertex(origin, blue);
    mesh.vertices[5] = R3D_LineVertex(V3(0.0f, 0.0f, length), blue);

    for(U32 i = 0; i < mesh.index_count; i += 1)
    {
        mesh.indices[i] = (U16)i;
    }
    return mesh;
}

// CPU ray/triangle pick against a mesh's triangles (double-sided, nearest
// positive t). The ray is transformed into the mesh's local space by the
// inverse model matrix without renormalizing its direction, so the returned t
// stays in world-ray parameter units. Invalid meshes, line topologies,
// singular models and degenerate rays return false. out_t may be null.
function B8
R3D_RaycastMesh(const R3D_MeshData *mesh, Mat4F32 model, Ray3F32 ray, F32 *out_t)
{
    B8 has_mesh = mesh != null;
    if(!has_mesh)
    {
        return false;
    }
    B8 is_triangles = mesh->topology == R3D_Topology_Triangles;
    B8 has_vertices = mesh->vertices != null && mesh->vertex_count > 0;
    B8 has_valid_indices = mesh->indices != null &&
                           R3D_TopologyIsValid(mesh->topology, mesh->index_count);
    B8 mesh_valid = is_triangles && has_vertices && has_valid_indices;
    if(!mesh_valid)
    {
        return false;
    }

    F32 dir_len_sq = Vec3F32_Dot(ray.direction, ray.direction);
    B8 ray_valid = dir_len_sq > 0.0000000001f;
    if(!ray_valid)
    {
        return false;
    }

    Mat4F32 inv_model = {};
    B8 invertible = Mat4F32_Inverse(model, &inv_model);
    if(!invertible)
    {
        return false;
    }

    Ray3F32 local_ray;
    local_ray.origin = Mat4F32_TransformPoint(inv_model, ray.origin);
    local_ray.direction = Mat4F32_TransformDirection(inv_model, ray.direction);

    F32 best_t = 1.0e30f;
    B8 hit = false;
    U32 tri_count = mesh->index_count / 3u;
    for(U32 tri = 0; tri < tri_count; tri += 1)
    {
        U16 ia = mesh->indices[tri * 3u + 0u];
        U16 ib = mesh->indices[tri * 3u + 1u];
        U16 ic = mesh->indices[tri * 3u + 2u];
        B8 indices_in_range = (U32)ia < mesh->vertex_count &&
                              (U32)ib < mesh->vertex_count &&
                              (U32)ic < mesh->vertex_count;
        if(!indices_in_range)
        {
            continue;
        }

        R3D_Vertex va = mesh->vertices[ia];
        R3D_Vertex vb = mesh->vertices[ib];
        R3D_Vertex vc = mesh->vertices[ic];
        Vec3F32 a = V3(va.x, va.y, va.z);
        Vec3F32 b = V3(vb.x, vb.y, vb.z);
        Vec3F32 c = V3(vc.x, vc.y, vc.z);

        F32 triangle_t = 0.0f;
        B8 triangle_hit = Ray3F32_IntersectTriangle(local_ray, a, b, c, &triangle_t);
        B8 closer = triangle_hit && triangle_t < best_t;
        if(closer)
        {
            best_t = triangle_t;
            hit = true;
        }
    }

    if(hit && out_t)
    {
        *out_t = best_t;
    }
    return hit;
}
