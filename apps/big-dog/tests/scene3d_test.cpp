// Minimal scene graph CPU tests: zero-init/Begin, AddNode hierarchy and growth,
// local/world transforms, visibility + draw list emission, and node raycast.
// No D3D device required.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/render3d.h"
#include "../code/big-dog-fw/scene3d.h"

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
NearV4(Vec4F32 a, Vec4F32 b, F32 eps)
{
    return Near(a.r, b.r, eps) && Near(a.g, b.g, eps) &&
           Near(a.b, b.b, eps) && Near(a.a, b.a, eps);
}

function B8
NearMat4(Mat4F32 a, Mat4F32 b, F32 eps)
{
    for(U32 i = 0; i < 16; i += 1)
    {
        if(!Near(a.m[i], b.m[i], eps))
        {
            return false;
        }
    }
    return true;
}

function void
TestZeroInitAndAddNode(Arena *arena)
{
    Scene3D_Scene zero_scene = {};
    Scene3D_Node zero_node = {};
    Check(zero_scene.arena == null);
    Check(zero_scene.nodes == null);
    Check(zero_scene.node_count == 0);
    Check(zero_scene.node_cap == 0);
    Check(zero_node.parent == 0);
    Check(!zero_node.visible);
    Check(zero_node.mesh == null);
    Check(zero_node.pick_mesh == null);
    Check(zero_node.name.data == null && zero_node.name.len == 0);

    // Zero-init scene is a valid empty scene; mutating calls are safe no-ops.
    Scene3D_UpdateWorld(&zero_scene);
    R3D_DrawList empty_dl = {};
    R3D_Begin(&empty_dl, arena);
    Scene3D_BuildDrawList(&zero_scene, &empty_dl);
    Check(empty_dl.cmd_count == 0);
    Ray3F32 empty_ray = { V3(0, 0, 5), V3(0, 0, -1) };
    F32 empty_t = -1.0f;
    S32 empty_node = -2;
    Check(!Scene3D_Raycast(&zero_scene, empty_ray, &empty_t, &empty_node));
    Check(empty_t == -1.0f && empty_node == -2);
    Check(Scene3D_AddNode(&zero_scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                          V3(1, 1, 1), S("sin arena")) == -1);
    Scene3D_UpdateWorld(null);
    Scene3D_BuildDrawList(null, &empty_dl);
    Scene3D_BuildDrawList(&zero_scene, null);
    Check(!Scene3D_Raycast(null, empty_ray, null, null));
    Check(Scene3D_NodeAt(null, 0) == null);
    Scene3D_Begin(null, arena);

    Scene3D_Scene no_arena = {};
    Scene3D_Begin(&no_arena, null);
    Check(no_arena.arena == null);
    Check(no_arena.nodes == null);
    Check(no_arena.node_count == 0);
    Check(Scene3D_AddNode(&no_arena, -1, V3(0, 0, 0), QuatF32_Identity(),
                          V3(1, 1, 1), S("x")) == -1);

    Scene3D_Scene scene = {};
    Scene3D_Begin(&scene, arena);
    Check(scene.arena == arena);
    Check(scene.node_count == 0);
    Check(scene.node_cap > 0);
    Check(scene.nodes != null);

    char stack_name[] = "Raíz";
    S32 root = Scene3D_AddNode(&scene, -1, V3(1, 2, 3), QuatF32_Identity(),
                               V3(2, 3, 4), String8_FromCString(stack_name));
    Check(root == 0);
    Check(scene.node_count == 1);
    Scene3D_Node *root_node = Scene3D_NodeAt(&scene, root);
    Check(root_node != null);
    Check(root_node->parent == -1);
    Check(root_node->visible);
    Check(root_node->mesh == null);
    Check(root_node->pick_mesh == null);
    Check(NearV3(root_node->translation, V3(1, 2, 3), 0.0001f));
    Check(NearV3(root_node->scale, V3(2, 3, 4), 0.0001f));
    Check(String8_Equal(root_node->name, S("Raíz")));
    Check(root_node->name.data != (U8 *)stack_name);
    Check(root_node->name.data[root_node->name.len] == 0);
    Check(NearMat4(root_node->local, Mat4F32_Compose(V3(1, 2, 3), QuatF32_Identity(),
                                                     V3(2, 3, 4)), 0.0001f));
    stack_name[0] = 'X';
    Check(root_node->name.data[0] == 'R');

    // Invalid parents are rejected without appending.
    Check(Scene3D_AddNode(&scene, 1, V3(0, 0, 0), QuatF32_Identity(),
                          V3(1, 1, 1), S("padre futuro")) == -1);
    Check(Scene3D_AddNode(&scene, -2, V3(0, 0, 0), QuatF32_Identity(),
                          V3(1, 1, 1), S("padre negativo")) == -1);
    Check(Scene3D_AddNode(&scene, 99, V3(0, 0, 0), QuatF32_Identity(),
                          V3(1, 1, 1), S("padre lejano")) == -1);
    Check(scene.node_count == 1);

    S32 child = Scene3D_AddNode(&scene, root, V3(0.5f, 0.0f, 0.0f),
                                QuatF32_Identity(), V3(1, 1, 1), S("Hijo"));
    Check(child == 1);
    Check(scene.nodes[child].parent == root);

    S32 empty_name_node = Scene3D_AddNode(&scene, -1, V3(0, 0, 0),
                                          QuatF32_Identity(), V3(1, 1, 1),
                                          String8{});
    Check(empty_name_node == 2);
    Check(scene.nodes[empty_name_node].name.len == 0);
    Check(scene.nodes[empty_name_node].name.data != null);
    Check(scene.nodes[empty_name_node].name.data[0] == 0);

    // Growth past the initial capacity preserves earlier nodes by index.
    U32 before_count = scene.node_count;
    for(U32 i = 0; i < 40; i += 1)
    {
        S32 index = Scene3D_AddNode(&scene, -1, V3((F32)i, -1.0f, 0.0f),
                                    QuatF32_Identity(), V3(1, 1, 1),
                                    S("Crecimiento"));
        Check(index == (S32)(before_count + i));
    }
    Check(scene.node_count == before_count + 40);
    Check(scene.node_cap >= scene.node_count);
    Check(scene.nodes[root].parent == -1);
    Check(NearV3(scene.nodes[root].translation, V3(1, 2, 3), 0.0001f));
    Check(String8_Equal(scene.nodes[root].name, S("Raíz")));
    Check(scene.nodes[child].parent == root);
    Check(String8_Equal(scene.nodes[child].name, S("Hijo")));
    Check(scene.nodes[empty_name_node].name.len == 0);
    Check(scene.nodes[empty_name_node].name.data[0] == 0);
    for(U32 i = 0; i < 40; i += 1)
    {
        U32 index = before_count + i;
        Check(Near(scene.nodes[index].translation.x, (F32)i, 0.0001f));
        Check(Near(scene.nodes[index].translation.y, -1.0f, 0.0001f));
        Check(String8_Equal(scene.nodes[index].name, S("Crecimiento")));
        Check(scene.nodes[index].visible);
    }

    Check(Scene3D_NodeAt(&scene, -1) == null);
    Check(Scene3D_NodeAt(&scene, (S32)scene.node_count) == null);
    Check(Scene3D_NodeAt(&scene, 0) == &scene.nodes[0]);
}

function void
TestZeroInitNodeSemantics(Arena *arena)
{
    Scene3D_Scene scene = {};
    Scene3D_Begin(&scene, arena);
    S32 index = Scene3D_AddNode(&scene, -1, V3(1, 2, 3), QuatF32_Identity(),
                                V3(1, 1, 1), S("Temporal"));
    Check(index == 0);
    scene.nodes[0] = Scene3D_Node{};
    Check(!scene.nodes[0].visible);

    R3D_MeshData box = R3D_MakeBox(arena, 2.0f, 2.0f, 2.0f);
    R3D_GPUMesh mesh = {};
    mesh.vb = (void *)0x1;
    mesh.ib = (void *)0x2;
    mesh.vertex_count = box.vertex_count;
    mesh.index_count = box.index_count;
    scene.nodes[0].mesh = &mesh;
    scene.nodes[0].pick_mesh = &box;

    Scene3D_UpdateWorld(&scene);
    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);
    Scene3D_BuildDrawList(&scene, &dl);
    Check(dl.cmd_count == 0);
    Ray3F32 ray = { V3(0, 0, 5), V3(0, 0, -1) };
    Check(!Scene3D_Raycast(&scene, ray, null, null));

    // Opting in makes the zero-init node drawable, but its zero scale is
    // singular so raycast against it still misses safely.
    Scene3D_SetVisible(&scene, 0, true);
    Scene3D_UpdateWorld(&scene);
    R3D_Begin(&dl, arena);
    Scene3D_BuildDrawList(&scene, &dl);
    Check(dl.cmd_count == 1);
    Check(!Scene3D_Raycast(&scene, ray, null, null));
}

function void
TestWorldTransforms(Arena *arena)
{
    Scene3D_Scene scene = {};
    Scene3D_Begin(&scene, arena);

    QuatF32 qy90 = QuatF32_FromAxisAngle(V3(0.0f, 1.0f, 0.0f), 1.57079632679f);
    S32 root = Scene3D_AddNode(&scene, -1, V3(10, 0, 0), qy90,
                               V3(2, 2, 2), S("Padre"));
    S32 child = Scene3D_AddNode(&scene, root, V3(1, 0, 0),
                                QuatF32_Identity(), V3(1, 1, 1), S("Hijo"));
    S32 grand = Scene3D_AddNode(&scene, child, V3(0, 1, 0),
                                QuatF32_Identity(), V3(0.5f, 0.5f, 0.5f),
                                S("Nieto"));
    S32 root_b = Scene3D_AddNode(&scene, -1, V3(0, 2, 0),
                                 QuatF32_Identity(), V3(1, 1, 1), S("Raíz B"));
    S32 zero_q = Scene3D_AddNode(&scene, -1, V3(3, 4, 5), QuatF32{},
                                 V3(2, 3, 4), S("CeroQ"));
    Check(root == 0 && child == 1 && grand == 2 && root_b == 3 && zero_q == 4);

    Scene3D_UpdateWorld(&scene);

    Mat4F32 root_local = Mat4F32_Compose(V3(10, 0, 0), qy90, V3(2, 2, 2));
    Check(NearMat4(scene.nodes[root].local, root_local, 0.0001f));
    Check(NearMat4(scene.nodes[root].world, root_local, 0.0001f));

    Mat4F32 child_local = Mat4F32_Compose(V3(1, 0, 0), QuatF32_Identity(), V3(1, 1, 1));
    Check(NearMat4(scene.nodes[child].local, child_local, 0.0001f));
    Mat4F32 child_world = Mat4F32_Multiply(root_local, child_local);
    Check(NearMat4(scene.nodes[child].world, child_world, 0.0001f));

    // Parent T(10,0,0) * RotY(90) * S(2) maps child point (1,0,0) to (10,0,-4).
    Vec3F32 child_world_point = Mat4F32_TransformPoint(scene.nodes[child].world,
                                                       V3(1, 0, 0));
    Check(NearV3(child_world_point, V3(10, 0, -4), 0.0001f));

    Mat4F32 grand_local = Mat4F32_Compose(V3(0, 1, 0), QuatF32_Identity(), V3(0.5f, 0.5f, 0.5f));
    Mat4F32 grand_world = Mat4F32_Multiply(child_world, grand_local);
    Check(NearMat4(scene.nodes[grand].local, grand_local, 0.0001f));
    Check(NearMat4(scene.nodes[grand].world, grand_world, 0.0001f));
    Vec3F32 grand_origin = Mat4F32_TransformPoint(scene.nodes[grand].world, V3(0, 0, 0));
    Vec3F32 expected_grand_origin = Mat4F32_TransformPoint(scene.nodes[child].world,
                                                           V3(0, 1, 0));
    Check(NearV3(grand_origin, expected_grand_origin, 0.0001f));

    Mat4F32 root_b_local = Mat4F32_Compose(V3(0, 2, 0), QuatF32_Identity(), V3(1, 1, 1));
    Check(NearMat4(scene.nodes[root_b].world, root_b_local, 0.0001f));

    Mat4F32 zero_q_expected = Mat4F32_Compose(V3(3, 4, 5), QuatF32_Identity(),
                                              V3(2, 3, 4));
    Check(NearMat4(scene.nodes[zero_q].world, zero_q_expected, 0.0001f));

    // Changing TRS is picked up on the next UpdateWorld, including children.
    Scene3D_SetNodeTRS(&scene, root, V3(-1, 0, 0), QuatF32_Identity(), V3(1, 1, 1));
    Scene3D_SetNodeTRS(&scene, child, V3(0, 0, 2), QuatF32_Identity(), V3(1, 1, 1));
    Scene3D_UpdateWorld(&scene);
    Mat4F32 new_root_expected = Mat4F32_Compose(V3(-1, 0, 0), QuatF32_Identity(),
                                                V3(1, 1, 1));
    Check(NearMat4(scene.nodes[root].world, new_root_expected, 0.0001f));
    Vec3F32 child_origin = Mat4F32_TransformPoint(scene.nodes[child].world, V3(0, 0, 0));
    Check(NearV3(child_origin, V3(-1, 0, 2), 0.0001f));
    Vec3F32 grand_origin_after = Mat4F32_TransformPoint(scene.nodes[grand].world, V3(0, 0, 0));
    Check(NearV3(grand_origin_after, V3(-1, 1, 2), 0.0001f));

    // Invalid indices in setters are safe no-ops.
    Mat4F32 before_bad = scene.nodes[root].local;
    Scene3D_SetNodeTRS(&scene, -1, V3(9, 9, 9), QuatF32_Identity(), V3(9, 9, 9));
    Scene3D_SetNodeTRS(null, 0, V3(9, 9, 9), QuatF32_Identity(), V3(9, 9, 9));
    Scene3D_SetMaterial(&scene, -1, R3D_MaterialUnlit(V4(1, 0, 0, 1)));
    Scene3D_SetVisible(null, 0, true);
    Check(NearMat4(scene.nodes[root].local, before_bad, 0.0001f));

    // Invalid parents fall back to root behavior during UpdateWorld.
    scene.nodes[grand].parent = (S32)scene.node_count;
    scene.nodes[root].parent = root;
    scene.nodes[child].parent = -5;
    Scene3D_UpdateWorld(&scene);
    Check(NearMat4(scene.nodes[grand].world, scene.nodes[grand].local, 0.0001f));
    Check(NearMat4(scene.nodes[root].world, scene.nodes[root].local, 0.0001f));
    Check(NearMat4(scene.nodes[child].world, scene.nodes[child].local, 0.0001f));
}

function void
TestDrawListAndVisibility(Arena *arena)
{
    R3D_GPUMesh mesh_a = {};
    mesh_a.vb = (void *)0x11;
    mesh_a.ib = (void *)0x12;
    mesh_a.vertex_count = 24;
    mesh_a.index_count = 36;

    R3D_GPUMesh mesh_b = {};
    mesh_b.vb = (void *)0x21;
    mesh_b.ib = (void *)0x22;
    mesh_b.vertex_count = 4;
    mesh_b.index_count = 6;

    R3D_GPUMesh line_mesh = {};
    line_mesh.vb = (void *)0x31;
    line_mesh.ib = (void *)0x32;
    line_mesh.vertex_count = 4;
    line_mesh.index_count = 4;
    line_mesh.topology = R3D_Topology_Lines;

    R3D_GPUMesh empty_mesh = {};

    R3D_GPUMesh bad_mesh = {};
    bad_mesh.vb = (void *)0x41;
    bad_mesh.ib = (void *)0x42;
    bad_mesh.vertex_count = 4;
    bad_mesh.index_count = 4; // not a multiple of 3
    bad_mesh.topology = R3D_Topology_Triangles;

    R_Texture fake_texture = {};
    R3D_Material mat_a = R3D_MaterialLit(V4(0.25f, 0.5f, 0.75f, 1.0f));
    R3D_Material mat_hidden = R3D_MaterialUnlit(V4(0.9f, 0.1f, 0.2f, 1.0f));
    R3D_Material mat_line = R3D_MaterialLine(V4(1.0f, 0.5f, 0.25f, 1.0f));
    R3D_Material mat_b = R3D_MaterialTexturedLit(V4(1.0f, 1.0f, 1.0f, 1.0f), &fake_texture);
    mat_b.flags |= R3D_MaterialFlag_Specular;
    mat_b.specular_color = V3(0.8f, 0.7f, 0.6f);
    mat_b.shininess = 64.0f;

    Scene3D_Scene scene = {};
    Scene3D_Begin(&scene, arena);

    S32 n0 = Scene3D_AddNode(&scene, -1, V3(1, 0, 0), QuatF32_Identity(),
                             V3(2, 1, 1), S("A"));
    Scene3D_SetMesh(&scene, n0, &mesh_a, mat_a, null);
    S32 n1 = Scene3D_AddNode(&scene, -1, V3(5, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("Oculto"));
    Scene3D_SetMesh(&scene, n1, &mesh_b, mat_hidden, null);
    Scene3D_SetVisible(&scene, n1, false);
    S32 n2 = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("SinMalla"));
    (void)n2;
    S32 n3 = Scene3D_AddNode(&scene, -1, V3(0, 2, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("Linea"));
    Scene3D_SetMesh(&scene, n3, &line_mesh, mat_line, null);
    S32 n4 = Scene3D_AddNode(&scene, -1, V3(-2, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("B"));
    Scene3D_SetMesh(&scene, n4, &mesh_b, mat_b, null);
    S32 n5 = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("Vacia"));
    Scene3D_SetMesh(&scene, n5, &empty_mesh, mat_a, null);
    S32 n6 = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("Nula"));
    Scene3D_SetMesh(&scene, n6, null, mat_a, null);
    S32 n7 = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                             V3(1, 1, 1), S("Invalida"));
    Scene3D_SetMesh(&scene, n7, &bad_mesh, mat_a, null);
    S32 n8 = Scene3D_AddNode(&scene, -1, V3(3, 4, 5), QuatF32_Identity(),
                             V3(1, 1, 1), S("B visible"));
    Scene3D_SetMesh(&scene, n8, &mesh_b, mat_a, null);

    Scene3D_UpdateWorld(&scene);
    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);
    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(60.0f), 1.0f, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(0, 2, 8), V3(0, 0, 0), V3(0, 1, 0));
    R3D_SetCamera(&dl, proj, view, V3(0, 2, 8));
    Scene3D_BuildDrawList(&scene, &dl);

    Check(dl.cmd_count == 4);
    Check(dl.cmds[0].mesh == &mesh_a);
    Check(NearMat4(dl.cmds[0].model, scene.nodes[n0].world, 0.0001f));
    Check(NearV4(dl.cmds[0].color, mat_a.color, 0.0001f));
    Check(dl.cmds[0].flags == 0);
    Check(dl.cmds[0].normal_matrix.m[0] > 0.0f);
    Check(dl.cmds[0].sort_index == 0u);

    Check(dl.cmds[1].mesh == &line_mesh);
    Check(NearMat4(dl.cmds[1].model, scene.nodes[n3].world, 0.0001f));
    Check(NearV4(dl.cmds[1].color, mat_line.color, 0.0001f));
    Check(dl.cmds[1].flags == R3D_MaterialFlag_Unlit);
    Check(dl.cmds[1].sort_index == 1u);

    Check(dl.cmds[2].mesh == &mesh_b);
    Check(NearMat4(dl.cmds[2].model, scene.nodes[n4].world, 0.0001f));
    Check(dl.cmds[2].texture == &fake_texture);
    U32 expected_b_flags = R3D_MaterialFlag_Textured | R3D_MaterialFlag_Specular;
    Check(dl.cmds[2].flags == expected_b_flags);
    Check(NearV3(dl.cmds[2].specular_color, V3(0.8f, 0.7f, 0.6f), 0.0001f));
    Check(Near(dl.cmds[2].shininess, 64.0f, 0.0001f));
    Check(dl.cmds[2].sort_index == 2u);

    Check(dl.cmds[3].mesh == &mesh_b);
    Check(NearMat4(dl.cmds[3].model, scene.nodes[n8].world, 0.0001f));
    Check(dl.cmds[3].sort_index == 3u);

    // Visibility, material and transform updates without changing mesh/pick.
    Scene3D_SetVisible(&scene, n0, false);
    Scene3D_SetVisible(&scene, n1, true);
    R3D_Material mat_b_unlit = R3D_MaterialUnlit(V4(0.1f, 0.2f, 0.3f, 1.0f));
    Scene3D_SetMaterial(&scene, n4, mat_b_unlit);
    Scene3D_SetNodeTRS(&scene, n8, V3(7, 8, 9), QuatF32_Identity(), V3(1, 1, 1));
    Scene3D_UpdateWorld(&scene);

    R3D_Begin(&dl, arena);
    Scene3D_BuildDrawList(&scene, &dl);
    Check(dl.cmd_count == 4);
    Check(dl.cmds[0].mesh == &mesh_b);
    Check(NearV4(dl.cmds[0].color, mat_hidden.color, 0.0001f));
    Check(dl.cmds[0].flags == R3D_MaterialFlag_Unlit);
    Check(dl.cmds[1].mesh == &line_mesh);
    Check(dl.cmds[2].mesh == &mesh_b);
    Check(NearV4(dl.cmds[2].color, mat_b_unlit.color, 0.0001f));
    Check(dl.cmds[2].flags == R3D_MaterialFlag_Unlit);
    Check(dl.cmds[2].texture == null);
    Check(dl.cmds[3].mesh == &mesh_b);
    Check(Near(dl.cmds[3].model.m[12], 7.0f, 0.0001f));
    Check(Near(dl.cmds[3].model.m[13], 8.0f, 0.0001f));
    Check(Near(dl.cmds[3].model.m[14], 9.0f, 0.0001f));

    // Clearing the mesh via SetMesh skips the node; null args are safe.
    Scene3D_SetMesh(&scene, n8, null, mat_a, null);
    R3D_Begin(&dl, arena);
    Scene3D_BuildDrawList(&scene, &dl);
    Check(dl.cmd_count == 3);
    Scene3D_BuildDrawList(null, &dl);
    Scene3D_BuildDrawList(&scene, null);
    Check(dl.cmd_count == 3);
}

function void
TestRaycast(Arena *arena)
{
    R3D_MeshData box = R3D_MakeBox(arena, 2.0f, 2.0f, 2.0f);
    R3D_MeshData plane = R3D_MakePlane(arena, 4.0f, 4.0f);
    R3D_MeshData lines = R3D_MakeAxes(arena, 1.0f);

    R3D_GPUMesh dummy_gpu = {};
    dummy_gpu.vb = (void *)0x1;
    dummy_gpu.ib = (void *)0x2;
    dummy_gpu.vertex_count = box.vertex_count;
    dummy_gpu.index_count = box.index_count;

    Scene3D_Scene scene = {};
    Scene3D_Begin(&scene, arena);

    S32 far_node = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                                   V3(1, 1, 1), S("Lejos"));
    Scene3D_SetMesh(&scene, far_node, &dummy_gpu, R3D_MaterialLit(V4(1, 1, 1, 1)), &box);
    S32 near_node = Scene3D_AddNode(&scene, -1, V3(0, 0, 4), QuatF32_Identity(),
                                    V3(1, 1, 1), S("Cerca"));
    Scene3D_SetMesh(&scene, near_node, null, R3D_MaterialLit(V4(1, 1, 1, 1)), &box);
    S32 hidden = Scene3D_AddNode(&scene, -1, V3(0, 0, 6), QuatF32_Identity(),
                                 V3(1, 1, 1), S("Oculto"));
    Scene3D_SetMesh(&scene, hidden, &dummy_gpu, R3D_MaterialLit(V4(1, 1, 1, 1)), &box);
    Scene3D_SetVisible(&scene, hidden, false);
    S32 no_pick = Scene3D_AddNode(&scene, -1, V3(0, 0, 8), QuatF32_Identity(),
                                  V3(1, 1, 1), S("SinPick"));
    Scene3D_SetMesh(&scene, no_pick, &dummy_gpu, R3D_MaterialLit(V4(1, 1, 1, 1)), null);
    S32 line_pick = Scene3D_AddNode(&scene, -1, V3(0, 0, 10), QuatF32_Identity(),
                                    V3(1, 1, 1), S("LineaPick"));
    Scene3D_SetMesh(&scene, line_pick, &dummy_gpu, R3D_MaterialLit(V4(1, 1, 1, 1)), &lines);

    Scene3D_UpdateWorld(&scene);
    Ray3F32 ray = { V3(0, 0, 12), V3(0, 0, -1) };
    F32 t = -1.0f;
    S32 node = -1;
    Check(Scene3D_Raycast(&scene, ray, &t, &node));
    Check(node == near_node);
    Check(Near(t, 7.0f, 0.0001f)); // front face of box centered at z=4 (z=5)

    Check(Scene3D_Raycast(&scene, ray, null, null));
    F32 t_only = -1.0f;
    Check(Scene3D_Raycast(&scene, ray, &t_only, null));
    Check(Near(t_only, 7.0f, 0.0001f));
    S32 node_only = -1;
    Check(Scene3D_Raycast(&scene, ray, null, &node_only));
    Check(node_only == near_node);

    // Hiding the nearest leaves the far box (front face z=1 -> t=11).
    Scene3D_SetVisible(&scene, near_node, false);
    Scene3D_UpdateWorld(&scene);
    Check(Scene3D_Raycast(&scene, ray, &t, &node));
    Check(node == far_node);
    Check(Near(t, 11.0f, 0.0001f));

    // Enabling the closer hidden node makes it win (front face z=7 -> t=5).
    Scene3D_SetVisible(&scene, hidden, true);
    Scene3D_UpdateWorld(&scene);
    Check(Scene3D_Raycast(&scene, ray, &t, &node));
    Check(node == hidden);
    Check(Near(t, 5.0f, 0.0001f));

    // Miss leaves output values untouched.
    Ray3F32 miss_ray = { V3(10, 0, 12), V3(0, 0, -1) };
    F32 miss_t = 123.0f;
    S32 miss_node = 77;
    Check(!Scene3D_Raycast(&scene, miss_ray, &miss_t, &miss_node));
    Check(miss_t == 123.0f && miss_node == 77);

    // Degenerate ray and null scene miss.
    Ray3F32 zero_ray = { V3(0, 0, 12), V3(0, 0, 0) };
    Check(!Scene3D_Raycast(&scene, zero_ray, &t, &node));
    Check(!Scene3D_Raycast(null, ray, &t, &node));

    // Transformed hierarchy: child world = parent T(3,0,0) * S(2) * child local.
    Scene3D_Scene hierarchy = {};
    Scene3D_Begin(&hierarchy, arena);
    S32 parent = Scene3D_AddNode(&hierarchy, -1, V3(3, 0, 0), QuatF32_Identity(),
                                 V3(2, 2, 2), S("Padre"));
    S32 child = Scene3D_AddNode(&hierarchy, parent, V3(0, 0, 0), QuatF32_Identity(),
                                V3(1, 1, 1), S("Hijo"));
    Scene3D_SetMesh(&hierarchy, child, &dummy_gpu, R3D_MaterialLit(V4(1, 1, 1, 1)), &box);
    Scene3D_UpdateWorld(&hierarchy);

    Ray3F32 z_ray = { V3(3, 0, 10), V3(0, 0, -1) };
    Check(Scene3D_Raycast(&hierarchy, z_ray, &t, &node));
    Check(node == child);
    Check(Near(t, 8.0f, 0.0001f)); // world box z extent 2, front face z=2

    QuatF32 qy90 = QuatF32_FromAxisAngle(V3(0, 1, 0), 1.57079632679f);
    Scene3D_SetNodeTRS(&hierarchy, parent, V3(3, 0, 2), qy90, V3(2, 2, 2));
    Scene3D_UpdateWorld(&hierarchy);
    Ray3F32 z_ray2 = { V3(3, 0, 10), V3(0, 0, -1) };
    Check(Scene3D_Raycast(&hierarchy, z_ray2, &t, &node));
    Check(node == child);
    Check(Near(t, 6.0f, 0.0001f)); // center z=2, front z=4
    Ray3F32 x_ray = { V3(10, 0, 2), V3(-1, 0, 0) };
    Check(Scene3D_Raycast(&hierarchy, x_ray, &t, &node));
    Check(node == child);
    Check(Near(t, 5.0f, 0.0001f)); // center x=3, half extent 2 -> x=5

    // Visibility is per-node, not inherited by children.
    Scene3D_SetVisible(&hierarchy, parent, false);
    Check(Scene3D_Raycast(&hierarchy, z_ray2, &t, &node));
    Check(node == child);

    // Ground plane node.
    Scene3D_Scene ground_scene = {};
    Scene3D_Begin(&ground_scene, arena);
    S32 ground = Scene3D_AddNode(&ground_scene, -1, V3(0, -1.5f, 0),
                                 QuatF32_Identity(), V3(24, 1, 24), S("Piso"));
    Scene3D_SetMesh(&ground_scene, ground, &dummy_gpu,
                    R3D_MaterialLit(V4(1, 1, 1, 1)), &plane);
    Scene3D_UpdateWorld(&ground_scene);
    Ray3F32 down_ray = { V3(0, 5, 0), V3(0, -1, 0) };
    Check(Scene3D_Raycast(&ground_scene, down_ray, &t, &node));
    Check(node == ground);
    Check(Near(t, 6.5f, 0.0001f));
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestZeroInitAndAddNode(&arena);
    TestZeroInitNodeSemantics(&arena);
    TestWorldTransforms(&arena);
    TestDrawListAndVisibility(&arena);
    TestRaycast(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
