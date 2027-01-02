// 3D math tests: quaternions/Euler, bounds/spheres, frustum culling, camera
// helpers and ray intersections. No D3D device required.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/math3d.h"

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

function Ray3F32
MakeRay(Vec3F32 origin, Vec3F32 direction)
{
    Ray3F32 r;
    r.origin = origin;
    r.direction = direction;
    return r;
}

function void
TestQuat(void)
{
    QuatF32 identity = QuatF32_Identity();
    Check(Near(identity.x, 0.0f, 0.0001f));
    Check(Near(identity.y, 0.0f, 0.0001f));
    Check(Near(identity.z, 0.0f, 0.0001f));
    Check(Near(identity.w, 1.0f, 0.0001f));
    Check(NearV3(QuatF32_RotateVec3(identity, V3(1, 2, 3)), V3(1, 2, 3), 0.0001f));

    // Zero-initialized quaternion behaves as identity in the operations.
    QuatF32 zero_quat = {};
    Check(NearV3(QuatF32_RotateVec3(zero_quat, V3(1, 2, 3)), V3(1, 2, 3), 0.0001f));
    Mat4F32 zero_mat = Mat4F32_FromQuat(zero_quat);
    Check(NearV3(Mat4F32_TransformDirection(zero_mat, V3(1, 2, 3)), V3(1, 2, 3), 0.0001f));

    F32 half_pi = 3.14159265f * 0.5f;
    QuatF32 qz90 = QuatF32_FromAxisAngle(V3(0, 0, 1), half_pi);
    QuatF32 qy90 = QuatF32_FromAxisAngle(V3(0, 1, 0), half_pi);
    QuatF32 qx90 = QuatF32_FromAxisAngle(V3(1, 0, 0), half_pi);
    Check(NearV3(QuatF32_RotateVec3(qz90, V3(1, 0, 0)), V3(0, 1, 0), 0.0001f));
    Check(NearV3(QuatF32_RotateVec3(qy90, V3(1, 0, 0)), V3(0, 0, -1), 0.0001f));
    Check(NearV3(QuatF32_RotateVec3(qx90, V3(0, 1, 0)), V3(0, 0, 1), 0.0001f));

    // Non-unit axis is normalized.
    QuatF32 scaled_axis = QuatF32_FromAxisAngle(V3(0, 0, 4), half_pi);
    Check(NearV3(QuatF32_RotateVec3(scaled_axis, V3(1, 0, 0)), V3(0, 1, 0), 0.0001f));

    // Zero axis is safe and yields identity.
    QuatF32 zero_axis = QuatF32_FromAxisAngle(V3(0, 0, 0), half_pi);
    Check(NearV3(QuatF32_RotateVec3(zero_axis, V3(1, 2, 3)), V3(1, 2, 3), 0.0001f));

    // Composition order: Multiply(a, b) applies b first, then a.
    QuatF32 z_after_x = QuatF32_Multiply(qz90, qx90);
    Check(NearV3(QuatF32_RotateVec3(z_after_x, V3(0, 1, 0)), V3(0, 0, 1), 0.0001f));
    QuatF32 x_after_z = QuatF32_Multiply(qx90, qz90);
    Check(NearV3(QuatF32_RotateVec3(x_after_z, V3(0, 1, 0)), V3(-1, 0, 0), 0.0001f));

    // Quaternion rotation agrees with the matrix generated from the quaternion.
    QuatF32 q = QuatF32_FromAxisAngle(V3(1.0f, 2.0f, 3.0f), 0.7f);
    Mat4F32 qm = Mat4F32_FromQuat(q);
    Vec3F32 vecs[] = {
        V3(1, 0, 0),
        V3(0, 1, 0),
        V3(0, 0, 1),
        V3(1, 2, 3),
        V3(-2, 0.5f, 4),
    };
    for(U32 i = 0; i < ArrayCount(vecs); i += 1)
    {
        Vec3F32 rotated = QuatF32_RotateVec3(q, vecs[i]);
        Vec3F32 matrix_rotated = Mat4F32_TransformDirection(qm, vecs[i]);
        Check(NearV3(rotated, matrix_rotated, 0.0001f));
    }

    // Euler matches RotateX * RotateY * RotateZ and yields an orthonormal matrix.
    F32 ex = 0.3f;
    F32 ey = -0.7f;
    F32 ez = 1.1f;
    QuatF32 qe = QuatF32_FromEuler(ex, ey, ez);
    Mat4F32 euler_mat = Mat4F32_FromQuat(qe);
    Mat4F32 expected_euler = Mat4F32_Multiply(Mat4F32_RotateX(ex),
        Mat4F32_Multiply(Mat4F32_RotateY(ey), Mat4F32_RotateZ(ez)));
    for(U32 i = 0; i < ArrayCount(vecs); i += 1)
    {
        Vec3F32 from_euler = Mat4F32_TransformDirection(euler_mat, vecs[i]);
        Vec3F32 from_expected = Mat4F32_TransformDirection(expected_euler, vecs[i]);
        Check(NearV3(from_euler, from_expected, 0.0001f));
    }

    Vec3F32 ax = Mat4F32_TransformDirection(euler_mat, V3(1, 0, 0));
    Vec3F32 ay = Mat4F32_TransformDirection(euler_mat, V3(0, 1, 0));
    Vec3F32 az = Mat4F32_TransformDirection(euler_mat, V3(0, 0, 1));
    Check(Near(Vec3F32_Length(ax), 1.0f, 0.0001f));
    Check(Near(Vec3F32_Length(ay), 1.0f, 0.0001f));
    Check(Near(Vec3F32_Length(az), 1.0f, 0.0001f));
    Check(Near(Vec3F32_Dot(ax, ay), 0.0f, 0.0001f));
    Check(Near(Vec3F32_Dot(ax, az), 0.0f, 0.0001f));
    Check(Near(Vec3F32_Dot(ay, az), 0.0f, 0.0001f));
    Check(Near(Vec3F32_Dot(Vec3F32_Cross(ax, ay), az), 1.0f, 0.0001f));

    // Compose = T * R * S.
    Vec3F32 pos = V3(10.0f, -2.0f, 3.0f);
    Vec3F32 scale = V3(2.0f, 2.0f, 2.0f);
    Mat4F32 composed = Mat4F32_Compose(pos, qy90, scale);
    Vec3F32 moved = Mat4F32_TransformPoint(composed, V3(1, 0, 0));
    Check(NearV3(moved, V3(10.0f, -2.0f, 1.0f), 0.0001f));
    Mat4F32 composed_manual = Mat4F32_Multiply(Mat4F32_Translate(pos),
        Mat4F32_Multiply(Mat4F32_FromQuat(qy90), Mat4F32_Scale(scale)));
    for(U32 i = 0; i < ArrayCount(vecs); i += 1)
    {
        Vec3F32 p0 = Mat4F32_TransformPoint(composed, vecs[i]);
        Vec3F32 p1 = Mat4F32_TransformPoint(composed_manual, vecs[i]);
        Check(NearV3(p0, p1, 0.0001f));
    }
}

function F32
QuatLength(QuatF32 q)
{
    return sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
}

function void
TestQuatSlerp(void)
{
    QuatF32 identity = QuatF32_Identity();
    F32 half_pi = 3.14159265f * 0.5f;
    F32 quarter_pi = half_pi * 0.5f;
    QuatF32 qz90 = QuatF32_FromAxisAngle(V3(0.0f, 0.0f, 1.0f), half_pi);
    Vec3F32 x_axis = V3(1.0f, 0.0f, 0.0f);

    // Endpoints return the normalized inputs.
    QuatF32 at_start = QuatF32_Slerp(identity, qz90, 0.0f);
    QuatF32 at_end = QuatF32_Slerp(identity, qz90, 1.0f);
    Check(NearV3(QuatF32_RotateVec3(at_start, x_axis), x_axis, 0.0001f));
    Check(NearV3(QuatF32_RotateVec3(at_end, x_axis), V3(0.0f, 1.0f, 0.0f), 0.0001f));

    // Identity -> 90 deg Z midpoint is 45 deg Z and unit length.
    QuatF32 mid = QuatF32_Slerp(identity, qz90, 0.5f);
    Vec3F32 expected_45 = V3(cosf(quarter_pi), sinf(quarter_pi), 0.0f);
    Check(NearV3(QuatF32_RotateVec3(mid, x_axis), expected_45, 0.0001f));
    Check(Near(QuatLength(mid), 1.0f, 0.0001f));
    for(U32 i = 0; i <= 10; i += 1)
    {
        F32 t = (F32)i / 10.0f;
        QuatF32 sample = QuatF32_Slerp(identity, qz90, t);
        Check(Near(QuatLength(sample), 1.0f, 0.0001f));
    }

    // Shortest path: negating the target quaternion represents the same
    // rotation and must still interpolate through +45 deg, not -135 deg.
    QuatF32 neg_qz90;
    neg_qz90.x = -qz90.x;
    neg_qz90.y = -qz90.y;
    neg_qz90.z = -qz90.z;
    neg_qz90.w = -qz90.w;
    QuatF32 shortest_mid = QuatF32_Slerp(identity, neg_qz90, 0.5f);
    Check(NearV3(QuatF32_RotateVec3(shortest_mid, x_axis), expected_45, 0.0001f));
    Check(Near(QuatLength(shortest_mid), 1.0f, 0.0001f));
    QuatF32 reverse_mid = QuatF32_Slerp(qz90, identity, 0.5f);
    Check(NearV3(QuatF32_RotateVec3(reverse_mid, x_axis), expected_45, 0.0001f));

    // Near-equal inputs take the normalized linear path and stay unit length.
    QuatF32 tiny_rot = QuatF32_FromAxisAngle(V3(0.0f, 0.0f, 1.0f), 0.001f);
    QuatF32 near_mid = QuatF32_Slerp(identity, tiny_rot, 0.5f);
    Check(Near(QuatLength(near_mid), 1.0f, 0.0001f));
    Vec3F32 expected_small = V3(cosf(0.0005f), sinf(0.0005f), 0.0f);
    Check(NearV3(QuatF32_RotateVec3(near_mid, x_axis), expected_small, 0.0001f));
    QuatF32 same_mid = QuatF32_Slerp(qz90, qz90, 0.3f);
    Check(NearV3(QuatF32_RotateVec3(same_mid, x_axis), V3(0.0f, 1.0f, 0.0f), 0.0001f));
    Check(Near(QuatLength(same_mid), 1.0f, 0.0001f));

    // Zero-initialized quaternions are normalized to identity first.
    QuatF32 zero_quat = {};
    QuatF32 zero_to_90 = QuatF32_Slerp(zero_quat, qz90, 0.5f);
    Check(NearV3(QuatF32_RotateVec3(zero_to_90, x_axis), expected_45, 0.0001f));
    Check(Near(QuatLength(zero_to_90), 1.0f, 0.0001f));
    QuatF32 zero_mid = QuatF32_Slerp(zero_quat, zero_quat, 0.5f);
    Check(NearV3(QuatF32_RotateVec3(zero_mid, V3(1.0f, 2.0f, 3.0f)), V3(1.0f, 2.0f, 3.0f), 0.0001f));
    Check(Near(QuatLength(zero_mid), 1.0f, 0.0001f));
}

function void
TestBounds(void)
{
    // Zero-init box is a degenerate point box at the origin.
    Box3F32 zero_box = {};
    Check(Box3F32_ContainsPoint(zero_box, V3(0, 0, 0)));
    Check(!Box3F32_ContainsPoint(zero_box, V3(0.001f, 0, 0)));
    Check(NearV3(Box3F32_Center(zero_box), V3(0, 0, 0), 0.0001f));
    Check(NearV3(Box3F32_HalfExtents(zero_box), V3(0, 0, 0), 0.0001f));

    Box3F32 around_origin = Box3F32_Make(V3(-1, -1, -1), V3(1, 1, 1));
    Box3F32 far_box = Box3F32_Make(V3(10, 10, 10), V3(11, 11, 11));
    Check(Box3F32_Intersects(zero_box, around_origin));
    Check(!Box3F32_Intersects(zero_box, far_box));

    // Empty box is rejected by queries and expands from points.
    Box3F32 empty = Box3F32_Empty();
    Check(empty.min.x > empty.max.x);
    Check(empty.min.y > empty.max.y);
    Check(empty.min.z > empty.max.z);
    Check(!Box3F32_ContainsPoint(empty, V3(0, 0, 0)));
    Check(!Box3F32_Intersects(empty, around_origin));

    Box3F32 expanded = Box3F32_ExpandPoint(empty, V3(1, 2, 3));
    Check(Box3F32_ContainsPoint(expanded, V3(1, 2, 3)));
    Check(NearV3(Box3F32_Center(expanded), V3(1, 2, 3), 0.0001f));
    expanded = Box3F32_ExpandPoint(expanded, V3(-1, 5, 0));
    Check(NearV3(expanded.min, V3(-1, 2, 0), 0.0001f));
    Check(NearV3(expanded.max, V3(1, 5, 3), 0.0001f));
    Check(NearV3(Box3F32_Center(expanded), V3(0, 3.5f, 1.5f), 0.0001f));
    Check(NearV3(Box3F32_HalfExtents(expanded), V3(1, 1.5f, 1.5f), 0.0001f));

    Check(!Box3F32_ContainsPoint(expanded, V3(0, 3.5f, 4.0f)));
    Check(Box3F32_ContainsPoint(expanded, V3(-1, 5, 0)));

    Box3F32 no_points = Box3F32_FromPoints(null, 0);
    Check(no_points.min.x > no_points.max.x);
    Vec3F32 points[3] = { V3(1, -2, 3), V3(-4, 5, 0), V3(2, 1, -1) };
    Box3F32 from_points = Box3F32_FromPoints(points, 3);
    Check(NearV3(from_points.min, V3(-4, -2, -1), 0.0001f));
    Check(NearV3(from_points.max, V3(2, 5, 3), 0.0001f));
    Box3F32 from_zero_points = Box3F32_FromPoints(points, 0);
    Check(from_zero_points.min.x > from_zero_points.max.x);

    // AABB overlap is inclusive on touching faces.
    Box3F32 a = Box3F32_Make(V3(0, 0, 0), V3(2, 2, 2));
    Box3F32 b = Box3F32_Make(V3(1, 1, 1), V3(3, 3, 3));
    Box3F32 touching = Box3F32_Make(V3(2, 0, 0), V3(3, 1, 1));
    Box3F32 separated = Box3F32_Make(V3(2.1f, 0, 0), V3(3, 1, 1));
    Check(Box3F32_Intersects(a, b));
    Check(Box3F32_Intersects(a, touching));
    Check(!Box3F32_Intersects(a, separated));

    SphereF32 sphere = SphereF32_Make(V3(1, 2, 3), 4.0f);
    Check(NearV3(sphere.center, V3(1, 2, 3), 0.0001f));
    Check(Near(sphere.radius, 4.0f, 0.0001f));
}

function void
TestCameraAndFrustum(void)
{
    F32 fov = DegToRad(60.0f);
    F32 aspect = 16.0f / 9.0f;
    F32 near_plane = 0.1f;
    F32 far_plane = 100.0f;
    Camera3DF32 cam = Camera3DF32_MakePerspective(V3(0, 0, 5), V3(0, 0, 0), V3(0, 1, 0),
        fov, aspect, near_plane, far_plane);

    // Near/far planes map to D3D NDC z 0/1 along the view axis.
    Vec3F32 near_ndc = Mat4F32_TransformPoint(cam.view_proj, V3(0, 0, 5.0f - near_plane));
    Vec3F32 far_ndc = Mat4F32_TransformPoint(cam.view_proj, V3(0, 0, 5.0f - far_plane));
    Check(Near(near_ndc.x, 0.0f, 0.0001f));
    Check(Near(near_ndc.y, 0.0f, 0.0001f));
    Check(Near(near_ndc.z, 0.0f, 0.0001f));
    Check(Near(far_ndc.x, 0.0f, 0.0001f));
    Check(Near(far_ndc.y, 0.0f, 0.0001f));
    Check(Near(far_ndc.z, 1.0f, 0.0001f));

    // Target in front of the camera lands inside NDC depth.
    Vec3F32 center_ndc = Mat4F32_TransformPoint(cam.view_proj, V3(0, 0, 0));
    Check(Near(center_ndc.x, 0.0f, 0.0001f));
    Check(Near(center_ndc.y, 0.0f, 0.0001f));
    Check(center_ndc.z > 0.0f && center_ndc.z < 1.0f);

    // Update recomputes matrices after moving the camera.
    Camera3DF32 moved = cam;
    moved.position = V3(0, 0, 10);
    Camera3DF32_Update(&moved);
    Vec3F32 moved_center = Mat4F32_TransformPoint(moved.view_proj, V3(0, 0, 0));
    Check(!Near(moved_center.z, center_ndc.z, 0.0001f));
    Check(moved_center.z > 0.0f && moved_center.z < 1.0f);

    // Zero-initialized camera stays finite and looks down -Z with defaults.
    Camera3DF32 zero_cam = {};
    Camera3DF32_Update(&zero_cam);
    for(U32 i = 0; i < 16; i += 1)
    {
        F32 v = zero_cam.view_proj.m[i];
        Check(v == v);
    }
    Vec3F32 zero_front = Mat4F32_TransformPoint(zero_cam.view_proj, V3(0, 0, -1.0f));
    Check(Near(zero_front.x, 0.0f, 0.0001f));
    Check(Near(zero_front.y, 0.0f, 0.0001f));
    Check(zero_front.z > 0.0f && zero_front.z < 1.0f);

    FrustumF32 frustum = FrustumF32_FromViewProj(cam.view_proj);
    SphereF32 inside_sphere = SphereF32_Make(V3(0, 0, 0), 1.0f);
    Check(FrustumF32_IntersectsSphere(frustum, inside_sphere));
    Check(FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(0, 0, 0), 0.0f)));

    // Behind the camera, beyond far and off to the side are rejected.
    Check(!FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(0, 0, 5.5f), 0.1f)));
    Check(!FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(0, 0, -200.0f), 1.0f)));
    Check(!FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(100.0f, 0, 0), 1.0f)));
    // Sphere overlapping the far plane (far plane world z = 5 - 100 = -95).
    Check(FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(0, 0, -96.0f), 2.0f)));
    Check(!FrustumF32_IntersectsSphere(frustum, SphereF32_Make(V3(0, 0, -98.0f), 2.0f)));

    Check(FrustumF32_IntersectsBox(frustum, Box3F32_Make(V3(-1, -1, -1), V3(1, 1, 1))));
    Check(!FrustumF32_IntersectsBox(frustum, Box3F32_Make(V3(-1, -1, 5.1f), V3(1, 1, 7.0f))));
    Check(!FrustumF32_IntersectsBox(frustum, Box3F32_Make(V3(-0.1f, -0.1f, 4.95f), V3(0.1f, 0.1f, 5.05f))));
    Check(FrustumF32_IntersectsBox(frustum, Box3F32_Make(V3(-0.1f, -0.1f, 4.85f), V3(0.1f, 0.1f, 4.95f))));
    Check(!FrustumF32_IntersectsBox(frustum, Box3F32_Make(V3(-1, -1, -120.0f), V3(1, 1, -110.0f))));
    Check(!FrustumF32_IntersectsBox(frustum, Box3F32_Empty()));

    // Zero-init frustum has zero planes and therefore contains everything.
    FrustumF32 zero_frustum = {};
    Check(FrustumF32_IntersectsSphere(zero_frustum, SphereF32_Make(V3(1000, 0, 0), 1.0f)));
    Check(FrustumF32_IntersectsBox(zero_frustum, Box3F32_Make(V3(-1, -1, -1), V3(1, 1, 1))));
    Check(!FrustumF32_IntersectsBox(zero_frustum, Box3F32_Empty()));

    // Ray from NDC center matches eye and points at target.
    Mat4F32 inv_view_proj = {};
    Check(Mat4F32_Inverse(cam.view_proj, &inv_view_proj));
    Ray3F32 center_ray = Ray3F32_FromNdc(inv_view_proj, cam.position, 0.0f, 0.0f);
    Check(NearV3(center_ray.origin, cam.position, 0.0001f));
    Check(NearV3(center_ray.direction, V3(0, 0, -1), 0.0001f));
    Check(Near(Vec3F32_Length(center_ray.direction), 1.0f, 0.0001f));

    Ray3F32 same_ray = Ray3F32_FromScreen(inv_view_proj, cam.position, 0.0f, 0.0f);
    Check(NearV3(same_ray.direction, center_ray.direction, 0.0001f));

    // Off-center ray unprojects back to the same NDC xy.
    Ray3F32 corner_ray = Ray3F32_FromNdc(inv_view_proj, cam.position, 1.0f, 1.0f);
    Check(Near(Vec3F32_Length(corner_ray.direction), 1.0f, 0.0001f));
    Check(corner_ray.direction.x > 0.0f);
    Check(corner_ray.direction.y > 0.0f);
    Check(corner_ray.direction.z < 0.0f);
    Vec3F32 corner_point = Ray3F32_At(corner_ray, 5.0f);
    Vec3F32 corner_ndc = Mat4F32_TransformPoint(cam.view_proj, corner_point);
    Check(Near(corner_ndc.x, 1.0f, 0.001f));
    Check(Near(corner_ndc.y, 1.0f, 0.001f));

    Check(NearV3(Ray3F32_At(MakeRay(V3(0, 0, 5), V3(0, 0, -1)), 4.0f), V3(0, 0, 1), 0.0001f));
}

function void
TestRays(void)
{
    Ray3F32 ray = MakeRay(V3(0, 0, 5), V3(0, 0, -1));
    Ray3F32 zero_ray = {};
    F32 t = -1.0f;

    // Sphere hits and misses.
    SphereF32 sphere = SphereF32_Make(V3(0, 0, 0), 1.0f);
    Check(Ray3F32_IntersectSphere(ray, sphere, &t));
    Check(Near(t, 4.0f, 0.0001f));
    Check(Ray3F32_IntersectSphere(ray, sphere, null));
    Check(!Ray3F32_IntersectSphere(MakeRay(V3(1.1f, 0, 5), V3(0, 0, -1)), sphere, &t));
    Check(!Ray3F32_IntersectSphere(MakeRay(V3(0, 0, 6), V3(0, 0, 1)), sphere, &t));
    Check(!Ray3F32_IntersectSphere(zero_ray, sphere, &t));

    // Tangent ray.
    SphereF32 tangent_sphere = SphereF32_Make(V3(1, 0, 0), 1.0f);
    Check(Ray3F32_IntersectSphere(ray, tangent_sphere, &t));
    Check(Near(t, 5.0f, 0.001f));

    // Origin inside sphere returns the exit distance.
    Check(Ray3F32_IntersectSphere(MakeRay(V3(0, 0, 0), V3(1, 0, 0)),
        SphereF32_Make(V3(0, 0, 0), 2.0f), &t));
    Check(Near(t, 2.0f, 0.0001f));

    // Slab box hits and misses.
    Box3F32 box = Box3F32_Make(V3(-1, -1, -1), V3(1, 1, 1));
    t = -1.0f;
    Check(Ray3F32_IntersectBox(ray, box, &t));
    Check(Near(t, 4.0f, 0.0001f));
    Check(Ray3F32_IntersectBox(ray, box, null));
    Check(!Ray3F32_IntersectBox(MakeRay(V3(2, 0, 5), V3(0, 0, -1)), box, &t));
    Check(!Ray3F32_IntersectBox(MakeRay(V3(0, 0, 5), V3(0, 0, 1)), box, &t));
    Check(!Ray3F32_IntersectBox(MakeRay(V3(0, 2, 5), V3(1, 0, 0)), box, &t));
    Check(!Ray3F32_IntersectBox(ray, Box3F32_Empty(), &t));
    Check(!Ray3F32_IntersectBox(zero_ray, box, &t));
    Check(!Ray3F32_IntersectBox(zero_ray, Box3F32_Make(V3(-1, -1, -1), V3(1, 1, 1)), &t));

    // Origin inside box returns the exit distance.
    Check(Ray3F32_IntersectBox(MakeRay(V3(0, 0, 0), V3(1, 0, 0)), box, &t));
    Check(Near(t, 1.0f, 0.0001f));

    // Double-sided triangle hits, misses and degenerate case.
    Vec3F32 ta = V3(-1, -1, 0);
    Vec3F32 tb = V3(1, -1, 0);
    Vec3F32 tc = V3(0, 1, 0);
    t = -1.0f;
    Check(Ray3F32_IntersectTriangle(ray, ta, tb, tc, &t));
    Check(Near(t, 5.0f, 0.0001f));
    Check(Ray3F32_IntersectTriangle(ray, ta, tb, tc, null));
    Check(Ray3F32_IntersectTriangle(MakeRay(V3(0, 0, -5), V3(0, 0, 1)), ta, tb, tc, &t));
    Check(Near(t, 5.0f, 0.0001f));
    Check(!Ray3F32_IntersectTriangle(MakeRay(V3(2, 0, 5), V3(0, 0, -1)), ta, tb, tc, &t));
    Check(!Ray3F32_IntersectTriangle(MakeRay(V3(0, 0, 5), V3(1, 0, 0)), ta, tb, tc, &t));
    Check(!Ray3F32_IntersectTriangle(MakeRay(V3(0, 0, -5), V3(0, 0, -1)), ta, tb, tc, &t));
    Check(!Ray3F32_IntersectTriangle(ray, V3(0, 0, 0), V3(1, 0, 0), V3(2, 0, 0), &t));
    Check(!Ray3F32_IntersectTriangle(zero_ray, ta, tb, tc, &t));
    // Edge hit.
    Check(Ray3F32_IntersectTriangle(MakeRay(V3(0, -1, 5), V3(0, 0, -1)), ta, tb, tc, &t));
    Check(Near(t, 5.0f, 0.0001f));
}

int main(void)
{
    TestQuat();
    TestQuatSlerp();
    TestBounds();
    TestCameraAndFrustum();
    TestRays();

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
