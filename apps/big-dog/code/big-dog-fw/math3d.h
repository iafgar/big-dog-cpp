#pragma once

// Minimal 3D math: Vec3, column-major Mat4/Mat3, right-handed camera looking
// down -Z with D3D11 clip depth 0..1. Matrices are stored column-major so the
// same floats can be uploaded directly to an HLSL cbuffer and multiplied with
// mul(M, v).

#include <math.h>
#include "math.h"

typedef union Vec3F32
{
    struct { F32 x, y, z; };
    F32 v[3];
} Vec3F32;

// Column-major 4x4: element(row, col) = m[col * 4 + row].
typedef struct Mat4F32
{
    F32 m[16];
} Mat4F32;

// Column-major 3x3: element(row, col) = m[col * 3 + row].
typedef struct Mat3F32
{
    F32 m[9];
} Mat3F32;

function F32
DegToRad(F32 degrees)
{
    return degrees * 0.017453292519943295f;
}

function Vec3F32
V3(F32 x, F32 y, F32 z)
{
    Vec3F32 r;
    r.x = x;
    r.y = y;
    r.z = z;
    return r;
}

function Vec3F32
Vec3F32_Add(Vec3F32 a, Vec3F32 b)
{
    return V3(a.x + b.x, a.y + b.y, a.z + b.z);
}

function Vec3F32
Vec3F32_Sub(Vec3F32 a, Vec3F32 b)
{
    return V3(a.x - b.x, a.y - b.y, a.z - b.z);
}

function Vec3F32
Vec3F32_Scale(Vec3F32 a, F32 s)
{
    return V3(a.x * s, a.y * s, a.z * s);
}

function F32
Vec3F32_Dot(Vec3F32 a, Vec3F32 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

function Vec3F32
Vec3F32_Cross(Vec3F32 a, Vec3F32 b)
{
    return V3(a.y * b.z - a.z * b.y,
              a.z * b.x - a.x * b.z,
              a.x * b.y - a.y * b.x);
}

function F32
Vec3F32_Length(Vec3F32 a)
{
    return sqrtf(Vec3F32_Dot(a, a));
}

function Vec3F32
Vec3F32_Normalize(Vec3F32 a)
{
    F32 len = Vec3F32_Length(a);
    if(len <= 0.000001f)
    {
        return V3(0.0f, 0.0f, 0.0f);
    }
    return Vec3F32_Scale(a, 1.0f / len);
}

function Mat4F32
Mat4F32_Identity(void)
{
    Mat4F32 r = {};
    r.m[0] = 1.0f;
    r.m[5] = 1.0f;
    r.m[10] = 1.0f;
    r.m[15] = 1.0f;
    return r;
}

function Mat4F32
Mat4F32_Multiply(Mat4F32 a, Mat4F32 b)
{
    Mat4F32 r = {};
    for(U32 col = 0; col < 4; col += 1)
    {
        for(U32 row = 0; row < 4; row += 1)
        {
            F32 sum = 0.0f;
            for(U32 k = 0; k < 4; k += 1)
            {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

function Mat4F32
Mat4F32_Transpose(Mat4F32 a)
{
    Mat4F32 r = {};
    for(U32 col = 0; col < 4; col += 1)
    {
        for(U32 row = 0; row < 4; row += 1)
        {
            r.m[col * 4 + row] = a.m[row * 4 + col];
        }
    }
    return r;
}

function Mat4F32
Mat4F32_Translate(Vec3F32 t)
{
    Mat4F32 r = Mat4F32_Identity();
    r.m[12] = t.x;
    r.m[13] = t.y;
    r.m[14] = t.z;
    return r;
}

function Mat4F32
Mat4F32_Scale(Vec3F32 s)
{
    Mat4F32 r = {};
    r.m[0] = s.x;
    r.m[5] = s.y;
    r.m[10] = s.z;
    r.m[15] = 1.0f;
    return r;
}

function Mat4F32
Mat4F32_RotateX(F32 radians)
{
    F32 c = cosf(radians);
    F32 s = sinf(radians);
    Mat4F32 r = Mat4F32_Identity();
    r.m[5] = c;
    r.m[6] = s;
    r.m[9] = -s;
    r.m[10] = c;
    return r;
}

function Mat4F32
Mat4F32_RotateY(F32 radians)
{
    F32 c = cosf(radians);
    F32 s = sinf(radians);
    Mat4F32 r = Mat4F32_Identity();
    r.m[0] = c;
    r.m[2] = -s;
    r.m[8] = s;
    r.m[10] = c;
    return r;
}

function Mat4F32
Mat4F32_RotateZ(F32 radians)
{
    F32 c = cosf(radians);
    F32 s = sinf(radians);
    Mat4F32 r = Mat4F32_Identity();
    r.m[0] = c;
    r.m[1] = s;
    r.m[4] = -s;
    r.m[5] = c;
    return r;
}

// Right-handed perspective for D3D11: camera looks down -Z, NDC z in [0, 1].
function Mat4F32
Mat4F32_PerspectiveD3D(F32 fov_y_radians, F32 aspect, F32 near_plane, F32 far_plane)
{
    Mat4F32 r = {};
    F32 f = 1.0f / tanf(fov_y_radians * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = far_plane / (near_plane - far_plane);
    r.m[11] = -1.0f;
    r.m[14] = (near_plane * far_plane) / (near_plane - far_plane);
    return r;
}

// Right-handed orthographic for a camera looking down -Z, NDC z in [0, 1].
function Mat4F32
Mat4F32_OrthoD3D(F32 left, F32 right, F32 bottom, F32 top, F32 near_plane, F32 far_plane)
{
    Mat4F32 r = {};
    r.m[0] = 2.0f / (right - left);
    r.m[5] = 2.0f / (top - bottom);
    r.m[10] = 1.0f / (near_plane - far_plane);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = near_plane / (near_plane - far_plane);
    r.m[15] = 1.0f;
    return r;
}

// World -> view matrix (right-handed, looking down -Z).
function Mat4F32
Mat4F32_LookAt(Vec3F32 eye, Vec3F32 target, Vec3F32 up)
{
    Vec3F32 f = Vec3F32_Normalize(Vec3F32_Sub(target, eye));
    Vec3F32 s = Vec3F32_Normalize(Vec3F32_Cross(f, up));
    Vec3F32 u = Vec3F32_Cross(s, f);

    Mat4F32 r = Mat4F32_Identity();
    r.m[0] = s.x;
    r.m[4] = s.y;
    r.m[8] = s.z;
    r.m[1] = u.x;
    r.m[5] = u.y;
    r.m[9] = u.z;
    r.m[2] = -f.x;
    r.m[6] = -f.y;
    r.m[10] = -f.z;
    r.m[12] = -Vec3F32_Dot(s, eye);
    r.m[13] = -Vec3F32_Dot(u, eye);
    r.m[14] = Vec3F32_Dot(f, eye);
    return r;
}

function B8
Mat4F32_Inverse(Mat4F32 m, Mat4F32 *out)
{
    if(!out)
    {
        return false;
    }

    F32 a[4][8];
    for(U32 row = 0; row < 4; row += 1)
    {
        for(U32 col = 0; col < 4; col += 1)
        {
            a[row][col] = m.m[col * 4 + row];
            a[row][4 + col] = (row == col) ? 1.0f : 0.0f;
        }
    }

    for(U32 col = 0; col < 4; col += 1)
    {
        U32 pivot_row = col;
        F32 pivot_abs = Abs(a[col][col]);
        for(U32 row = col + 1; row < 4; row += 1)
        {
            F32 v = Abs(a[row][col]);
            if(v > pivot_abs)
            {
                pivot_abs = v;
                pivot_row = row;
            }
        }

        B8 is_singular = pivot_abs < 0.0000001f;
        if(is_singular)
        {
            return false;
        }

        if(pivot_row != col)
        {
            for(U32 k = 0; k < 8; k += 1)
            {
                F32 tmp = a[col][k];
                a[col][k] = a[pivot_row][k];
                a[pivot_row][k] = tmp;
            }
        }

        F32 inv_pivot = 1.0f / a[col][col];
        for(U32 k = 0; k < 8; k += 1)
        {
            a[col][k] *= inv_pivot;
        }

        for(U32 row = 0; row < 4; row += 1)
        {
            if(row == col)
            {
                continue;
            }
            F32 factor = a[row][col];
            if(factor == 0.0f)
            {
                continue;
            }
            for(U32 k = 0; k < 8; k += 1)
            {
                a[row][k] -= factor * a[col][k];
            }
        }
    }

    Mat4F32 r = {};
    for(U32 row = 0; row < 4; row += 1)
    {
        for(U32 col = 0; col < 4; col += 1)
        {
            r.m[col * 4 + row] = a[row][4 + col];
        }
    }
    *out = r;
    return true;
}

function Vec3F32
Mat4F32_TransformPoint(Mat4F32 m, Vec3F32 p)
{
    F32 x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12];
    F32 y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13];
    F32 z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14];
    F32 w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    if(Abs(w) > 0.0000001f)
    {
        x /= w;
        y /= w;
        z /= w;
    }
    return V3(x, y, z);
}

function Vec3F32
Mat4F32_TransformDirection(Mat4F32 m, Vec3F32 d)
{
    F32 x = m.m[0] * d.x + m.m[4] * d.y + m.m[8] * d.z;
    F32 y = m.m[1] * d.x + m.m[5] * d.y + m.m[9] * d.z;
    F32 z = m.m[2] * d.x + m.m[6] * d.y + m.m[10] * d.z;
    return V3(x, y, z);
}

function Vec3F32
Mat3F32_TransformDirection(Mat3F32 m, Vec3F32 d)
{
    F32 x = m.m[0] * d.x + m.m[3] * d.y + m.m[6] * d.z;
    F32 y = m.m[1] * d.x + m.m[4] * d.y + m.m[7] * d.z;
    F32 z = m.m[2] * d.x + m.m[5] * d.y + m.m[8] * d.z;
    return V3(x, y, z);
}

// Inverse-transpose of the upper-left 3x3, used to transform normals.
function Mat3F32
Mat3F32_NormalFromMat4(Mat4F32 m)
{
    F32 a00 = m.m[0], a10 = m.m[1], a20 = m.m[2];
    F32 a01 = m.m[4], a11 = m.m[5], a21 = m.m[6];
    F32 a02 = m.m[8], a12 = m.m[9], a22 = m.m[10];

    F32 det = a00 * (a11 * a22 - a12 * a21)
            - a01 * (a10 * a22 - a12 * a20)
            + a02 * (a10 * a21 - a11 * a20);

    Mat3F32 r = {};
    if(Abs(det) < 0.0000001f)
    {
        r.m[0] = 1.0f;
        r.m[4] = 1.0f;
        r.m[8] = 1.0f;
        return r;
    }

    F32 inv_det = 1.0f / det;

    // Normal[row][col] = cofactor[row][col] / det.
    F32 n00 = (a11 * a22 - a12 * a21) * inv_det;
    F32 n01 = (a12 * a20 - a10 * a22) * inv_det;
    F32 n02 = (a10 * a21 - a11 * a20) * inv_det;
    F32 n10 = (a02 * a21 - a01 * a22) * inv_det;
    F32 n11 = (a00 * a22 - a02 * a20) * inv_det;
    F32 n12 = (a01 * a20 - a00 * a21) * inv_det;
    F32 n20 = (a01 * a12 - a02 * a11) * inv_det;
    F32 n21 = (a02 * a10 - a00 * a12) * inv_det;
    F32 n22 = (a00 * a11 - a01 * a10) * inv_det;

    r.m[0] = n00; r.m[3] = n01; r.m[6] = n02;
    r.m[1] = n10; r.m[4] = n11; r.m[7] = n12;
    r.m[2] = n20; r.m[5] = n21; r.m[8] = n22;
    return r;
}

// ---------------------------------------------------------------------------
// Quaternions and TRS composition
// ---------------------------------------------------------------------------

// Unit quaternion (x, y, z, w) for right-handed active rotations.
// Zero-initialization (x = y = z = w = 0) is accepted by Normalize/FromQuat/
// RotateVec3 as identity so `QuatF32 q = {};` stays a valid default. Use
// QuatF32_Identity() when a full unit quaternion is needed directly.
typedef struct QuatF32
{
    F32 x, y, z, w;
} QuatF32;

static_assert(sizeof(QuatF32) == 16, "QuatF32 must be 16 bytes.");

function QuatF32
QuatF32_Identity(void)
{
    QuatF32 r;
    r.x = 0.0f;
    r.y = 0.0f;
    r.z = 0.0f;
    r.w = 1.0f;
    return r;
}

function QuatF32
QuatF32_Normalize(QuatF32 q)
{
    F32 len = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    B8 is_zero = len <= 0.000001f;
    if(is_zero)
    {
        return QuatF32_Identity();
    }
    F32 inv_len = 1.0f / len;
    QuatF32 r;
    r.x = q.x * inv_len;
    r.y = q.y * inv_len;
    r.z = q.z * inv_len;
    r.w = q.w * inv_len;
    return r;
}

// Spherical linear interpolation between two unit quaternions, taking the
// shortest path (dot < 0 negates the second). Near-parallel inputs use a
// normalized linear blend to avoid division by a tiny sin(theta). Zero
// quaternions are normalized to identity first.
function QuatF32
QuatF32_Slerp(QuatF32 a, QuatF32 b, F32 t)
{
    QuatF32 qa = QuatF32_Normalize(a);
    QuatF32 qb = QuatF32_Normalize(b);

    F32 dot = qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w;
    B8 opposite = dot < 0.0f;
    if(opposite)
    {
        qb.x = -qb.x;
        qb.y = -qb.y;
        qb.z = -qb.z;
        qb.w = -qb.w;
        dot = -dot;
    }
    if(dot > 1.0f)
    {
        dot = 1.0f;
    }

    B8 near_equal = dot > 0.9995f;
    if(near_equal)
    {
        QuatF32 r;
        r.x = qa.x + (qb.x - qa.x) * t;
        r.y = qa.y + (qb.y - qa.y) * t;
        r.z = qa.z + (qb.z - qa.z) * t;
        r.w = qa.w + (qb.w - qa.w) * t;
        return QuatF32_Normalize(r);
    }

    F32 theta = acosf(dot);
    F32 sin_theta = sinf(theta);
    B8 degenerate = Abs(sin_theta) <= 0.000001f;
    if(degenerate)
    {
        return qa;
    }
    F32 w0 = sinf((1.0f - t) * theta) / sin_theta;
    F32 w1 = sinf(t * theta) / sin_theta;
    QuatF32 r;
    r.x = qa.x * w0 + qb.x * w1;
    r.y = qa.y * w0 + qb.y * w1;
    r.z = qa.z * w0 + qb.z * w1;
    r.w = qa.w * w0 + qb.w * w1;
    return QuatF32_Normalize(r);
}

function QuatF32
QuatF32_FromAxisAngle(Vec3F32 axis, F32 radians)
{
    F32 axis_len = Vec3F32_Length(axis);
    B8 has_axis = axis_len > 0.000001f;
    if(!has_axis)
    {
        return QuatF32_Identity();
    }
    Vec3F32 n = Vec3F32_Scale(axis, 1.0f / axis_len);
    F32 half = radians * 0.5f;
    F32 s = sinf(half);
    QuatF32 r;
    r.x = n.x * s;
    r.y = n.y * s;
    r.z = n.z * s;
    r.w = cosf(half);
    return r;
}

// Hamilton product a * b: applying Multiply(a, b) to a vector rotates by b
// first and then by a (same order as Mat4F32_Multiply(FromQuat(a), FromQuat(b))).
function QuatF32
QuatF32_Multiply(QuatF32 a, QuatF32 b)
{
    QuatF32 r;
    r.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    r.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
    r.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
    r.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    return r;
}

function Vec3F32
QuatF32_RotateVec3(QuatF32 q, Vec3F32 v)
{
    F32 len = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    B8 is_zero = len <= 0.000001f;
    if(is_zero)
    {
        return v;
    }
    QuatF32 n = QuatF32_Normalize(q);
    Vec3F32 qv = V3(n.x, n.y, n.z);
    Vec3F32 t = Vec3F32_Scale(Vec3F32_Cross(qv, v), 2.0f);
    Vec3F32 wt = Vec3F32_Scale(t, n.w);
    Vec3F32 c = Vec3F32_Cross(qv, t);
    return Vec3F32_Add(Vec3F32_Add(v, wt), c);
}

// Intrinsic XYZ Euler: q = qx * qy * qz, matching the matrix product
// RotateX(x) * RotateY(y) * RotateZ(z) (a column vector is rotated by Z first,
// then Y, then X).
function QuatF32
QuatF32_FromEuler(F32 x_rad, F32 y_rad, F32 z_rad)
{
    QuatF32 qx = QuatF32_FromAxisAngle(V3(1.0f, 0.0f, 0.0f), x_rad);
    QuatF32 qy = QuatF32_FromAxisAngle(V3(0.0f, 1.0f, 0.0f), y_rad);
    QuatF32 qz = QuatF32_FromAxisAngle(V3(0.0f, 0.0f, 1.0f), z_rad);
    return QuatF32_Multiply(QuatF32_Multiply(qx, qy), qz);
}

// Rotation-only 4x4 matrix (column-major). Normalizes q; zero quat -> identity.
function Mat4F32
Mat4F32_FromQuat(QuatF32 q)
{
    QuatF32 n = QuatF32_Normalize(q);
    F32 x = n.x, y = n.y, z = n.z, w = n.w;
    F32 xx = x * x, yy = y * y, zz = z * z;
    F32 xy = x * y, xz = x * z, yz = y * z;
    F32 wx = w * x, wy = w * y, wz = w * z;

    Mat4F32 r = {};
    r.m[0] = 1.0f - 2.0f * (yy + zz);
    r.m[1] = 2.0f * (xy + wz);
    r.m[2] = 2.0f * (xz - wy);
    r.m[4] = 2.0f * (xy - wz);
    r.m[5] = 1.0f - 2.0f * (xx + zz);
    r.m[6] = 2.0f * (yz + wx);
    r.m[8] = 2.0f * (xz + wy);
    r.m[9] = 2.0f * (yz - wx);
    r.m[10] = 1.0f - 2.0f * (xx + yy);
    r.m[15] = 1.0f;
    return r;
}

// M = T(pos) * R(rot) * S(scale), column-vector convention.
function Mat4F32
Mat4F32_Compose(Vec3F32 pos, QuatF32 rot, Vec3F32 scale)
{
    Mat4F32 t = Mat4F32_Translate(pos);
    Mat4F32 r = Mat4F32_FromQuat(rot);
    Mat4F32 s = Mat4F32_Scale(scale);
    return Mat4F32_Multiply(t, Mat4F32_Multiply(r, s));
}

// ---------------------------------------------------------------------------
// Bounds, spheres and frustum
// ---------------------------------------------------------------------------

// AABB. Zero-initialization is a degenerate box at the origin (min = max = 0),
// which is valid and contains the origin. An empty box has min > max on at
// least one axis; Box3F32_Empty() builds one and Intersects/ContainsPoint
// reject it.
typedef struct Box3F32
{
    Vec3F32 min, max;
} Box3F32;

static_assert(sizeof(Box3F32) == 24, "Box3F32 must be 24 bytes.");

function Box3F32
Box3F32_Empty(void)
{
    Box3F32 r;
    r.min = V3(1.0e30f, 1.0e30f, 1.0e30f);
    r.max = V3(-1.0e30f, -1.0e30f, -1.0e30f);
    return r;
}

function Box3F32
Box3F32_Make(Vec3F32 min_corner, Vec3F32 max_corner)
{
    Box3F32 r;
    r.min = min_corner;
    r.max = max_corner;
    return r;
}

// Grows the box to include point. Works on an empty box.
function Box3F32
Box3F32_ExpandPoint(Box3F32 box, Vec3F32 point)
{
    if(point.x < box.min.x) box.min.x = point.x;
    if(point.y < box.min.y) box.min.y = point.y;
    if(point.z < box.min.z) box.min.z = point.z;
    if(point.x > box.max.x) box.max.x = point.x;
    if(point.y > box.max.y) box.max.y = point.y;
    if(point.z > box.max.z) box.max.z = point.z;
    return box;
}

// Count == 0 or null points returns Box3F32_Empty().
function Box3F32
Box3F32_FromPoints(const Vec3F32 *points, U32 count)
{
    Box3F32 r = Box3F32_Empty();
    if(!points)
    {
        return r;
    }
    for(U32 i = 0; i < count; i += 1)
    {
        r = Box3F32_ExpandPoint(r, points[i]);
    }
    return r;
}

function Vec3F32
Box3F32_Center(Box3F32 box)
{
    return Vec3F32_Scale(Vec3F32_Add(box.min, box.max), 0.5f);
}

function Vec3F32
Box3F32_HalfExtents(Box3F32 box)
{
    return Vec3F32_Scale(Vec3F32_Sub(box.max, box.min), 0.5f);
}

function B8
Box3F32_ContainsPoint(Box3F32 box, Vec3F32 point)
{
    B8 inside_x = point.x >= box.min.x && point.x <= box.max.x;
    B8 inside_y = point.y >= box.min.y && point.y <= box.max.y;
    B8 inside_z = point.z >= box.min.z && point.z <= box.max.z;
    return inside_x && inside_y && inside_z;
}

function B8
Box3F32_Intersects(Box3F32 a, Box3F32 b)
{
    B8 overlap_x = a.min.x <= b.max.x && a.max.x >= b.min.x;
    B8 overlap_y = a.min.y <= b.max.y && a.max.y >= b.min.y;
    B8 overlap_z = a.min.z <= b.max.z && a.max.z >= b.min.z;
    return overlap_x && overlap_y && overlap_z;
}

// Sphere. Zero-initialization is a point sphere at the origin (radius 0).
typedef struct SphereF32
{
    Vec3F32 center;
    F32 radius;
} SphereF32;

static_assert(sizeof(SphereF32) == 16, "SphereF32 must be 16 bytes.");

function SphereF32
SphereF32_Make(Vec3F32 center, F32 radius)
{
    SphereF32 r;
    r.center = center;
    r.radius = radius;
    return r;
}

// Plane layout is (a, b, c, d): point is inside when a*x + b*y + c*z + d >= 0.
// Planes are normalized. Zero-initialization yields six zero planes, so a
// zero-init frustum contains everything (safe default for culling).
typedef struct FrustumF32
{
    F32 planes[6][4];
} FrustumF32;

static_assert(sizeof(FrustumF32) == 96, "FrustumF32 must be 96 bytes.");

function void
FrustumF32_SetPlane(FrustumF32 *frustum, U32 index, F32 a, F32 b, F32 c, F32 d)
{
    F32 len = sqrtf(a * a + b * b + c * c);
    B8 can_normalize = len > 0.0000001f;
    if(can_normalize)
    {
        F32 inv_len = 1.0f / len;
        a *= inv_len;
        b *= inv_len;
        c *= inv_len;
        d *= inv_len;
    }
    frustum->planes[index][0] = a;
    frustum->planes[index][1] = b;
    frustum->planes[index][2] = c;
    frustum->planes[index][3] = d;
}

// Extract the six inward planes from a D3D11 view-projection matrix:
// clip x,y in [-1, 1] and clip z in [0, 1].
function FrustumF32
FrustumF32_FromViewProj(Mat4F32 view_proj)
{
    F32 row0[4] = { view_proj.m[0], view_proj.m[4], view_proj.m[8], view_proj.m[12] };
    F32 row1[4] = { view_proj.m[1], view_proj.m[5], view_proj.m[9], view_proj.m[13] };
    F32 row2[4] = { view_proj.m[2], view_proj.m[6], view_proj.m[10], view_proj.m[14] };
    F32 row3[4] = { view_proj.m[3], view_proj.m[7], view_proj.m[11], view_proj.m[15] };

    FrustumF32 r = {};
    // Left: x >= -w, Right: x <= w, Bottom: y >= -w, Top: y <= w.
    FrustumF32_SetPlane(&r, 0, row3[0] + row0[0], row3[1] + row0[1], row3[2] + row0[2], row3[3] + row0[3]);
    FrustumF32_SetPlane(&r, 1, row3[0] - row0[0], row3[1] - row0[1], row3[2] - row0[2], row3[3] - row0[3]);
    FrustumF32_SetPlane(&r, 2, row3[0] + row1[0], row3[1] + row1[1], row3[2] + row1[2], row3[3] + row1[3]);
    FrustumF32_SetPlane(&r, 3, row3[0] - row1[0], row3[1] - row1[1], row3[2] - row1[2], row3[3] - row1[3]);
    // Near: z >= 0, Far: z <= w.
    FrustumF32_SetPlane(&r, 4, row2[0], row2[1], row2[2], row2[3]);
    FrustumF32_SetPlane(&r, 5, row3[0] - row2[0], row3[1] - row2[1], row3[2] - row2[2], row3[3] - row2[3]);
    return r;
}

function B8
FrustumF32_IntersectsSphere(FrustumF32 frustum, SphereF32 sphere)
{
    for(U32 i = 0; i < 6; i += 1)
    {
        F32 a = frustum.planes[i][0];
        F32 b = frustum.planes[i][1];
        F32 c = frustum.planes[i][2];
        F32 d = frustum.planes[i][3];
        F32 distance = a * sphere.center.x + b * sphere.center.y + c * sphere.center.z + d;
        B8 outside = distance < -sphere.radius;
        if(outside)
        {
            return false;
        }
    }
    return true;
}

function B8
FrustumF32_IntersectsBox(FrustumF32 frustum, Box3F32 box)
{
    B8 box_has_extent = box.min.x <= box.max.x &&
                        box.min.y <= box.max.y &&
                        box.min.z <= box.max.z;
    if(!box_has_extent)
    {
        return false;
    }
    Vec3F32 center = Box3F32_Center(box);
    Vec3F32 half = Box3F32_HalfExtents(box);
    for(U32 i = 0; i < 6; i += 1)
    {
        F32 a = frustum.planes[i][0];
        F32 b = frustum.planes[i][1];
        F32 c = frustum.planes[i][2];
        F32 d = frustum.planes[i][3];
        F32 distance = a * center.x + b * center.y + c * center.z + d;
        F32 extent = Abs(a) * half.x + Abs(b) * half.y + Abs(c) * half.z;
        B8 outside = distance < -extent;
        if(outside)
        {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Camera helper
// ---------------------------------------------------------------------------

typedef struct Camera3DF32
{
    Vec3F32 position;
    Vec3F32 target;
    Vec3F32 up;
    F32 fov_y_radians;
    F32 aspect;
    F32 near_plane;
    F32 far_plane;
    Mat4F32 view;
    Mat4F32 projection;
    Mat4F32 view_proj;
} Camera3DF32;

// Recomputes view, projection and view_proj from the camera parameters.
// Zero-initialization is valid: invalid fov/aspect/near/far fall back to
// 60 deg, aspect 1, near 0.1 and far near+100, and a zero look direction or
// degenerate up vector falls back to look down -Z with +Y up. The fields are
// left untouched; only the matrices reflect the sanitized values.
function void
Camera3DF32_Update(Camera3DF32 *cam)
{
    if(!cam)
    {
        return;
    }

    F32 fov = cam->fov_y_radians;
    B8 invalid_fov = fov <= 0.0f || fov >= 3.14159265f;
    if(invalid_fov)
    {
        fov = DegToRad(60.0f);
    }
    F32 aspect = cam->aspect;
    B8 invalid_aspect = aspect <= 0.0f;
    if(invalid_aspect)
    {
        aspect = 1.0f;
    }
    F32 near_plane = cam->near_plane;
    B8 invalid_near = near_plane <= 0.0f;
    if(invalid_near)
    {
        near_plane = 0.1f;
    }
    F32 far_plane = cam->far_plane;
    B8 invalid_far = far_plane <= near_plane;
    if(invalid_far)
    {
        far_plane = near_plane + 100.0f;
    }

    Vec3F32 eye = cam->position;
    Vec3F32 target = cam->target;
    Vec3F32 up = cam->up;
    Vec3F32 forward = Vec3F32_Sub(target, eye);
    B8 degenerate_forward = Vec3F32_Length(forward) <= 0.000001f;
    if(degenerate_forward)
    {
        forward = V3(0.0f, 0.0f, -1.0f);
        target = Vec3F32_Add(eye, forward);
    }
    Vec3F32 side = Vec3F32_Cross(forward, up);
    B8 degenerate_up = Vec3F32_Length(side) <= 0.000001f;
    if(degenerate_up)
    {
        up = V3(0.0f, 1.0f, 0.0f);
        side = Vec3F32_Cross(forward, up);
        B8 still_degenerate = Vec3F32_Length(side) <= 0.000001f;
        if(still_degenerate)
        {
            up = V3(1.0f, 0.0f, 0.0f);
        }
    }

    cam->view = Mat4F32_LookAt(eye, target, up);
    cam->projection = Mat4F32_PerspectiveD3D(fov, aspect, near_plane, far_plane);
    cam->view_proj = Mat4F32_Multiply(cam->projection, cam->view);
}

function Camera3DF32
Camera3DF32_MakePerspective(Vec3F32 position, Vec3F32 target, Vec3F32 up, F32 fov_y_radians, F32 aspect, F32 near_plane, F32 far_plane)
{
    Camera3DF32 cam = {};
    cam.position = position;
    cam.target = target;
    cam.up = up;
    cam.fov_y_radians = fov_y_radians;
    cam.aspect = aspect;
    cam.near_plane = near_plane;
    cam.far_plane = far_plane;
    Camera3DF32_Update(&cam);
    return cam;
}

// ---------------------------------------------------------------------------
// Rays and intersections
// ---------------------------------------------------------------------------

// Zero-initialization is a degenerate ray at the origin with zero direction:
// valid, and every intersection query returns false.
typedef struct Ray3F32
{
    Vec3F32 origin;
    Vec3F32 direction;
} Ray3F32;

static_assert(sizeof(Ray3F32) == 24, "Ray3F32 must be 24 bytes.");

function Vec3F32
Ray3F32_At(Ray3F32 ray, F32 t)
{
    return Vec3F32_Add(ray.origin, Vec3F32_Scale(ray.direction, t));
}

// Unprojects (ndc_x, ndc_y) through inv_view_proj from NDC depth 0 to 1 and
// returns a ray whose origin is eye and whose direction is normalized. The
// origin/direction layout matches a perspective camera; for orthographic
// cameras the direction is still the view direction.
function Ray3F32
Ray3F32_FromNdc(Mat4F32 inv_view_proj, Vec3F32 eye, F32 ndc_x, F32 ndc_y)
{
    Vec3F32 near_point = Mat4F32_TransformPoint(inv_view_proj, V3(ndc_x, ndc_y, 0.0f));
    Vec3F32 far_point = Mat4F32_TransformPoint(inv_view_proj, V3(ndc_x, ndc_y, 1.0f));
    Ray3F32 r;
    r.origin = eye;
    r.direction = Vec3F32_Normalize(Vec3F32_Sub(far_point, near_point));
    return r;
}

// Same as Ray3F32_FromNdc; named for screen/NDC picking call sites.
function Ray3F32
Ray3F32_FromScreen(Mat4F32 inv_view_proj, Vec3F32 eye, F32 ndc_x, F32 ndc_y)
{
    return Ray3F32_FromNdc(inv_view_proj, eye, ndc_x, ndc_y);
}

// Forward ray hit only. If the origin is inside the sphere, out_t is the exit
// distance. out_t may be null.
function B8
Ray3F32_IntersectSphere(Ray3F32 ray, SphereF32 sphere, F32 *out_t)
{
    Vec3F32 oc = Vec3F32_Sub(ray.origin, sphere.center);
    F32 a = Vec3F32_Dot(ray.direction, ray.direction);
    F32 b = 2.0f * Vec3F32_Dot(oc, ray.direction);
    F32 c = Vec3F32_Dot(oc, oc) - sphere.radius * sphere.radius;
    F32 discriminant = b * b - 4.0f * a * c;
    B8 parallel_or_negative = a <= 0.0000001f;
    B8 no_hit = discriminant < 0.0f;
    if(parallel_or_negative || no_hit)
    {
        return false;
    }

    F32 sqrt_disc = sqrtf(discriminant);
    F32 inv_2a = 1.0f / (2.0f * a);
    F32 t0 = (-b - sqrt_disc) * inv_2a;
    F32 t1 = (-b + sqrt_disc) * inv_2a;
    F32 t = t0;
    B8 nearest_behind = t < 0.0f;
    if(nearest_behind)
    {
        t = t1;
    }
    B8 all_behind = t < 0.0f;
    if(all_behind)
    {
        return false;
    }
    if(out_t)
    {
        *out_t = t;
    }
    return true;
}

// Slab test. Empty boxes miss. If the origin is inside the box, out_t is the
// exit distance. out_t may be null.
function B8
Ray3F32_IntersectBox(Ray3F32 ray, Box3F32 box, F32 *out_t)
{
    B8 box_has_extent = box.min.x <= box.max.x &&
                        box.min.y <= box.max.y &&
                        box.min.z <= box.max.z;
    F32 dir_len_sq = Vec3F32_Dot(ray.direction, ray.direction);
    B8 zero_direction = dir_len_sq <= 0.0000000001f;
    if(!box_has_extent || zero_direction)
    {
        return false;
    }

    F32 t_min = -1.0e30f;
    F32 t_max = 1.0e30f;
    for(U32 axis = 0; axis < 3; axis += 1)
    {
        F32 o = ray.origin.v[axis];
        F32 d = ray.direction.v[axis];
        F32 lo = box.min.v[axis];
        F32 hi = box.max.v[axis];
        B8 parallel = Abs(d) <= 0.00000001f;
        if(parallel)
        {
            B8 outside_slab = o < lo || o > hi;
            if(outside_slab)
            {
                return false;
            }
            continue;
        }
        F32 inv_d = 1.0f / d;
        F32 t1 = (lo - o) * inv_d;
        F32 t2 = (hi - o) * inv_d;
        B8 swapped = t1 > t2;
        if(swapped)
        {
            F32 tmp = t1;
            t1 = t2;
            t2 = tmp;
        }
        if(t1 > t_min) t_min = t1;
        if(t2 < t_max) t_max = t2;
        B8 empty_interval = t_min > t_max;
        if(empty_interval)
        {
            return false;
        }
    }

    B8 box_behind = t_max < 0.0f;
    if(box_behind)
    {
        return false;
    }
    F32 t = t_min >= 0.0f ? t_min : t_max;
    if(out_t)
    {
        *out_t = t;
    }
    return true;
}

// Double-sided Moller-Trumbore (no backface culling). Returns t >= 0.
// out_t may be null.
function B8
Ray3F32_IntersectTriangle(Ray3F32 ray, Vec3F32 a, Vec3F32 b, Vec3F32 c, F32 *out_t)
{
    Vec3F32 edge1 = Vec3F32_Sub(b, a);
    Vec3F32 edge2 = Vec3F32_Sub(c, a);
    Vec3F32 h = Vec3F32_Cross(ray.direction, edge2);
    F32 det = Vec3F32_Dot(edge1, h);
    B8 parallel = Abs(det) < 0.0000001f;
    if(parallel)
    {
        return false;
    }

    F32 inv_det = 1.0f / det;
    Vec3F32 s = Vec3F32_Sub(ray.origin, a);
    F32 u = Vec3F32_Dot(s, h) * inv_det;
    B8 outside_u = u < -0.000001f || u > 1.0f + 0.000001f;
    if(outside_u)
    {
        return false;
    }

    Vec3F32 q = Vec3F32_Cross(s, edge1);
    F32 v = Vec3F32_Dot(ray.direction, q) * inv_det;
    B8 outside_v = v < -0.000001f || u + v > 1.0f + 0.000001f;
    if(outside_v)
    {
        return false;
    }

    F32 t = Vec3F32_Dot(edge2, q) * inv_det;
    B8 behind = t < 0.0f;
    if(behind)
    {
        return false;
    }
    if(out_t)
    {
        *out_t = t;
    }
    return true;
}
