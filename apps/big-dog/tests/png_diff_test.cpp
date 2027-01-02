// Console PNG comparator for headless capture tests. Usage:
//   png_diff_test.exe <reference.png> <actual.png> [--tol N] [--max-bad-pixels N]
// Exits 0 on match, 1 on image mismatch, 2 on usage/load errors.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"

#define STB_IMAGE_IMPLEMENTATION
#include "../code/big-dog-fw/deps/stb/stb_image.h"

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

function B8
ParseNonNegativeInt(const char *text, int *out)
{
    if(!text || !text[0])
    {
        return false;
    }
    char *end = null;
    long value = strtol(text, &end, 10);
    if(!end || *end != '\0' || value < 0 || value > 0x7FFFFFFF)
    {
        return false;
    }
    *out = (int)value;
    return true;
}

int
main(int argc, char **argv)
{
    const char *ref_path = null;
    const char *actual_path = null;
    int tolerance = 2;
    int max_bad_pixels = 0;

    for(int i = 1; i < argc; i += 1)
    {
        const char *arg = argv[i];
        if(strcmp(arg, "--tol") == 0)
        {
            if(i + 1 >= argc || !ParseNonNegativeInt(argv[i + 1], &tolerance))
            {
                fprintf(stderr, "png_diff: invalid value for --tol\n");
                return 2;
            }
            i += 1;
        }
        else if(strcmp(arg, "--max-bad-pixels") == 0)
        {
            if(i + 1 >= argc || !ParseNonNegativeInt(argv[i + 1], &max_bad_pixels))
            {
                fprintf(stderr, "png_diff: invalid value for --max-bad-pixels\n");
                return 2;
            }
            i += 1;
        }
        else if(arg[0] == '-')
        {
            fprintf(stderr, "png_diff: unknown option '%s'\n", arg);
            return 2;
        }
        else if(!ref_path)
        {
            ref_path = arg;
        }
        else if(!actual_path)
        {
            actual_path = arg;
        }
        else
        {
            fprintf(stderr, "png_diff: too many positional arguments\n");
            return 2;
        }
    }

    if(!ref_path || !actual_path)
    {
        fprintf(stderr,
                "usage: png_diff_test.exe <reference.png> <actual.png> "
                "[--tol N] [--max-bad-pixels N]\n");
        return 2;
    }

    int ref_w = 0, ref_h = 0, ref_channels = 0;
    int actual_w = 0, actual_h = 0, actual_channels = 0;
    unsigned char *ref_pixels = stbi_load(ref_path, &ref_w, &ref_h, &ref_channels, 4);
    if(!ref_pixels)
    {
        fprintf(stderr, "png_diff: could not load '%s': %s\n",
                ref_path, stbi_failure_reason());
        return 2;
    }
    unsigned char *actual_pixels = stbi_load(actual_path, &actual_w, &actual_h,
                                             &actual_channels, 4);
    if(!actual_pixels)
    {
        fprintf(stderr, "png_diff: could not load '%s': %s\n",
                actual_path, stbi_failure_reason());
        stbi_image_free(ref_pixels);
        return 2;
    }

    if(ref_w != actual_w || ref_h != actual_h)
    {
        printf("png_diff: dimension mismatch reference=%dx%d actual=%dx%d\n",
               ref_w, ref_h, actual_w, actual_h);
        stbi_image_free(ref_pixels);
        stbi_image_free(actual_pixels);
        return 1;
    }

    int width = ref_w;
    int height = ref_h;
    long long bad_pixels = 0;
    int max_diff = 0;
    int first_bad_x = -1;
    int first_bad_y = -1;
    int first_bad_ref[4] = {};
    int first_bad_actual[4] = {};
    int first_bad_diff = 0;

    for(int y = 0; y < height; y += 1)
    {
        for(int x = 0; x < width; x += 1)
        {
            USize index = ((USize)y * (USize)width + (USize)x) * 4;
            int pixel_diff = 0;
            int channel_diffs[4] = {};
            for(int c = 0; c < 4; c += 1)
            {
                int a = (int)ref_pixels[index + (USize)c];
                int b = (int)actual_pixels[index + (USize)c];
                int diff = a >= b ? a - b : b - a;
                channel_diffs[c] = diff;
                if(diff > pixel_diff)
                {
                    pixel_diff = diff;
                }
            }
            if(pixel_diff > max_diff)
            {
                max_diff = pixel_diff;
            }
            if(pixel_diff > tolerance)
            {
                bad_pixels += 1;
                if(first_bad_x < 0)
                {
                    first_bad_x = x;
                    first_bad_y = y;
                    first_bad_diff = pixel_diff;
                    for(int c = 0; c < 4; c += 1)
                    {
                        first_bad_ref[c] = (int)ref_pixels[index + (USize)c];
                        first_bad_actual[c] = (int)actual_pixels[index + (USize)c];
                    }
                }
            }
        }
    }

    USize total_pixels = (USize)width * (USize)height;
    printf("png_diff: reference=%s actual=%s size=%dx%d tol=%d max_bad_pixels=%d\n",
           ref_path, actual_path, width, height, tolerance, max_bad_pixels);
    printf("png_diff: bad_pixels=%lld/%llu max_channel_diff=%d\n",
           bad_pixels, (unsigned long long)total_pixels, max_diff);
    if(first_bad_x >= 0)
    {
        printf("png_diff: first bad at (%d,%d) ref=#%02X%02X%02X actual=#%02X%02X%02X diff=%d\n",
               first_bad_x, first_bad_y,
               (unsigned)first_bad_ref[0], (unsigned)first_bad_ref[1],
               (unsigned)first_bad_ref[2],
               (unsigned)first_bad_actual[0], (unsigned)first_bad_actual[1],
               (unsigned)first_bad_actual[2],
               first_bad_diff);
    }

    B8 within_budget = bad_pixels <= (long long)max_bad_pixels;
    printf("png_diff: %s\n", within_budget ? "PASS" : "FAIL");

    stbi_image_free(ref_pixels);
    stbi_image_free(actual_pixels);
    return within_budget ? 0 : 1;
}
