// CPU pose evaluation + skinning tests: handcrafted hierarchy/TRS sampling,
// STEP/linear/clamping/loop wrapping, skin matrices (world * IBM), weighted
// vertex/normal blending, and the elephant GLB rest vs Walk integration.
// Also writes BUILD.out\Elephant_walk_test.png (rest vs Walk side by side)
// through the deterministic CPU rasterizer.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/gltf.h"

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
NearV3(Vec3F32 a, Vec3F32 b, F32 eps)
{
    return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

function B8
IsFiniteF32(F32 value)
{
    B8 is_nan = value != value;
    B8 too_large = value < -1.0e30f || value > 1.0e30f;
    return !is_nan && !too_large;
}

function GLTF_Node
MakeNode(S32 parent, Vec3F32 translation, QuatF32 rotation, Vec3F32 scale)
{
    GLTF_Node node = {};
    node.parent = parent;
    node.translation = translation;
    node.rotation = rotation;
    node.scale = scale;
    node.rest_local = Mat4F32_Compose(translation, rotation, scale);
    node.has_matrix = false;
    return node;
}

function void
SetLinearSampler(GLTF_AnimationSampler *sampler, U32 key_count, F32 *times,
                 F32 *values, U32 components)
{
    sampler->interpolation = GLTF_AnimationInterpolation_Linear;
    sampler->key_count = key_count;
    sampler->times = times;
    sampler->values = values;
    sampler->components = components;
}

function void
SetStepSampler(GLTF_AnimationSampler *sampler, U32 key_count, F32 *times,
               F32 *values, U32 components)
{
    sampler->interpolation = GLTF_AnimationInterpolation_Step;
    sampler->key_count = key_count;
    sampler->times = times;
    sampler->values = values;
    sampler->components = components;
}

function B8
PoseOrderValid(const GLTF_Model *model, const GLTF_Pose *pose)
{
    B8 count_matches = pose->node_count == model->node_count;
    if(!count_matches)
    {
        return false;
    }
    if(model->node_count == 0)
    {
        return true;
    }
    B8 has_order = pose->order != NULL;
    if(!has_order)
    {
        return false;
    }
    for(U32 ki = 0; ki < pose->node_count; ki += 1)
    {
        U32 node = pose->order[ki];
        B8 in_range = node < model->node_count;
        if(!in_range)
        {
            return false;
        }
        for(U32 prev = 0; prev < ki; prev += 1)
        {
            B8 duplicate = pose->order[prev] == node;
            if(duplicate)
            {
                return false;
            }
        }
        S32 parent = model->nodes[node].parent;
        B8 parent_in_range = parent >= 0 && (U32)parent < model->node_count;
        if(parent_in_range)
        {
            B8 parent_before = false;
            for(U32 prev = 0; prev < ki; prev += 1)
            {
                if(pose->order[prev] == (U32)parent)
                {
                    parent_before = true;
                    break;
                }
            }
            if(!parent_before)
            {
                return false;
            }
        }
    }
    return true;
}

function B8
MatrixNearIdentity(Mat4F32 m, F32 eps)
{
    for(U32 col = 0; col < 4; col += 1)
    {
        for(U32 row = 0; row < 4; row += 1)
        {
            F32 expected = row == col ? 1.0f : 0.0f;
            B8 close_enough = Near(m.m[col * 4 + row], expected, eps);
            if(!close_enough)
            {
                return false;
            }
        }
    }
    return true;
}

function B8
MatrixNear(Mat4F32 a, Mat4F32 b, F32 eps)
{
    for(U32 i = 0; i < 16; i += 1)
    {
        B8 close_enough = Near(a.m[i], b.m[i], eps);
        if(!close_enough)
        {
            return false;
        }
    }
    return true;
}

function B8
VerticesNear(const R3D_Vertex *a, const R3D_Vertex *b, U32 count, F32 eps)
{
    for(U32 i = 0; i < count; i += 1)
    {
        const R3D_Vertex *va = &a[i];
        const R3D_Vertex *vb = &b[i];
        B8 near_position = Near(va->x, vb->x, eps) &&
                           Near(va->y, vb->y, eps) &&
                           Near(va->z, vb->z, eps);
        B8 near_normal = Near(va->nx, vb->nx, eps) &&
                         Near(va->ny, vb->ny, eps) &&
                         Near(va->nz, vb->nz, eps);
        B8 near_uv = Near(va->u, vb->u, eps) && Near(va->v, vb->v, eps);
        B8 near_color = Near(va->r, vb->r, eps) && Near(va->g, vb->g, eps) &&
                        Near(va->b, vb->b, eps) && Near(va->a, vb->a, eps);
        if(!near_position || !near_normal || !near_uv || !near_color)
        {
            return false;
        }
    }
    return true;
}

function void
TestPoseSampling(Arena *arena)
{
    GLTF_Model model = {};
    model.node_count = 4;
    model.nodes = PushArrayZero(arena, GLTF_Node, model.node_count);
    model.nodes[0] = MakeNode(-1, V3(1.0f, 0.0f, 0.0f), QuatF32_Identity(), V3(1, 1, 1));
    model.nodes[1] = MakeNode(0, V3(0.0f, 2.0f, 0.0f), QuatF32_Identity(), V3(1, 1, 1));
    model.nodes[2] = MakeNode(0, V3(0.0f, 0.0f, 0.0f), QuatF32_Identity(), V3(1, 1, 1));
    model.nodes[3] = MakeNode(-1, V3(0.0f, 0.0f, 0.0f), QuatF32_Identity(), V3(1, 1, 1));

    F32 times_linear[2] = {0.0f, 1.0f};
    F32 translate_values[6] = {
        0.0f, 0.0f, 0.0f,
        4.0f, 0.0f, 0.0f,
    };
    F32 half_pi = 3.14159265f * 0.5f;
    QuatF32 qz90 = QuatF32_FromAxisAngle(V3(0, 0, 1), half_pi);
    F32 rotate_values[8] = {
        0.0f, 0.0f, 0.0f, 1.0f,
        qz90.x, qz90.y, qz90.z, qz90.w,
    };
    F32 step_values[6] = {
        0.0f, 0.0f, 0.0f,
        0.0f, 5.0f, 0.0f,
    };
    F32 constant_times[1] = {0.0f};
    F32 constant_scale[3] = {2.0f, 2.0f, 2.0f};
    F32 clamp_times[2] = {0.25f, 0.75f};
    F32 clamp_values[6] = {
        10.0f, 0.0f, 0.0f,
        20.0f, 0.0f, 0.0f,
    };
    F32 constant3_times[1] = {0.3f};
    F32 constant3_values[3] = {3.0f, 3.0f, 3.0f};

    model.animation_count = 2;
    model.animations = PushArrayZero(arena, GLTF_Animation, model.animation_count);

    GLTF_Animation *anim0 = &model.animations[0];
    anim0->name = "Test";
    anim0->duration = 1.0f;
    anim0->sampler_count = 4;
    anim0->samplers = PushArrayZero(arena, GLTF_AnimationSampler, anim0->sampler_count);
    SetLinearSampler(&anim0->samplers[0], 2, times_linear, translate_values, 3);
    SetLinearSampler(&anim0->samplers[1], 2, times_linear, rotate_values, 4);
    SetStepSampler(&anim0->samplers[2], 2, times_linear, step_values, 3);
    SetLinearSampler(&anim0->samplers[3], 1, constant_times, constant_scale, 3);
    anim0->channel_count = 4;
    anim0->channels = PushArrayZero(arena, GLTF_AnimationChannel, anim0->channel_count);
    anim0->channels[0].node = 0;
    anim0->channels[0].sampler = 0;
    anim0->channels[0].path = GLTF_AnimationPath_Translation;
    anim0->channels[1].node = 1;
    anim0->channels[1].sampler = 1;
    anim0->channels[1].path = GLTF_AnimationPath_Rotation;
    anim0->channels[2].node = 2;
    anim0->channels[2].sampler = 2;
    anim0->channels[2].path = GLTF_AnimationPath_Translation;
    anim0->channels[3].node = 3;
    anim0->channels[3].sampler = 3;
    anim0->channels[3].path = GLTF_AnimationPath_Scale;

    GLTF_Animation *anim1 = &model.animations[1];
    anim1->name = "Clamp";
    anim1->duration = 0.75f;
    anim1->sampler_count = 2;
    anim1->samplers = PushArrayZero(arena, GLTF_AnimationSampler, anim1->sampler_count);
    SetLinearSampler(&anim1->samplers[0], 2, clamp_times, clamp_values, 3);
    SetLinearSampler(&anim1->samplers[1], 1, constant3_times, constant3_values, 3);
    anim1->channel_count = 2;
    anim1->channels = PushArrayZero(arena, GLTF_AnimationChannel, anim1->channel_count);
    anim1->channels[0].node = 0;
    anim1->channels[0].sampler = 0;
    anim1->channels[0].path = GLTF_AnimationPath_Translation;
    anim1->channels[1].node = 3;
    anim1->channels[1].sampler = 1;
    anim1->channels[1].path = GLTF_AnimationPath_Scale;

    Check(GLTF_FindAnimation(&model, S("Clamp")) == 1);
    Check(GLTF_FindAnimation(&model, S("Nope")) == -1);

    GLTF_Pose pose = GLTF_PoseAlloc(arena, &model);
    Check(pose.node_count == model.node_count);
    Check(pose.order != null);
    Check(PoseOrderValid(&model, &pose));

    // Rest pose (animation -1).
    GLTF_EvaluatePose(&model, -1, 0.5f, true, &pose);
    Check(NearV3(pose.translation[0], V3(1, 0, 0), 0.0001f));
    Check(Near(pose.rotation[1].w, 1.0f, 0.0001f));
    Check(NearV3(pose.scale[3], V3(1, 1, 1), 0.0001f));
    Vec3F32 rest_child_world = Mat4F32_TransformPoint(pose.world[1], V3(0, 0, 0));
    Check(NearV3(rest_child_world, V3(1, 2, 0), 0.0001f));

    // Invalid animation index also falls back to rest pose.
    GLTF_EvaluatePose(&model, 99, 0.5f, true, &pose);
    Check(NearV3(pose.translation[0], V3(1, 0, 0), 0.0001f));

    // Linear T midpoint, linear rotation slerp midpoint, STEP, constant key.
    GLTF_EvaluatePose(&model, 0, 0.5f, false, &pose);
    Check(NearV3(pose.translation[0], V3(2, 0, 0), 0.0001f));
    Vec3F32 rotated_x = QuatF32_RotateVec3(pose.rotation[1], V3(1, 0, 0));
    F32 quarter_pi = half_pi * 0.5f;
    Check(NearV3(rotated_x, V3(cosf(quarter_pi), sinf(quarter_pi), 0), 0.0001f));
    Check(NearV3(pose.translation[2], V3(0, 0, 0), 0.0001f));
    Check(NearV3(pose.scale[3], V3(2, 2, 2), 0.0001f));

    // Hierarchy: child local is composed after sampled rotation; world = parent * local.
    Vec3F32 child_origin = Mat4F32_TransformPoint(pose.world[1], V3(0, 0, 0));
    Check(NearV3(child_origin, V3(2, 2, 0), 0.0001f));
    Vec3F32 child_x_world = Mat4F32_TransformDirection(pose.world[1], V3(1, 0, 0));
    Check(NearV3(child_x_world, V3(cosf(quarter_pi), sinf(quarter_pi), 0), 0.0001f));

    // STEP holds key 0 until the next key time, then jumps to key 1.
    GLTF_EvaluatePose(&model, 0, 0.999f, false, &pose);
    Check(NearV3(pose.translation[2], V3(0, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 0, 1.0f, false, &pose);
    Check(NearV3(pose.translation[2], V3(0, 5, 0), 0.0001f));

    // Non-loop clamps to [0, duration]; duration is key1 not wrapped.
    GLTF_EvaluatePose(&model, 0, -5.0f, false, &pose);
    Check(NearV3(pose.translation[0], V3(0, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 0, 5.0f, false, &pose);
    Check(NearV3(pose.translation[0], V3(4, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 0, 1.0f, false, &pose);
    Check(NearV3(pose.translation[0], V3(4, 0, 0), 0.0001f));

    // Loop wraps exact duration to 0 and negative times correctly.
    GLTF_EvaluatePose(&model, 0, 1.0f, true, &pose);
    Check(NearV3(pose.translation[0], V3(0, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 0, 2.0f, true, &pose);
    Check(NearV3(pose.translation[0], V3(0, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 0, 0.25f, true, &pose);
    Vec3F32 sample_quarter = pose.translation[0];
    GLTF_EvaluatePose(&model, 0, 1.25f, true, &pose);
    Check(NearV3(pose.translation[0], sample_quarter, 0.0001f));
    GLTF_EvaluatePose(&model, 0, -0.75f, true, &pose);
    Check(NearV3(pose.translation[0], sample_quarter, 0.0001f));

    // Before-first and after-last keys clamp; single-key samplers stay constant.
    GLTF_EvaluatePose(&model, 1, 0.0f, false, &pose);
    Check(NearV3(pose.translation[0], V3(10, 0, 0), 0.0001f));
    Check(NearV3(pose.scale[3], V3(3, 3, 3), 0.0001f));
    GLTF_EvaluatePose(&model, 1, 0.5f, false, &pose);
    Check(NearV3(pose.translation[0], V3(15, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 1, 2.0f, false, &pose);
    Check(NearV3(pose.translation[0], V3(20, 0, 0), 0.0001f));
    GLTF_EvaluatePose(&model, 1, 2.0f, true, &pose);
    Check(NearV3(pose.scale[3], V3(3, 3, 3), 0.0001f));

    // Zero-initialized / invalid pose inputs do not crash.
    GLTF_Model empty_model = {};
    GLTF_Pose empty_pose = GLTF_PoseAlloc(arena, &empty_model);
    Check(empty_pose.node_count == 0);
    Check(empty_pose.order == null);
    GLTF_EvaluatePose(&empty_model, 0, 1.0f, true, &empty_pose);
    GLTF_EvaluatePose(null, 0, 1.0f, true, &pose);
    GLTF_EvaluatePose(&model, 0, 1.0f, true, null);

    // Cyclic parents are broken safely by PoseAlloc.
    GLTF_Model cycle_model = {};
    cycle_model.node_count = 2;
    cycle_model.nodes = PushArrayZero(arena, GLTF_Node, 2);
    cycle_model.nodes[0] = MakeNode(1, V3(0, 0, 0), QuatF32_Identity(), V3(1, 1, 1));
    cycle_model.nodes[1] = MakeNode(0, V3(0, 0, 0), QuatF32_Identity(), V3(1, 1, 1));
    GLTF_Pose cycle_pose = GLTF_PoseAlloc(arena, &cycle_model);
    Check(cycle_pose.node_count == 2);
    Check(cycle_pose.order != null);
    if(cycle_pose.order != null)
    {
        Check(cycle_pose.order[0] != cycle_pose.order[1]);
        Check(cycle_pose.order[0] < 2 && cycle_pose.order[1] < 2);
    }
    GLTF_EvaluatePose(&cycle_model, -1, 0.0f, true, &cycle_pose);
    for(U32 i = 0; i < 16; i += 1)
    {
        Check(IsFiniteF32(cycle_pose.world[0].m[i]));
        Check(IsFiniteF32(cycle_pose.world[1].m[i]));
    }
}

function void
TestSkinMatricesAndMeshBlend(Arena *arena)
{
    // Skin matrix = world(joint) * inverseBindMatrix.
    GLTF_Model model = {};
    model.node_count = 1;
    model.nodes = PushArrayZero(arena, GLTF_Node, 1);
    model.nodes[0] = MakeNode(-1, V3(1, 0, 0), QuatF32_Identity(), V3(1, 1, 1));

    F32 times[2] = {0.0f, 1.0f};
    F32 translate_values[6] = {
        1.0f, 0.0f, 0.0f,
        3.0f, 0.0f, 0.0f,
    };
    model.animation_count = 1;
    model.animations = PushArrayZero(arena, GLTF_Animation, 1);
    GLTF_Animation *anim = &model.animations[0];
    anim->name = "Move";
    anim->duration = 1.0f;
    anim->sampler_count = 1;
    anim->samplers = PushArrayZero(arena, GLTF_AnimationSampler, 1);
    SetLinearSampler(&anim->samplers[0], 2, times, translate_values, 3);
    anim->channel_count = 1;
    anim->channels = PushArrayZero(arena, GLTF_AnimationChannel, 1);
    anim->channels[0].node = 0;
    anim->channels[0].sampler = 0;
    anim->channels[0].path = GLTF_AnimationPath_Translation;

    model.skin_count = 1;
    model.skins = PushArrayZero(arena, GLTF_Skin, 1);
    GLTF_Skin *skin = &model.skins[0];
    skin->joint_count = 1;
    skin->joints = PushArrayZero(arena, U32, 1);
    skin->joints[0] = 0;
    skin->inverse_bind_matrices = PushArrayZero(arena, Mat4F32, 1);
    skin->inverse_bind_matrices[0] = Mat4F32_Translate(V3(-1, 0, 0));

    GLTF_Pose pose = GLTF_PoseAlloc(arena, &model);
    Mat4F32 joint_matrix = {};
    Check(GLTF_ComputeSkinMatrices(&model, 0, &pose, &joint_matrix));

    GLTF_EvaluatePose(&model, -1, 0.0f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, 0, &pose, &joint_matrix));
    Check(MatrixNearIdentity(joint_matrix, 0.00001f));
    Check(!GLTF_ComputeSkinMatrices(&model, 1, &pose, &joint_matrix));
    Check(!GLTF_ComputeSkinMatrices(&model, 0, &pose, null));

    GLTF_EvaluatePose(&model, 0, 1.0f, false, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, 0, &pose, &joint_matrix));
    Vec3F32 moved_origin = Mat4F32_TransformPoint(joint_matrix, V3(0, 0, 0));
    Check(NearV3(moved_origin, V3(2, 0, 0), 0.0001f));
    Mat4F32 expected_translate = Mat4F32_Translate(V3(2, 0, 0));
    Check(MatrixNear(joint_matrix, expected_translate, 0.0001f));

    // Weighted vertex blend 0.25/0.75, normal rotation/normalization and fallback.
    R3D_Vertex bind_vertices[2] = {};
    bind_vertices[0].x = 0.0f;
    bind_vertices[0].y = 0.0f;
    bind_vertices[0].z = 0.0f;
    bind_vertices[0].nx = 1.0f;
    bind_vertices[0].ny = 0.0f;
    bind_vertices[0].nz = 0.0f;
    bind_vertices[0].u = 0.25f;
    bind_vertices[0].v = 0.75f;
    bind_vertices[0].r = 0.1f;
    bind_vertices[0].g = 0.2f;
    bind_vertices[0].b = 0.3f;
    bind_vertices[0].a = 0.4f;

    bind_vertices[1].x = 1.0f;
    bind_vertices[1].y = 2.0f;
    bind_vertices[1].z = 3.0f;
    bind_vertices[1].nx = 0.0f;
    bind_vertices[1].ny = 0.0f;
    bind_vertices[1].nz = 0.0f;
    bind_vertices[1].u = 0.5f;
    bind_vertices[1].v = 0.5f;
    bind_vertices[1].r = 0.5f;
    bind_vertices[1].g = 0.6f;
    bind_vertices[1].b = 0.7f;
    bind_vertices[1].a = 0.8f;

    GLTF_VertexSkin vertex_skins[2] = {};
    vertex_skins[0].joints[0] = 0;
    vertex_skins[0].joints[1] = 1;
    vertex_skins[0].weights[0] = 0.25f;
    vertex_skins[0].weights[1] = 0.75f;
    vertex_skins[1].joints[0] = 1;
    vertex_skins[1].weights[0] = 1.0f;

    GLTF_Mesh mesh = {};
    mesh.data.vertices = bind_vertices;
    mesh.data.vertex_count = 2;
    mesh.data.index_count = 0;
    mesh.skinned = true;
    mesh.skin_vertices = vertex_skins;

    Mat4F32 blend_matrices[2] = {};
    blend_matrices[0] = Mat4F32_Multiply(Mat4F32_Translate(V3(4, 0, 0)),
                                         Mat4F32_RotateZ(3.14159265f * 0.5f));
    blend_matrices[1] = Mat4F32_Translate(V3(0, 4, 0));

    R3D_Vertex skinned_vertices[2] = {};
    Check(GLTF_SkinMeshCPU(&mesh, blend_matrices, skinned_vertices));

    Check(NearV3(V3(skinned_vertices[0].x, skinned_vertices[0].y, skinned_vertices[0].z),
                 V3(1.0f, 3.0f, 0.0f), 0.0001f));
    Vec3F32 blended_normal = V3(skinned_vertices[0].nx,
                                skinned_vertices[0].ny,
                                skinned_vertices[0].nz);
    Vec3F32 expected_normal = Vec3F32_Normalize(V3(0.75f, 0.25f, 0.0f));
    Check(NearV3(blended_normal, expected_normal, 0.0001f));
    Check(Near(Vec3F32_Length(blended_normal), 1.0f, 0.0001f));
    Check(Near(skinned_vertices[0].u, 0.25f, 0.000001f));
    Check(Near(skinned_vertices[0].v, 0.75f, 0.000001f));
    Check(Near(skinned_vertices[0].r, 0.1f, 0.000001f));
    Check(Near(skinned_vertices[0].g, 0.2f, 0.000001f));
    Check(Near(skinned_vertices[0].b, 0.3f, 0.000001f));
    Check(Near(skinned_vertices[0].a, 0.4f, 0.000001f));

    Check(NearV3(V3(skinned_vertices[1].x, skinned_vertices[1].y, skinned_vertices[1].z),
                 V3(1.0f, 6.0f, 3.0f), 0.0001f));
    Check(NearV3(V3(skinned_vertices[1].nx, skinned_vertices[1].ny, skinned_vertices[1].nz),
                 V3(0.0f, 1.0f, 0.0f), 0.0001f));
    Check(Near(skinned_vertices[1].u, 0.5f, 0.000001f));
    Check(Near(skinned_vertices[1].v, 0.5f, 0.000001f));
    Check(Near(skinned_vertices[1].r, 0.5f, 0.000001f));
    Check(Near(skinned_vertices[1].g, 0.6f, 0.000001f));
    Check(Near(skinned_vertices[1].b, 0.7f, 0.000001f));
    Check(Near(skinned_vertices[1].a, 0.8f, 0.000001f));

    Check(!GLTF_SkinMeshCPU(null, blend_matrices, skinned_vertices));
    Check(!GLTF_SkinMeshCPU(&mesh, null, skinned_vertices));
    Check(!GLTF_SkinMeshCPU(&mesh, blend_matrices, null));
}

function void
RenderElephantArtifact(Arena *arena, const GLTF_Mesh *mesh,
                       const R3D_Vertex *walk_vertices)
{
    const U32 half_w = 320;
    const U32 half_h = 240;
    Raster3D_Target rest_target = {};
    Raster3D_Target walk_target = {};
    Raster3D_Target combined = {};
    B8 init_ok = Raster3D_TargetInit(arena, &rest_target, half_w, half_h) &&
                 Raster3D_TargetInit(arena, &walk_target, half_w, half_h) &&
                 Raster3D_TargetInit(arena, &combined, half_w * 2u, half_h);
    Check(init_ok);
    if(!init_ok)
    {
        return;
    }

    Vec4F32 background = V4(0.02f, 0.03f, 0.05f, 1.0f);
    Raster3D_Clear(&rest_target, background, 1.0f);
    Raster3D_Clear(&walk_target, background, 1.0f);

    Raster3D_State state = {};
    state.cull_back = true;
    state.lit = true;
    state.ambient_color = V4(0.22f, 0.24f, 0.28f, 1.0f);
    state.light_dir = V3(0.4f, 1.0f, 0.3f);
    state.light_color = V4(0.95f, 0.9f, 0.8f, 1.0f);

    Mat4F32 projection = Mat4F32_PerspectiveD3D(DegToRad(48.0f),
                                                (F32)half_w / (F32)half_h,
                                                0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(3.6f, 2.4f, 4.8f), V3(0.0f, 0.15f, 0.15f),
                                  V3(0.0f, 1.0f, 0.0f));
    Mat4F32 model = Mat4F32_Multiply(Mat4F32_Translate(V3(0.0f, -1.0f, 0.0f)),
                                     Mat4F32_Scale(V3(0.85f, 0.85f, 0.85f)));

    Raster3D_DrawIndexed(&rest_target, mesh->data.vertices, mesh->data.vertex_count,
                         mesh->data.indices, mesh->data.index_count,
                         Mat4F32_Multiply(projection, view), model, state);
    Raster3D_DrawIndexed(&walk_target, walk_vertices, mesh->data.vertex_count,
                         mesh->data.indices, mesh->data.index_count,
                         Mat4F32_Multiply(projection, view), model, state);

    U32 differing_pixels = 0;
    for(U32 y = 0; y < half_h; y += 1)
    {
        for(U32 x = 0; x < half_w; x += 1)
        {
            USize pixel = (USize)y * half_w + x;
            const F32 *rp = rest_target.rgba + pixel * 4;
            const F32 *wp = walk_target.rgba + pixel * 4;
            F32 dr = Abs(rp[0] - wp[0]);
            F32 dg = Abs(rp[1] - wp[1]);
            F32 db = Abs(rp[2] - wp[2]);
            B8 differs = dr > 0.02f || dg > 0.02f || db > 0.02f;
            if(differs)
            {
                differing_pixels += 1;
            }

            USize left_dst = ((USize)y * combined.width + x) * 4;
            USize right_dst = ((USize)y * combined.width + (x + half_w)) * 4;
            for(U32 c = 0; c < 4; c += 1)
            {
                combined.rgba[left_dst + c] = rp[c];
                combined.rgba[right_dst + c] = wp[c];
            }
            combined.depth[(USize)y * combined.width + x] = rest_target.depth[pixel];
            combined.depth[(USize)y * combined.width + (x + half_w)] = walk_target.depth[pixel];
        }
    }
    Check(differing_pixels > 100);

    const char *path = "BUILD.out\\Elephant_walk_test.png";
    B8 saved = Raster3D_SavePng(path, &combined);
    Check(saved);
    if(saved)
    {
        printf("artifact %s (%ux%u, %u differing pixels)\n",
               path, combined.width, combined.height, differing_pixels);
    }
}

function void
TestElephantIntegration(Arena *arena)
{
    GLTF_Model model = {};
    ErrorStatus err = {};
    Check(GLTF_LoadFile(arena, S("assets\\models\\elephant.glb"), &model, &err));
    Check(ErrorStatus_IsNone(&err));
    B8 model_ready = model.mesh_count > 0 && model.skin_count > 0 &&
                     model.animation_count > 0 && model.nodes != null;
    Check(model_ready);
    if(!model_ready)
    {
        return;
    }

    U32 mesh_index = U32_Max;
    for(U32 i = 0; i < model.mesh_count; i += 1)
    {
        const GLTF_Mesh *candidate = &model.meshes[i];
        B8 skinned_candidate = candidate->skinned && candidate->skin_vertices != null &&
                               candidate->skin_index < model.skin_count &&
                               candidate->data.vertices != null &&
                               candidate->data.vertex_count > 0;
        if(skinned_candidate)
        {
            mesh_index = i;
            break;
        }
    }
    B8 mesh_found = mesh_index != U32_Max;
    Check(mesh_found);
    if(!mesh_found)
    {
        return;
    }

    const GLTF_Mesh *mesh = &model.meshes[mesh_index];
    const R3D_MeshData *mesh_data = &mesh->data;
    const GLTF_Skin *skin = &model.skins[mesh->skin_index];
    S32 walk_anim = GLTF_FindAnimation(&model, S("Walk"));
    Check(walk_anim >= 0);

    GLTF_Pose pose = GLTF_PoseAlloc(arena, &model);
    Check(pose.node_count == model.node_count);
    Check(pose.order != null);
    Check(PoseOrderValid(&model, &pose));

    U32 joint_count = skin->joint_count;
    U32 vertex_count = mesh_data->vertex_count;
    Mat4F32 *joint_matrices = PushArrayZero(arena, Mat4F32, joint_count);
    R3D_Vertex *rest_vertices = PushArrayZero(arena, R3D_Vertex, vertex_count);
    R3D_Vertex *walk_vertices = PushArrayZero(arena, R3D_Vertex, vertex_count);
    R3D_Vertex *scratch_vertices = PushArrayZero(arena, R3D_Vertex, vertex_count);

    // Rest pose (animation -1): skin matrices are identity and skinning
    // reproduces the bind vertices.
    GLTF_EvaluatePose(&model, -1, 0.0f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    for(U32 ji = 0; ji < joint_count; ji += 1)
    {
        Check(MatrixNearIdentity(joint_matrices[ji], 0.0001f));
    }
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, rest_vertices));
    for(U32 vi = 0; vi < vertex_count; vi += 1)
    {
        const R3D_Vertex *bind = &mesh_data->vertices[vi];
        const R3D_Vertex *rest = &rest_vertices[vi];
        Check(Near(rest->x, bind->x, 0.00001f));
        Check(Near(rest->y, bind->y, 0.00001f));
        Check(Near(rest->z, bind->z, 0.00001f));
        Check(Near(rest->nx, bind->nx, 0.00001f));
        Check(Near(rest->ny, bind->ny, 0.00001f));
        Check(Near(rest->nz, bind->nz, 0.00001f));
        Check(Near(rest->u, bind->u, 0.0000001f));
        Check(Near(rest->v, bind->v, 0.0000001f));
        Check(Near(rest->r, bind->r, 0.0000001f));
        Check(Near(rest->g, bind->g, 0.0000001f));
        Check(Near(rest->b, bind->b, 0.0000001f));
        Check(Near(rest->a, bind->a, 0.0000001f));
        if(g_failures > 30)
        {
            return;
        }
    }

    // Walk t=0 moves vertices away from the bind pose.
    GLTF_EvaluatePose(&model, walk_anim, 0.0f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    B8 matrix_differs = false;
    for(U32 ji = 0; ji < joint_count; ji += 1)
    {
        B8 identity = MatrixNearIdentity(joint_matrices[ji], 0.0001f);
        if(!identity)
        {
            matrix_differs = true;
            break;
        }
    }
    Check(matrix_differs);
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));
    F32 max_walk_delta = 0.0f;
    for(U32 vi = 0; vi < vertex_count; vi += 1)
    {
        F32 dx = walk_vertices[vi].x - rest_vertices[vi].x;
        F32 dy = walk_vertices[vi].y - rest_vertices[vi].y;
        F32 dz = walk_vertices[vi].z - rest_vertices[vi].z;
        F32 delta = sqrtf(dx * dx + dy * dy + dz * dz);
        if(delta > max_walk_delta)
        {
            max_walk_delta = delta;
        }
    }
    Check(max_walk_delta > 0.001f);

    F32 duration = 1.0f;
    if(model.animations != null && walk_anim >= 0)
    {
        duration = model.animations[walk_anim].duration;
    }
    Check(duration > 0.0f);

    // Loop wrap: t=0, duration, 2*duration match; 0.25, 1.25, -0.75 match.
    GLTF_EvaluatePose(&model, walk_anim, 0.0f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));

    GLTF_EvaluatePose(&model, walk_anim, duration, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    GLTF_EvaluatePose(&model, walk_anim, duration * 2.0f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    GLTF_EvaluatePose(&model, walk_anim, 0.25f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));

    GLTF_EvaluatePose(&model, walk_anim, 1.25f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    GLTF_EvaluatePose(&model, walk_anim, -0.75f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    // Non-loop clamp: negative -> 0, past duration -> duration.
    GLTF_EvaluatePose(&model, walk_anim, 0.0f, false, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));

    GLTF_EvaluatePose(&model, walk_anim, -5.0f, false, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    GLTF_EvaluatePose(&model, walk_anim, duration, false, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));

    GLTF_EvaluatePose(&model, walk_anim, duration + 5.0f, false, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, scratch_vertices));
    Check(VerticesNear(walk_vertices, scratch_vertices, vertex_count, 0.0001f));

    // Finite positions, unit normals, colors/UV preserved, sane bounds.
    GLTF_EvaluatePose(&model, walk_anim, 0.25f, true, &pose);
    Check(GLTF_ComputeSkinMatrices(&model, mesh->skin_index, &pose, joint_matrices));
    Check(GLTF_SkinMeshCPU(mesh, joint_matrices, walk_vertices));
    Vec3F32 mn = V3(1.0e30f, 1.0e30f, 1.0e30f);
    Vec3F32 mx = V3(-1.0e30f, -1.0e30f, -1.0e30f);
    for(U32 vi = 0; vi < vertex_count; vi += 1)
    {
        const R3D_Vertex *v = &walk_vertices[vi];
        const R3D_Vertex *bind = &mesh_data->vertices[vi];
        B8 finite_position = IsFiniteF32(v->x) && IsFiniteF32(v->y) && IsFiniteF32(v->z);
        B8 finite_normal = IsFiniteF32(v->nx) && IsFiniteF32(v->ny) && IsFiniteF32(v->nz);
        Check(finite_position && finite_normal);
        F32 normal_len = Vec3F32_Length(V3(v->nx, v->ny, v->nz));
        Check(Near(normal_len, 1.0f, 0.001f));
        Check(Near(v->u, bind->u, 0.000001f));
        Check(Near(v->v, bind->v, 0.000001f));
        Check(Near(v->r, bind->r, 0.000001f));
        Check(Near(v->g, bind->g, 0.000001f));
        Check(Near(v->b, bind->b, 0.000001f));
        Check(Near(v->a, bind->a, 0.000001f));
        if(v->x < mn.x) mn.x = v->x;
        if(v->y < mn.y) mn.y = v->y;
        if(v->z < mn.z) mn.z = v->z;
        if(v->x > mx.x) mx.x = v->x;
        if(v->y > mx.y) mx.y = v->y;
        if(v->z > mx.z) mx.z = v->z;
        if(g_failures > 30)
        {
            return;
        }
    }
    B8 bounds_sane = mn.x > -10.0f && mn.y > -10.0f && mn.z > -10.0f &&
                     mx.x < 10.0f && mx.y < 10.0f && mx.z < 10.0f &&
                     (mx.x - mn.x) > 0.1f && (mx.y - mn.y) > 0.1f &&
                     (mx.z - mn.z) > 0.1f;
    Check(bounds_sane);
    for(U32 i = 0; i < 3; i += 1)
    {
        Check(IsFiniteF32(mn.v[i]) && IsFiniteF32(mx.v[i]));
    }

    RenderElephantArtifact(arena, mesh, walk_vertices);
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestPoseSampling(&arena);
    TestSkinMatricesAndMeshBlend(&arena);
    TestElephantIntegration(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
