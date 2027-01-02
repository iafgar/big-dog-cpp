#pragma once

// Minimal 3D demo: procedural checker-textured cube, lit sphere and ground
// plane rendered through the R3D pipeline behind the UI. Includes three
// orbiting colored point lights and a Perlin noise texture that modulates
// surface colors.

#include "../noise.h"

#define DEMO3D_FIXED_STEP (1.0f / 60.0f)

#define DEMO3D_ORBIT_SPEED        0.16f
#define DEMO3D_ORBIT_SENSITIVITY  0.006f
#define DEMO3D_PAN_SENSITIVITY    0.0015f
#define DEMO3D_PITCH_MIN         (-1.4f)
#define DEMO3D_PITCH_MAX          1.4f
#define DEMO3D_DISTANCE_MIN       1.5f
#define DEMO3D_DISTANCE_MAX       30.0f
#define DEMO3D_FOV_DEGREES        50.0f
#define DEMO3D_NEAR_PLANE         0.1f
#define DEMO3D_FAR_PLANE          100.0f
#define DEMO3D_DEFAULT_TARGET_Y  (-0.35f)
#define DEMO3D_DEFAULT_RADIUS     7.4f
#define DEMO3D_DEFAULT_EYE_Y      3.2f

typedef enum Demo3DDragMode
{
    Demo3DDrag_None = 0,
    Demo3DDrag_Orbit = 1,
    Demo3DDrag_Pan = 2,
} Demo3DDragMode;

typedef struct Demo3DState
{
    R3D_GPUMesh box;
    R3D_GPUMesh plane;
    R3D_GPUMesh sphere;
    R3D_GPUMesh grid;
    R3D_GPUMesh axes;
    R3D_GPUMesh box_edges;
    R3D_GPUMesh box_wireframe;
    R3D_MeshData cpu_box;
    R3D_MeshData cpu_plane;
    R3D_MeshData cpu_sphere;
    R_Texture checker;
    R_Texture noise;
    GLTF_Model tree_model;
    GLTF_Model elephant_model;
    R3D_GPUMesh *tree_meshes;
    R_Texture *tree_textures;
    R3D_GPUMesh *elephant_meshes;
    R_Texture *elephant_textures;
    B32 tree_loaded;
    B32 elephant_loaded;
    B32 elephant_walk;
    B32 elephant_skin_ready;
    S32 elephant_anim_index;
    U32 elephant_skin_index;
    U32 elephant_skinned_mesh_index;
    GLTF_Pose elephant_pose;
    Mat4F32 *elephant_joint_matrices;
    R3D_Vertex *elephant_skinned_vertices;
    B32 animating;
    B32 use_noise;
    B32 use_point_lights;
    B32 use_specular;
    B32 use_normal_debug;
    B32 use_fog;
    B32 show_grid;
    B32 show_axes;
    B32 show_edges;
    B32 show_wireframe;
    F32 sim_time;
    F32 accumulator;

    // Orbit camera state: eye = target + spherical offset(yaw, pitch, distance).
    Vec3F32 cam_target;
    F32 cam_yaw;
    F32 cam_pitch;
    F32 cam_distance;
    B32 cam_auto_orbit;
    Demo3DDragMode cam_drag_mode;
    Vec2F32 cam_last_mouse;
    B32 left_press_pending;
    B32 left_press_moved;
    Vec2F32 left_press_mouse;
    B32 pick_pending;
    F32 pick_ndc_x;
    F32 pick_ndc_y;

    // Picking result (updated only on click in the 3D content area).
    const char *selected_name;
    B32 has_selection;
    Vec3F32 selection_point;
    F32 selection_distance;

    // Scene graph nodes for the demo objects (indices stay valid on growth).
    Scene3D_Scene scene;
    S32 grid_node;
    S32 axes_node;
    S32 sphere_node;
    S32 cube_node;
    S32 box_edges_node;
    S32 box_wireframe_node;
    S32 light_nodes[3];
    S32 selection_node;
} Demo3DState;

global_var Demo3DState g_demo3d;

function void
Demo3D_CreateGPUMesh(R3D_MeshData *data, R3D_GPUMesh *out, const char *label)
{
    ErrorStatus err = {};
    B8 created = R3D_GPUMeshCreate(data, out, &err);
    if(!created)
    {
        ErrorStatus_AddContext(&err, "Demo3D_Init: %s", label);
        ErrorStatus_Report(&err);
        Log_WriteF(LogLevel_Warn, "[demo3d] GPU mesh creation failed: %s", label);
    }
}

function void
Demo3D_LoadModel(Arena *arena, const char *relative_path, GLTF_Model *model,
                 R3D_GPUMesh **out_meshes, R_Texture **out_textures, B32 *loaded)
{
    *out_meshes = null;
    *out_textures = null;
    *loaded = false;

    char path[MAX_PATH];
    Platform_Path(path, sizeof(path), relative_path);
    ErrorStatus err = {};
    B8 glb_loaded = GLTF_LoadFile(arena, String8_FromCString(path), model, &err);
    if(!glb_loaded)
    {
        ErrorStatus_AddContext(&err, "Demo3D_LoadModel");
        ErrorStatus_Report(&err);
        Log_WriteF(LogLevel_Warn, "[demo3d] no se pudo cargar %s", relative_path);
        return;
    }

    U32 mesh_count = model->mesh_count;
    R3D_GPUMesh *gpu_meshes = PushArrayZero(arena, R3D_GPUMesh, mesh_count);
    R_Texture *textures = PushArrayZero(arena, R_Texture, mesh_count);

    B8 gpu_ok = true;
    for(U32 i = 0; i < mesh_count; i += 1)
    {
        const GLTF_Mesh *mesh = &model->meshes[i];
        B8 skinned_mesh = mesh->skinned != 0 && mesh->skin_vertices != null;
        B8 model_has_skin_and_animation = model->skin_count > 0 && model->animation_count > 0;
        B8 use_dynamic_vertices = skinned_mesh && model_has_skin_and_animation;
        R3D_MeshUsage usage = use_dynamic_vertices
                                  ? R3D_MeshUsage_DynamicVertex
                                  : R3D_MeshUsage_Static;
        ErrorStatus mesh_err = {};
        B8 mesh_created = R3D_GPUMeshCreateEx(&mesh->data, usage, &gpu_meshes[i], &mesh_err);
        if(!mesh_created)
        {
            ErrorStatus_AddContext(&mesh_err, "Demo3D_LoadModel: GPU mesh %u", (unsigned)i);
            ErrorStatus_Report(&mesh_err);
            Log_WriteF(LogLevel_Warn, "[demo3d] GPU mesh %u failed for %s",
                       (unsigned)i, relative_path);
            gpu_ok = false;
            break;
        }

        B8 has_embedded_image = mesh->has_base_color_texture &&
                                mesh->base_color_image_bytes != null &&
                                mesh->base_color_image_size > 0;
        if(has_embedded_image)
        {
            R_TextureOptions tex_options = GLTF_TextureOptions(&mesh->base_color_sampler);
            ErrorStatus tex_err = {};
            B8 texture_created = R_TextureFromImageMemoryEx(
                mesh->base_color_image_bytes, mesh->base_color_image_size,
                tex_options, &textures[i], &tex_err);
            if(!texture_created)
            {
                ErrorStatus_AddContext(&tex_err, "Demo3D_LoadModel: texture %u", (unsigned)i);
                ErrorStatus_Report(&tex_err);
                Log_WriteF(LogLevel_Warn, "[demo3d] texture %u failed for %s",
                           (unsigned)i, relative_path);
            }
        }
    }

    if(!gpu_ok)
    {
        for(U32 i = 0; i < mesh_count; i += 1)
        {
            R3D_GPUMeshRelease(&gpu_meshes[i]);
            R_TextureRelease(&textures[i]);
        }
        return;
    }

    *out_meshes = gpu_meshes;
    *out_textures = textures;
    *loaded = true;
}

function R3D_Material
Demo3D_MakeGLTFMaterial(const GLTF_Mesh *mesh, R_Texture *textures, U32 texture_index)
{
    B8 has_texture = textures != null && textures[texture_index].srv != null;

    R3D_Material mat = {};
    mat.color = mesh->base_color;
    mat.flags = R3D_MaterialFlag_LinearColor;
    if(mesh->unlit)
    {
        mat.flags |= R3D_MaterialFlag_Unlit;
    }
    if(mesh->double_sided)
    {
        mat.flags |= R3D_MaterialFlag_DoubleSided;
    }
    if(has_texture)
    {
        mat.flags |= R3D_MaterialFlag_Textured;
        mat.texture = &textures[texture_index];
    }
    if(mesh->alpha_mode == GLTF_AlphaMode_Mask)
    {
        mat.flags |= R3D_MaterialFlag_AlphaTest;
        mat.alpha_cutoff = mesh->alpha_cutoff;
    }
    else if(mesh->alpha_mode == GLTF_AlphaMode_Blend)
    {
        mat.flags |= R3D_MaterialFlag_Transparent;
    }
    if(mesh->has_emissive)
    {
        mat.flags |= R3D_MaterialFlag_Emissive;
        mat.emissive = mesh->emissive;
        mat.emissive_intensity = 1.0f; // strength already folded into mesh->emissive
    }
    return mat;
}

function S32
Demo3D_AddSceneNode(S32 parent, Vec3F32 translation, QuatF32 rotation,
                    Vec3F32 scale, String8 name)
{
    S32 index = Scene3D_AddNode(&g_demo3d.scene, parent, translation, rotation,
                                scale, name);
    if(index < 0)
    {
        Log_WriteF(LogLevel_Warn, "[demo3d] no se pudo agregar nodo de escena");
    }
    return index;
}

function void
Demo3D_ClampCamera(void)
{
    g_demo3d.cam_pitch = Clamp(DEMO3D_PITCH_MIN, g_demo3d.cam_pitch, DEMO3D_PITCH_MAX);
    g_demo3d.cam_distance = Clamp(DEMO3D_DISTANCE_MIN, g_demo3d.cam_distance, DEMO3D_DISTANCE_MAX);
}

// Restores the deterministic default view: same yaw/eye as the original
// hardcoded orbit camera at sim_time = 0, with auto-orbit enabled.
function void
Demo3D_ResetCamera(void)
{
    g_demo3d.cam_target = V3(0.0f, DEMO3D_DEFAULT_TARGET_Y, 0.0f);
    g_demo3d.cam_yaw = 0.55f;
    F32 eye_offset_y = DEMO3D_DEFAULT_EYE_Y - DEMO3D_DEFAULT_TARGET_Y;
    g_demo3d.cam_pitch = atan2f(eye_offset_y, DEMO3D_DEFAULT_RADIUS);
    g_demo3d.cam_distance = sqrtf(DEMO3D_DEFAULT_RADIUS * DEMO3D_DEFAULT_RADIUS +
                                  eye_offset_y * eye_offset_y);
    g_demo3d.cam_auto_orbit = true;
    g_demo3d.cam_drag_mode = Demo3DDrag_None;
    Demo3D_ClampCamera();
}

function Camera3DF32
Demo3D_MakeCamera(void)
{
    F32 auto_yaw = g_demo3d.cam_auto_orbit ? g_demo3d.sim_time * DEMO3D_ORBIT_SPEED : 0.0f;
    F32 yaw = g_demo3d.cam_yaw + auto_yaw;
    F32 pitch = Clamp(DEMO3D_PITCH_MIN, g_demo3d.cam_pitch, DEMO3D_PITCH_MAX);
    F32 distance = Clamp(DEMO3D_DISTANCE_MIN, g_demo3d.cam_distance, DEMO3D_DISTANCE_MAX);
    F32 cos_pitch = cosf(pitch);
    F32 sin_pitch = sinf(pitch);
    Vec3F32 offset = V3(sinf(yaw) * cos_pitch * distance,
                        sin_pitch * distance,
                        cosf(yaw) * cos_pitch * distance);
    Vec3F32 eye = Vec3F32_Add(g_demo3d.cam_target, offset);

    Camera3DF32 cam = Camera3DF32_MakePerspective(
        eye, g_demo3d.cam_target, V3(0.0f, 1.0f, 0.0f),
        DegToRad(DEMO3D_FOV_DEGREES), Render_TargetAspect(),
        DEMO3D_NEAR_PLANE, DEMO3D_FAR_PLANE);
    return cam;
}

function void
Demo3D_Init(Arena *arena)
{
    g_demo3d = {};
    g_demo3d.animating = true;
    g_demo3d.use_noise = true;
    g_demo3d.use_point_lights = true;
    g_demo3d.use_specular = true;
    g_demo3d.use_normal_debug = false;
    g_demo3d.use_fog = false;
    g_demo3d.show_grid = true;
    g_demo3d.show_axes = true;
    g_demo3d.show_edges = false;
    g_demo3d.show_wireframe = false;
    g_demo3d.elephant_walk = true;
    g_demo3d.elephant_skinned_mesh_index = U32_Max;
    g_demo3d.selected_name = "Nada";
    Demo3D_ResetCamera();

    g_demo3d.cpu_box = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&g_demo3d.cpu_box, &g_demo3d.box, "box");
    g_demo3d.cpu_plane = R3D_MakePlane(arena, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&g_demo3d.cpu_plane, &g_demo3d.plane, "plane");
    g_demo3d.cpu_sphere = R3D_MakeSphere(arena, 1.0f, 32, 16);
    Demo3D_CreateGPUMesh(&g_demo3d.cpu_sphere, &g_demo3d.sphere, "sphere");

    R3D_MeshData grid_data = R3D_MakeGrid(arena, 8.0f, 16,
                                           V4(0.26f, 0.30f, 0.36f, 1.0f),
                                           V4(0.22f, 0.45f, 0.62f, 1.0f));
    Demo3D_CreateGPUMesh(&grid_data, &g_demo3d.grid, "grid");
    R3D_MeshData axes_data = R3D_MakeAxes(arena, 1.2f);
    Demo3D_CreateGPUMesh(&axes_data, &g_demo3d.axes, "axes");
    R3D_MeshData box_edges_data = R3D_MakeBoxEdges(arena, 1.0f, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&box_edges_data, &g_demo3d.box_edges, "box edges");
    R3D_MeshData box_wireframe_data = R3D_MakeWireframe(arena, &g_demo3d.cpu_box);
    Demo3D_CreateGPUMesh(&box_wireframe_data, &g_demo3d.box_wireframe, "box wireframe");

    // 8x8 checker, sRGB texture with nearest sampling so the 3D UV orientation
    // is easy to see.
    const U32 size = 64;
    const U32 cell = 8;
    U8 *pixels = PushArray(arena, U8, size * size * 4);
    for(U32 y = 0; y < size; y += 1)
    {
        for(U32 x = 0; x < size; x += 1)
        {
            B32 alt = ((x / cell) + (y / cell)) & 1;
            U8 r = alt ? 232 : 46;
            U8 g = alt ? 234 : 108;
            U8 b = alt ? 240 : 196;
            U32 p = (y * size + x) * 4;
            pixels[p + 0] = r;
            pixels[p + 1] = g;
            pixels[p + 2] = b;
            pixels[p + 3] = 255;
        }
    }

    ErrorStatus err = {};
    if(!R_TextureFromPixels(pixels, size, size, true, &g_demo3d.checker, &err))
    {
        ErrorStatus_AddContext(&err, "Demo3D_Init");
        ErrorStatus_Report(&err);
        Log_WriteF(LogLevel_Warn, "[demo3d] checker texture creation failed; cube uses vertex color only");
    }

    // Tileable Perlin fbm texture: raw linear data, sampled linear with repeat
    // wrap by the 3D shader (no sRGB decode, no mips).
    const U32 noise_size = 128;
    U8 *noise_pixels = PushArray(arena, U8, noise_size * noise_size * 4);
    Perlin_MakeTextureRGBA8(noise_pixels, noise_size, noise_size, 8, 1337);
    R_TextureOptions noise_options = {};
    noise_options.min_filter = R_TextureFilter_Linear;
    noise_options.mag_filter = R_TextureFilter_Linear;
    noise_options.mip_filter = R_TextureMipFilter_Linear;
    noise_options.wrap_u = R_TextureWrap_Repeat;
    noise_options.wrap_v = R_TextureWrap_Repeat;
    noise_options.color_space = R_TextureColorSpace_Linear;
    noise_options.generate_mipmaps = false;
    ErrorStatus noise_err = {};
    if(!R_TextureFromPixelsEx(noise_pixels, noise_size, noise_size, noise_options,
                              &g_demo3d.noise, &noise_err))
    {
        ErrorStatus_AddContext(&noise_err, "Demo3D_Init");
        ErrorStatus_Report(&noise_err);
        Log_WriteF(LogLevel_Warn, "[demo3d] noise texture creation failed; noise modulation disabled");
    }

    Demo3D_LoadModel(arena, "..\\assets\\models\\tree.glb",
                     &g_demo3d.tree_model,
                     &g_demo3d.tree_meshes,
                     &g_demo3d.tree_textures,
                     &g_demo3d.tree_loaded);
    Demo3D_LoadModel(arena, "..\\assets\\models\\elephant.glb",
                     &g_demo3d.elephant_model,
                     &g_demo3d.elephant_meshes,
                     &g_demo3d.elephant_textures,
                     &g_demo3d.elephant_loaded);

    g_demo3d.elephant_walk = true;
    if(g_demo3d.elephant_loaded)
    {
        const GLTF_Model *model = &g_demo3d.elephant_model;
        U32 skinned_mesh_index = U32_Max;
        for(U32 i = 0; i < model->mesh_count; i += 1)
        {
            const GLTF_Mesh *mesh = &model->meshes[i];
            B8 candidate = mesh->skinned && mesh->skin_vertices != null &&
                           mesh->skin_index < model->skin_count;
            if(candidate)
            {
                skinned_mesh_index = i;
                break;
            }
        }

        B8 has_skinned_mesh = skinned_mesh_index != U32_Max;
        B8 has_skin_and_animation = model->skin_count > 0 && model->animation_count > 0;
        if(has_skinned_mesh && has_skin_and_animation)
        {
            g_demo3d.elephant_skinned_mesh_index = skinned_mesh_index;
            const GLTF_Mesh *mesh = &model->meshes[skinned_mesh_index];
            U32 skin_index = mesh->skin_index;
            const GLTF_Skin *skin = &model->skins[skin_index];
            g_demo3d.elephant_anim_index = GLTF_FindAnimation(model, S("Walk"));
            if(g_demo3d.elephant_anim_index < 0)
            {
                g_demo3d.elephant_anim_index = 0;
            }
            g_demo3d.elephant_skin_index = skin_index;
            g_demo3d.elephant_pose = GLTF_PoseAlloc(arena, model);

            U32 node_count = model->node_count;
            B8 pose_ok = g_demo3d.elephant_pose.node_count == node_count &&
                         (node_count == 0 || g_demo3d.elephant_pose.order != null);
            U32 joint_count = skin->joint_count;
            U32 vertex_count = mesh->data.vertex_count;
            B8 counts_ok = pose_ok && joint_count > 0 && vertex_count > 0;
            if(counts_ok)
            {
                g_demo3d.elephant_joint_matrices =
                    PushArrayZero(arena, Mat4F32, joint_count);
                g_demo3d.elephant_skinned_vertices =
                    PushArrayZero(arena, R3D_Vertex, vertex_count);
                B8 alloc_ok = g_demo3d.elephant_joint_matrices != null &&
                              g_demo3d.elephant_skinned_vertices != null;
                if(alloc_ok)
                {
                    g_demo3d.elephant_skin_ready = true;
                }
            }
        }
        if(!g_demo3d.elephant_skin_ready)
        {
            Log_WriteF(LogLevel_Warn, "[demo3d] elephant skinning setup failed; bind pose only");
        }
    }

    Scene3D_Begin(&g_demo3d.scene, arena);
    QuatF32 identity_rot = QuatF32_Identity();

    // Ground plane.
    S32 ground_node = Demo3D_AddSceneNode(-1, V3(0.0f, -1.5f, 0.0f), identity_rot,
                                          V3(24.0f, 1.0f, 24.0f), S("Piso"));
    Scene3D_SetMesh(&g_demo3d.scene, ground_node, &g_demo3d.plane,
                    R3D_MaterialLit(V4(0.22f, 0.28f, 0.36f, 1.0f)),
                    &g_demo3d.cpu_plane);

    // Line helpers: grid and axes.
    Vec4F32 line_white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    g_demo3d.grid_node = Demo3D_AddSceneNode(-1, V3(0.0f, -1.5f, 0.0f), identity_rot,
                                             V3(1.0f, 1.0f, 1.0f), S("Grilla"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.grid_node, &g_demo3d.grid,
                    R3D_MaterialLine(line_white), null);
    g_demo3d.axes_node = Demo3D_AddSceneNode(-1, V3(0.0f, -1.49f, 0.0f), identity_rot,
                                             V3(1.0f, 1.0f, 1.0f), S("Ejes"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.axes_node, &g_demo3d.axes,
                    R3D_MaterialLine(line_white), null);

    // Imported GLB props, placed by hand for now.
    if(g_demo3d.tree_loaded)
    {
        for(U32 i = 0; i < g_demo3d.tree_model.mesh_count; i += 1)
        {
            const GLTF_Mesh *mesh = &g_demo3d.tree_model.meshes[i];
            R3D_Material mat = Demo3D_MakeGLTFMaterial(mesh, g_demo3d.tree_textures, i);
            S32 node = Demo3D_AddSceneNode(-1, V3(-2.4f, -1.5f, -0.8f), identity_rot,
                                           V3(0.42f, 0.42f, 0.42f), S("Árbol"));
            Scene3D_SetMesh(&g_demo3d.scene, node, &g_demo3d.tree_meshes[i],
                            mat, &mesh->data);
        }
    }
    if(g_demo3d.elephant_loaded)
    {
        U32 mesh_count = g_demo3d.elephant_model.mesh_count;
        R3D_MeshData *elephant_pick_meshes = PushArray(arena, R3D_MeshData, mesh_count);
        QuatF32 elephant_rot = QuatF32_FromAxisAngle(V3(0.0f, 1.0f, 0.0f), 0.45f);
        for(U32 i = 0; i < mesh_count; i += 1)
        {
            const GLTF_Mesh *mesh = &g_demo3d.elephant_model.meshes[i];
            R3D_MeshData pick_mesh = mesh->data;
            B8 use_skinned = g_demo3d.elephant_skin_ready &&
                             i == g_demo3d.elephant_skinned_mesh_index &&
                             g_demo3d.elephant_skinned_vertices != null;
            if(use_skinned)
            {
                pick_mesh.vertices = g_demo3d.elephant_skinned_vertices;
            }
            elephant_pick_meshes[i] = pick_mesh;
            R3D_Material mat = Demo3D_MakeGLTFMaterial(mesh, g_demo3d.elephant_textures, i);
            S32 node = Demo3D_AddSceneNode(-1, V3(1.8f, -1.5f, 0.2f), elephant_rot,
                                           V3(0.85f, 0.85f, 0.85f), S("Elefante"));
            Scene3D_SetMesh(&g_demo3d.scene, node, &g_demo3d.elephant_meshes[i],
                            mat, &elephant_pick_meshes[i]);
        }
    }

    // Small procedural props to keep the textured/noise path visible.
    Vec4F32 sphere_color = V4(0.95f, 0.45f, 0.18f, 1.0f);
    g_demo3d.sphere_node = Demo3D_AddSceneNode(-1, V3(0.55f, -1.05f, 1.0f),
                                               identity_rot, V3(0.45f, 0.45f, 0.45f),
                                               S("Esfera"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.sphere_node, &g_demo3d.sphere,
                    R3D_MaterialLit(sphere_color), &g_demo3d.cpu_sphere);

    g_demo3d.cube_node = Demo3D_AddSceneNode(-1, V3(-0.45f, -1.2f, 1.0f),
                                             identity_rot, V3(0.55f, 0.55f, 0.55f),
                                             S("Cubo"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.cube_node, &g_demo3d.box,
                    R3D_MaterialTexturedLit(V4(1.0f, 1.0f, 1.0f, 1.0f), &g_demo3d.checker),
                    &g_demo3d.cpu_box);

    // Box overlays are children of the cube with local scale 1.002, yielding
    // cube_world * Scale(1.002) via the hierarchy.
    Vec3F32 overlay_scale = V3(1.002f, 1.002f, 1.002f);
    g_demo3d.box_edges_node = Demo3D_AddSceneNode(g_demo3d.cube_node, V3(0.0f, 0.0f, 0.0f),
                                                  identity_rot, overlay_scale,
                                                  S("Aristas"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.box_edges_node, &g_demo3d.box_edges,
                    R3D_MaterialLine(V4(1.0f, 0.92f, 0.55f, 1.0f)), null);
    g_demo3d.box_wireframe_node = Demo3D_AddSceneNode(g_demo3d.cube_node, V3(0.0f, 0.0f, 0.0f),
                                                      identity_rot, overlay_scale,
                                                      S("Wireframe"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.box_wireframe_node, &g_demo3d.box_wireframe,
                    R3D_MaterialLine(V4(0.45f, 0.85f, 1.0f, 1.0f)), null);

    // Small unlit markers at the point light positions.
    Vec4F32 light_marker_colors[3] = {
        V4(1.00f, 0.22f, 0.16f, 1.0f),
        V4(0.20f, 1.00f, 0.30f, 1.0f),
        V4(0.25f, 0.50f, 1.00f, 1.0f),
    };
    for(U32 i = 0; i < 3; i += 1)
    {
        g_demo3d.light_nodes[i] = Demo3D_AddSceneNode(-1, V3(0.0f, 0.0f, 0.0f),
                                                      identity_rot,
                                                      V3(0.09f, 0.09f, 0.09f),
                                                      S("Luz"));
        Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.light_nodes[i], &g_demo3d.sphere,
                        R3D_MaterialUnlit(light_marker_colors[i]), null);
    }

    // Small unlit hit marker at the last clicked point (depth tested).
    g_demo3d.selection_node = Demo3D_AddSceneNode(-1, V3(0.0f, 0.0f, 0.0f),
                                                  identity_rot,
                                                  V3(0.07f, 0.07f, 0.07f),
                                                  S("Selección"));
    Scene3D_SetMesh(&g_demo3d.scene, g_demo3d.selection_node, &g_demo3d.sphere,
                    R3D_MaterialUnlit(V4(1.0f, 0.92f, 0.25f, 1.0f)), null);
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.selection_node, false);
}

function void
Demo3D_ReleaseModel(GLTF_Model *model, R3D_GPUMesh *meshes, R_Texture *textures)
{
    if(meshes)
    {
        for(U32 i = 0; i < model->mesh_count; i += 1)
        {
            R3D_GPUMeshRelease(&meshes[i]);
        }
    }
    if(textures)
    {
        for(U32 i = 0; i < model->mesh_count; i += 1)
        {
            R_TextureRelease(&textures[i]);
        }
    }
}

function void
Demo3D_Shutdown(void)
{
    R3D_GPUMeshRelease(&g_demo3d.box);
    R3D_GPUMeshRelease(&g_demo3d.plane);
    R3D_GPUMeshRelease(&g_demo3d.sphere);
    R3D_GPUMeshRelease(&g_demo3d.grid);
    R3D_GPUMeshRelease(&g_demo3d.axes);
    R3D_GPUMeshRelease(&g_demo3d.box_edges);
    R3D_GPUMeshRelease(&g_demo3d.box_wireframe);
    Demo3D_ReleaseModel(&g_demo3d.tree_model, g_demo3d.tree_meshes, g_demo3d.tree_textures);
    Demo3D_ReleaseModel(&g_demo3d.elephant_model, g_demo3d.elephant_meshes, g_demo3d.elephant_textures);
    R_TextureRelease(&g_demo3d.checker);
    R_TextureRelease(&g_demo3d.noise);
    Platform_MemZero(&g_demo3d, sizeof(g_demo3d));
}

function void
Demo3D_Update(F64 dt)
{
    if(!g_demo3d.animating)
    {
        return;
    }

    F64 clamped = dt;
    if(clamped < 0.0) clamped = 0.0;
    if(clamped > 0.25) clamped = 0.25;
    g_demo3d.accumulator += (F32)clamped;
    while(g_demo3d.accumulator >= DEMO3D_FIXED_STEP)
    {
        g_demo3d.accumulator -= DEMO3D_FIXED_STEP;
        g_demo3d.sim_time += DEMO3D_FIXED_STEP;
    }
}

// Keeps the current view continuous when cam_auto_orbit flips: disabling banks
// the accumulated auto yaw into cam_yaw; enabling subtracts it so the effective
// yaw (cam_yaw + sim_time * speed) stays where the user left it.
function void
Demo3D_SyncAutoOrbitAngle(B8 was_enabled)
{
    B8 is_enabled = g_demo3d.cam_auto_orbit != 0;
    if(was_enabled == is_enabled)
    {
        return;
    }
    F32 auto_angle = g_demo3d.sim_time * DEMO3D_ORBIT_SPEED;
    if(was_enabled)
    {
        g_demo3d.cam_yaw += auto_angle;
    }
    else
    {
        g_demo3d.cam_yaw -= auto_angle;
    }
}

function void
Demo3D_QueuePick(Vec2F32 mouse_logical)
{
    F32 ui_scale = Render_UiScale();
    F32 render_w = Max(1.0f, (F32)g_render.render_width);
    F32 render_h = Max(1.0f, (F32)g_render.render_height);
    F32 px = mouse_logical.x * ui_scale;
    F32 py = mouse_logical.y * ui_scale;
    g_demo3d.pick_pending = true;
    g_demo3d.pick_ndc_x = (px / render_w) * 2.0f - 1.0f;
    g_demo3d.pick_ndc_y = 1.0f - (py / render_h) * 2.0f;
}

// Called from App_ProcessInput with the mouse already converted to UI logical
// coordinates and the 3D content hover flag computed from the content box rect.
function void
Demo3D_ProcessInput(const HostInput *input, Vec2F32 mouse, B8 view_hovered)
{
    if(!input)
    {
        return;
    }

    if(input->focus_lost)
    {
        g_demo3d.cam_drag_mode = Demo3DDrag_None;
        g_demo3d.left_press_pending = false;
        g_demo3d.left_press_moved = false;
        g_demo3d.cam_last_mouse = mouse;
        return;
    }

    B8 has_buttons = input->mouse_down != null &&
                     input->mouse_pressed != null &&
                     input->mouse_released != null &&
                     input->mouse_button_count >= 3;
    B8 left_down = has_buttons && input->mouse_down[0] != 0;
    B8 left_pressed = has_buttons && input->mouse_pressed[0] != 0;
    B8 left_released = has_buttons && input->mouse_released[0] != 0;
    B8 right_down = has_buttons && input->mouse_down[1] != 0;
    B8 right_pressed = has_buttons && input->mouse_pressed[1] != 0;
    B8 right_released = has_buttons && input->mouse_released[1] != 0;
    B8 middle_down = has_buttons && input->mouse_down[2] != 0;
    B8 middle_pressed = has_buttons && input->mouse_pressed[2] != 0;
    B8 middle_released = has_buttons && input->mouse_released[2] != 0;

    B8 orbit_ended = g_demo3d.cam_drag_mode == Demo3DDrag_Orbit &&
                     (right_released || !right_down);
    B8 pan_ended = g_demo3d.cam_drag_mode == Demo3DDrag_Pan &&
                   (middle_released || !middle_down);
    if(orbit_ended || pan_ended)
    {
        g_demo3d.cam_drag_mode = Demo3DDrag_None;
    }

    B8 can_start_drag = view_hovered && g_demo3d.cam_drag_mode == Demo3DDrag_None;
    B8 start_orbit = can_start_drag && right_pressed;
    B8 start_pan = can_start_drag && !start_orbit && middle_pressed;
    if(start_orbit)
    {
        g_demo3d.cam_drag_mode = Demo3DDrag_Orbit;
        g_demo3d.cam_last_mouse = mouse;
        B8 was_auto_orbit = g_demo3d.cam_auto_orbit != 0;
        g_demo3d.cam_auto_orbit = false;
        Demo3D_SyncAutoOrbitAngle(was_auto_orbit);
        g_demo3d.left_press_pending = false;
    }
    else if(start_pan)
    {
        g_demo3d.cam_drag_mode = Demo3DDrag_Pan;
        g_demo3d.cam_last_mouse = mouse;
        g_demo3d.left_press_pending = false;
    }

    B8 orbiting = g_demo3d.cam_drag_mode == Demo3DDrag_Orbit && right_down;
    if(orbiting)
    {
        Vec2F32 delta = Vec2F32_Sub(mouse, g_demo3d.cam_last_mouse);
        g_demo3d.cam_yaw -= delta.x * DEMO3D_ORBIT_SENSITIVITY;
        g_demo3d.cam_pitch += delta.y * DEMO3D_ORBIT_SENSITIVITY;
        Demo3D_ClampCamera();
        g_demo3d.cam_last_mouse = mouse;
    }

    B8 panning = g_demo3d.cam_drag_mode == Demo3DDrag_Pan && middle_down;
    if(panning)
    {
        Vec2F32 delta = Vec2F32_Sub(mouse, g_demo3d.cam_last_mouse);
        Camera3DF32 cam = Demo3D_MakeCamera();
        Vec3F32 forward = Vec3F32_Normalize(Vec3F32_Sub(g_demo3d.cam_target, cam.position));
        Vec3F32 right = Vec3F32_Normalize(Vec3F32_Cross(forward, V3(0.0f, 1.0f, 0.0f)));
        Vec3F32 up = Vec3F32_Cross(right, forward);
        F32 pan_scale = Clamp(DEMO3D_DISTANCE_MIN, g_demo3d.cam_distance,
                              DEMO3D_DISTANCE_MAX) * DEMO3D_PAN_SENSITIVITY;
        Vec3F32 pan = Vec3F32_Add(Vec3F32_Scale(right, -delta.x * pan_scale),
                                  Vec3F32_Scale(up, delta.y * pan_scale));
        g_demo3d.cam_target = Vec3F32_Add(g_demo3d.cam_target, pan);
        g_demo3d.cam_last_mouse = mouse;
    }

    B8 wheel_over_view = view_hovered && input->wheel != 0.0f &&
                         g_demo3d.cam_drag_mode == Demo3DDrag_None;
    if(wheel_over_view)
    {
        F32 wheel = Clamp(-10.0f, input->wheel, 10.0f);
        g_demo3d.cam_distance *= powf(0.88f, wheel);
        Demo3D_ClampCamera();
    }

    B8 left_press_in_view = left_pressed && view_hovered &&
                            g_demo3d.cam_drag_mode == Demo3DDrag_None;
    if(left_press_in_view)
    {
        g_demo3d.left_press_pending = true;
        g_demo3d.left_press_moved = false;
        g_demo3d.left_press_mouse = mouse;
    }

    B8 tracking_left = g_demo3d.left_press_pending && left_down;
    if(tracking_left && !g_demo3d.left_press_moved)
    {
        Vec2F32 move = Vec2F32_Sub(mouse, g_demo3d.left_press_mouse);
        F32 click_slop = 5.0f;
        F32 drift_sq = move.x * move.x + move.y * move.y;
        B8 exceeded_slop = drift_sq > click_slop * click_slop;
        if(exceeded_slop)
        {
            g_demo3d.left_press_moved = true;
        }
    }

    if(left_released && g_demo3d.left_press_pending)
    {
        B8 is_click = !g_demo3d.left_press_moved;
        if(is_click)
        {
            Vec2F32 pick_mouse = view_hovered ? mouse : g_demo3d.left_press_mouse;
            Demo3D_QueuePick(pick_mouse);
        }
        g_demo3d.left_press_pending = false;
        g_demo3d.left_press_moved = false;
    }
    else if(!left_down && !left_released)
    {
        g_demo3d.left_press_pending = false;
        g_demo3d.left_press_moved = false;
    }
}

function void
Demo3D_SyncSelectionNode(void)
{
    Vec3F32 marker_pos = V3(0.0f, 0.0f, 0.0f);
    B8 has_selection = g_demo3d.has_selection != 0;
    if(has_selection)
    {
        marker_pos = g_demo3d.selection_point;
    }
    Scene3D_SetNodeTRS(&g_demo3d.scene, g_demo3d.selection_node, marker_pos,
                       QuatF32_Identity(), V3(0.07f, 0.07f, 0.07f));
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.selection_node, has_selection);
}

function void
Demo3D_PickAt(F32 ndc_x, F32 ndc_y, Camera3DF32 cam)
{
    Mat4F32 inv_view_proj = {};
    B8 invertible = Mat4F32_Inverse(cam.view_proj, &inv_view_proj);
    if(!invertible)
    {
        return;
    }

    Ray3F32 ray = Ray3F32_FromNdc(inv_view_proj, cam.position, ndc_x, ndc_y);
    F32 best_t = 0.0f;
    S32 best_node = -1;
    B8 any_hit = Scene3D_Raycast(&g_demo3d.scene, ray, &best_t, &best_node);

    if(any_hit)
    {
        const Scene3D_Node *node = &g_demo3d.scene.nodes[best_node];
        g_demo3d.has_selection = true;
        g_demo3d.selected_name = node->name.data ? (const char *)node->name.data : "Nada";
        g_demo3d.selection_distance = best_t;
        g_demo3d.selection_point = Ray3F32_At(ray, best_t);
    }
    else
    {
        g_demo3d.has_selection = false;
        g_demo3d.selected_name = "Nada";
        g_demo3d.selection_distance = 0.0f;
        g_demo3d.selection_point = V3(0.0f, 0.0f, 0.0f);
    }
}

function void
Demo3D_UpdateElephant(F32 time)
{
    B8 skin_ready = g_demo3d.elephant_skin_ready != 0;
    B8 has_loaded_model = g_demo3d.elephant_loaded != 0;
    if(!skin_ready || !has_loaded_model)
    {
        return;
    }

    const GLTF_Model *model = &g_demo3d.elephant_model;
    U32 mesh_index = U32_Max;
    for(U32 i = 0; i < model->mesh_count; i += 1)
    {
        const GLTF_Mesh *mesh = &model->meshes[i];
        B8 candidate = mesh->skinned && mesh->skin_vertices != null &&
                       mesh->skin_index == g_demo3d.elephant_skin_index;
        if(candidate)
        {
            mesh_index = i;
            break;
        }
    }
    B8 mesh_found = mesh_index != U32_Max;
    if(!mesh_found)
    {
        return;
    }

    const GLTF_Mesh *mesh = &model->meshes[mesh_index];
    S32 animation_index = g_demo3d.elephant_walk ? g_demo3d.elephant_anim_index : -1;
    GLTF_EvaluatePose(model, animation_index, time, true, &g_demo3d.elephant_pose);

    B8 matrices_ok = GLTF_ComputeSkinMatrices(model, g_demo3d.elephant_skin_index,
                                              &g_demo3d.elephant_pose,
                                              g_demo3d.elephant_joint_matrices);
    B8 skinned_ok = matrices_ok && GLTF_SkinMeshCPU(mesh, g_demo3d.elephant_joint_matrices,
                                                    g_demo3d.elephant_skinned_vertices);
    if(!skinned_ok)
    {
        Log_WriteF(LogLevel_Warn, "[demo3d] elephant skinning failed");
        return;
    }

    ErrorStatus err = {};
    B8 updated = R3D_GPUMeshUpdateVertices(&g_demo3d.elephant_meshes[mesh_index],
                                           g_demo3d.elephant_skinned_vertices,
                                           mesh->data.vertex_count, &err);
    if(!updated)
    {
        ErrorStatus_AddContext(&err, "Demo3D_UpdateElephant");
        ErrorStatus_Report(&err);
        Log_WriteF(LogLevel_Warn, "[demo3d] elephant vertex buffer update failed");
    }
}

function void
Demo3D_BuildScene(R3D_DrawList *scene, Arena *arena, const HostFrame *frame)
{
    (void)frame;

    R3D_Begin(scene, arena);

    F32 t = g_demo3d.sim_time;
    Camera3DF32 cam = Demo3D_MakeCamera();
    R3D_SetCamera(scene, cam.projection, cam.view, cam.position);

    Vec4F32 ambient = V4(0.16f, 0.18f, 0.24f, 1.0f);
    Vec3F32 light_dir = V3(0.5f, 0.9f, 0.35f);
    Vec4F32 light_color = V4(0.62f, 0.60f, 0.54f, 1.0f);
    R3D_SetLighting(scene, ambient, light_dir, light_color);

    R3D_SetNoise(scene, &g_demo3d.noise, 0.38f, g_demo3d.use_noise ? 0.30f : 0.0f);

    if(g_demo3d.use_fog)
    {
        R3D_SetFogLinear(scene, V4(0.34f, 0.38f, 0.48f, 1.0f), 7.0f, 24.0f);
    }

    // Three colored point lights orbiting the scene, each on its own phase.
    F32 light_orbit_radius = 3.3f;
    Vec4F32 light_colors[3] = {
        V4(1.00f, 0.22f, 0.16f, 2.8f),
        V4(0.20f, 1.00f, 0.30f, 2.5f),
        V4(0.25f, 0.50f, 1.00f, 3.0f),
    };
    Vec3F32 light_positions[3] = {};
    if(g_demo3d.use_point_lights)
    {
        for(U32 i = 0; i < 3; i += 1)
        {
            F32 phase = (F32)i * 2.0943951f;
            F32 angle = t * 0.85f + phase;
            F32 height = 1.0f + sinf(t * 1.25f + phase * 1.7f) * 0.9f;
            Vec3F32 pos = V3(cosf(angle) * light_orbit_radius, height,
                             sinf(angle) * light_orbit_radius);
            light_positions[i] = pos;
            R3D_AddPointLight(scene, pos, light_colors[i], 9.0f);
        }
    }

    QuatF32 identity_rot = QuatF32_Identity();

    // Dynamic procedural props.
    F32 sphere_y = -1.05f + sinf(t * 1.3f) * 0.10f;
    Scene3D_SetNodeTRS(&g_demo3d.scene, g_demo3d.sphere_node,
                       V3(0.55f, sphere_y, 1.0f), identity_rot,
                       V3(0.45f, 0.45f, 0.45f));

    QuatF32 cube_rot = QuatF32_Multiply(QuatF32_FromAxisAngle(V3(0.0f, 1.0f, 0.0f), t * 0.8f),
                                        QuatF32_FromAxisAngle(V3(1.0f, 0.0f, 0.0f), t * 0.37f));
    Scene3D_SetNodeTRS(&g_demo3d.scene, g_demo3d.cube_node,
                       V3(-0.45f, -1.2f + sinf(t * 0.9f) * 0.06f, 1.0f), cube_rot,
                       V3(0.55f, 0.55f, 0.55f));

    Vec4F32 sphere_color = V4(0.95f, 0.45f, 0.18f, 1.0f);
    R3D_Material sphere_mat = g_demo3d.use_specular
                                  ? R3D_MaterialPhong(sphere_color, V3(0.9f, 0.85f, 0.75f), 48.0f)
                                  : R3D_MaterialLit(sphere_color);
    if(g_demo3d.use_normal_debug)
    {
        sphere_mat.flags |= R3D_MaterialFlag_NormalDebug;
    }
    Scene3D_SetMaterial(&g_demo3d.scene, g_demo3d.sphere_node, sphere_mat);

    R3D_Material cube_mat = R3D_MaterialTexturedLit(V4(1.0f, 1.0f, 1.0f, 1.0f),
                                                    &g_demo3d.checker);
    if(g_demo3d.use_specular)
    {
        cube_mat.flags |= R3D_MaterialFlag_Specular;
        cube_mat.specular_color = V3(0.85f, 0.85f, 0.80f);
        cube_mat.shininess = 32.0f;
    }
    if(g_demo3d.use_normal_debug)
    {
        cube_mat.flags |= R3D_MaterialFlag_NormalDebug;
    }
    Scene3D_SetMaterial(&g_demo3d.scene, g_demo3d.cube_node, cube_mat);

    // Visibility toggles.
    B8 draw_grid = g_demo3d.show_grid != 0;
    B8 draw_axes = g_demo3d.show_axes != 0;
    B8 draw_box_edges = g_demo3d.show_edges != 0;
    B8 draw_box_wireframe = g_demo3d.show_wireframe != 0;
    B8 draw_light_markers = g_demo3d.use_point_lights != 0;
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.grid_node, draw_grid);
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.axes_node, draw_axes);
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.box_edges_node, draw_box_edges);
    Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.box_wireframe_node, draw_box_wireframe);
    for(U32 i = 0; i < 3; i += 1)
    {
        Scene3D_SetVisible(&g_demo3d.scene, g_demo3d.light_nodes[i], draw_light_markers);
        if(draw_light_markers)
        {
            Scene3D_SetNodeTRS(&g_demo3d.scene, g_demo3d.light_nodes[i],
                               light_positions[i], identity_rot, V3(0.09f, 0.09f, 0.09f));
        }
    }

    if(g_demo3d.elephant_loaded)
    {
        Demo3D_UpdateElephant(t);
    }

    Demo3D_SyncSelectionNode();
    Scene3D_UpdateWorld(&g_demo3d.scene);

    B8 pick_requested = g_demo3d.pick_pending != 0;
    if(pick_requested)
    {
        g_demo3d.pick_pending = false;
        Demo3D_PickAt(g_demo3d.pick_ndc_x, g_demo3d.pick_ndc_y, cam);
        Demo3D_SyncSelectionNode();
        Scene3D_UpdateWorld(&g_demo3d.scene);
    }

    Scene3D_BuildDrawList(&g_demo3d.scene, scene);
}
