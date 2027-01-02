// CPU texture helper tests: option defaults/legacy mapping, mip count, sRGB
// transfer and RGBA8 downsample filtering. No D3D device required.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/texture.h"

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
ByteNear(U8 value, S32 expected, S32 tolerance)
{
    S32 diff = (S32)value - expected;
    if(diff < 0) diff = -diff;
    return diff <= tolerance;
}

function void
TestOptions(void)
{
    R_TextureOptions zero = {};
    Check(zero.min_filter == R_TextureFilter_Linear);
    Check(zero.mag_filter == R_TextureFilter_Linear);
    Check(zero.mip_filter == R_TextureMipFilter_Linear);
    Check(zero.wrap_u == R_TextureWrap_Clamp);
    Check(zero.wrap_v == R_TextureWrap_Clamp);
    Check(zero.color_space == R_TextureColorSpace_Srgb);
    Check(!zero.generate_mipmaps);
    Check(!zero.anisotropic);
    Check(zero.max_anisotropy == 0);

    R_TextureOptions nearest_clamp = R_TextureOptionsFromLegacy(true, false);
    Check(nearest_clamp.min_filter == R_TextureFilter_Nearest);
    Check(nearest_clamp.mag_filter == R_TextureFilter_Nearest);
    Check(nearest_clamp.mip_filter == R_TextureMipFilter_Linear);
    Check(nearest_clamp.wrap_u == R_TextureWrap_Clamp);
    Check(nearest_clamp.wrap_v == R_TextureWrap_Clamp);
    Check(nearest_clamp.color_space == R_TextureColorSpace_Srgb);
    Check(!nearest_clamp.generate_mipmaps);
    Check(!nearest_clamp.anisotropic);
    Check(nearest_clamp.max_anisotropy == 0);

    R_TextureOptions linear_repeat = R_TextureOptionsFromLegacy(false, true);
    Check(linear_repeat.min_filter == R_TextureFilter_Linear);
    Check(linear_repeat.mag_filter == R_TextureFilter_Linear);
    Check(linear_repeat.mip_filter == R_TextureMipFilter_Linear);
    Check(linear_repeat.wrap_u == R_TextureWrap_Repeat);
    Check(linear_repeat.wrap_v == R_TextureWrap_Repeat);
    Check(linear_repeat.color_space == R_TextureColorSpace_Srgb);
    Check(!linear_repeat.generate_mipmaps);
    Check(!linear_repeat.anisotropic);

    R_TextureOptions nearest_repeat = R_TextureOptionsFromLegacy(true, true);
    Check(nearest_repeat.min_filter == R_TextureFilter_Nearest);
    Check(nearest_repeat.mag_filter == R_TextureFilter_Nearest);
    Check(nearest_repeat.wrap_u == R_TextureWrap_Repeat);
    Check(nearest_repeat.wrap_v == R_TextureWrap_Repeat);
}

function void
TestMipCount(void)
{
    struct MipCase
    {
        U32 width;
        U32 height;
        U32 expected;
    };
    MipCase cases[] = {
        {1, 1, 1},
        {2, 2, 2},
        {4, 4, 3},
        {5, 3, 3},
        {16, 1, 5},
        {16384, 16384, 15},
        {16384, 1, 15},
        {256, 64, 9},
        {3, 3, 2},
        {16384, 4096, 15},
        {0, 0, 1},
    };

    for(U32 i = 0; i < ArrayCount(cases); i += 1)
    {
        U32 count = R_TextureMipCount(cases[i].width, cases[i].height);
        Check(count == cases[i].expected);
    }
}

function void
TestSrgb(void)
{
    Check(R_SrgbByteToLinear(0) == 0.0f);
    Check(Near(R_SrgbByteToLinear(255), 1.0f, 0.0001f));
    Check(Near(R_SrgbByteToLinear(128), 0.2158605f, 0.001f));
    Check(Near(R_SrgbByteToLinear(10), 0.0030353f, 0.0001f));

    Check(R_LinearToSrgbByte(0.0f) == 0);
    Check(R_LinearToSrgbByte(1.0f) == 255);
    Check(R_LinearToSrgbByte(0.5f) == 188);
    Check(R_LinearToSrgbByte(-1.0f) == 0);
    Check(R_LinearToSrgbByte(2.0f) == 255);

    B8 roundtrip_ok = true;
    for(U32 i = 0; i <= 255; i += 1)
    {
        U8 value = (U8)i;
        U8 back = R_LinearToSrgbByte(R_SrgbByteToLinear(value));
        if(back != value)
        {
            roundtrip_ok = false;
        }
    }
    Check(roundtrip_ok);
}

function void
TestDownsampleBlackWhite(void)
{
    U8 src[2 * 2 * 4] = {
        255, 255, 255, 0,
        0, 0, 0, 64,
        0, 0, 0, 128,
        255, 255, 255, 255,
    };

    U8 dst_srgb[4] = {};
    R_TextureDownsampleRGBA8(dst_srgb, 1, 1, src, 2, 2, true);
    Check(ByteNear(dst_srgb[0], 188, 2));
    Check(ByteNear(dst_srgb[1], 188, 2));
    Check(ByteNear(dst_srgb[2], 188, 2));
    Check(ByteNear(dst_srgb[3], 112, 1));

    U8 dst_linear[4] = {};
    R_TextureDownsampleRGBA8(dst_linear, 1, 1, src, 2, 2, false);
    Check(ByteNear(dst_linear[0], 128, 1));
    Check(ByteNear(dst_linear[1], 128, 1));
    Check(ByteNear(dst_linear[2], 128, 1));
    Check(ByteNear(dst_linear[3], 112, 1));
}

function void
TestDownsample4x4To2x2(void)
{
    U8 src[4 * 4 * 4] = {};
    for(U32 y = 0; y < 4; y += 1)
    {
        for(U32 x = 0; x < 4; x += 1)
        {
            U32 block = (y / 2) * 2 + (x / 2);
            U32 in_block = (y % 2) * 2 + (x % 2);
            U32 idx = (y * 4 + x) * 4;
            src[idx + 0] = (U8)(block * 40 + in_block * 10);
            src[idx + 1] = 20;
            src[idx + 2] = 40;
            src[idx + 3] = 255;
        }
    }

    U8 dst_linear[2 * 2 * 4] = {};
    R_TextureDownsampleRGBA8(dst_linear, 2, 2, src, 4, 4, false);
    S32 expected[4] = {15, 55, 95, 135};
    for(U32 i = 0; i < 4; i += 1)
    {
        Check(ByteNear(dst_linear[i * 4 + 0], expected[i], 1));
        Check(dst_linear[i * 4 + 1] == 20);
        Check(dst_linear[i * 4 + 2] == 40);
        Check(dst_linear[i * 4 + 3] == 255);
    }

    // Same layout with black/white checker inside each 2x2 source block.
    U8 bw[4 * 4 * 4] = {};
    for(U32 y = 0; y < 4; y += 1)
    {
        for(U32 x = 0; x < 4; x += 1)
        {
            B8 white = ((x % 2) + (y % 2)) % 2 == 0;
            U8 value = white ? 255 : 0;
            U32 idx = (y * 4 + x) * 4;
            bw[idx + 0] = value;
            bw[idx + 1] = value;
            bw[idx + 2] = value;
            bw[idx + 3] = 255;
        }
    }

    U8 dst_srgb[2 * 2 * 4] = {};
    R_TextureDownsampleRGBA8(dst_srgb, 2, 2, bw, 4, 4, true);
    for(U32 i = 0; i < 4; i += 1)
    {
        Check(ByteNear(dst_srgb[i * 4 + 0], 188, 2));
        Check(ByteNear(dst_srgb[i * 4 + 1], 188, 2));
        Check(ByteNear(dst_srgb[i * 4 + 2], 188, 2));
        Check(dst_srgb[i * 4 + 3] == 255);
    }

    U8 dst_bw_linear[2 * 2 * 4] = {};
    R_TextureDownsampleRGBA8(dst_bw_linear, 2, 2, bw, 4, 4, false);
    for(U32 i = 0; i < 4; i += 1)
    {
        Check(ByteNear(dst_bw_linear[i * 4 + 0], 128, 1));
        Check(ByteNear(dst_bw_linear[i * 4 + 1], 128, 1));
        Check(ByteNear(dst_bw_linear[i * 4 + 2], 128, 1));
        Check(dst_bw_linear[i * 4 + 3] == 255);
    }
}

function void
TestDownsampleOddEdges(void)
{
    U8 values[9] = {10, 20, 30, 40, 50, 60, 70, 80, 90};
    U8 src[3 * 3 * 4] = {};
    for(U32 y = 0; y < 3; y += 1)
    {
        for(U32 x = 0; x < 3; x += 1)
        {
            U32 idx = (y * 3 + x) * 4;
            src[idx + 0] = values[y * 3 + x];
            src[idx + 1] = 7;
            src[idx + 2] = 9;
            src[idx + 3] = 255;
        }
    }

    U8 dst2[2 * 2 * 4] = {};
    R_TextureDownsampleRGBA8(dst2, 2, 2, src, 3, 3, false);
    S32 expected[4] = {30, 45, 75, 90};
    for(U32 i = 0; i < 4; i += 1)
    {
        Check(ByteNear(dst2[i * 4 + 0], expected[i], 1));
        Check(dst2[i * 4 + 1] == 7);
        Check(dst2[i * 4 + 2] == 9);
        Check(dst2[i * 4 + 3] == 255);
    }

    U8 dst1[4] = {};
    R_TextureDownsampleRGBA8(dst1, 1, 1, src, 3, 3, false);
    Check(ByteNear(dst1[0], 30, 1));
    Check(dst1[1] == 7);
    Check(dst1[2] == 9);
    Check(dst1[3] == 255);

    // Invalid argument guards leave the destination untouched.
    U8 sentinel[4] = {1, 2, 3, 4};
    R_TextureDownsampleRGBA8(NULL, 1, 1, src, 2, 2, false);
    R_TextureDownsampleRGBA8(sentinel, 1, 1, NULL, 2, 2, false);
    R_TextureDownsampleRGBA8(sentinel, 0, 0, src, 2, 2, false);
    R_TextureDownsampleRGBA8(sentinel, 1, 1, src, 0, 0, false);
    Check(sentinel[0] == 1);
    Check(sentinel[1] == 2);
    Check(sentinel[2] == 3);
    Check(sentinel[3] == 4);
}

int main(void)
{
    TestOptions();
    TestMipCount();
    TestSrgb();
    TestDownsampleBlackWhite();
    TestDownsample4x4To2x2();
    TestDownsampleOddEdges();

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
