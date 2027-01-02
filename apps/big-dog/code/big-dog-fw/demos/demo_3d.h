#pragma once

// Minimal 3D demo: procedural checker-textured cube, lit sphere and ground
// plane rendered through the R3D pipeline behind the UI. Includes three
// orbiting colored point lights and a Perlin noise texture that modulates
// surface colors.

#include "../noise.h"

#define DEMO3D_FIXED_STEP (1.0f / 60.0f)

typedef struct Demo3DState
{
    R3D_GPUMesh box;
    R3D_GPUMesh plane;
    R3D_GPUMesh sphere;
    R3D_GPUMesh grid;
    R3D_GPUMesh axes;
    R3D_GPUMesh box_edges;
    R3D_GPUMesh box_wireframe;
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
    GLTF_Pose elephant_pose;
    Mat4F32 *elephant_joint_matrices;
    R3D_Vertex *elephant_skinned_vertices;
    B32 animating;
    B32 use_noise;
    B32 use_point_lights;
    B32 show_grid;
    B32 show_axes;
    B32 show_edges;
    B32 show_wireframe;
    F32 sim_time;
    F32 accumulator;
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

function void
Demo3D_DrawModel(R3D_DrawList *scene, const GLTF_Model *model,
                 const R3D_GPUMesh *gpu_meshes, R_Texture *textures, Mat4F32 root)
{
    B8 has_gpu_meshes = gpu_meshes != null;
    if(!has_gpu_meshes)
    {
        return;
    }

    for(U32 i = 0; i < model->mesh_count; i += 1)
    {
        const GLTF_Mesh *mesh = &model->meshes[i];
        B8 has_texture = textures != null && textures[i].srv != null;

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
            mat.texture = &textures[i];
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
        R3D_PushGPUMesh(scene, &gpu_meshes[i], root, mat);
    }
}

function void
Demo3D_Init(Arena *arena)
{
    g_demo3d = {};
    g_demo3d.animating = true;
    g_demo3d.use_noise = true;
    g_demo3d.use_point_lights = true;
    g_demo3d.show_grid = true;
    g_demo3d.show_axes = true;
    g_demo3d.show_edges = false;
    g_demo3d.show_wireframe = false;
    g_demo3d.elephant_walk = true;

    R3D_MeshData box_data = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&box_data, &g_demo3d.box, "box");
    R3D_MeshData plane_data = R3D_MakePlane(arena, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&plane_data, &g_demo3d.plane, "plane");
    R3D_MeshData sphere_data = R3D_MakeSphere(arena, 1.0f, 32, 16);
    Demo3D_CreateGPUMesh(&sphere_data, &g_demo3d.sphere, "sphere");

    R3D_MeshData grid_data = R3D_MakeGrid(arena, 8.0f, 16,
                                           V4(0.26f, 0.30f, 0.36f, 1.0f),
                                           V4(0.22f, 0.45f, 0.62f, 1.0f));
    Demo3D_CreateGPUMesh(&grid_data, &g_demo3d.grid, "grid");
    R3D_MeshData axes_data = R3D_MakeAxes(arena, 1.2f);
    Demo3D_CreateGPUMesh(&axes_data, &g_demo3d.axes, "axes");
    R3D_MeshData box_edges_data = R3D_MakeBoxEdges(arena, 1.0f, 1.0f, 1.0f);
    Demo3D_CreateGPUMesh(&box_edges_data, &g_demo3d.box_edges, "box edges");
    R3D_MeshData box_wireframe_data = R3D_MakeWireframe(arena, &box_data);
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
    F32 aspect = Render_TargetAspect();
    F32 cam_angle = 0.55f + t * 0.16f;
    F32 cam_radius = 7.4f;
    Vec3F32 eye = V3(sinf(cam_angle) * cam_radius, 3.2f, cosf(cam_angle) * cam_radius);
    Vec3F32 target = V3(0.0f, -0.35f, 0.0f);

    Mat4F32 projection = Mat4F32_PerspectiveD3D(DegToRad(50.0f), aspect, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(eye, target, V3(0.0f, 1.0f, 0.0f));
    R3D_SetCamera(scene, projection, view, eye);

    Vec4F32 ambient = V4(0.16f, 0.18f, 0.24f, 1.0f);
    Vec3F32 light_dir = V3(0.5f, 0.9f, 0.35f);
    Vec4F32 light_color = V4(0.62f, 0.60f, 0.54f, 1.0f);
    R3D_SetLighting(scene, ambient, light_dir, light_color);

    R3D_SetNoise(scene, &g_demo3d.noise, 0.38f, g_demo3d.use_noise ? 0.30f : 0.0f);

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

    // Ground plane.
    Mat4F32 ground_model = Mat4F32_Multiply(Mat4F32_Translate(V3(0.0f, -1.5f, 0.0f)),
                                            Mat4F32_Scale(V3(24.0f, 1.0f, 24.0f)));
    R3D_PushGPUMesh(scene, &g_demo3d.plane, ground_model,
                    R3D_MaterialLit(V4(0.22f, 0.28f, 0.36f, 1.0f)));

    // Unlit line helpers: grid on the ground and RGB axes slightly above it.
    Vec4F32 line_white = V4(1.0f, 1.0f, 1.0f, 1.0f);
    B8 draw_grid = g_demo3d.show_grid != 0;
    if(draw_grid)
    {
        Mat4F32 grid_model = Mat4F32_Translate(V3(0.0f, -1.5f, 0.0f));
        R3D_PushLines(scene, &g_demo3d.grid, grid_model, line_white);
    }
    B8 draw_axes = g_demo3d.show_axes != 0;
    if(draw_axes)
    {
        Mat4F32 axes_model = Mat4F32_Translate(V3(0.0f, -1.49f, 0.0f));
        R3D_PushLines(scene, &g_demo3d.axes, axes_model, line_white);
    }

    // Imported GLB props, placed by hand for now.
    if(g_demo3d.tree_loaded)
    {
        Mat4F32 tree_model = Mat4F32_Multiply(Mat4F32_Translate(V3(-2.4f, -1.5f, -0.8f)),
                                              Mat4F32_Scale(V3(0.42f, 0.42f, 0.42f)));
        Demo3D_DrawModel(scene, &g_demo3d.tree_model, g_demo3d.tree_meshes,
                         g_demo3d.tree_textures, tree_model);
    }
    if(g_demo3d.elephant_loaded)
    {
        Demo3D_UpdateElephant(t);
        Mat4F32 elephant_model = Mat4F32_Multiply(
            Mat4F32_Translate(V3(1.8f, -1.5f, 0.2f)),
            Mat4F32_Multiply(Mat4F32_RotateY(0.45f),
                             Mat4F32_Scale(V3(0.85f, 0.85f, 0.85f))));
        Demo3D_DrawModel(scene, &g_demo3d.elephant_model, g_demo3d.elephant_meshes,
                         g_demo3d.elephant_textures, elephant_model);
    }

    // Small procedural props to keep the textured/noise path visible.
    F32 sphere_y = -1.05f + sinf(t * 1.3f) * 0.10f;
    Mat4F32 sphere_model = Mat4F32_Multiply(Mat4F32_Translate(V3(0.55f, sphere_y, 1.0f)),
                                            Mat4F32_Scale(V3(0.45f, 0.45f, 0.45f)));
    R3D_PushGPUMesh(scene, &g_demo3d.sphere, sphere_model,
                    R3D_MaterialLit(V4(0.95f, 0.45f, 0.18f, 1.0f)));

    Mat4F32 cube_model = Mat4F32_Identity();
    cube_model = Mat4F32_Multiply(cube_model,
                                  Mat4F32_Translate(V3(-0.45f, -1.2f + sinf(t * 0.9f) * 0.06f, 1.0f)));
    cube_model = Mat4F32_Multiply(cube_model, Mat4F32_RotateY(t * 0.8f));
    cube_model = Mat4F32_Multiply(cube_model, Mat4F32_RotateX(t * 0.37f));
    cube_model = Mat4F32_Multiply(cube_model, Mat4F32_Scale(V3(0.55f, 0.55f, 0.55f)));

    R3D_Material cube_mat = R3D_MaterialTexturedLit(V4(1.0f, 1.0f, 1.0f, 1.0f),
                                                    &g_demo3d.checker);
    R3D_PushGPUMesh(scene, &g_demo3d.box, cube_model, cube_mat);

    B8 draw_box_edges = g_demo3d.show_edges != 0;
    B8 draw_box_wireframe = g_demo3d.show_wireframe != 0;
    if(draw_box_edges || draw_box_wireframe)
    {
        Mat4F32 overlay_model = Mat4F32_Multiply(cube_model,
                                                 Mat4F32_Scale(V3(1.002f, 1.002f, 1.002f)));
        if(draw_box_edges)
        {
            R3D_PushLines(scene, &g_demo3d.box_edges, overlay_model,
                          V4(1.0f, 0.92f, 0.55f, 1.0f));
        }
        if(draw_box_wireframe)
        {
            R3D_PushLines(scene, &g_demo3d.box_wireframe, overlay_model,
                          V4(0.45f, 0.85f, 1.0f, 1.0f));
        }
    }

    // Small unlit markers at the point light positions.
    if(g_demo3d.use_point_lights)
    {
        for(U32 i = 0; i < 3; i += 1)
        {
            Mat4F32 marker_model = Mat4F32_Multiply(Mat4F32_Translate(light_positions[i]),
                                                    Mat4F32_Scale(V3(0.09f, 0.09f, 0.09f)));
            Vec4F32 marker_color = light_colors[i];
            marker_color.a = 1.0f;
            R3D_PushGPUMesh(scene, &g_demo3d.sphere, marker_model,
                            R3D_MaterialUnlit(marker_color));
        }
    }
}
