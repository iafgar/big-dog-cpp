#pragma once

// Math types and 2D helpers: vectors, rectangles, px rects, min/max/clamp.
// Included by base.h after the basic types; depends on those primitives.

#include <math.h>

typedef enum Axis2
{
    Axis2_X,
    Axis2_Y,
    Axis2_COUNT
} Axis2;

typedef union Vec2F32
{
    struct { F32 x, y; };
    F32 v[Axis2_COUNT];
} Vec2F32;

typedef union Vec2S32
{
    struct { S32 x, y; };
    S32 v[Axis2_COUNT];
} Vec2S32;

typedef struct Vec4F32
{
    F32 r, g, b, a;
} Vec4F32;

// p0 is always the minimum corner, p1 the maximum corner.
typedef struct Rng2F32
{
    Vec2F32 p0, p1;
} Rng2F32;

function F32
Min(F32 a, F32 b)
{
    return a < b ? a : b;
}

function F32
Max(F32 a, F32 b)
{
    return a > b ? a : b;
}

function S32
MinS32(S32 a, S32 b)
{
    return a < b ? a : b;
}

function S32
MaxS32(S32 a, S32 b)
{
    return a > b ? a : b;
}

function F32
Clamp(F32 lo, F32 v, F32 hi)
{
    if(v < lo) v = lo;
    if(v > hi) v = hi;
    return v;
}

function F32
Abs(F32 v)
{
    return v < 0.0f ? -v : v;
}

function F32
Floor(F32 v)
{
    return floorf(v);
}

function Vec2F32
V2(F32 x, F32 y)
{
    Vec2F32 r;
    r.x = x;
    r.y = y;
    return r;
}

function Vec2S32
V2S32(S32 x, S32 y)
{
    Vec2S32 r;
    r.x = x;
    r.y = y;
    return r;
}

function Vec2F32
Vec2F32_Add(Vec2F32 a, Vec2F32 b)
{
    return V2(a.x + b.x, a.y + b.y);
}

function Vec2F32
Vec2F32_Sub(Vec2F32 a, Vec2F32 b)
{
    return V2(a.x - b.x, a.y - b.y);
}

function Vec2F32
Vec2F32_Scale(Vec2F32 a, F32 s)
{
    return V2(a.x * s, a.y * s);
}

function Vec4F32
V4(F32 r, F32 g, F32 b, F32 a)
{
    Vec4F32 c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

function Vec4F32
Vec4F32_Lerp(Vec4F32 a, Vec4F32 b, F32 t)
{
    t = Clamp(0.0f, t, 1.0f);
    return V4(a.r + (b.r - a.r) * t,
              a.g + (b.g - a.g) * t,
              a.b + (b.b - a.b) * t,
              a.a + (b.a - a.a) * t);
}

function Vec4F32
Vec4F32_Scale(Vec4F32 a, F32 s)
{
    return V4(a.r * s, a.g * s, a.b * s, a.a);
}

function Rng2F32
Rng2F32_Make(Vec2F32 p0, Vec2F32 p1)
{
    Rng2F32 r;
    r.p0.x = Min(p0.x, p1.x);
    r.p0.y = Min(p0.y, p1.y);
    r.p1.x = Max(p0.x, p1.x);
    r.p1.y = Max(p0.y, p1.y);
    return r;
}

function Rng2F32
Rng2F32_FromXYWH(F32 x, F32 y, F32 w, F32 h)
{
    return Rng2F32_Make(V2(x, y), V2(x + w, y + h));
}

function F32
Rng2F32_Width(Rng2F32 r)
{
    return r.p1.x - r.p0.x;
}

function F32
Rng2F32_Height(Rng2F32 r)
{
    return r.p1.y - r.p0.y;
}

function Vec2F32
Rng2F32_Center(Rng2F32 r)
{
    return V2((r.p0.x + r.p1.x) * 0.5f, (r.p0.y + r.p1.y) * 0.5f);
}

function B8
Rng2F32_Contains(Rng2F32 r, Vec2F32 p)
{
    return (p.x >= r.p0.x && p.x < r.p1.x &&
            p.y >= r.p0.y && p.y < r.p1.y);
}

function B8
Rng2F32_IsEmpty(Rng2F32 r)
{
    return (r.p1.x <= r.p0.x || r.p1.y <= r.p0.y);
}

function Rng2F32
Rng2F32_Intersect(Rng2F32 a, Rng2F32 b)
{
    Rng2F32 r;
    r.p0.x = Max(a.p0.x, b.p0.x);
    r.p0.y = Max(a.p0.y, b.p0.y);
    r.p1.x = Min(a.p1.x, b.p1.x);
    r.p1.y = Min(a.p1.y, b.p1.y);
    return r;
}

// Integer pixel rectangles (image crops, bands, icons).
typedef struct RectPx
{
    S32 x, y, w, h;
} RectPx;

function RectPx
RectPx_Make(S32 x, S32 y, S32 w, S32 h)
{
    RectPx r = {x, y, w, h};
    return r;
}

function B8
RectPx_IsEmpty(RectPx r)
{
    return r.w <= 0 || r.h <= 0;
}

function RectPx
RectPx_Clamp(RectPx r, S32 bounds_w, S32 bounds_h)
{
    S64 bw = bounds_w > 0 ? (S64)bounds_w : 0;
    S64 bh = bounds_h > 0 ? (S64)bounds_h : 0;
    S64 x0 = (S64)r.x;
    S64 y0 = (S64)r.y;
    S64 x1 = (S64)r.x + (S64)r.w;
    S64 y1 = (S64)r.y + (S64)r.h;
    if(x1 < x0)
    {
        S64 t = x0;
        x0 = x1;
        x1 = t;
    }
    if(y1 < y0)
    {
        S64 t = y0;
        y0 = y1;
        y1 = t;
    }
    if(x0 < 0) x0 = 0;
    if(x0 > bw) x0 = bw;
    if(y0 < 0) y0 = 0;
    if(y0 > bh) y0 = bh;
    if(x1 < 0) x1 = 0;
    if(x1 > bw) x1 = bw;
    if(y1 < 0) y1 = 0;
    if(y1 > bh) y1 = bh;
    if(x1 < x0) x1 = x0;
    if(y1 < y0) y1 = y0;
    RectPx out = {};
    out.x = (S32)x0;
    out.y = (S32)y0;
    out.w = (S32)(x1 - x0);
    out.h = (S32)(y1 - y0);
    return out;
}

function RectPx
RectPx_RoundAndClamp(F64 x, F64 y, F64 w, F64 h, S32 bounds_w, S32 bounds_h)
{
    F64 rx = (x != x) ? 0.0 : x;
    F64 ry = (y != y) ? 0.0 : y;
    F64 rw = (w != w) ? 0.0 : w;
    F64 rh = (h != h) ? 0.0 : h;
    if(rx >= 9.0e18) rx = 9.0e18;
    if(rx <= -9.0e18) rx = -9.0e18;
    if(ry >= 9.0e18) ry = 9.0e18;
    if(ry <= -9.0e18) ry = -9.0e18;
    if(rw >= 9.0e18) rw = 9.0e18;
    if(rw <= -9.0e18) rw = -9.0e18;
    if(rh >= 9.0e18) rh = 9.0e18;
    if(rh <= -9.0e18) rh = -9.0e18;
    S64 x0 = (S64)(rx >= 0.0 ? rx + 0.5 : rx - 0.5);
    S64 y0 = (S64)(ry >= 0.0 ? ry + 0.5 : ry - 0.5);
    S64 sw = (S64)(rw >= 0.0 ? rw + 0.5 : rw - 0.5);
    S64 sh = (S64)(rh >= 0.0 ? rh + 0.5 : rh - 0.5);
    if(sw < 0)
    {
        x0 += sw;
        sw = -sw;
    }
    if(sh < 0)
    {
        y0 += sh;
        sh = -sh;
    }
    RectPx r = {0, 0, 0, 0};
    // Reuse the same clamp rules; coordinates are already rounded.
    S64 bw = bounds_w > 0 ? (S64)bounds_w : 0;
    S64 bh = bounds_h > 0 ? (S64)bounds_h : 0;
    S64 x1 = x0 + sw;
    S64 y1 = y0 + sh;
    if(x0 < 0) x0 = 0;
    if(x0 > bw) x0 = bw;
    if(y0 < 0) y0 = 0;
    if(y0 > bh) y0 = bh;
    if(x1 < 0) x1 = 0;
    if(x1 > bw) x1 = bw;
    if(y1 < 0) y1 = 0;
    if(y1 > bh) y1 = bh;
    if(x1 < x0) x1 = x0;
    if(y1 < y0) y1 = y0;
    r.x = (S32)x0;
    r.y = (S32)y0;
    r.w = (S32)(x1 - x0);
    r.h = (S32)(y1 - y0);
    return r;
}


