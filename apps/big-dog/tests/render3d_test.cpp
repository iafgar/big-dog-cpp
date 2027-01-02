// Render 3D CPU-side tests: math conventions, geometry winding/normals and
// draw-list emission with GPU mesh handles. No D3D device required.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/render3d.h"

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

function void
TestMath(void)
{
    Vec3F32 x = V3(1.0f, 0.0f, 0.0f);
    Vec3F32 y = V3(0.0f, 1.0f, 0.0f);
    Check(NearV3(Vec3F32_Cross(x, y), V3(0.0f, 0.0f, 1.0f), 0.0001f));
    Check(Near(Vec3F32_Dot(V3(1, 2, 3), V3(4, -5, 6)), 12.0f, 0.0001f));
    Check(Near(Vec3F32_Length(V3(3, 4, 0)), 5.0f, 0.0001f));

    Mat4F32 identity = Mat4F32_Identity();
    Check(NearV3(Mat4F32_TransformPoint(identity, V3(2, 3, 4)), V3(2, 3, 4), 0.0001f));

    Mat4F32 t = Mat4F32_Translate(V3(10.0f, -2.0f, 0.5f));
    Check(NearV3(Mat4F32_TransformPoint(t, V3(1, 1, 1)), V3(11, -1, 1.5f), 0.0001f));

    // Right-handed rotation around +Y: +X rotates toward -Z.
    Mat4F32 ry = Mat4F32_RotateY(3.14159265f * 0.5f);
    Check(NearV3(Mat4F32_TransformPoint(ry, V3(1, 0, 0)), V3(0, 0, -1), 0.0001f));
    Mat4F32 rx = Mat4F32_RotateX(3.14159265f * 0.5f);
    Check(NearV3(Mat4F32_TransformPoint(rx, V3(0, 1, 0)), V3(0, 0, 1), 0.0001f));

    // Perspective maps near/far to D3D depth 0/1.
    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(90.0f), 1.0f, 1.0f, 10.0f);
    Vec3F32 near_pt = Mat4F32_TransformPoint(proj, V3(0, 0, -1.0f));
    Vec3F32 far_pt = Mat4F32_TransformPoint(proj, V3(0, 0, -10.0f));
    Check(Near(near_pt.z, 0.0f, 0.0001f));
    Check(Near(far_pt.z, 1.0f, 0.0001f));
    Vec3F32 side_pt = Mat4F32_TransformPoint(proj, V3(1.0f, 0, -1.0f));
    Check(Near(side_pt.x, 1.0f, 0.0001f)); // fov 90 => f=1

    // LookAt: camera at +Z looking at origin sees origin 5 units down -Z.
    Mat4F32 view = Mat4F32_LookAt(V3(0, 0, 5), V3(0, 0, 0), V3(0, 1, 0));
    Check(NearV3(Mat4F32_TransformPoint(view, V3(0, 0, 0)), V3(0, 0, -5), 0.0001f));
    Check(NearV3(Mat4F32_TransformPoint(view, V3(0, 0, 5)), V3(0, 0, 0), 0.0001f));
    Check(NearV3(Mat4F32_TransformPoint(view, V3(1, 0, 0)), V3(1, 0, -5), 0.0001f));

    // Matrix inverse round-trips.
    Mat4F32 m = Mat4F32_Multiply(t, Mat4F32_Multiply(ry, Mat4F32_Scale(V3(2, 3, 4))));
    Mat4F32 inv = {};
    Check(Mat4F32_Inverse(m, &inv));
    Mat4F32 prod = Mat4F32_Multiply(m, inv);
    for(U32 col = 0; col < 4; col += 1)
    {
        for(U32 row = 0; row < 4; row += 1)
        {
            F32 expected = (col == row) ? 1.0f : 0.0f;
            Check(Near(prod.m[col * 4 + row], expected, 0.0001f));
        }
    }

    // Normal matrix compensates non-uniform scale.
    Mat3F32 normal_mat = Mat3F32_NormalFromMat4(Mat4F32_Scale(V3(2, 3, 4)));
    F32 *nmat = normal_mat.m;
    Check(Near(nmat[0], 0.5f, 0.0001f));
    Check(Near(nmat[4], 1.0f / 3.0f, 0.0001f));
    Check(Near(nmat[8], 0.25f, 0.0001f));
}

function void
CheckTriangleWinding(const R3D_MeshData *mesh)
{
    for(U32 i = 0; i + 2 < mesh->index_count; i += 3)
    {
        U16 ia = mesh->indices[i + 0];
        U16 ib = mesh->indices[i + 1];
        U16 ic = mesh->indices[i + 2];
        Check(ia < mesh->vertex_count && ib < mesh->vertex_count && ic < mesh->vertex_count);

        R3D_Vertex a = mesh->vertices[ia];
        R3D_Vertex b = mesh->vertices[ib];
        R3D_Vertex c = mesh->vertices[ic];
        Vec3F32 pa = V3(a.x, a.y, a.z);
        Vec3F32 pb = V3(b.x, b.y, b.z);
        Vec3F32 pc = V3(c.x, c.y, c.z);
        Vec3F32 cross = Vec3F32_Cross(Vec3F32_Sub(pb, pa), Vec3F32_Sub(pc, pa));
        Vec3F32 n = V3(a.nx, a.ny, a.nz);
        F32 area2 = Vec3F32_Length(cross);
        Check(area2 > 0.000001f);
        Check(Vec3F32_Dot(cross, n) > 0.0f);
    }
}

function void
TestGeometry(Arena *arena)
{
    R3D_MeshData box = R3D_MakeBox(arena, 2.0f, 4.0f, 6.0f);
    Check(box.vertex_count == 24);
    Check(box.index_count == 36);
    CheckTriangleWinding(&box);

    F32 min_x = 1000.0f, max_x = -1000.0f;
    F32 min_y = 1000.0f, max_y = -1000.0f;
    F32 min_z = 1000.0f, max_z = -1000.0f;
    for(U32 i = 0; i < box.vertex_count; i += 1)
    {
        R3D_Vertex v = box.vertices[i];
        if(v.x < min_x) min_x = v.x;
        if(v.x > max_x) max_x = v.x;
        if(v.y < min_y) min_y = v.y;
        if(v.y > max_y) max_y = v.y;
        if(v.z < min_z) min_z = v.z;
        if(v.z > max_z) max_z = v.z;
        F32 nlen = Vec3F32_Length(V3(v.nx, v.ny, v.nz));
        Check(Near(nlen, 1.0f, 0.0001f));
        // Axis-aligned box normals should be exactly one unit axis.
        F32 axis_abs = Abs(v.nx) + Abs(v.ny) + Abs(v.nz);
        Check(Near(axis_abs, 1.0f, 0.0001f));
    }
    Check(Near(min_x, -1.0f, 0.0001f) && Near(max_x, 1.0f, 0.0001f));
    Check(Near(min_y, -2.0f, 0.0001f) && Near(max_y, 2.0f, 0.0001f));
    Check(Near(min_z, -3.0f, 0.0001f) && Near(max_z, 3.0f, 0.0001f));

    R3D_MeshData plane = R3D_MakePlane(arena, 4.0f, 2.0f);
    Check(plane.vertex_count == 4);
    Check(plane.index_count == 6);
    CheckTriangleWinding(&plane);
    for(U32 i = 0; i < plane.vertex_count; i += 1)
    {
        Check(Near(plane.vertices[i].nx, 0.0f, 0.0001f));
        Check(Near(plane.vertices[i].ny, 1.0f, 0.0001f));
        Check(Near(plane.vertices[i].nz, 0.0f, 0.0001f));
    }

    R3D_MeshData sphere = R3D_MakeSphere(arena, 2.0f, 12, 8);
    Check(sphere.vertex_count == 13 * 9);
    Check(sphere.index_count == 2u * 12u * 7u * 3u);
    CheckTriangleWinding(&sphere);
    for(U32 i = 0; i < sphere.vertex_count; i += 1)
    {
        R3D_Vertex v = sphere.vertices[i];
        Vec3F32 p = V3(v.x, v.y, v.z);
        Check(Near(Vec3F32_Length(p), 2.0f, 0.0001f));
        Check(Near(Vec3F32_Length(V3(v.nx, v.ny, v.nz)), 1.0f, 0.0001f));
        Check(v.u >= 0.0f && v.u <= 1.0f);
        Check(v.v >= 0.0f && v.v <= 1.0f);
    }
}

function void
TestDrawList(Arena *arena)
{
    R3D_MeshData box = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    R3D_GPUMesh mesh = {};
    mesh.vb = (void *)0x1;
    mesh.ib = (void *)0x2;
    mesh.vertex_count = box.vertex_count;
    mesh.index_count = box.index_count;

    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);

    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(0, 0, 5), V3(0, 0, 0), V3(0, 1, 0));
    R3D_SetCamera(&dl, proj, view, V3(0, 0, 5));
    R3D_SetLighting(&dl, V4(0.25f, 0.25f, 0.25f, 1.0f), V3(0, 2, 1), V4(1, 1, 1, 1));
    Check(Near(Vec3F32_Length(dl.light_dir), 1.0f, 0.0001f));

    R3D_SetNoise(&dl, null, 4.0f, 2.0f);
    Check(Near(dl.noise_scale, 4.0f, 0.0001f));
    Check(Near(dl.noise_strength, 1.0f, 0.0001f)); // clamped
    Check(dl.noise_texture == null);

    for(U32 i = 0; i < R3D_MAX_POINT_LIGHTS + 2; i += 1)
    {
        R3D_AddPointLight(&dl, V3((F32)i, 0, 0), V4(1, 0, 0, 2.0f), 5.0f);
    }
    Check(dl.point_light_count == R3D_MAX_POINT_LIGHTS);
    Check(Near(dl.point_lights[0].position.x, 0.0f, 0.0001f));
    Check(Near(dl.point_lights[0].color.a, 2.0f, 0.0001f));
    Check(Near(dl.point_lights[0].range, 5.0f, 0.0001f));

    Mat4F32 model_a = Mat4F32_Translate(V3(1, 0, 0));
    Mat4F32 model_b = Mat4F32_RotateY(0.5f);
    R3D_Material mat = R3D_MaterialTexturedLit(V4(1, 1, 1, 1), null);
    Check(R3D_PushGPUMesh(&dl, &mesh, model_a, mat));
    Check(dl.cmd_count == 1);
    Check(dl.cmds[0].mesh == &mesh);
    Check(dl.cmds[0].flags == R3D_MaterialFlag_Textured);
    Check(Near(dl.cmds[0].color.r, 1.0f, 0.0001f));
    Check(Near(dl.cmds[0].alpha_cutoff, 0.0f, 0.0001f));
    Check(Near(dl.cmds[0].model.m[12], 1.0f, 0.0001f));
    Check(Near(dl.cmds[0].normal_matrix.m[0], 1.0f, 0.0001f));
    Check(Near(dl.cmds[0].normal_matrix.m[4], 1.0f, 0.0001f));
    Check(Near(dl.cmds[0].normal_matrix.m[8], 1.0f, 0.0001f));

    Vec4F32 unlit_color = V4(0.5f, 0.5f, 0.5f, 1.0f);
    Check(R3D_PushGPUMesh(&dl, &mesh, model_b, R3D_MaterialUnlit(unlit_color)));
    Check(dl.cmd_count == 2);
    Check(dl.cmds[1].mesh == &mesh);
    Check(dl.cmds[1].flags == R3D_MaterialFlag_Unlit);
    Check(Near(dl.cmds[1].color.r, 0.5f, 0.0001f));
    Check(Near(dl.cmds[1].color.a, 1.0f, 0.0001f));
    Mat3F32 expected_normal_b = Mat3F32_NormalFromMat4(model_b);
    Check(Near(dl.cmds[1].normal_matrix.m[0], expected_normal_b.m[0], 0.0001f));
    Check(Near(dl.cmds[1].normal_matrix.m[4], expected_normal_b.m[4], 0.0001f));

    // Normal matrix compensates non-uniform scale.
    Mat4F32 scaled_model = Mat4F32_Scale(V3(2.0f, 3.0f, 4.0f));
    Check(R3D_PushGPUMesh(&dl, &mesh, scaled_model, R3D_MaterialLit(V4(1, 1, 1, 1))));
    Check(dl.cmd_count == 3);
    Check(Near(dl.cmds[2].normal_matrix.m[0], 0.5f, 0.0001f));
    Check(Near(dl.cmds[2].normal_matrix.m[4], 1.0f / 3.0f, 0.0001f));
    Check(Near(dl.cmds[2].normal_matrix.m[8], 0.25f, 0.0001f));

    // Alpha test uses 0.5 when cutoff is unspecified and keeps explicit values.
    R3D_Material alpha_mat = R3D_MaterialLit(V4(1, 1, 1, 1));
    alpha_mat.flags = R3D_MaterialFlag_AlphaTest;
    Check(R3D_PushGPUMesh(&dl, &mesh, model_a, alpha_mat));
    Check(dl.cmd_count == 4);
    Check(dl.cmds[3].flags == R3D_MaterialFlag_AlphaTest);
    Check(Near(dl.cmds[3].alpha_cutoff, 0.5f, 0.0001f));

    alpha_mat.alpha_cutoff = 0.25f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model_a, alpha_mat));
    Check(dl.cmd_count == 5);
    Check(Near(dl.cmds[4].alpha_cutoff, 0.25f, 0.0001f));

    // Cutoff is ignored when AlphaTest is off.
    R3D_Material opaque_mat = R3D_MaterialLit(V4(1, 1, 1, 1));
    opaque_mat.alpha_cutoff = 0.25f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model_a, opaque_mat));
    Check(dl.cmd_count == 6);
    Check(Near(dl.cmds[5].alpha_cutoff, 0.0f, 0.0001f));

    // DoubleSided and Transparent flags are preserved.
    R3D_Material flags_mat = R3D_MaterialLit(V4(1, 1, 1, 1));
    flags_mat.flags = R3D_MaterialFlag_DoubleSided | R3D_MaterialFlag_Transparent;
    Check(R3D_PushGPUMesh(&dl, &mesh, model_a, flags_mat));
    Check(dl.cmd_count == 7);
    U32 expected_flags = R3D_MaterialFlag_DoubleSided | R3D_MaterialFlag_Transparent;
    Check(dl.cmds[6].flags == expected_flags);
    Check(Near(dl.cmds[6].alpha_cutoff, 0.0f, 0.0001f));

    // Empty or null mesh is a no-op.
    R3D_GPUMesh empty = {};
    Check(R3D_PushGPUMesh(&dl, &empty, model_a, mat));
    Check(R3D_PushGPUMesh(&dl, null, model_a, mat));
    Check(dl.cmd_count == 7);

    // view_proj wins over translation: origin maps to center-ish clip space.
    Vec3F32 projected = Mat4F32_TransformPoint(dl.view_proj, V3(0, 0, 0));
    Check(Near(projected.x, 0.0f, 0.0001f));
    Check(Near(projected.y, 0.0f, 0.0001f));
    Check(projected.z > 0.0f && projected.z < 1.0f);
}

function void
CheckLineMeshValid(const R3D_MeshData *mesh)
{
    Check(mesh->topology == R3D_Topology_Lines);
    Check(mesh->vertex_count <= 65536u);
    B8 index_parity_ok = (mesh->index_count % 2u) == 0u;
    Check(index_parity_ok);
    B8 pointers_ok = (mesh->index_count == 0 || mesh->indices != null) &&
                     (mesh->vertex_count == 0 || mesh->vertices != null);
    Check(pointers_ok);
    for(U32 i = 0; i < mesh->index_count; i += 1)
    {
        Check((U32)mesh->indices[i] < mesh->vertex_count);
    }
    for(U32 i = 0; i < mesh->vertex_count; i += 1)
    {
        R3D_Vertex v = mesh->vertices[i];
        Check(Near(v.nx, 0.0f, 0.0001f));
        Check(Near(v.ny, 1.0f, 0.0001f));
        Check(Near(v.nz, 0.0f, 0.0001f));
        Check(Near(v.u, 0.0f, 0.0001f));
        Check(Near(v.v, 0.0f, 0.0001f));
    }
}

function U32
CountUniqueEdges(const R3D_MeshData *mesh)
{
    U32 pair_count = mesh->index_count / 2u;
    U32 unique = 0;
    for(U32 i = 0; i < pair_count; i += 1)
    {
        U16 a = mesh->indices[i * 2u + 0u];
        U16 b = mesh->indices[i * 2u + 1u];
        U16 lo = a < b ? a : b;
        U16 hi = a < b ? b : a;
        B8 seen = false;
        for(U32 j = 0; j < i; j += 1)
        {
            U16 c = mesh->indices[j * 2u + 0u];
            U16 d = mesh->indices[j * 2u + 1u];
            U16 clo = c < d ? c : d;
            U16 chi = c < d ? d : c;
            B8 same_edge = lo == clo && hi == chi;
            if(same_edge)
            {
                seen = true;
                break;
            }
        }
        if(!seen)
        {
            unique += 1;
        }
    }
    return unique;
}

function void
TestLineGenerators(Arena *arena)
{
    Check(R3D_TopologyIsValid(R3D_Topology_Triangles, 3));
    Check(R3D_TopologyIsValid(R3D_Topology_Triangles, 6));
    Check(!R3D_TopologyIsValid(R3D_Topology_Triangles, 0));
    Check(!R3D_TopologyIsValid(R3D_Topology_Triangles, 2));
    Check(!R3D_TopologyIsValid(R3D_Topology_Triangles, 4));
    Check(R3D_TopologyIsValid(R3D_Topology_Lines, 2));
    Check(R3D_TopologyIsValid(R3D_Topology_Lines, 6));
    Check(!R3D_TopologyIsValid(R3D_Topology_Lines, 0));
    Check(!R3D_TopologyIsValid(R3D_Topology_Lines, 1));
    Check(!R3D_TopologyIsValid(R3D_Topology_Lines, 3));
    R3D_Topology invalid_topology = (R3D_Topology)7;
    Check(!R3D_TopologyIsValid(invalid_topology, 6));

    Vec4F32 line_color_v4 = V4(0.2f, 0.4f, 0.6f, 1.0f);
    R3D_Material line_mat = R3D_MaterialLine(line_color_v4);
    Check(line_mat.flags == R3D_MaterialFlag_Unlit);
    Check(line_mat.texture == null);
    Check(Near(line_mat.alpha_cutoff, 0.0f, 0.0001f));
    Check(NearV4(line_mat.color, line_color_v4, 0.0001f));

    // Box edges: 8 corners, 12 edges, bounds +/- half extents.
    R3D_MeshData box_edges = R3D_MakeBoxEdges(arena, 2.0f, 4.0f, 6.0f);
    Check(box_edges.vertex_count == 8);
    Check(box_edges.index_count == 24);
    CheckLineMeshValid(&box_edges);
    Check(CountUniqueEdges(&box_edges) == 12);
    for(U32 i = 0; i < box_edges.vertex_count; i += 1)
    {
        R3D_Vertex v = box_edges.vertices[i];
        Check(Near(Abs(v.x), 1.0f, 0.0001f));
        Check(Near(Abs(v.y), 2.0f, 0.0001f));
        Check(Near(Abs(v.z), 3.0f, 0.0001f));
        Vec4F32 white = V4(1.0f, 1.0f, 1.0f, 1.0f);
        Check(NearV4(V4(v.r, v.g, v.b, v.a), white, 0.0001f));
    }

    R3D_MeshData box = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    R3D_MeshData box_edges_30 = R3D_MakeEdges(arena, &box, 30.0f);
    Check(box_edges_30.vertex_count == 8);
    Check(box_edges_30.index_count == 24);
    CheckLineMeshValid(&box_edges_30);
    Check(CountUniqueEdges(&box_edges_30) == 12);
    R3D_MeshData box_edges_100 = R3D_MakeEdges(arena, &box, 100.0f);
    Check(box_edges_100.topology == R3D_Topology_Lines);
    Check(box_edges_100.vertex_count == 0);
    Check(box_edges_100.index_count == 0);
    Check(box_edges_30.index_count >= box_edges_100.index_count);

    // Plane: 2 triangles share a coplanar diagonal; threshold 0 keeps it,
    // larger thresholds emit only the 4 boundary edges.
    R3D_MeshData plane = R3D_MakePlane(arena, 2.0f, 2.0f);
    R3D_MeshData plane_edges_0 = R3D_MakeEdges(arena, &plane, 0.0f);
    R3D_MeshData plane_edges_1 = R3D_MakeEdges(arena, &plane, 1.0f);
    R3D_MeshData plane_edges_30 = R3D_MakeEdges(arena, &plane, 30.0f);
    CheckLineMeshValid(&plane_edges_0);
    CheckLineMeshValid(&plane_edges_1);
    CheckLineMeshValid(&plane_edges_30);
    Check(plane_edges_0.vertex_count == 4);
    Check(plane_edges_0.index_count == 10);
    Check(CountUniqueEdges(&plane_edges_0) == 5);
    Check(plane_edges_1.vertex_count == 4);
    Check(plane_edges_1.index_count == 8);
    Check(CountUniqueEdges(&plane_edges_1) == 4);
    Check(plane_edges_30.index_count == 8);
    Check(plane_edges_0.index_count >= plane_edges_1.index_count);
    Check(plane_edges_1.index_count >= plane_edges_30.index_count);

    // Sphere thresholds are monotonic (higher threshold never adds edges).
    R3D_MeshData sphere = R3D_MakeSphere(arena, 1.0f, 12, 8);
    R3D_MeshData sphere_edges_0 = R3D_MakeEdges(arena, &sphere, 0.0f);
    R3D_MeshData sphere_edges_30 = R3D_MakeEdges(arena, &sphere, 30.0f);
    R3D_MeshData sphere_edges_60 = R3D_MakeEdges(arena, &sphere, 60.0f);
    R3D_MeshData sphere_edges_120 = R3D_MakeEdges(arena, &sphere, 120.0f);
    CheckLineMeshValid(&sphere_edges_0);
    CheckLineMeshValid(&sphere_edges_30);
    CheckLineMeshValid(&sphere_edges_60);
    CheckLineMeshValid(&sphere_edges_120);
    Check(sphere_edges_0.index_count > 0);
    Check(sphere_edges_0.index_count >= sphere_edges_30.index_count);
    Check(sphere_edges_30.index_count >= sphere_edges_60.index_count);
    Check(sphere_edges_60.index_count >= sphere_edges_120.index_count);
    R3D_MeshData sphere_wire = R3D_MakeWireframe(arena, &sphere);
    CheckLineMeshValid(&sphere_wire);
    Check(sphere_wire.index_count == sphere_edges_0.index_count);
    Check(sphere_wire.vertex_count == sphere_edges_0.vertex_count);

    // Wireframe: unique triangle edges (box = 12 box edges + 6 diagonals).
    R3D_MeshData box_wire = R3D_MakeWireframe(arena, &box);
    Check(box_wire.vertex_count == 8);
    Check(box_wire.index_count == 36);
    CheckLineMeshValid(&box_wire);
    Check(CountUniqueEdges(&box_wire) == 18);
    R3D_MeshData plane_wire = R3D_MakeWireframe(arena, &plane);
    Check(plane_wire.vertex_count == 4);
    Check(plane_wire.index_count == 10);
    CheckLineMeshValid(&plane_wire);
    Check(CountUniqueEdges(&plane_wire) == 5);

    // Non-triangle, null and empty inputs return an empty Lines mesh.
    R3D_MeshData edges_of_lines = R3D_MakeEdges(arena, &box_edges, 30.0f);
    Check(edges_of_lines.topology == R3D_Topology_Lines);
    Check(edges_of_lines.vertex_count == 0 && edges_of_lines.index_count == 0);
    Check(edges_of_lines.vertices == null && edges_of_lines.indices == null);
    R3D_MeshData edges_of_null = R3D_MakeEdges(arena, null, 30.0f);
    Check(edges_of_null.topology == R3D_Topology_Lines);
    Check(edges_of_null.vertex_count == 0 && edges_of_null.index_count == 0);
    R3D_MeshData wire_of_lines = R3D_MakeWireframe(arena, &box_edges);
    Check(wire_of_lines.topology == R3D_Topology_Lines);
    Check(wire_of_lines.vertex_count == 0 && wire_of_lines.index_count == 0);
    R3D_MeshData empty_tris = {};
    empty_tris.topology = R3D_Topology_Triangles;
    R3D_MeshData edges_of_empty = R3D_MakeEdges(arena, &empty_tris, 30.0f);
    Check(edges_of_empty.topology == R3D_Topology_Lines);
    Check(edges_of_empty.vertex_count == 0 && edges_of_empty.index_count == 0);
    R3D_MeshData wire_of_empty = R3D_MakeWireframe(arena, &empty_tris);
    Check(wire_of_empty.topology == R3D_Topology_Lines);
    Check(wire_of_empty.vertex_count == 0 && wire_of_empty.index_count == 0);

    // Collinear triangle is skipped (no edge emitted, empty Lines mesh).
    R3D_Vertex degenerate_verts[3] = {};
    degenerate_verts[1].x = 1.0f;
    degenerate_verts[2].x = 2.0f;
    U16 degenerate_indices[3] = {0, 1, 2};
    R3D_MeshData degenerate = {};
    degenerate.topology = R3D_Topology_Triangles;
    degenerate.vertices = degenerate_verts;
    degenerate.vertex_count = 3;
    degenerate.indices = degenerate_indices;
    degenerate.index_count = 3;
    R3D_MeshData degenerate_edges = R3D_MakeEdges(arena, &degenerate, 30.0f);
    Check(degenerate_edges.topology == R3D_Topology_Lines);
    Check(degenerate_edges.vertex_count == 0 && degenerate_edges.index_count == 0);
    R3D_MeshData degenerate_wire = R3D_MakeWireframe(arena, &degenerate);
    Check(degenerate_wire.topology == R3D_Topology_Lines);
    Check(degenerate_wire.vertex_count == 0 && degenerate_wire.index_count == 0);

    // Grid: XZ plane, 4*(divisions+1) vertices/indices, center lines use
    // axis_color only when divisions is even.
    Vec4F32 grid_line_color = V4(0.25f, 0.30f, 0.35f, 1.0f);
    Vec4F32 grid_axis_color = V4(0.20f, 0.50f, 0.80f, 1.0f);
    R3D_MeshData grid = R3D_MakeGrid(arena, 8.0f, 16, grid_line_color, grid_axis_color);
    CheckLineMeshValid(&grid);
    Check(grid.vertex_count == 4u * 17u);
    Check(grid.index_count == grid.vertex_count);
    for(U32 i = 0; i < grid.index_count; i += 1)
    {
        Check(grid.indices[i] == (U16)i);
    }
    U32 axis_color_count = 0;
    U32 line_color_count = 0;
    for(U32 i = 0; i < grid.vertex_count; i += 1)
    {
        R3D_Vertex v = grid.vertices[i];
        Check(Near(v.y, 0.0f, 0.0001f));
        Check(v.x >= -8.0001f && v.x <= 8.0001f);
        Check(v.z >= -8.0001f && v.z <= 8.0001f);
        Vec4F32 color = V4(v.r, v.g, v.b, v.a);
        B8 is_axis_color = NearV4(color, grid_axis_color, 0.0001f);
        B8 is_line_color = NearV4(color, grid_line_color, 0.0001f);
        Check(is_axis_color || is_line_color);
        if(is_axis_color)
        {
            axis_color_count += 1;
            B8 on_center_axis = (Near(v.x, 0.0f, 0.0001f) && Near(Abs(v.z), 8.0f, 0.0001f)) ||
                                (Near(v.z, 0.0f, 0.0001f) && Near(Abs(v.x), 8.0f, 0.0001f));
            Check(on_center_axis);
        }
        if(is_line_color)
        {
            line_color_count += 1;
        }
    }
    Check(axis_color_count == 4);
    Check(line_color_count == 64);

    R3D_MeshData grid_odd = R3D_MakeGrid(arena, 4.0f, 3, grid_line_color, grid_axis_color);
    CheckLineMeshValid(&grid_odd);
    Check(grid_odd.vertex_count == 16);
    Check(grid_odd.index_count == 16);
    U32 odd_axis_count = 0;
    for(U32 i = 0; i < grid_odd.vertex_count; i += 1)
    {
        R3D_Vertex v = grid_odd.vertices[i];
        Vec4F32 color = V4(v.r, v.g, v.b, v.a);
        if(NearV4(color, grid_axis_color, 0.0001f)) odd_axis_count += 1;
    }
    Check(odd_axis_count == 0);

    R3D_MeshData grid_clamp_low = R3D_MakeGrid(arena, 1.0f, 0, grid_line_color, grid_axis_color);
    CheckLineMeshValid(&grid_clamp_low);
    Check(grid_clamp_low.vertex_count == 8);
    Check(grid_clamp_low.index_count == 8);
    R3D_MeshData grid_clamp_high = R3D_MakeGrid(arena, 1.0f, 1000, grid_line_color, grid_axis_color);
    CheckLineMeshValid(&grid_clamp_high);
    Check(grid_clamp_high.vertex_count == 4u * 257u);
    Check(grid_clamp_high.vertex_count <= 65536u);

    // Axes: 3 RGB segments from the origin.
    R3D_MeshData axes = R3D_MakeAxes(arena, 2.0f);
    CheckLineMeshValid(&axes);
    Check(axes.vertex_count == 6);
    Check(axes.index_count == 6);
    for(U32 i = 0; i < axes.index_count; i += 1)
    {
        Check(axes.indices[i] == (U16)i);
    }
    Vec4F32 red = V4(1.0f, 0.0f, 0.0f, 1.0f);
    Vec4F32 green = V4(0.0f, 1.0f, 0.0f, 1.0f);
    Vec4F32 blue = V4(0.0f, 0.0f, 1.0f, 1.0f);
    Check(Near(axes.vertices[0].x, 0.0f, 0.0001f) && Near(axes.vertices[0].y, 0.0f, 0.0001f) && Near(axes.vertices[0].z, 0.0f, 0.0001f));
    Check(Near(axes.vertices[1].x, 2.0f, 0.0001f) && Near(axes.vertices[1].y, 0.0f, 0.0001f) && Near(axes.vertices[1].z, 0.0f, 0.0001f));
    Check(Near(axes.vertices[2].x, 0.0f, 0.0001f) && Near(axes.vertices[2].y, 0.0f, 0.0001f) && Near(axes.vertices[2].z, 0.0f, 0.0001f));
    Check(Near(axes.vertices[3].x, 0.0f, 0.0001f) && Near(axes.vertices[3].y, 2.0f, 0.0001f) && Near(axes.vertices[3].z, 0.0f, 0.0001f));
    Check(Near(axes.vertices[4].x, 0.0f, 0.0001f) && Near(axes.vertices[4].y, 0.0f, 0.0001f) && Near(axes.vertices[4].z, 0.0f, 0.0001f));
    Check(Near(axes.vertices[5].x, 0.0f, 0.0001f) && Near(axes.vertices[5].y, 0.0f, 0.0001f) && Near(axes.vertices[5].z, 2.0f, 0.0001f));
    Check(NearV4(V4(axes.vertices[0].r, axes.vertices[0].g, axes.vertices[0].b, axes.vertices[0].a), red, 0.0001f));
    Check(NearV4(V4(axes.vertices[1].r, axes.vertices[1].g, axes.vertices[1].b, axes.vertices[1].a), red, 0.0001f));
    Check(NearV4(V4(axes.vertices[2].r, axes.vertices[2].g, axes.vertices[2].b, axes.vertices[2].a), green, 0.0001f));
    Check(NearV4(V4(axes.vertices[3].r, axes.vertices[3].g, axes.vertices[3].b, axes.vertices[3].a), green, 0.0001f));
    Check(NearV4(V4(axes.vertices[4].r, axes.vertices[4].g, axes.vertices[4].b, axes.vertices[4].a), blue, 0.0001f));
    Check(NearV4(V4(axes.vertices[5].r, axes.vertices[5].g, axes.vertices[5].b, axes.vertices[5].a), blue, 0.0001f));

    R3D_MeshData axes_zero = R3D_MakeAxes(arena, 0.0f);
    Check(axes_zero.topology == R3D_Topology_Lines);
    Check(axes_zero.vertex_count == 0 && axes_zero.index_count == 0);
    Check(axes_zero.vertices == null && axes_zero.indices == null);
    R3D_MeshData axes_negative = R3D_MakeAxes(arena, -1.0f);
    Check(axes_negative.topology == R3D_Topology_Lines);
    Check(axes_negative.vertex_count == 0 && axes_negative.index_count == 0);
}

function void
TestLinesDrawList(Arena *arena)
{
    R3D_GPUMesh lines_mesh = {};
    lines_mesh.vb = (void *)0x3;
    lines_mesh.ib = (void *)0x4;
    lines_mesh.vertex_count = 4;
    lines_mesh.index_count = 4;
    lines_mesh.topology = R3D_Topology_Lines;

    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);
    Mat4F32 model = Mat4F32_Translate(V3(2.0f, -1.0f, 0.5f));
    Vec4F32 color = V4(0.25f, 0.5f, 0.75f, 1.0f);
    Check(R3D_PushLines(&dl, &lines_mesh, model, color));
    Check(dl.cmd_count == 1);
    Check(dl.cmds[0].mesh == &lines_mesh);
    Check(dl.cmds[0].flags == R3D_MaterialFlag_Unlit);
    Check(NearV4(dl.cmds[0].color, color, 0.0001f));
    Check(Near(dl.cmds[0].model.m[12], 2.0f, 0.0001f));
    Check(Near(dl.cmds[0].model.m[13], -1.0f, 0.0001f));
    Check(Near(dl.cmds[0].model.m[14], 0.5f, 0.0001f));
    Check(Near(dl.cmds[0].normal_matrix.m[0], 1.0f, 0.0001f));
    Check(Near(dl.cmds[0].alpha_cutoff, 0.0f, 0.0001f));

    // Wrong topology is ignored and returns false.
    R3D_GPUMesh triangle_mesh = {};
    triangle_mesh.vb = (void *)0x5;
    triangle_mesh.ib = (void *)0x6;
    triangle_mesh.vertex_count = 4;
    triangle_mesh.index_count = 6;
    triangle_mesh.topology = R3D_Topology_Triangles;
    Check(!R3D_PushLines(&dl, &triangle_mesh, model, color));
    Check(dl.cmd_count == 1);

    // Null/empty line meshes are no-ops returning true.
    R3D_GPUMesh empty_lines = {};
    empty_lines.topology = R3D_Topology_Lines;
    Check(R3D_PushLines(&dl, &empty_lines, model, color));
    Check(R3D_PushLines(&dl, null, model, color));
    Check(dl.cmd_count == 1);

    // Invalid topology enum and odd line index count are rejected.
    R3D_GPUMesh odd_lines = lines_mesh;
    odd_lines.index_count = 3;
    Check(!R3D_PushGPUMesh(&dl, &odd_lines, model, R3D_MaterialLine(color)));
    Check(!R3D_PushLines(&dl, &odd_lines, model, color));
    R3D_GPUMesh bad_enum = lines_mesh;
    bad_enum.topology = (R3D_Topology)7;
    Check(!R3D_PushGPUMesh(&dl, &bad_enum, model, R3D_MaterialLine(color)));
    Check(!R3D_PushLines(&dl, &bad_enum, model, color));
    R3D_GPUMesh bad_triangles = triangle_mesh;
    bad_triangles.index_count = 4;
    Check(!R3D_PushGPUMesh(&dl, &bad_triangles, model, R3D_MaterialLit(color)));
    Check(dl.cmd_count == 1);
}

function void
TestRendererState(Arena *arena)
{
    R3D_DrawList dl = {};
    Check(!dl.has_clear_color);
    Check(!dl.has_viewport);
    Check(!dl.has_scissor);

    R3D_Begin(&dl, arena);
    Check(!dl.has_clear_color);
    Check(!dl.has_viewport);
    Check(!dl.has_scissor);

    Vec4F32 clear_color = V4(0.1f, 0.2f, 0.3f, 0.5f);
    R3D_SetClearColor(&dl, clear_color);
    Check(dl.has_clear_color);
    Check(NearV4(dl.clear_color, clear_color, 0.0001f));

    Rng2F32 viewport = Rng2F32_FromXYWH(10.0f, 20.0f, 300.0f, 200.0f);
    R3D_SetViewport(&dl, viewport);
    Check(dl.has_viewport);
    Check(Near(dl.viewport.p0.x, 10.0f, 0.0001f));
    Check(Near(dl.viewport.p0.y, 20.0f, 0.0001f));
    Check(Near(dl.viewport.p1.x, 310.0f, 0.0001f));
    Check(Near(dl.viewport.p1.y, 220.0f, 0.0001f));

    Rng2F32 scissor = Rng2F32_FromXYWH(30.0f, 40.0f, 100.0f, 50.0f);
    R3D_SetScissor(&dl, scissor);
    Check(dl.has_scissor);
    Check(Near(dl.scissor.p0.x, 30.0f, 0.0001f));
    Check(Near(dl.scissor.p0.y, 40.0f, 0.0001f));
    Check(Near(dl.scissor.p1.x, 130.0f, 0.0001f));
    Check(Near(dl.scissor.p1.y, 90.0f, 0.0001f));

    // CPU sRGB->linear helper matches the shader transfer function.
    Check(Near(R3D_SrgbToLinear(0.0f), 0.0f, 0.0001f));
    Check(Near(R3D_SrgbToLinear(1.0f), 1.0f, 0.0001f));
    Check(Near(R3D_SrgbToLinear(0.02f), 0.02f / 12.92f, 0.0001f));
    F32 mid_srgb = 0.5f;
    F32 expected_mid = powf((mid_srgb + 0.055f) / 1.055f, 2.4f);
    Check(Near(R3D_SrgbToLinear(mid_srgb), expected_mid, 0.0001f));
    Check(R3D_SrgbToLinear(0.25f) > 0.0f && R3D_SrgbToLinear(0.25f) < 0.25f);
}

function void
TestTransparentSort(Arena *arena)
{
    R3D_MeshData box = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    R3D_GPUMesh mesh = {};
    mesh.vb = (void *)0x1;
    mesh.ib = (void *)0x2;
    mesh.vertex_count = box.vertex_count;
    mesh.index_count = box.index_count;

    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);
    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(0, 0, 5), V3(0, 0, 0), V3(0, 1, 0));
    R3D_SetCamera(&dl, proj, view, V3(0, 0, 5));

    R3D_Material opaque = R3D_MaterialLit(V4(1, 1, 1, 1));
    R3D_Material transparent = R3D_MaterialLit(V4(1, 1, 1, 1));
    transparent.flags = R3D_MaterialFlag_Transparent;

    Mat4F32 far_model = Mat4F32_Translate(V3(0.0f, 0.0f, -3.0f));
    Mat4F32 mid_model = Mat4F32_Translate(V3(0.0f, 0.0f, 0.0f));
    Mat4F32 near_model = Mat4F32_Translate(V3(0.0f, 0.0f, 3.0f));

    R3D_Material color_a = opaque;
    color_a.color = V4(0.1f, 0.0f, 0.0f, 1.0f);
    R3D_Material color_b = opaque;
    color_b.color = V4(0.2f, 0.0f, 0.0f, 1.0f);
    R3D_Material color_far = transparent;
    color_far.color = V4(0.4f, 0.0f, 0.0f, 1.0f);
    R3D_Material color_mid = transparent;
    color_mid.color = V4(0.5f, 0.0f, 0.0f, 1.0f);
    R3D_Material color_near = transparent;
    color_near.color = V4(0.3f, 0.0f, 0.0f, 1.0f);

    // Push order: opaque A, transparent far, opaque B, transparent near,
    // transparent mid.
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, color_a));
    Check(R3D_PushGPUMesh(&dl, &mesh, far_model, color_far));
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, color_b));
    Check(R3D_PushGPUMesh(&dl, &mesh, near_model, color_near));
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, color_mid));
    Check(dl.cmd_count == 5);

    // sort_depth comes from the model origin through view_proj; sort_index is
    // the original push index.
    Vec3F32 world_far = Mat4F32_TransformPoint(far_model, V3(0.0f, 0.0f, 0.0f));
    Vec3F32 expected_far = Mat4F32_TransformPoint(dl.view_proj, world_far);
    Check(Near(dl.cmds[1].sort_depth, expected_far.z, 0.0001f));
    Check(dl.cmds[1].sort_index == 1u);
    Check(dl.cmds[0].sort_index == 0u);
    Check(dl.cmds[4].sort_index == 4u);
    Check(dl.cmds[3].sort_depth < dl.cmds[4].sort_depth);
    Check(dl.cmds[4].sort_depth < dl.cmds[1].sort_depth);

    R3D_SortCommands(&dl);
    Check(dl.cmd_count == 5);
    Check(Near(dl.cmds[0].color.r, 0.1f, 0.0001f)); // opaque A
    Check(Near(dl.cmds[1].color.r, 0.2f, 0.0001f)); // opaque B
    // Back-to-front: higher NDC depth (farther) first, near drawn last.
    Check(Near(dl.cmds[2].color.r, 0.4f, 0.0001f)); // transparent far
    Check(Near(dl.cmds[3].color.r, 0.5f, 0.0001f)); // transparent mid
    Check(Near(dl.cmds[4].color.r, 0.3f, 0.0001f)); // transparent near
    Check(dl.cmds[0].sort_index == 0u);
    Check(dl.cmds[1].sort_index == 2u);
    Check(dl.cmds[2].sort_index == 1u);
    Check(dl.cmds[3].sort_index == 4u);
    Check(dl.cmds[4].sort_index == 3u);

    // Equal transparent depths keep push order (stable tie-break); opaque
    // commands also ignore depth and stay in original relative order.
    R3D_Begin(&dl, arena);
    R3D_SetCamera(&dl, proj, view, V3(0, 0, 5));
    R3D_Material trans_1 = transparent;
    trans_1.color = V4(1.0f, 0.0f, 0.0f, 1.0f);
    R3D_Material trans_2 = transparent;
    trans_2.color = V4(2.0f, 0.0f, 0.0f, 1.0f);
    R3D_Material trans_3 = transparent;
    trans_3.color = V4(3.0f, 0.0f, 0.0f, 1.0f);
    R3D_Material opaque_far = opaque;
    opaque_far.color = V4(0.6f, 0.0f, 0.0f, 1.0f);
    R3D_Material opaque_near = opaque;
    opaque_near.color = V4(0.7f, 0.0f, 0.0f, 1.0f);

    Check(R3D_PushGPUMesh(&dl, &mesh, far_model, opaque_far));
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, trans_1));
    Check(R3D_PushGPUMesh(&dl, &mesh, near_model, opaque_near));
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, trans_2));
    Check(R3D_PushGPUMesh(&dl, &mesh, mid_model, trans_3));

    R3D_SortCommands(&dl);
    Check(Near(dl.cmds[0].color.r, 0.6f, 0.0001f)); // opaque far first
    Check(Near(dl.cmds[1].color.r, 0.7f, 0.0001f)); // opaque near second
    Check(Near(dl.cmds[2].color.r, 1.0f, 0.0001f)); // equal depth -> push order
    Check(Near(dl.cmds[3].color.r, 2.0f, 0.0001f));
    Check(Near(dl.cmds[4].color.r, 3.0f, 0.0001f));

    // Sorting an empty command list is a no-op.
    R3D_Begin(&dl, arena);
    R3D_SortCommands(&dl);
    Check(dl.cmd_count == 0);
}

function void
TestMaterialExtensions(Arena *arena)
{
    Check(R3D_MaterialFlag_Specular == (1u << 6));
    Check(R3D_MaterialFlag_Emissive == (1u << 7));
    Check(R3D_MaterialFlag_NormalDebug == (1u << 8));

    Vec4F32 base = V4(0.5f, 0.25f, 0.75f, 1.0f);
    Vec3F32 spec = V3(1.0f, 0.5f, 0.25f);
    R3D_Material phong = R3D_MaterialPhong(base, spec, 64.0f);
    Check(phong.flags == R3D_MaterialFlag_Specular);
    Check(NearV4(phong.color, base, 0.0001f));
    Check(NearV3(phong.specular_color, spec, 0.0001f));
    Check(Near(phong.shininess, 64.0f, 0.0001f));
    Check(phong.texture == null);

    R3D_Material normal_dbg = R3D_MaterialNormalDebug(base);
    Check(normal_dbg.flags == R3D_MaterialFlag_NormalDebug);
    Check(NearV4(normal_dbg.color, base, 0.0001f));
    Check(normal_dbg.texture == null);

    // Zero-init/default constructors keep the new extensions off.
    R3D_Material lit = R3D_MaterialLit(base);
    Check(NearV3(lit.specular_color, V3(0.0f, 0.0f, 0.0f), 0.0001f));
    Check(Near(lit.shininess, 0.0f, 0.0001f));
    Check(NearV3(lit.emissive, V3(0.0f, 0.0f, 0.0f), 0.0001f));
    Check(Near(lit.emissive_intensity, 0.0f, 0.0001f));

    R3D_MeshData box = R3D_MakeBox(arena, 1.0f, 1.0f, 1.0f);
    R3D_GPUMesh mesh = {};
    mesh.vb = (void *)0x1;
    mesh.ib = (void *)0x2;
    mesh.vertex_count = box.vertex_count;
    mesh.index_count = box.index_count;

    R3D_DrawList dl = {};
    R3D_Begin(&dl, arena);
    Check(Near(dl.view.m[0], 1.0f, 0.0001f));
    Check(Near(dl.view.m[5], 1.0f, 0.0001f));
    Check(Near(dl.view.m[10], 1.0f, 0.0001f));
    Check(Near(dl.view.m[15], 1.0f, 0.0001f));
    Check(Near(dl.view.m[12], 0.0f, 0.0001f));

    Mat4F32 proj = Mat4F32_PerspectiveD3D(DegToRad(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    Mat4F32 view = Mat4F32_LookAt(V3(1.0f, 2.0f, 5.0f), V3(0.0f, 0.0f, 0.0f), V3(0.0f, 1.0f, 0.0f));
    R3D_SetCamera(&dl, proj, view, V3(1.0f, 2.0f, 5.0f));
    for(U32 i = 0; i < 16; i += 1)
    {
        Check(Near(dl.view.m[i], view.m[i], 0.0001f));
    }

    Mat4F32 model = Mat4F32_Translate(V3(1.0f, 0.0f, 0.0f));

    // Specular flag resolves color and shininess; shininess <= 0 defaults 32.
    Check(R3D_PushGPUMesh(&dl, &mesh, model, phong));
    Check(dl.cmd_count == 1);
    Check(dl.cmds[0].flags == R3D_MaterialFlag_Specular);
    Check(NearV3(dl.cmds[0].specular_color, spec, 0.0001f));
    Check(Near(dl.cmds[0].shininess, 64.0f, 0.0001f));

    R3D_Material spec_default = R3D_MaterialPhong(base, spec, 0.0f);
    Check(R3D_PushGPUMesh(&dl, &mesh, model, spec_default));
    Check(dl.cmd_count == 2);
    Check(NearV3(dl.cmds[1].specular_color, spec, 0.0001f));
    Check(Near(dl.cmds[1].shininess, 32.0f, 0.0001f));

    // Specular fields without the flag are cleared.
    R3D_Material spec_no_flag = R3D_MaterialLit(base);
    spec_no_flag.specular_color = spec;
    spec_no_flag.shininess = 99.0f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, spec_no_flag));
    Check(dl.cmd_count == 3);
    Check(NearV3(dl.cmds[2].specular_color, V3(0.0f, 0.0f, 0.0f), 0.0001f));
    Check(Near(dl.cmds[2].shininess, 0.0f, 0.0001f));

    // Emissive flag resolves emissive/intensity; <= 0 intensity defaults 1.
    R3D_Material emissive = R3D_MaterialLit(base);
    emissive.flags |= R3D_MaterialFlag_Emissive;
    emissive.emissive = V3(0.1f, 0.2f, 0.3f);
    emissive.emissive_intensity = 2.5f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, emissive));
    Check(dl.cmd_count == 4);
    Check(dl.cmds[3].flags == R3D_MaterialFlag_Emissive);
    Check(NearV3(dl.cmds[3].emissive, V3(0.1f, 0.2f, 0.3f), 0.0001f));
    Check(Near(dl.cmds[3].emissive_intensity, 2.5f, 0.0001f));

    R3D_Material emissive_default = emissive;
    emissive_default.emissive_intensity = 0.0f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, emissive_default));
    Check(dl.cmd_count == 5);
    Check(Near(dl.cmds[4].emissive_intensity, 1.0f, 0.0001f));

    // Emissive is suppressed when Unlit is also set.
    R3D_Material emissive_unlit = emissive;
    emissive_unlit.flags |= R3D_MaterialFlag_Unlit;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, emissive_unlit));
    Check(dl.cmd_count == 6);
    Check(dl.cmds[5].flags == (R3D_MaterialFlag_Emissive | R3D_MaterialFlag_Unlit));
    Check(NearV3(dl.cmds[5].emissive, V3(0.0f, 0.0f, 0.0f), 0.0001f));
    Check(Near(dl.cmds[5].emissive_intensity, 0.0f, 0.0001f));

    // Emissive fields without the flag are cleared.
    R3D_Material emissive_no_flag = R3D_MaterialLit(base);
    emissive_no_flag.emissive = V3(0.5f, 0.5f, 0.5f);
    emissive_no_flag.emissive_intensity = 3.0f;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, emissive_no_flag));
    Check(dl.cmd_count == 7);
    Check(NearV3(dl.cmds[6].emissive, V3(0.0f, 0.0f, 0.0f), 0.0001f));
    Check(Near(dl.cmds[6].emissive_intensity, 0.0f, 0.0001f));

    // NormalDebug flag is passed through in flags.
    R3D_Material debug_mat = R3D_MaterialNormalDebug(base);
    debug_mat.flags |= R3D_MaterialFlag_Specular;
    debug_mat.specular_color = spec;
    Check(R3D_PushGPUMesh(&dl, &mesh, model, debug_mat));
    Check(dl.cmd_count == 8);
    U32 expected_dbg_flags = R3D_MaterialFlag_NormalDebug | R3D_MaterialFlag_Specular;
    Check(dl.cmds[7].flags == expected_dbg_flags);
    Check(Near(dl.cmds[7].shininess, 32.0f, 0.0001f));
}

function void
TestFog(Arena *arena)
{
    R3D_DrawList dl = {};
    Check(!dl.has_fog);
    R3D_Begin(&dl, arena);
    Check(!dl.has_fog);
    Check(dl.fog_mode == 0);

    // Linear fog factor: 1 before/at start, 0.5 at midpoint, 0 at/past end.
    Check(Near(R3D_FogFactorLinear(0.0f, 1.0f, 5.0f), 1.0f, 0.0001f));
    Check(Near(R3D_FogFactorLinear(1.0f, 1.0f, 5.0f), 1.0f, 0.0001f));
    Check(Near(R3D_FogFactorLinear(3.0f, 1.0f, 5.0f), 0.5f, 0.0001f));
    Check(Near(R3D_FogFactorLinear(5.0f, 1.0f, 5.0f), 0.0f, 0.0001f));
    Check(Near(R3D_FogFactorLinear(6.0f, 1.0f, 5.0f), 0.0f, 0.0001f));

    // Exp2 fog factor: 1 at distance 0 and for density 0, matches exp(-(d*density)^2).
    Check(Near(R3D_FogFactorExp2(0.0f, 1.0f), 1.0f, 0.0001f));
    Check(Near(R3D_FogFactorExp2(5.0f, 0.0f), 1.0f, 0.0001f));
    Check(Near(R3D_FogFactorExp2(2.0f, 0.5f), expf(-1.0f), 0.0001f));
    Check(R3D_FogFactorExp2(1.0f, 1.0f) > R3D_FogFactorExp2(2.0f, 1.0f));
    Check(R3D_FogFactorExp2(2.0f, 1.0f) > R3D_FogFactorExp2(3.0f, 1.0f));
    Check(Near(R3D_FogFactorExp2(2.0f, 1.0f), expf(-4.0f), 0.0001f));

    Vec4F32 fog_color = V4(0.1f, 0.2f, 0.3f, 1.0f);
    R3D_SetFogLinear(&dl, fog_color, 2.0f, 8.0f);
    Check(dl.has_fog);
    Check(dl.fog_mode == 1);
    Check(NearV4(dl.fog_color, fog_color, 0.0001f));
    Check(Near(dl.fog_start, 2.0f, 0.0001f));
    Check(Near(dl.fog_end, 8.0f, 0.0001f));
    Check(Near(dl.fog_density, 0.0f, 0.0001f));

    // end <= start clamps end to start + 1e-3.
    R3D_SetFogLinear(&dl, fog_color, 3.0f, 1.0f);
    Check(Near(dl.fog_start, 3.0f, 0.0001f));
    Check(Near(dl.fog_end, 3.001f, 0.0001f));
    R3D_SetFogLinear(&dl, fog_color, 3.0f, 3.0f);
    Check(Near(dl.fog_end, 3.001f, 0.0001f));

    R3D_SetFogExp2(&dl, fog_color, 0.25f);
    Check(dl.has_fog);
    Check(dl.fog_mode == 2);
    Check(NearV4(dl.fog_color, fog_color, 0.0001f));
    Check(Near(dl.fog_density, 0.25f, 0.0001f));
    R3D_SetFogExp2(&dl, fog_color, -2.0f);
    Check(Near(dl.fog_density, 0.0f, 0.0001f));

    R3D_ClearFog(&dl);
    Check(!dl.has_fog);
    Check(dl.fog_mode == 0);
    Check(Near(dl.fog_start, 0.0f, 0.0001f));
    Check(Near(dl.fog_end, 0.0f, 0.0001f));
    Check(Near(dl.fog_density, 0.0f, 0.0001f));
}

function void
TestRaycastMesh(Arena *arena)
{
    R3D_MeshData box = R3D_MakeBox(arena, 2.0f, 2.0f, 2.0f);
    R3D_MeshData plane = R3D_MakePlane(arena, 1.0f, 1.0f);
    R3D_MeshData sphere = R3D_MakeSphere(arena, 1.0f, 32, 16);

    // Unit-scale box from +Z: nearest face is z = +1 at distance 4.
    Ray3F32 box_ray = { V3(0.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, -1.0f) };
    F32 t = -1.0f;
    Check(R3D_RaycastMesh(&box, Mat4F32_Identity(), box_ray, &t));
    Check(Near(t, 4.0f, 0.0001f));
    Check(t < 6.0f); // front face, not the far face at t = 6

    // out_t is optional and misses return false without requiring it.
    Check(R3D_RaycastMesh(&box, Mat4F32_Identity(), box_ray, null));
    Ray3F32 box_miss = { V3(2.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, -1.0f) };
    Check(!R3D_RaycastMesh(&box, Mat4F32_Identity(), box_miss, &t));

    // Ray behind the box points away: no hit.
    Ray3F32 box_back = { V3(0.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, 1.0f) };
    Check(!R3D_RaycastMesh(&box, Mat4F32_Identity(), box_back, &t));

    // Transformed model: T(3,1,0) * RotY(90) * Scale(2,4,6) turns the local
    // 2x2x2 box into world half extents (6, 4, 2) centered at (3,1,0).
    Mat4F32 model = Mat4F32_Multiply(
        Mat4F32_Translate(V3(3.0f, 1.0f, 0.0f)),
        Mat4F32_Multiply(Mat4F32_RotateY(1.57079633f),
                         Mat4F32_Scale(V3(2.0f, 4.0f, 6.0f))));
    Ray3F32 z_ray = { V3(3.0f, 1.0f, 10.0f), V3(0.0f, 0.0f, -1.0f) };
    Check(R3D_RaycastMesh(&box, model, z_ray, &t));
    Check(Near(t, 8.0f, 0.0001f)); // world front face z = +2
    Ray3F32 x_ray = { V3(10.0f, 1.0f, 0.0f), V3(-1.0f, 0.0f, 0.0f) };
    Check(R3D_RaycastMesh(&box, model, x_ray, &t));
    Check(Near(t, 1.0f, 0.0001f)); // longest axis comes from local Z * 6
    Ray3F32 y_miss = { V3(3.0f, 6.0f, 10.0f), V3(0.0f, 0.0f, -1.0f) };
    Check(!R3D_RaycastMesh(&box, model, y_miss, &t));

    // Ground plane: scaled 24x24 at y=-1.5, double-sided.
    Mat4F32 ground = Mat4F32_Multiply(Mat4F32_Translate(V3(0.0f, -1.5f, 0.0f)),
                                      Mat4F32_Scale(V3(24.0f, 1.0f, 24.0f)));
    Ray3F32 down_ray = { V3(0.0f, 5.0f, 0.0f), V3(0.0f, -1.0f, 0.0f) };
    Check(R3D_RaycastMesh(&plane, ground, down_ray, &t));
    Check(Near(t, 6.5f, 0.0001f));
    Ray3F32 up_ray = { V3(0.0f, -5.0f, 0.0f), V3(0.0f, 1.0f, 0.0f) };
    Check(R3D_RaycastMesh(&plane, ground, up_ray, &t));
    Check(Near(t, 3.5f, 0.0001f));
    Ray3F32 far_ray = { V3(20.0f, 5.0f, 20.0f), V3(0.0f, -1.0f, 0.0f) };
    Check(!R3D_RaycastMesh(&plane, ground, far_ray, &t));

    // Sphere at origin radius 1: faceted mesh hit near distance 4.
    Ray3F32 sphere_ray = { V3(0.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, -1.0f) };
    Check(R3D_RaycastMesh(&sphere, Mat4F32_Identity(), sphere_ray, &t));
    Check(t > 3.9f && t < 4.2f);
    Ray3F32 sphere_miss = { V3(0.0f, 2.0f, 5.0f), V3(0.0f, 0.0f, -1.0f) };
    Check(!R3D_RaycastMesh(&sphere, Mat4F32_Identity(), sphere_miss, &t));

    // Nearest among multiple candidates: nearer translated box wins.
    Mat4F32 near_model = Mat4F32_Translate(V3(0.0f, 0.0f, 1.0f));
    F32 t_near = -1.0f;
    Check(R3D_RaycastMesh(&box, near_model, box_ray, &t_near));
    Check(Near(t_near, 3.0f, 0.0001f));
    Check(t_near < t);

    // Camera unprojection + mesh raycast integration.
    Camera3DF32 cam = Camera3DF32_MakePerspective(
        V3(0.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, 0.0f), V3(0.0f, 1.0f, 0.0f),
        DegToRad(50.0f), 1.0f, 0.1f, 100.0f);
    Mat4F32 inv_view_proj = {};
    Check(Mat4F32_Inverse(cam.view_proj, &inv_view_proj));
    Ray3F32 pick_ray = Ray3F32_FromNdc(inv_view_proj, cam.position, 0.0f, 0.0f);
    Check(R3D_RaycastMesh(&box, Mat4F32_Identity(), pick_ray, &t));
    Check(Near(t, 4.0f, 0.0001f));

    // Invalid inputs are rejected.
    Check(!R3D_RaycastMesh(null, Mat4F32_Identity(), box_ray, &t));
    Ray3F32 zero_ray = { V3(0.0f, 0.0f, 5.0f), V3(0.0f, 0.0f, 0.0f) };
    Check(!R3D_RaycastMesh(&box, Mat4F32_Identity(), zero_ray, &t));
    Mat4F32 singular = Mat4F32_Scale(V3(0.0f, 1.0f, 1.0f));
    Check(!R3D_RaycastMesh(&box, singular, box_ray, &t));
    R3D_MeshData lines = R3D_MakeAxes(arena, 1.0f);
    Check(!R3D_RaycastMesh(&lines, Mat4F32_Identity(), box_ray, &t));
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestMath();
    TestGeometry(&arena);
    TestDrawList(&arena);
    TestLineGenerators(&arena);
    TestLinesDrawList(&arena);
    TestRendererState(&arena);
    TestMaterialExtensions(&arena);
    TestFog(&arena);
    TestTransparentSort(&arena);
    TestRaycastMesh(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
