#pragma once

// CPU texture description and sampling helpers. No backend/GPU dependency:
// render2d.h includes this for the R_TextureOptions boundary and the D3D11
// backend uses the same helpers for format mapping and CPU mip generation.

#include "base.h"

typedef enum R_TextureWrap
{
    R_TextureWrap_Clamp = 0,
    R_TextureWrap_Repeat = 1,
    R_TextureWrap_Mirror = 2,
} R_TextureWrap;

typedef enum R_TextureFilter
{
    R_TextureFilter_Linear = 0,
    R_TextureFilter_Nearest = 1,
} R_TextureFilter;

typedef enum R_TextureMipFilter
{
    R_TextureMipFilter_Linear = 0,
    R_TextureMipFilter_Nearest = 1,
} R_TextureMipFilter;

typedef enum R_TextureColorSpace
{
    // Bytes are sRGB: the backend creates a _SRGB SRV and the hardware
    // decodes, filters and mips in linear space.
    R_TextureColorSpace_Srgb = 0,
    // Bytes are already linear: the backend creates a plain UNORM SRV.
    R_TextureColorSpace_Linear = 1,
} R_TextureColorSpace;

// Zero-initialized defaults: linear filters, clamp wrap, sRGB color space,
// no generated mipmaps and no anisotropy.
typedef struct R_TextureOptions
{
    R_TextureFilter min_filter;
    R_TextureFilter mag_filter;
    R_TextureMipFilter mip_filter;
    R_TextureWrap wrap_u;
    R_TextureWrap wrap_v;
    R_TextureColorSpace color_space;
    B8 generate_mipmaps;
    B8 anisotropic;
    U8 max_anisotropy;
} R_TextureOptions;

function R_TextureOptions
R_TextureOptionsFromLegacy(B8 nearest, B8 repeat)
{
    R_TextureOptions options = {};
    options.min_filter = nearest ? R_TextureFilter_Nearest : R_TextureFilter_Linear;
    options.mag_filter = nearest ? R_TextureFilter_Nearest : R_TextureFilter_Linear;
    options.mip_filter = R_TextureMipFilter_Linear;
    options.wrap_u = repeat ? R_TextureWrap_Repeat : R_TextureWrap_Clamp;
    options.wrap_v = repeat ? R_TextureWrap_Repeat : R_TextureWrap_Clamp;
    options.color_space = R_TextureColorSpace_Srgb;
    options.generate_mipmaps = false;
    options.anisotropic = false;
    options.max_anisotropy = 0;
    return options;
}

// Number of mip levels for a texture: 1 + floor(log2(max(w, h))), capped at
// 15 levels (16384x16384 is the largest supported size).
function U32
R_TextureMipCount(U32 width, U32 height)
{
    U32 max_dim = width > height ? width : height;
    if(max_dim == 0)
    {
        return 1;
    }

    U32 levels = 1;
    while(max_dim > 1 && levels < 15)
    {
        max_dim >>= 1;
        levels += 1;
    }
    return levels;
}

function F32
R_SrgbByteToLinear(U8 value)
{
    F64 c = (F64)value / 255.0;
    F64 linear = c / 12.92;
    if(c > 0.04045)
    {
        linear = pow((c + 0.055) / 1.055, 2.4);
    }
    return (F32)linear;
}

function U8
R_LinearToSrgbByte(F32 linear)
{
    F64 c = (F64)Clamp(0.0f, linear, 1.0f);
    F64 srgb = c * 12.92;
    if(c > 0.0031308)
    {
        srgb = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    }

    F64 scaled = srgb * 255.0 + 0.5;
    if(scaled < 0.0)
    {
        scaled = 0.0;
    }
    if(scaled > 255.0)
    {
        scaled = 255.0;
    }
    return (U8)scaled;
}

// 2x2 box downsample of an RGBA8 image. Source coordinates are clamped to the
// edge so odd dimensions replicate their last row/column. When `srgb` is true
// RGB is decoded to linear before averaging and re-encoded after; alpha is
// always averaged linearly.
function void
R_TextureDownsampleRGBA8(U8 *dst, U32 dst_w, U32 dst_h, const U8 *src,
                         U32 src_w, U32 src_h, B8 srgb)
{
    B8 valid_args = dst != NULL && src != NULL && dst_w > 0 && dst_h > 0 &&
                    src_w > 0 && src_h > 0;
    if(!valid_args)
    {
        return;
    }

    for(U32 y = 0; y < dst_h; y += 1)
    {
        USize sy0 = (USize)y * 2;
        USize sy1 = sy0 + 1;
        if(sy0 >= src_h) sy0 = src_h - 1;
        if(sy1 >= src_h) sy1 = src_h - 1;

        for(U32 x = 0; x < dst_w; x += 1)
        {
            USize sx0 = (USize)x * 2;
            USize sx1 = sx0 + 1;
            if(sx0 >= src_w) sx0 = src_w - 1;
            if(sx1 >= src_w) sx1 = src_w - 1;

            const U8 *p00 = src + (sy0 * src_w + sx0) * 4;
            const U8 *p10 = src + (sy0 * src_w + sx1) * 4;
            const U8 *p01 = src + (sy1 * src_w + sx0) * 4;
            const U8 *p11 = src + (sy1 * src_w + sx1) * 4;

            F32 r = 0.0f;
            F32 g = 0.0f;
            F32 b = 0.0f;
            if(srgb)
            {
                r = (R_SrgbByteToLinear(p00[0]) + R_SrgbByteToLinear(p10[0]) +
                     R_SrgbByteToLinear(p01[0]) + R_SrgbByteToLinear(p11[0])) * 0.25f;
                g = (R_SrgbByteToLinear(p00[1]) + R_SrgbByteToLinear(p10[1]) +
                     R_SrgbByteToLinear(p01[1]) + R_SrgbByteToLinear(p11[1])) * 0.25f;
                b = (R_SrgbByteToLinear(p00[2]) + R_SrgbByteToLinear(p10[2]) +
                     R_SrgbByteToLinear(p01[2]) + R_SrgbByteToLinear(p11[2])) * 0.25f;
            }
            else
            {
                r = (F32)(p00[0] + p10[0] + p01[0] + p11[0]) * 0.25f;
                g = (F32)(p00[1] + p10[1] + p01[1] + p11[1]) * 0.25f;
                b = (F32)(p00[2] + p10[2] + p01[2] + p11[2]) * 0.25f;
            }

            F32 a = (F32)(p00[3] + p10[3] + p01[3] + p11[3]) * 0.25f;

            U8 *out_pixel = dst + ((USize)y * dst_w + x) * 4;
            if(srgb)
            {
                out_pixel[0] = R_LinearToSrgbByte(r);
                out_pixel[1] = R_LinearToSrgbByte(g);
                out_pixel[2] = R_LinearToSrgbByte(b);
            }
            else
            {
                out_pixel[0] = (U8)(r + 0.5f);
                out_pixel[1] = (U8)(g + 0.5f);
                out_pixel[2] = (U8)(b + 0.5f);
            }
            out_pixel[3] = (U8)(a + 0.5f);
        }
    }
}
