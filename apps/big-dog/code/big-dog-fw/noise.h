#pragma once
#include "base.h"

// Deterministic tileable 2D Perlin gradient noise.
// x/y are lattice-space coordinates. `period` is the integer period in lattice
// cells for wrapping (must be >=1), `seed` selects the gradient table.
// Returns a value roughly in [-1, 1].
function F32 Perlin_Noise2D(F32 x, F32 y, U32 period, U32 seed);

// Writes an RGBA8 image (width*height*4 bytes, row-major top-left). Channels
// r/g/b hold three independent tileable fbm Perlin octaves/offsets mapped
// from [-1,1] to [0,255] with smooth contrast, alpha=255. The image tiles
// seamlessly across edges for sampling with wrap/repeat.
function void Perlin_MakeTextureRGBA8(U8 *pixels, U32 width, U32 height, U32 base_period, U32 seed);

//
// Perlin helpers
//

function U32
Perlin_Hash2D(U32 x, U32 y, U32 seed)
{
    U64 h = (U64)seed * 0x9E3779B97F4A7C15ull;
    h ^= (U64)x * 0xBF58476D1CE4E5B9ull;
    h ^= (U64)y * 0x94D049BB133111EBull;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBull;
    h ^= h >> 31;
    return (U32)(h >> 32);
}

function U32
Perlin_WrapLattice(S64 coord, U32 period)
{
    S64 p = (S64)period;
    S64 m = coord % p;
    if(m < 0)
    {
        m += p;
    }
    return (U32)m;
}

function F32
Perlin_Fade(F32 t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

function F32
Perlin_Lerp(F32 a, F32 b, F32 t)
{
    return a + (b - a) * t;
}

function F32
Perlin_GradientDot(U32 hash, F32 x, F32 y)
{
    switch(hash & 7u)
    {
        case 0: return x;
        case 1: return -x;
        case 2: return y;
        case 3: return -y;
        case 4: return 0.70710678f * (x + y);
        case 5: return 0.70710678f * (x - y);
        case 6: return 0.70710678f * (-x + y);
        default: return -0.70710678f * (x + y);
    }
}

function F32
Perlin_Noise2D(F32 x, F32 y, U32 period, U32 seed)
{
    U32 p = period;
    if(p == 0)
    {
        p = 1;
    }

    F32 fx = floorf(x);
    F32 fy = floorf(y);
    F32 tx = x - fx;
    F32 ty = y - fy;

    S64 ix = (S64)fx;
    S64 iy = (S64)fy;

    U32 x0 = Perlin_WrapLattice(ix, p);
    U32 y0 = Perlin_WrapLattice(iy, p);
    U32 x1 = Perlin_WrapLattice(ix + 1, p);
    U32 y1 = Perlin_WrapLattice(iy + 1, p);

    F32 dx0 = tx;
    F32 dx1 = tx - 1.0f;
    F32 dy0 = ty;
    F32 dy1 = ty - 1.0f;

    F32 g00 = Perlin_GradientDot(Perlin_Hash2D(x0, y0, seed), dx0, dy0);
    F32 g10 = Perlin_GradientDot(Perlin_Hash2D(x1, y0, seed), dx1, dy0);
    F32 g01 = Perlin_GradientDot(Perlin_Hash2D(x0, y1, seed), dx0, dy1);
    F32 g11 = Perlin_GradientDot(Perlin_Hash2D(x1, y1, seed), dx1, dy1);

    F32 u = Perlin_Fade(tx);
    F32 v = Perlin_Fade(ty);

    F32 nx0 = Perlin_Lerp(g00, g10, u);
    F32 nx1 = Perlin_Lerp(g01, g11, u);
    F32 value = Perlin_Lerp(nx0, nx1, v);

    // unit gradients + 8 directions give a raw range near [-0.707, 0.707].
    F32 result = Clamp(-1.0f, value * 1.41421356f, 1.0f);
    return result;
}

function F32
Perlin_Fbm2D(F32 x, F32 y, U32 base_period, U32 seed)
{
    F32 sum = 0.0f;
    F32 amp = 1.0f;
    U32 freq = 1;
    U32 period = base_period;

    for(U32 octave = 0; octave < 3; octave += 1)
    {
        U32 octave_seed = seed + octave * 0x9E3779B9u;
        F32 n = Perlin_Noise2D(x * (F32)freq, y * (F32)freq, period, octave_seed);
        sum += n * amp;
        amp *= 0.5f;
        freq *= 2;
        period *= 2;
    }

    return sum / 1.75f;
}

function U8
Perlin_ToByte(F32 value)
{
    F32 t = Clamp(-1.0f, value, 1.0f) * 0.5f + 0.5f;
    t = t * t * (3.0f - 2.0f * t);
    F32 scaled = Clamp(0.0f, t, 1.0f) * 255.0f + 0.5f;
    return (U8)scaled;
}

function void
Perlin_MakeTextureRGBA8(U8 *pixels, U32 width, U32 height, U32 base_period, U32 seed)
{
    B8 invalid_args = pixels == null || width == 0 || height == 0;
    if(invalid_args)
    {
        return;
    }

    U32 period = base_period;
    if(period == 0)
    {
        period = 1;
    }

    F32 period_f = (F32)period;
    F32 step_x = period_f / (F32)width;
    F32 step_y = period_f / (F32)height;

    for(U32 py = 0; py < height; py += 1)
    {
        F32 y = (F32)py * step_y;
        for(U32 px = 0; px < width; px += 1)
        {
            F32 x = (F32)px * step_x;
            U8 *out = pixels + ((USize)py * (USize)width + (USize)px) * 4;

            for(U32 channel = 0; channel < 3; channel += 1)
            {
                F32 channel_f = (F32)channel;
                F32 cx = x + channel_f * 13.75f + 0.37f;
                F32 cy = y + channel_f * 7.25f + 0.61f;
                U32 channel_seed = seed + channel * 0x85EBCA6Bu;
                F32 n = Perlin_Fbm2D(cx, cy, period, channel_seed);
                out[channel] = Perlin_ToByte(n);
            }
            out[3] = 255;
        }
    }
}
