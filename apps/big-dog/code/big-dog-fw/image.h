#pragma once

// Image helpers: inspect/decode from memory, crop RGBA and encode PNG to an
// arena buffer. The translation unit must include the stb headers (main.cpp
// does; tests define the implementations before including this header).

#include "base.h"

typedef struct ImagePixels
{
    U8 *pixels; // RGBA8, width * height * 4 bytes
    U32 width;
    U32 height;
} ImagePixels;

function B8
Image_InfoFromMemory(const void *bytes, USize size, U32 *width, U32 *height, ErrorStatus *err)
{
    if(width) *width = 0;
    if(height) *height = 0;
    if(!bytes || size == 0 || size > 0x7FFFFFFF)
    {
        ErrorStatus_Set(err, ErrorCode_Image_Decode, "Image data is empty or too large");
        return false;
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    if(!stbi_info_from_memory((const stbi_uc *)bytes, (int)size, &w, &h, &channels) || w <= 0 || h <= 0)
    {
        ErrorStatus_Set(err, ErrorCode_Image_Decode, "Could not inspect image header");
        return false;
    }
    if(width) *width = (U32)w;
    if(height) *height = (U32)h;
    return true;
}

function B8
Image_DecodeMemory(Arena *arena, const void *bytes, USize size, ImagePixels *out, ErrorStatus *err)
{
    if(out) *out = {};
    if(!arena || !out || !bytes || size == 0 || size > 0x7FFFFFFF)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Image_DecodeMemory: invalid argument");
        return false;
    }

    int w = 0;
    int h = 0;
    int channels = 0;
    stbi_uc *pixels = stbi_load_from_memory((const stbi_uc *)bytes, (int)size, &w, &h, &channels, 4);
    if(!pixels || w <= 0 || h <= 0)
    {
        ErrorStatus_Set(err, ErrorCode_Image_Decode, "Could not decode image from memory");
        if(pixels) stbi_image_free(pixels);
        return false;
    }

    USize pixel_bytes = (USize)w * (USize)h * 4;
    U8 *copy = (U8 *)Arena_Push(arena, pixel_bytes, 8);
    Platform_MemCopy(copy, pixels, pixel_bytes);
    stbi_image_free(pixels);

    out->pixels = copy;
    out->width = (U32)w;
    out->height = (U32)h;
    return true;
}

function B8
Image_CropRGBA(Arena *arena, const U8 *rgba, U32 src_w, U32 src_h, RectPx crop, ImagePixels *out, ErrorStatus *err)
{
    if(out) *out = {};
    if(!arena || !out || !rgba || src_w == 0 || src_h == 0 || src_w > (U32)S32_Max || src_h > (U32)S32_Max)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Image_CropRGBA: invalid argument");
        return false;
    }

    RectPx clamped = RectPx_Clamp(crop, (S32)src_w, (S32)src_h);
    if(RectPx_IsEmpty(clamped))
    {
        ErrorStatus_Set(err, ErrorCode_Image_Invalid, "Image crop is empty after clamping");
        return false;
    }

    USize row_bytes = (USize)clamped.w * 4;
    U8 *dst = (U8 *)Arena_Push(arena, row_bytes * (USize)clamped.h, 8);
    for(S32 row = 0; row < clamped.h; row += 1)
    {
        const U8 *src = rgba + (((USize)(clamped.y + row) * (USize)src_w) + (USize)clamped.x) * 4;
        Platform_MemCopy(dst + (USize)row * row_bytes, (void *)src, row_bytes);
    }

    out->pixels = dst;
    out->width = (U32)clamped.w;
    out->height = (U32)clamped.h;
    return true;
}

typedef struct ImagePngWriteCtx
{
    Arena *arena;
    String8Buffer buf;
    B8 failed;
} ImagePngWriteCtx;

function void
Image_PngWriteCallback(void *context, void *data, int size)
{
    ImagePngWriteCtx *ctx = (ImagePngWriteCtx *)context;
    if(!ctx || ctx->failed || size <= 0) return;
    if(!String8Buffer_PushBytes(ctx->arena, &ctx->buf, data, (USize)size))
    {
        ctx->failed = true;
    }
}

function B8
Image_EncodePNG(Arena *arena, const void *rgba, U32 width, U32 height, String8 *out_bytes, ErrorStatus *err)
{
    if(out_bytes) *out_bytes = {};
    if(!arena || !out_bytes || !rgba || width == 0 || height == 0 || width > (U32)S32_Max || height > (U32)S32_Max)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Image_EncodePNG: invalid argument");
        return false;
    }

    ImagePngWriteCtx ctx = {};
    ctx.arena = arena;
    ctx.buf = String8Buffer_Alloc(arena, 256);
    int stride = (int)(width * 4);
    int ok = stbi_write_png_to_func(Image_PngWriteCallback, &ctx, (int)width, (int)height, 4, rgba, stride);
    if(!ok || ctx.failed || ctx.buf.len == 0)
    {
        ErrorStatus_Set(err, ErrorCode_Image_Encode, "Could not encode PNG");
        return false;
    }

    *out_bytes = String8Buffer_View(&ctx.buf);
    return true;
}
