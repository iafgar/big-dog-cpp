#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"

#include "../code/big-dog-fw/noise.h"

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

//
// Perlin_Noise2D tests
//

function void
TestPerlinBasics(void)
{
    F32 a = Perlin_Noise2D(1.25f, 2.75f, 8, 1234);
    F32 b = Perlin_Noise2D(1.25f, 2.75f, 8, 1234);
    F32 c = Perlin_Noise2D(-0.25f, 3.5f, 5, 99);
    F32 d = Perlin_Noise2D(-0.25f, 3.5f, 5, 99);
    Check(a == b);
    Check(c == d);
    Check(Perlin_Noise2D(0.0f, 0.0f, 8, 1234) == Perlin_Noise2D(0.0f, 0.0f, 8, 1234));

    // lattice points should be exactly zero.
    Check(Abs(Perlin_Noise2D(3.0f, 4.0f, 8, 5)) < 1e-6f);
    Check(Abs(Perlin_Noise2D(-2.0f, -7.0f, 8, 5)) < 1e-6f);

    // range bounds over a grid of periods, seeds, and negative coordinates.
    B8 in_range = true;
    F32 min_value = 1e9f;
    F32 max_value = -1e9f;
    for(U32 s = 0; s < 8; s += 1)
    {
        for(U32 pi = 0; pi < 5; pi += 1)
        {
            U32 periods[] = {1, 2, 4, 7, 16};
            U32 period = periods[pi];
            for(U32 i = 0; i < 16; i += 1)
            {
                F32 x = (F32)i * 0.37f - 2.1f + (F32)s * 0.11f;
                F32 y = (F32)i * 0.61f - 3.4f + (F32)pi * 0.17f;
                F32 n = Perlin_Noise2D(x, y, period, s * 7u + 3u);
                if(n < min_value) min_value = n;
                if(n > max_value) max_value = n;
                B8 sample_in_range = n >= -1.05f && n <= 1.05f;
                if(!sample_in_range) in_range = false;
            }
        }
    }
    Check(in_range);
    Check(min_value >= -1.05f);
    Check(max_value <= 1.05f);
    Check(min_value < -0.05f);
    Check(max_value > 0.05f);

    // exact tileability along x, y, and both axes.
    B8 tiles_x = true;
    B8 tiles_y = true;
    B8 tiles_xy = true;
    for(U32 pi = 0; pi < 4; pi += 1)
    {
        U32 periods[] = {1, 3, 8, 13};
        U32 period = periods[pi];
        for(U32 i = 0; i < 20; i += 1)
        {
            F32 x = (F32)i * 0.31f + 0.19f;
            F32 y = (F32)i * 0.53f + 0.41f;
            U32 seed = 42u + pi * 11u;
            F32 n0 = Perlin_Noise2D(x, y, period, seed);
            F32 nx = Perlin_Noise2D(x + (F32)period, y, period, seed);
            F32 ny = Perlin_Noise2D(x, y + (F32)period, period, seed);
            F32 nxy = Perlin_Noise2D(x + (F32)period, y + (F32)period, period, seed);
            if(Abs(n0 - nx) > 1e-4f) tiles_x = false;
            if(Abs(n0 - ny) > 1e-4f) tiles_y = false;
            if(Abs(n0 - nxy) > 1e-4f) tiles_xy = false;
        }
    }
    Check(tiles_x);
    Check(tiles_y);
    Check(tiles_xy);

    // negative coordinates wrap the same way as positive ones.
    Check(Abs(Perlin_Noise2D(-2.3f, 1.7f, 5, 77) - Perlin_Noise2D(2.7f, 1.7f, 5, 77)) < 1e-4f);
    Check(Abs(Perlin_Noise2D(1.7f, -2.3f, 5, 77) - Perlin_Noise2D(1.7f, 2.7f, 5, 77)) < 1e-4f);

    // seed variation: different seeds should produce different fields.
    F32 seed_a = Perlin_Noise2D(1.37f, 2.91f, 8, 1);
    F32 seed_b = Perlin_Noise2D(1.37f, 2.91f, 8, 2);
    Check(Abs(seed_a - seed_b) > 1e-4f);
    U32 differing_samples = 0;
    for(U32 i = 0; i < 16; i += 1)
    {
        F32 x = (F32)i * 0.43f + 0.27f;
        F32 y = (F32)i * 0.29f + 1.13f;
        F32 va = Perlin_Noise2D(x, y, 8, 100);
        F32 vb = Perlin_Noise2D(x, y, 8, 200);
        if(Abs(va - vb) > 1e-5f) differing_samples += 1;
    }
    Check(differing_samples > 12);

    // zero period is clamped defensively instead of dividing/modding by zero.
    F32 zero_period_value = Perlin_Noise2D(1.3f, 2.7f, 0, 9);
    B8 zero_period_valid = zero_period_value >= -1.05f && zero_period_value <= 1.05f;
    Check(zero_period_valid);
    Check(Perlin_Noise2D(1.3f, 2.7f, 0, 9) == Perlin_Noise2D(1.3f, 2.7f, 1, 9));
}

//
// Perlin_MakeTextureRGBA8 tests
//

#define TEST_TEX_W 64
#define TEST_TEX_H 48
#define TEST_TEX_BYTES (TEST_TEX_W * TEST_TEX_H * 4)
#define TEST_TEX_GUARD 16

static U8 g_tex_a[TEST_TEX_BYTES + TEST_TEX_GUARD];
static U8 g_tex_b[TEST_TEX_BYTES + TEST_TEX_GUARD];

function void
TestTexture(void)
{
    for(U32 i = 0; i < TEST_TEX_BYTES + TEST_TEX_GUARD; i += 1)
    {
        g_tex_a[i] = 0xCD;
        g_tex_b[i] = 0xCD;
    }

    Perlin_MakeTextureRGBA8(g_tex_a, TEST_TEX_W, TEST_TEX_H, 4, 7);

    // exact write bounds: guard bytes must remain untouched.
    B8 guard_ok = true;
    for(U32 i = TEST_TEX_BYTES; i < TEST_TEX_BYTES + TEST_TEX_GUARD; i += 1)
    {
        if(g_tex_a[i] != 0xCD) guard_ok = false;
    }
    Check(guard_ok);

    // determinism.
    Perlin_MakeTextureRGBA8(g_tex_b, TEST_TEX_W, TEST_TEX_H, 4, 7);
    B8 same = true;
    for(U32 i = 0; i < TEST_TEX_BYTES; i += 1)
    {
        if(g_tex_a[i] != g_tex_b[i]) same = false;
    }
    Check(same);

    // alpha channel always opaque, RGB nonzero variance.
    U32 bad_alpha = 0;
    U32 channel_min[3] = {255, 255, 255};
    U32 channel_max[3] = {0, 0, 0};
    U64 channel_sum[3] = {0, 0, 0};
    U32 differing_channels = 0;
    for(U32 i = 0; i < TEST_TEX_W * TEST_TEX_H; i += 1)
    {
        U8 *p = g_tex_a + i * 4;
        if(p[3] != 255) bad_alpha += 1;
        for(U32 ch = 0; ch < 3; ch += 1)
        {
            U32 v = p[ch];
            if(v < channel_min[ch]) channel_min[ch] = v;
            if(v > channel_max[ch]) channel_max[ch] = v;
            channel_sum[ch] += v;
        }
        if(p[0] != p[1] || p[1] != p[2]) differing_channels += 1;
    }
    Check(bad_alpha == 0);
    Check(channel_max[0] - channel_min[0] > 30);
    Check(channel_max[1] - channel_min[1] > 30);
    Check(channel_max[2] - channel_min[2] > 30);
    Check(differing_channels > TEST_TEX_W * TEST_TEX_H / 2);

    U32 total_pixels = TEST_TEX_W * TEST_TEX_H;
    for(U32 ch = 0; ch < 3; ch += 1)
    {
        U32 mean = (U32)(channel_sum[ch] / total_pixels);
        B8 mean_centered = mean > 60 && mean < 196;
        Check(mean_centered);
    }

    // seamless tiling: the wrap seam step should not be larger than the
    // largest adjacent-pixel step inside the image.
    U32 interior_h_max = 0;
    U32 interior_v_max = 0;
    U32 seam_h_max = 0;
    U32 seam_v_max = 0;
    for(U32 y = 0; y < TEST_TEX_H; y += 1)
    {
        for(U32 x = 0; x < TEST_TEX_W; x += 1)
        {
            U8 *p = g_tex_a + ((USize)y * TEST_TEX_W + (USize)x) * 4;
            U8 *next_x = g_tex_a + ((USize)y * TEST_TEX_W + (USize)((x + 1) % TEST_TEX_W)) * 4;
            U8 *next_y = g_tex_a + ((USize)((y + 1) % TEST_TEX_H) * TEST_TEX_W + (USize)x) * 4;
            for(U32 ch = 0; ch < 3; ch += 1)
            {
                U32 dx = (U32)Abs((F32)p[ch] - (F32)next_x[ch]);
                U32 dy = (U32)Abs((F32)p[ch] - (F32)next_y[ch]);
                if(x == TEST_TEX_W - 1)
                {
                    if(dx > seam_h_max) seam_h_max = dx;
                }
                else
                {
                    if(dx > interior_h_max) interior_h_max = dx;
                }
                if(y == TEST_TEX_H - 1)
                {
                    if(dy > seam_v_max) seam_v_max = dy;
                }
                else
                {
                    if(dy > interior_v_max) interior_v_max = dy;
                }
            }
        }
    }
    Check(seam_h_max <= interior_h_max + 2);
    Check(seam_v_max <= interior_v_max + 2);
    Check(seam_h_max < 128);
    Check(seam_v_max < 128);

    // direct seam continuity check for each row: pixel(0,y) vs pixel(width-1,y).
    B8 row_seams_smooth = true;
    for(U32 y = 0; y < TEST_TEX_H; y += 1)
    {
        U8 *first = g_tex_a + ((USize)y * TEST_TEX_W) * 4;
        U8 *last = g_tex_a + ((USize)y * TEST_TEX_W + (TEST_TEX_W - 1)) * 4;
        for(U32 ch = 0; ch < 3; ch += 1)
        {
            U32 delta = (U32)Abs((F32)first[ch] - (F32)last[ch]);
            if(delta > interior_h_max + 2) row_seams_smooth = false;
        }
    }
    Check(row_seams_smooth);

    // different seed produces a different image.
    Perlin_MakeTextureRGBA8(g_tex_b, TEST_TEX_W, TEST_TEX_H, 4, 8);
    U32 changed = 0;
    for(U32 i = 0; i < TEST_TEX_W * TEST_TEX_H; i += 1)
    {
        U8 *pa = g_tex_a + i * 4;
        U8 *pb = g_tex_b + i * 4;
        if(pa[0] != pb[0] || pa[1] != pb[1] || pa[2] != pb[2]) changed += 1;
    }
    Check(changed > TEST_TEX_W * TEST_TEX_H / 2);

    // base_period=1 still works and is opaque.
    Perlin_MakeTextureRGBA8(g_tex_b, TEST_TEX_W, TEST_TEX_H, 1, 7);
    U32 alpha_ok = 0;
    for(U32 i = 0; i < TEST_TEX_W * TEST_TEX_H; i += 1)
    {
        if(g_tex_b[i * 4 + 3] == 255) alpha_ok += 1;
    }
    Check(alpha_ok == TEST_TEX_W * TEST_TEX_H);

    // zero dimensions and null pointer are safe no-ops.
    U8 sentinel[8];
    for(U32 i = 0; i < ArrayCount(sentinel); i += 1) sentinel[i] = 0xAB;
    Perlin_MakeTextureRGBA8(sentinel, 0, 4, 4, 7);
    Perlin_MakeTextureRGBA8(sentinel, 4, 0, 4, 7);
    Perlin_MakeTextureRGBA8(null, 4, 4, 4, 7);
    B8 no_write = true;
    for(U32 i = 0; i < ArrayCount(sentinel); i += 1)
    {
        if(sentinel[i] != 0xAB) no_write = false;
    }
    Check(no_write);
}

int main(void)
{
    TestPerlinBasics();
    TestTexture();

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }

    printf("all %d checks passed\n", g_checks);
    return 0;
}
