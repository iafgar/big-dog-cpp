#pragma once

#include <windows.h> // VirtualAlloc(), VirtualFree()
#include <stdio.h>   // printf()
#include <stdarg.h>  // va_list, vsnprintf()
#include <math.h>    // floorf(), expf()

#ifdef _MSC_VER
#include <intrin.h>  // __debugbreak()
#endif

#include <type_traits> // std::remove_reference_t

// The math types below use anonymous structs inside unions (v[axis] and .x/.y
// access to the same memory). That is a Microsoft extension, on purpose.
#pragma warning(disable : 4201)

//
//
// MACROS
//
//

#define function static
#define global_var static
#define persist_var static

#ifndef null
#define null nullptr
#endif

#define Stringify(x) #x

#define ArrayCount(a) (sizeof(a) / sizeof((a)[0]))

#define IsBetween(lower, x, upper) (((lower) <= (x)) && ((x) <= (upper)))

#define IndexOf(type, mtype, member) (offsetof(type, member) / sizeof(mtype))

#define StructClearField(strc, field) Platform_MemZero(&(strc).field, sizeof((strc).field))

#define TypeCast(type, expr) ((type)(expr))

// runs 'start', then runs 'end' when the loop finishes (including via break).
#define DeferLoop(start, end) for(int _defer_ = ((start), 0); !_defer_; _defer_ += 1, (end))
#define DeferLoopChecked(start, end) for(int _defer_ = 0; _defer_ < 2; _defer_ += 1, (end)) if(_defer_ || (start))

#define Bit(x) (1u << (x))
#define Bit64(x) ((U64)1 << (x))
#define HasBit(n, pos) ((n) & (1u << (pos)))

#define FlagSet(n, f) ((n) |= (f))
#define FlagClear(n, f) ((n) &= ~(f))
#define FlagToggle(n, f) ((n) ^= (f))
#define FlagExists(n, f) (((n) & (f)) == (f))   // checks if all bits in 'f' are set in 'n'.
#define FlagEquals(n, f) (((n) == (f)))         // checks if 'n' is exactly equal to 'f'.
#define FlagIntersects(n, f) (((n) & (f)) > 0)  // checks if any bits in 'f' are set in 'n'.


#if APP_CONSOLE

#define Assertion_L(__file, __func, __line, expr)                                                 \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            printf("%s:%s:%d [ASSERTION FAILED] %s\n", __file, __func, __line, Stringify(expr));  \
            fflush(stdout);                                                                 \
            __debugbreak();                                                                 \
        }                                                                                   \
    } while (false)

#define Assertion_MsgL(__file, __func, __line, expr, ...)                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                        \
            printf("%s:%s:%d [ASSERTION FAILED] %s\n", __file, __func, __line, Stringify(expr));  \
            printf("%s:%s:%d [ASSERTION FAILED] ", __file, __func, __line);                       \
            printf(__VA_ARGS__);                                                            \
            printf("\n");                                                                   \
            fflush(stdout);                                                                 \
            __debugbreak();                                                                 \
        }                                                                                   \
    } while (false)

#define Assertion(expr) Assertion_L(__FILE__, __FUNCTION__, __LINE__, expr)
#define Assertion_Msg(expr) Assertion_MsgL(__FILE__, __FUNCTION__, __LINE__, expr)

#else

// Assertion failures are shown in a modal Windows dialog so they are impossible
// to miss when running without a console. The same text is copied to stderr
// (which main.cpp redirects to game_log.txt) and to the debugger output.
function void
Assertion_ShowDialogV(const char *file, const char *func, int line, const char *expr, const char *detail)
{
    char message[4096];

    int at = snprintf(message, sizeof(message),
        "[ASSERTION FAILED]\n\n"
        "Expression: %s\n"
        "Location:   %s:%d\n"
        "Function:   %s\n",
        expr, file, line, func);

    if (at < 0)
    {
        at = 0;
    }
    if (at > (int)sizeof(message) - 1)
    {
        at = (int)sizeof(message) - 1;
    }

    if (detail && detail[0] != '\0')
    {
        int written = snprintf(message + at, (int)sizeof(message) - at, "\n%s", detail);
        if (written > 0)
        {
            at += written;
            if (at > (int)sizeof(message) - 1)
            {
                at = (int)sizeof(message) - 1;
            }
        }
    }

    fputs(message, stderr);
    fputc('\n', stderr);
    fflush(stderr);

    OutputDebugStringA(message);
    OutputDebugStringA("\n");

    MessageBoxA(GetActiveWindow(), message, "Assertion failed",
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

function void
Assertion_ShowDialog(const char *file, const char *func, int line, const char *expr)
{
    Assertion_ShowDialogV(file, func, line, expr, null);
}

function void
Assertion_ShowDialogF(const char *file, const char *func, int line, const char *expr, const char *fmt, ...)
{
    char detail[2048];
    detail[0] = '\0';

    va_list args;
    va_start(args, fmt);
    vsnprintf(detail, sizeof(detail), fmt, args);
    va_end(args);

    Assertion_ShowDialogV(file, func, line, expr, detail);
}

#define Assertion_L(__file, __func, __line, expr)                                                 \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            Assertion_ShowDialog(__file, __func, __line, Stringify(expr));                   \
            __debugbreak();                                                                 \
        }                                                                                   \
    } while (false)

#define Assertion_MsgL(__file, __func, __line, expr, ...)                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            Assertion_ShowDialogF(__file, __func, __line, Stringify(expr), __VA_ARGS__);     \
            __debugbreak();                                                                 \
        }                                                                                   \
    } while (false)

#define Assertion(expr) Assertion_L(__FILE__, __FUNCTION__, __LINE__, expr)
#define Assertion_Msg(expr, ...) Assertion_MsgL(__FILE__, __FUNCTION__, __LINE__, expr, __VA_ARGS__)

#endif

//
//
// BASIC TYPES
//
//

typedef char S8;
typedef short S16;
typedef int S32;
typedef long long S64;

typedef unsigned char U8;
typedef unsigned short U16;
typedef unsigned int U32;
typedef unsigned long long U64;

typedef U8 B8;
typedef U32 B32;

typedef float F32;
typedef double F64;

typedef U64 USize;
typedef U64 UIntPtr;

typedef U32 Codepoint_Decoded;

static_assert(sizeof(S8) == 1, "S8 size must be 1.");
static_assert(sizeof(S16) == 2, "S16 size must be 2.");
static_assert(sizeof(S32) == 4, "S32 size must be 4.");
static_assert(sizeof(S64) == 8, "S64 size must be 8.");

static_assert(sizeof(U8) == 1, "U8 size must be 1.");
static_assert(sizeof(U16) == 2, "U16 size must be 2.");
static_assert(sizeof(U32) == 4, "U32 size must be 4.");
static_assert(sizeof(U64) == 8, "U64 size must be 8.");

static_assert(sizeof(B8) == 1, "B8 size must be 1.");
static_assert(sizeof(B32) == 4, "B32 size must be 4.");

static_assert(sizeof(F32) == 4, "F32 size must be 4.");
static_assert(sizeof(F64) == 8, "F64 size must be 8.");

static_assert(sizeof(UIntPtr) == sizeof(void *), "UIntPtr must be the same bytes as void *.");
static_assert(sizeof(USize) == sizeof(void *), "USize must be the same bytes as void *.");

static_assert(sizeof(Codepoint_Decoded) == 4, "Codepoint_Decoded size must be 4.");

global_var const U8 U8_Max = 0xFFu;
global_var const U16 U16_Max = 0xFFFFu;
global_var const U32 U32_Max = 0xFFFFFFFFu;
global_var const U64 U64_Max = 0xFFFFFFFFFFFFFFFFu;

global_var const S8 S8_Min = -128;
global_var const S8 S8_Max = 127;
global_var const S16 S16_Min = -32768;
global_var const S16 S16_Max = 32767;
global_var const S32 S32_Min = -2147483647 - 1;
global_var const S32 S32_Max = 2147483647;
global_var const S64 S64_Min = -9223372036854775807ll - 1;
global_var const S64 S64_Max = 9223372036854775807ll;

global_var const USize USize_Max = 0xFFFFFFFFFFFFFFFFu;


//
//
// MAGNITUDES
//
//

#define Kibibyte(value) (1024ll * (value))
#define Mebibyte(value) (1024ll * Kibibyte(value))
#define Gibibyte(value) (1024ll * Mebibyte(value))
#define Tebibyte(value) (1024ll * Gibibyte(value))

#define Thousands(value) (1000ll * (value))
#define Millions(value) (1000ll * Thousands(value))
#define Billions(value) (1000ll * Millions(value))
#define Trillions(value) (1000ll * Billions(value))

#define MilliFromSeconds(value) Thousands(value)
#define MicroFromMilliseconds(value) Thousands(value)
#define MicroFromSeconds(value) Millions(value)

#define MilliFromMicroseconds(value) ((value) / 1000ll)
#define SecFromMicroseconds(value) ((value) / 1000000ll)

#define ToKibibytes(value) ((U64)((value) / 1024.0))
#define ToMebibytes(value) ((U64)(ToKibibytes(value) / 1024.0))
#define ToGibibytes(value) ((U64)(ToMebibytes(value) / 1024.0))
#define ToTebibytes(value) ((U64)(ToGibibytes(value) / 1024.0))

#define ToThousands(value) ((U64)((value) / 1000.0))
#define ToMillions(value) ((U64)(ToThousands(value) / 1000.0))
#define ToBillions(value) ((U64)(ToMillions(value) / 1000.0))
#define ToTrillions(value) ((U64)(ToBillions(value) / 1000.0))


//
//
// MATH
//
//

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
Vec2F32Add(Vec2F32 a, Vec2F32 b)
{
    return V2(a.x + b.x, a.y + b.y);
}

function Vec2F32
Vec2F32Sub(Vec2F32 a, Vec2F32 b)
{
    return V2(a.x - b.x, a.y - b.y);
}

function Vec2F32
Vec2F32Scale(Vec2F32 a, F32 s)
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
Vec4F32Lerp(Vec4F32 a, Vec4F32 b, F32 t)
{
    t = Clamp(0.0f, t, 1.0f);
    return V4(a.r + (b.r - a.r) * t,
              a.g + (b.g - a.g) * t,
              a.b + (b.b - a.b) * t,
              a.a + (b.a - a.a) * t);
}

function Vec4F32
Vec4F32Scale(Vec4F32 a, F32 s)
{
    return V4(a.r * s, a.g * s, a.b * s, a.a);
}

function Rng2F32
Rng2F32Make(Vec2F32 p0, Vec2F32 p1)
{
    Rng2F32 r;
    r.p0.x = Min(p0.x, p1.x);
    r.p0.y = Min(p0.y, p1.y);
    r.p1.x = Max(p0.x, p1.x);
    r.p1.y = Max(p0.y, p1.y);
    return r;
}

function Rng2F32
Rng2F32FromXYWH(F32 x, F32 y, F32 w, F32 h)
{
    return Rng2F32Make(V2(x, y), V2(x + w, y + h));
}

function F32
Rng2F32Width(Rng2F32 r)
{
    return r.p1.x - r.p0.x;
}

function F32
Rng2F32Height(Rng2F32 r)
{
    return r.p1.y - r.p0.y;
}

function Vec2F32
Rng2F32Center(Rng2F32 r)
{
    return V2((r.p0.x + r.p1.x) * 0.5f, (r.p0.y + r.p1.y) * 0.5f);
}

function B8
Rng2F32Contains(Rng2F32 r, Vec2F32 p)
{
    return (p.x >= r.p0.x && p.x < r.p1.x &&
            p.y >= r.p0.y && p.y < r.p1.y);
}

function B8
Rng2F32IsEmpty(Rng2F32 r)
{
    return (r.p1.x <= r.p0.x || r.p1.y <= r.p0.y);
}

function Rng2F32
Rng2F32Intersect(Rng2F32 a, Rng2F32 b)
{
    Rng2F32 r;
    r.p0.x = Max(a.p0.x, b.p0.x);
    r.p0.y = Max(a.p0.y, b.p0.y);
    r.p1.x = Min(a.p1.x, b.p1.x);
    r.p1.y = Min(a.p1.y, b.p1.y);
    return r;
}


//
//
// HASING
//
//

#define FNV64_OFFSET_BASIS 0xcbf29ce484222325
#define DJB2_OFFSET_BASIS 5381

#define FNV64_PRIME 0x100000001B3

#define Hash_Mem Hash_FNV1A

typedef USize Hash;

function Hash
Hash_FNV1A(U8 *data, USize size, Hash seed)
{
    Hash hash = seed;
    if(seed == 0) hash = FNV64_OFFSET_BASIS;

    for(USize i = 0; i < size; ++i)
    {
        hash ^= (USize)data[i];
        hash *= FNV64_PRIME;

    }

    return hash;
}

function Hash
Hash_DJB2(U8 *data, USize size, Hash seed)
{
    Hash hash = seed;
    if (seed == 0) hash = DJB2_OFFSET_BASIS;

    for(USize i = 0; i < size; ++i)
    {
        hash = ((hash << 5) + hash) + (USize)data[i];
    }

    return hash;
}

function Hash
Hash_splitmix64(U64 x)
{
	Hash z = x + 0x9e3779b97f4a7c15;
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
	z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
	return z ^ (z >> 31);
}

function Hash
Hash_murmur3_fmix64(U64 x)
{
	Hash h = x;
	h ^= h >> 33;
	h *= 0xff51afd7ed558ccd;
	h ^= h >> 33;
	h *= 0xc4ceb9fe1a85ec53;
	h ^= h >> 33;
	return h;
}

//
//
// MEMORY FUNCTIONS
//
//

#define Platform_MemAlloc(size) __Platform_MemAlloc((size), __FILE__, __FUNCTION__, __LINE__)
#define Platform_MemFree(mem) __Platform_MemFree((mem), __FILE__, __FUNCTION__, __LINE__)

function void *
__Platform_MemAlloc(U64 size, char *file, char *func, int line)
{
    void *mem = VirtualAlloc(0, size, MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    Assertion_MsgL(file, func, line, mem != null, "Memory allocation failed.");

    return mem;
}

function void
__Platform_MemFree(void *mem, char *file, char *func, int line)
{
    Assertion_MsgL(file, func, line, mem != null, "Use after free.");
    VirtualFree(mem, 0, MEM_RELEASE);
}

function void
Platform_MemZero(void *dst, USize size)
{
    ZeroMemory(dst, size);
}

function void
Platform_MemCopy(void *dst, void *src, USize size)
{
    CopyMemory(dst, src, size);
}

function void
Platform_MemCopyBack(void *dst, void *src, USize size)
{
    if(size == 0)
    {
        return;
    }

    U8 *dst_u8 = (U8 *)dst + size - 1;
    U8 *src_u8 = (U8 *)src + size - 1;

    while(size != 0)
    {
        *dst_u8-- = *src_u8--;
        --size;
    }
}

function void
Platform_MemMove(void *dst, void *src, USize size)
{
    MoveMemory(dst, src, size);
}

function void
Platform_MemSet(void *dst, int val, USize size)
{
    memset(dst, val, size);
}

function USize
Platform_MemAlignForward(USize size, USize alignment)
{
    Assertion(alignment != 0 && (alignment & (alignment - 1)) == 0);
    return (size + alignment - 1) & ~(alignment - 1);
}

//
//
// ARENAS
//
//

#define ARENA_DEFAULT_CAP Mebibyte(64)
#define ARENA_DEFAULT_ALIGNMENT 8

#define Arena_Alloc(cap, alignment)                 __Arena_Alloc((cap), (alignment))
#define Arena_Release(arena)                        __Arena_Release((arena), __FILE__, __FUNCTION__, __LINE__)
#define Arena_GetPos(arena)                         __Arena_GetPos((arena), __FILE__, __FUNCTION__, __LINE__)
#define Arena_SetPos(arena, pos)                    __Arena_SetPos((arena), (pos), __FILE__, __FUNCTION__, __LINE__)
#define Arena_Push(arena, size, alignment)          __Arena_Push((arena), (size), (alignment), __FILE__, __FUNCTION__, __LINE__)
#define Arena_PushZero(arena, size, alignment)      __Arena_PushZero((arena), (size), (alignment), __FILE__, __FUNCTION__, __LINE__)
#define Arena_PushCopy(arena, src, size, alignment) __Arena_PushCopy((arena), (src), (size), (alignment), __FILE__, __FUNCTION__, __LINE__)
#define Arena_Pop(arena, size, alignment)           __Arena_Pop((arena), (size), (alignment), __FILE__, __FUNCTION__, __LINE__)

typedef struct Arena
{
    void *base;
    USize pos;
    USize cap;
    USize alignment;
} Arena;

function Arena
__Arena_Alloc(USize cap, U64 alignment)
{
    if (cap == 0) cap = ARENA_DEFAULT_CAP;
    if (alignment == 0) alignment = ARENA_DEFAULT_ALIGNMENT;

    Arena arena;
    arena.base = Platform_MemAlloc(cap);
    arena.cap = cap;
    arena.pos = 0;
    arena.alignment = alignment;

    return arena;
}

function void
__Arena_Release(Arena *arena, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    Platform_MemFree(arena->base);
    *arena = {};
}

function void *
__Arena_GetPos(Arena *arena, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    void *pos = (U8 *)arena->base + arena->pos;
    return pos;
}

function void
__Arena_SetPos(Arena *arena, USize pos, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);
    Assertion_L(file, func, line, pos <= arena->cap);
    // pushes only round the size up, so the position must stay aligned for
    // returned pointers to remain aligned.
    Assertion_L(file, func, line, (pos % arena->alignment) == 0);

    arena->pos = pos;
}

function void *
__Arena_Push(Arena *arena, USize size, USize alignment, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    if (alignment == 0) alignment = arena->alignment;
    size = Platform_MemAlignForward(size, alignment);
    // overflow-safe: pos + size could wrap for huge sizes.
    Assertion_L(file, func, line, size <= arena->cap - arena->pos);

    void *mem = Arena_GetPos(arena);
    arena->pos += size;

    return mem;
}

function void *
__Arena_PushZero(Arena *arena, USize size, USize alignment, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    void *mem = Arena_Push(arena, size, alignment);

    Platform_MemZero(mem, size);

    return mem;
}

function void *
__Arena_PushCopy(Arena *arena, void *src, USize size, USize alignment, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    void *mem = Arena_Push(arena, size, alignment);

    Platform_MemCopy(mem, src, size);

    return mem;
}

function void
__Arena_Pop(Arena *arena, USize size, USize alignment, char *file, char *func, int line)
{
    Assertion_L(file, func, line, arena != null);

    if (alignment == 0) alignment = arena->alignment;
    size = Platform_MemAlignForward(size, alignment);
    Assertion_L(file, func, line, size <= arena->pos);

    arena->pos -= size;
}

#define PushArray(arena, type, count) (type *)Arena_Push((arena), sizeof(type) * (count), 0)
#define PushStruct(arena, type) PushArray(arena, type, 1)
#define PushStructFromPtrType(arena, ptr) (decltype(ptr))Arena_Push((arena), sizeof(*(ptr)), 0)

#define PushArrayZero(arena, type, count) (type *)Arena_PushZero((arena), sizeof(type) * (count), 0)
#define PushStructZero(arena, type) PushArrayZero(arena, type, 1)
#define PushStructZeroFromPtrType(arena, ptr) (decltype(ptr))Arena_PushZero((arena), sizeof(*(ptr)), 0)

#define PushArrayCopy(arena, src, type, count) (type *)Arena_PushCopy((arena), (src), sizeof(type) * (count), 0)
#define PushStructCopy(arena, src, type) PushArrayCopy((arena), src, type, 1)

struct Arena_Temp
{
    Arena *arena;
    USize pos;
    USize alignment;
};

function Arena_Temp
Arena_TempBegin(Arena *arena)
{
    Arena_Temp temp;
    temp.arena = arena;
    temp.pos = arena->pos;
    temp.alignment = arena->alignment;

    return temp;
}

function void
Arena_TempEnd(Arena_Temp *temp)
{
    Arena *arena = temp->arena;
    
    Assertion(arena != null);

    arena->pos = temp->pos;
    arena->alignment = temp->alignment;

    *temp = {};
}

//
//
// C-STYLE UTF-8 STRINGS
//
//

// counts the number of bytes, not characters.
function USize
CString_Length(char *str)
{
    if(!str)
    {
        return 0;
    }

    USize size = 0;

    while(*str)
    {
        ++str;
        ++size;
    }

    return size;
}

//
//
// UTF-8 LENGTH-BASED STRINGS
//
//

typedef struct
{
    U8 *data;
    USize length; // length in bytes, not utf-8 codepoints.
} String8_View;

#ifdef __cplusplus
    #define S(str) String8_View{ (U8 *)(str), sizeof(str) - 1 }
#else
    #define S(str) ((String8_View){ .data = (U8 *)(str), .length = sizeof(str) - 1 })
#endif

function String8_View
String8_View_Alloc(Arena *arena, char *src, USize len)
{
    String8_View str;
    str.data = (U8 *)Arena_PushCopy(arena, src, len, 0);
    str.length = len;
    return str;
}

function String8_View
String8_View_Clone(Arena *arena, String8_View src)
{
    String8_View str;
    str.data = (U8 *)Arena_PushCopy(arena, src.data, src.length, 0);
    str.length = src.length;
    return str;
}

function B8
String8_View_Equal(String8_View str1, String8_View str2)
{
    if(str1.length != str2.length)
    {
        return false;
    }

    if(str1.length == 0)
    {
        return true;
    }

    if(!str1.data || !str2.data)
    {
        return false;
    }

    for(USize i = 0; i < str1.length; ++i)
    {
        if(str1.data[i] != str2.data[i])
        {
            return false;
        }
    }

    return true;
}

function Hash
String8_View_Hash(String8_View str)
{
    Hash h = Hash_Mem(str.data, str.length, 0);
    return h;
}

function String8_View
Str8_View_FromCString(char *str)
{
    String8_View result;
    result.data = (U8 *)str;
    result.length = str ? CString_Length(str) : 0;
    return result;
}

function String8_View
Str8_View_Skip(String8_View str, USize amount)
{
    if(amount > str.length) amount = str.length;
    str.data += amount;
    str.length -= amount;
    return str;
}

function String8_View
Str8_View_Prefix(String8_View str, USize amount)
{
    if(amount < str.length) str.length = amount;
    return str;
}

// returns str.length if the needle is not found.
function USize
Str8_View_Find(String8_View str, char *needle, USize start)
{
    USize needle_len = CString_Length(needle);

    if(needle_len == 0 || needle_len > str.length || start > str.length)
    {
        return str.length;
    }

    for(USize i = start; i + needle_len <= str.length; ++i)
    {
        B8 match = true;
        for(USize j = 0; j < needle_len; ++j)
        {
            if(str.data[i + j] != (U8)needle[j])
            {
                match = false;
                break;
            }
        }
        if(match)
        {
            return i;
        }
    }

    return str.length;
}

// clones str and guarantees a null terminator (useful for UTF-8 cursors).
function String8_View
Str8_View_CloneZ(Arena *arena, String8_View src)
{
    String8_View result;
    U8 *mem = (U8 *)Arena_PushZero(arena, src.length + 1, 0);
    Platform_MemCopy(mem, src.data, src.length);
    result.data = mem;
    result.length = src.length;
    return result;
}

function String8_View
Str8_View_PushFV(Arena *arena, char *fmt, va_list args)
{
    String8_View result = {};

    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(null, 0, fmt, copy);
    va_end(copy);

    if(needed < 0)
    {
        return result;
    }

    char *mem = (char *)Arena_PushZero(arena, (USize)needed + 1, 0);
    vsnprintf(mem, (USize)needed + 1, fmt, args);

    result.data = (U8 *)mem;
    result.length = (USize)needed;
    return result;
}

function String8_View
Str8_View_PushF(Arena *arena, char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    String8_View result = Str8_View_PushFV(arena, fmt, args);
    va_end(args);
    return result;
}

//
// UTF-8 ITERATION (length-bounded; no null terminator required)
//

function USize
Str8_ByteCountForLead(U8 lead)
{
    if(lead < 0x80) return 1;
    if((lead & 0xE0) == 0xC0) return 2;
    if((lead & 0xF0) == 0xE0) return 3;
    if((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

// decodes the codepoint starting at 'at'; *size_out gets its byte length.
function Codepoint_Decoded
Str8_DecodeAt(String8_View str, USize at, USize *size_out)
{
    Codepoint_Decoded cp = 0xFFFD;
    USize size = 1;

    if(at >= str.length)
    {
        if(size_out) *size_out = 0;
        return 0;
    }

    U8 lead = str.data[at];
    size = Str8_ByteCountForLead(lead);

    if((lead & 0xC0) == 0x80)
    {
        // stray continuation byte: invalid, consume one byte.
        cp = 0xFFFD;
        size = 1;
    }
    else if(size == 1)
    {
        cp = lead;
    }
    else if(at + size <= str.length)
    {
        cp = lead & (size == 2 ? 0x1F : (size == 3 ? 0x0F : 0x07));

        for(USize i = 1; i < size; ++i)
        {
            U8 b = str.data[at + i];
            if((b & 0xC0) != 0x80)
            {
                cp = 0xFFFD;
                size = 1;
                break;
            }
            cp = (cp << 6) | (b & 0x3F);
        }

        // reject overlong encodings, surrogates and out-of-range codepoints.
        if(size > 1 &&
           ((size == 2 && cp < 0x80) ||
            (size == 3 && cp < 0x800) ||
            (size == 4 && cp < 0x10000) ||
            cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)))
        {
            cp = 0xFFFD;
            size = 1;
        }
    }
    else
    {
        cp = 0xFFFD;
        size = 1;
    }

    if(size_out) *size_out = size;
    return cp;
}

function USize
Str8_NextCodepoint(String8_View str, USize at)
{
    if(at >= str.length) return str.length;
    USize size = 0;
    Str8_DecodeAt(str, at, &size);
    if(size == 0) size = 1;
    at += size;
    return at > str.length ? str.length : at;
}

function USize
Str8_PrevCodepoint(String8_View str, USize at)
{
    if(at == 0) return 0;
    if(at > str.length) at = str.length;

    at -= 1;
    while(at > 0 && (str.data[at] & 0xC0) == 0x80)
    {
        at -= 1;
    }
    return at;
}

function B8
Str8_CpIsSpace(Codepoint_Decoded cp)
{
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r';
}

function B8
Str8_CpIsWord(Codepoint_Decoded cp)
{
    return (cp >= 'a' && cp <= 'z') ||
           (cp >= 'A' && cp <= 'Z') ||
           (cp >= '0' && cp <= '9') ||
           cp == '_' ||
           cp >= 0x80; // treat non-ascii as word characters
}

// end of the word at/after 'at' (like ctrl+right). punctuation runs count as a
// "word" too, so ctrl+delete over "+" or "." does something.
function USize
Str8_NextWord(String8_View str, USize at)
{
    if(at > str.length) at = str.length;

    // skip whitespace
    while(at < str.length)
    {
        USize size = 0;
        Codepoint_Decoded cp = Str8_DecodeAt(str, at, &size);
        if(!Str8_CpIsSpace(cp)) break;
        at += size;
    }

    if(at >= str.length)
    {
        return str.length;
    }

    USize size = 0;
    B8 word = Str8_CpIsWord(Str8_DecodeAt(str, at, &size));

    while(at < str.length)
    {
        Codepoint_Decoded cp = Str8_DecodeAt(str, at, &size);

        if(word ? !Str8_CpIsWord(cp) : (Str8_CpIsSpace(cp) || Str8_CpIsWord(cp)))
        {
            break;
        }

        at += size;
    }

    return at;
}

// start of the word before 'at' (like ctrl+left / ctrl+backspace).
function USize
Str8_PrevWord(String8_View str, USize at)
{
    if(at > str.length) at = str.length;

    // skip whitespace backwards
    while(at > 0)
    {
        USize size = 0;
        Codepoint_Decoded cp = Str8_DecodeAt(str, Str8_PrevCodepoint(str, at), &size);
        if(!Str8_CpIsSpace(cp)) break;
        at = Str8_PrevCodepoint(str, at);
    }

    if(at == 0)
    {
        return 0;
    }

    USize size = 0;
    B8 word = Str8_CpIsWord(Str8_DecodeAt(str, Str8_PrevCodepoint(str, at), &size));

    while(at > 0)
    {
        USize prev = Str8_PrevCodepoint(str, at);
        Codepoint_Decoded cp = Str8_DecodeAt(str, prev, &size);

        if(word ? !Str8_CpIsWord(cp) : (Str8_CpIsSpace(cp) || Str8_CpIsWord(cp)))
        {
            break;
        }

        at = prev;
    }

    return at;
}

function USize
Str8_LineStart(String8_View str, USize at)
{
    if(at > str.length) at = str.length;

    while(at > 0 && str.data[at - 1] != '\n')
    {
        at -= 1;
    }
    return at;
}

// index of the '\n' that ends the line, or str.length
function USize
Str8_LineEnd(String8_View str, USize at)
{
    if(at >= str.length) return str.length;

    while(at < str.length && str.data[at] != '\n')
    {
        at += 1;
    }
    return at;
}

function USize
Str8_NextLine(String8_View str, USize at)
{
    USize end = Str8_LineEnd(str, at);
    return (end < str.length) ? end + 1 : str.length;
}

function USize
Str8_PrevLine(String8_View str, USize at)
{
    USize start = Str8_LineStart(str, at);
    if(start == 0) return 0;
    return Str8_LineStart(str, start - 1);
}

// number of codepoints between two offsets on the same line
function U32
Str8_ColumnFromOffset(String8_View str, USize line_start, USize at)
{
    if(at > str.length) at = str.length;

    U32 column = 0;
    USize i = line_start;

    while(i < at)
    {
        i = Str8_NextCodepoint(str, i);
        column += 1;
    }
    return column;
}

function USize
Str8_OffsetFromColumn(String8_View str, USize line_start, U32 column)
{
    USize i = line_start;
    for(U32 c = 0; c < column && i < str.length && str.data[i] != '\n'; c += 1)
    {
        i = Str8_NextCodepoint(str, i);
    }
    return i;
}

function USize
Str8_EncodeCodepoint(Codepoint_Decoded cp, U8 *out)
{
    if(cp <= 0x7F)
    {
        out[0] = (U8)cp;
        return 1;
    }
    if(cp <= 0x7FF)
    {
        out[0] = (U8)(0xC0 | (cp >> 6));
        out[1] = (U8)(0x80 | (cp & 0x3F));
        return 2;
    }
    if(cp <= 0xFFFF)
    {
        out[0] = (U8)(0xE0 | (cp >> 12));
        out[1] = (U8)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (U8)(0x80 | (cp & 0x3F));
        return 3;
    }
    if(cp <= 0x10FFFF)
    {
        out[0] = (U8)(0xF0 | (cp >> 18));
        out[1] = (U8)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (U8)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (U8)(0x80 | (cp & 0x3F));
        return 4;
    }
    return 0;
}

//
// EDITABLE STRING BUFFER (fixed capacity, never reallocates)
//

typedef struct Str8_Buffer
{
    U8 *data;
    U32 len;
    U32 cap;
} Str8_Buffer;

function Str8_Buffer
Str8_BufferAlloc(Arena *arena, U32 cap)
{
    Str8_Buffer buffer;
    buffer.data = (U8 *)Arena_PushZero(arena, cap + 1, 0);
    buffer.len = 0;
    buffer.cap = cap;
    return buffer;
}

function String8_View
Str8_BufferView(Str8_Buffer *buffer)
{
    String8_View result;
    result.data = buffer->data;
    result.length = buffer->len;
    return result;
}

function void
Str8_BufferSet(Str8_Buffer *buffer, String8_View text)
{
    if(text.length > buffer->cap)
    {
        text.length = buffer->cap;
    }

    if(text.length)
    {
        Platform_MemCopy(buffer->data, text.data, text.length);
    }

    buffer->len = (U32)text.length;
    buffer->data[buffer->len] = 0;
}

function void
Str8_BufferCopy(Str8_Buffer *dst, Str8_Buffer *src)
{
    Str8_BufferSet(dst, Str8_BufferView(src));
}

function B8
Str8_BufferInsert(Str8_Buffer *buffer, U32 at, String8_View text)
{
    if(at > buffer->len) at = buffer->len;
    if(text.length == 0) return true;
    if(buffer->len + text.length > buffer->cap) return false;

    Platform_MemMove(buffer->data + at + text.length, buffer->data + at, buffer->len - at);
    Platform_MemCopy(buffer->data + at, text.data, text.length);
    buffer->len += (U32)text.length;
    buffer->data[buffer->len] = 0;
    return true;
}

function void
Str8_BufferRemove(Str8_Buffer *buffer, U32 at, U32 count)
{
    if(at >= buffer->len || count == 0) return;
    if(at + count > buffer->len) count = buffer->len - at;

    Platform_MemMove(buffer->data + at, buffer->data + at + count, buffer->len - at - count);
    buffer->len -= count;
    buffer->data[buffer->len] = 0;
}

// implemented by the platform layer (main.cpp)
function String8_View Platform_ClipboardGetText(Arena *arena);
function B8 Platform_ClipboardSetText(String8_View text);

//
//
// FILE HANDLING
//
//

struct File
{
    USize size;
    U8 *content;
};

function B8
Platform_FileLoad(Arena *arena, char *filepath, File *file)
{
    HANDLE file_handle = CreateFileA(
        filepath,
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if (file_handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    LARGE_INTEGER file_size;
    if(!GetFileSizeEx(file_handle, &file_size))
    {
        CloseHandle(file_handle);
        return false;
    }

    *file = {};

    file->size = (USize)file_size.QuadPart;
    file->content = (U8 *)Arena_PushZero(arena, file->size + 1, 0);

    // ReadFile takes a DWORD and may return short reads: loop in chunks.
    U64 at = 0;
    B8 ok = true;
    while(at < file->size)
    {
        U64 remaining = file->size - at;
        DWORD chunk = (DWORD)(remaining < 0x40000000 ? remaining : 0x40000000);
        DWORD bytes_read = 0;

        if(!ReadFile(file_handle, file->content + at, chunk, &bytes_read, NULL) || bytes_read == 0)
        {
            ok = false;
            break;
        }

        at += bytes_read;
    }

    CloseHandle(file_handle);

    if(!ok)
    {
        // undo exactly what was pushed, not just what was read.
        Arena_Pop(arena, file->size + 1, 0);
        *file = {};
        return false;
    }

    // ensure null termination in case the buffer is printed as text
    file->content[at] = '\0';

    return true;
}

//
//
// DATA STRUCTURES
//
//

// STACKS

#define Stack_PushN(first, node, next) \
    ((node)->next = (first), (first) = (node))

#define StackPopN(first, next) \
    ((first) = (first)->next)

// QUEUES

#define Queue_PushN(first, last, node, next) ((first) == null ? \
    ((first) = (last) = (node), (node)->next = null) : \
    ((last)->next = (node), (last) = (node), (node)->next = null))

#define Queue_PopN(first, last, next) ((first) == (last) ? \
    (first) = (last) = null : \
    (first) = (first)->next))

#define Queue_Push(first, last, node) Queue_PushN(first, last, node, next)
#define Queue_Pop(first, last) Queue_PopN(first, last, next)

// DOUBLE LINKED LISTS

#define DLL_PushBack(first, last, node) DLL_PushBackNP(first, last, node, next, prev)
#define DLL_PushFront(first, last, node) DLL_PushFrontNP(first, last, node, next, prev)
#define DLL_InsertAfter(first, last, refNode, node) DLL_InsertAfterNP(first, last, refNode, node, next, prev)
#define DLL_InsertBefore(first, last, refNode, node) DLL_InsertBeforeNP(first, last, refNode, node, next, prev)
#define DLL_Remove(first, last, node) DLL_RemoveNP(first, last, node, next, prev)

#define DLL_PushBackNP(first, last, node, next, prev) \
    ((first) == null ? \
        ((first) = (last) = (node), (node)->next = (node)->prev = null) : \
        ((last)->next = (node), (node)->prev = (last), (last) = (node), (node)->next = null))

#define DLL_PushFrontNP(first, last, node, next, prev) \
    DLL_PushBackNP(last, first, node, prev, next)

#define DLL_InsertAfterNP(first, last, refNode, node, next, prev) \
    (((last) == (refNode)) ? \
        DLL_PushBackNP(first, last, node, next, prev) : \
        ((node)->prev = (refNode), (node)->next = (refNode)->next, (refNode)->next->prev = (node), (refNode)->next = (node)))

#define DLL_InsertBeforeNP(first, last, refNode, node, next, prev) \
    DLL_InsertAfterNP(last, first, refNode, node, prev, next)

#define DLL_RemoveFirstNP(first, last, next, prev) \
    (((first) == (last)) ? \
        (first) = (last) = null : \
        ((first) = (first)->next, (first)->prev = null))

#define DLL_RemoveLastNP(first, last, next, prev) \
    DLL_RemoveFirstNP(last, first, prev, next)

#define DLL_RemoveNP(first, last, node, next, prev) \
    (((first) == (node)) ? \
        DLL_RemoveFirstNP(first, last, next, prev) : \
        ((last) == (node)) ? \
            DLL_RemoveLastNP(first, last, next, prev) : \
            ((node)->next->prev = (node)->prev, (node)->prev->next = (node)->next))

#if 0

struct Employee
{
    String8_View name;
    struct Employee *prev, *next;
};

struct Employee_List
{
    Employee *first_employee, *last_employee;
};

function void
dll_demo()
{
    Arena arena = Arena_Alloc(0, 0);

    Employee_List *list = PushStruct(&arena, Employee_List);

    Employee *bob = PushStruct(&arena, Employee);
    bob->name = S("Bob");

    Employee *jeff = PushStruct(&arena, Employee);
    jeff->name = S("Jeff");

    Employee *karla = PushStruct(&arena, Employee);
    karla->name = S("Karla");

    Employee *yamal = PushStruct(&arena, Employee);
    yamal->name = S("Yamal");

    Employee *nico = PushStruct(&arena, Employee);
    nico->name = S("Nico");

    DLL_PushBack(list->first_employee, list->last_employee, bob);
    DLL_PushBack(list->first_employee, list->last_employee, karla);
    DLL_PushBack(list->first_employee, list->last_employee, yamal);
    // DLL_InsertAfter(list->first_employee, list->last_employee, bob, jeff);
    DLL_InsertBefore(list->first_employee, list->last_employee, karla, jeff);
    DLL_PushFront(list->first_employee, list->last_employee, nico);

    DLL_Remove(list->first_employee, list->last_employee, karla);

    Employee *it = list->first_employee;
    while(it)
    {
        (void *)0;
        it = it->next;
    }

    Arena_Release(&arena);
}

#endif


//
//
// BUMP ARRAYS
//
//

#define _Array_Header_ struct { USize count; USize cap; }

typedef _Array_Header_ Array_Header;

#define Array_Header_Cast(a) ((Array_Header *)&(a))
#define Array_Item_Size(a)   (sizeof(*(a).v))

#define Array_Declare(type, name) struct name { _Array_Header_; type *v; }

function void *
Array_Grow(Arena *arena, Array_Header *header, void *array, USize item_size, USize count, B8 clear_to_zero)
{
    USize new_count = header->count + count;

    if(new_count > header->cap)
    {
        USize new_cap = header->cap != 0 ? header->cap : 1;
        while(new_cap < new_count)
        {
            Assertion(new_cap <= USize_Max / 2);
            new_cap *= 2;
        }

        Assertion(item_size <= USize_Max / new_cap);
        void *new_array = Arena_Push(arena, item_size * new_cap, 0);
        Platform_MemCopy(new_array, array, header->count * item_size);
    
        if(clear_to_zero)
        {
            Platform_MemZero((U8 *)new_array + header->count * item_size, count * item_size);
        }
    
        header->cap = new_cap;
        array = new_array;
    }
    else
    {
        if(clear_to_zero)
        {
            Platform_MemZero((U8 *)array + header->count * item_size, count * item_size);
        }
    }

    return array;
}

function void
Array_Shift(Array_Header *header, void *array, USize item_size, USize from_index)
{
    Assertion(header->count >= from_index);

    Platform_MemCopyBack((U8 *)array + (from_index + 1) * item_size, (U8 *)array + from_index * item_size, (header->count - from_index) * item_size);
}

#define Array_Header_Copy(a, result)  \
    ((result).count = (a).count, \
    (result).cap = (a).cap, \
    (result).v = (a).v)

#define Array_PushV(arena, a, value, v) \
    (*((void **)&(a).v) = Array_Grow((arena), Array_Header_Cast(a), (a).v, Array_Item_Size(a), 1, false), \
    (a).v[(a).count++] = (value))

#define Array_Push(arena, a, value) Array_PushV((arena), (a), (value), v)

#define Array_Add(arena, a, n) \
    (*((void **)&(a).v) = Array_Grow((arena), Array_Header_Cast(a), (a).v, Array_Item_Size(a), (n), false), \
    (a).count += (n), \
    &(a).v[(a).count - (n)])

#define Array_AddClear(arena, a, n) \
    ((a).v = Array_Grow((arena), Array_Header_Cast(a), (a).v, Array_Item_Size(a), (n), true), \
    (a).count += (n), \
    &(a).v[(a).count - (n)])

#define Array_ReserveV(arena, a, n, v) \
    (*(void **)&(a).v = Array_Grow((arena), Array_Header_Cast(a), (a).v, Array_Item_Size(a), (n), false))

#define Array_Reserve(arena, a, n) Array_ReserveV((arena), (a), (n), v)

#define Array_Insert(arena, a, i, value) \
    (*((void **)&(a).v) = Array_Grow((arena), Array_Header_Cast(a), (a).v, Array_Item_Size(a), 1, false), \
    Array_Shift(Array_Header_Cast(a), (a).v, Array_Item_Size(a), i), \
    (a).count += 1, \
    (a).v[(i)] = value)

#define Array_Remove(a, i, n) \
    (Assertion((i) <= (a).count && (n) <= (a).count - (i)), \
    Platform_MemCopy((a).v + (i), (a).v + (i) + (n), Array_Item_Size(a) * ((a).count - (i) - (n))), \
    (a).count -= (n))

#define Array_Clear(a) Platform_MemZero((a).v, Array_Item_Size(a) * (a).count)

#define Array_Clone(arena, a, result) \
    ((result).count = (a).count, \
    Array_Reserve((arena), (result), (a).cap), \
    Platform_MemCopy((result).v, (a).v, Array_Item_Size(result) * (result).count))

#if 0

//struct Array_F32{ _Array_Header_; F32 *v; };
Array_Declare(F32, Array_F32);

function void
bump_array_demo()
{
    Arena arena = Arena_Alloc(0, 0);
    //Arena xx;
    //Platform_MemCopyBack(&xx, &arena, sizeof(arena));

    Array_F32 floats = {};
    Array_Reserve(&arena, floats, 128);
    Array_Push(&arena, floats, 3.6);
    Array_Add(&arena, floats, 10);
    Array_Insert(&arena, floats, 0, 4.8f);
    Array_Insert(&arena, floats, 1, 1.5f);
    Array_Insert(&arena, floats, 3, 6.7f);
    Array_Insert(&arena, floats, 2, 13.f);

    for(USize i = 0; i < floats.count; ++i)
    {
        F32 print_val = floats.v[i];
    }
    // 4.8f, 1.5f, 13.0f, 3.6f, 6.7f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0


    Arena_Release(&arena);
}
#endif

