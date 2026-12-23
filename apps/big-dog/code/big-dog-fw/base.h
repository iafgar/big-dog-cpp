#pragma once

#include <windows.h> // VirtualAlloc(), VirtualFree()
#include <stdio.h>   // printf()
#include <stdarg.h>  // va_list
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
// (which main.cpp redirects to app_log.txt) and to the debugger output.
// Definitions live after the string buffer implementation (they use PushV).
function void Assertion_ShowDialog(const char *file, const char *func, int line, const char *expr);
function void Assertion_ShowDialogF(const char *file, const char *func, int line, const char *expr, const char *fmt, ...);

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

typedef U32 Codepoint;
typedef Codepoint UTF8Decoded;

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

static_assert(sizeof(Codepoint) == 4, "Codepoint size must be 4.");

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
Hash_SplitMix64(U64 x)
{
	Hash z = x + 0x9e3779b97f4a7c15;
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
	z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
	return z ^ (z >> 31);
}

function Hash
Hash_Murmur3Fmix64(U64 x)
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

struct ArenaTemp
{
    Arena *arena;
    USize pos;
    USize alignment;
};

function ArenaTemp
ArenaTemp_Begin(Arena *arena)
{
    ArenaTemp temp;
    temp.arena = arena;
    temp.pos = arena->pos;
    temp.alignment = arena->alignment;

    return temp;
}

function void
ArenaTemp_End(ArenaTemp *temp)
{
    Arena *arena = temp->arena;
    
    Assertion(arena != null);

    arena->pos = temp->pos;
    arena->alignment = temp->alignment;

    *temp = {};
}

//
//
// C STRINGS
//
//

function USize
String8_CStringLength(const char *str)
{
    if(!str)
    {
        return 0;
    }

    USize size = 0;
    while(str[size])
    {
        ++size;
    }
    return size;
}

//
//
// UTF-8 / UTF-16 LENGTH-BASED STRINGS
//
//

typedef struct String8
{
    U8 *data;
    USize len; // bytes, not codepoints.
} String8;

typedef struct String16
{
    U16 *data;
    USize len; // UTF-16 code units.
} String16;

typedef struct String8Buffer
{
    U8 *data;
    USize len;
    USize cap;
} String8Buffer;

typedef struct String8Iter
{
    USize next;   // byte offset of the next codepoint to decode.
    Codepoint cp; // last decoded codepoint.
} String8Iter;

#ifdef __cplusplus
    #define S(str) String8{ (U8 *)(str), sizeof(str) - 1 }
    #define SW(str) String16{ (U16 *)(str), sizeof(str) / sizeof((str)[0]) - 1 }
#else
    #define S(str) ((String8){ .data = (U8 *)(str), .len = sizeof(str) - 1 })
    #define SW(str) ((String16){ .data = (U16 *)(str), .len = sizeof(str) / sizeof((str)[0]) - 1 })
#endif

function String8
String8_FromCString(const char *str)
{
    String8 result;
    result.data = (U8 *)str;
    result.len = str ? String8_CStringLength(str) : 0;
    return result;
}

function String8
String8_Alloc(Arena *arena, const char *src, USize len)
{
    String8 str = {};
    if(len == 0)
    {
        return str;
    }

    str.data = (U8 *)Arena_PushCopy(arena, (void *)src, len, 0);
    str.len = len;
    return str;
}

function String8
String8_Clone(Arena *arena, String8 src)
{
    String8 str = {};
    if(src.len == 0)
    {
        return str;
    }

    str.data = (U8 *)Arena_PushCopy(arena, src.data, src.len, 0);
    str.len = src.len;
    return str;
}

function B8
String8_Equal(String8 str1, String8 str2)
{
    if(str1.len != str2.len)
    {
        return false;
    }

    if(str1.len == 0)
    {
        return true;
    }

    if(!str1.data || !str2.data)
    {
        return false;
    }

    for(USize i = 0; i < str1.len; ++i)
    {
        if(str1.data[i] != str2.data[i])
        {
            return false;
        }
    }

    return true;
}

function Hash
String8_Hash(String8 str)
{
    Hash h = Hash_Mem(str.data, str.len, 0);
    return h;
}

function String8
String8_Skip(String8 str, USize amount)
{
    if(amount > str.len) amount = str.len;
    str.data += amount;
    str.len -= amount;
    return str;
}

function String8
String8_Prefix(String8 str, USize amount)
{
    if(amount < str.len) str.len = amount;
    return str;
}

// returns str.len if the needle is not found.
function USize
String8_Find(String8 str, String8 needle, USize start)
{
    if(needle.len == 0 || needle.len > str.len || start > str.len)
    {
        return str.len;
    }

    for(USize i = start; i + needle.len <= str.len; ++i)
    {
        B8 match = true;
        for(USize j = 0; j < needle.len; ++j)
        {
            if(str.data[i + j] != needle.data[j])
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

    return str.len;
}

// clones str and guarantees a null terminator (useful for C APIs).
function String8
String8_CloneZ(Arena *arena, String8 src)
{
    String8 result = {};
    U8 *mem = (U8 *)Arena_PushZero(arena, src.len + 1, 0);
    if(src.len && src.data)
    {
        Platform_MemCopy(mem, src.data, src.len);
    }
    result.data = mem;
    result.len = src.len;
    return result;
}

//
// UTF-8 ITERATION (length-bounded; no null terminator required)
//

function USize
String8_ByteCountForLead(U8 lead)
{
    if(lead < 0x80) return 1;
    if((lead & 0xE0) == 0xC0) return 2;
    if((lead & 0xF0) == 0xE0) return 3;
    if((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

// strict decode: returns false for invalid sequences. on success *cp_out and
// *size_out describe the decoded codepoint.
function B8
String8_DecodeAtEx(String8 str, USize at, Codepoint *cp_out, USize *size_out)
{
    if(cp_out) *cp_out = 0;
    if(size_out) *size_out = 0;

    if(at >= str.len || !str.data)
    {
        return false;
    }

    U8 lead = str.data[at];

    if(lead < 0x80)
    {
        if(cp_out) *cp_out = lead;
        if(size_out) *size_out = 1;
        return true;
    }

    USize size = String8_ByteCountForLead(lead);

    // stray continuation bytes and invalid lead bytes.
    if(size == 1 || (lead & 0xC0) == 0x80)
    {
        if(cp_out) *cp_out = 0xFFFD;
        if(size_out) *size_out = 1;
        return false;
    }

    if(at + size > str.len)
    {
        if(cp_out) *cp_out = 0xFFFD;
        if(size_out) *size_out = 1;
        return false;
    }

    Codepoint cp = lead & (size == 2 ? 0x1F : (size == 3 ? 0x0F : 0x07));

    for(USize i = 1; i < size; ++i)
    {
        U8 b = str.data[at + i];
        if((b & 0xC0) != 0x80)
        {
            if(cp_out) *cp_out = 0xFFFD;
            if(size_out) *size_out = 1;
            return false;
        }
        cp = (cp << 6) | (b & 0x3F);
    }

    // reject overlong encodings, surrogates and out-of-range codepoints.
    if((size == 2 && cp < 0x80) ||
       (size == 3 && cp < 0x800) ||
       (size == 4 && cp < 0x10000) ||
       cp > 0x10FFFF ||
       (cp >= 0xD800 && cp <= 0xDFFF))
    {
        if(cp_out) *cp_out = 0xFFFD;
        if(size_out) *size_out = 1;
        return false;
    }

    if(cp_out) *cp_out = cp;
    if(size_out) *size_out = size;
    return true;
}

// lenient decode: invalid sequences become U+FFFD and consume one byte.
// decodes the codepoint starting at 'at'; *size_out gets its byte length.
function Codepoint
String8_DecodeAt(String8 str, USize at, USize *size_out)
{
    if(at >= str.len)
    {
        if(size_out) *size_out = 0;
        return 0;
    }

    Codepoint cp = 0;
    USize size = 0;
    if(!String8_DecodeAtEx(str, at, &cp, &size))
    {
        cp = 0xFFFD;
        size = 1;
    }

    if(size_out) *size_out = size;
    return cp;
}

function B8
String8_NextCodepoint(String8 str, String8Iter *it)
{
    if(!it || it->next >= str.len)
    {
        if(it) it->cp = 0;
        return false;
    }

    USize size = 0;
    it->cp = String8_DecodeAt(str, it->next, &size);
    if(size == 0) size = 1;
    it->next += size;
    if(it->next > str.len) it->next = str.len;
    return true;
}

// byte offset immediately after the codepoint starting at 'at'.
function USize
String8_NextOffset(String8 str, USize at)
{
    if(at >= str.len) return str.len;
    USize size = 0;
    String8_DecodeAt(str, at, &size);
    if(size == 0) size = 1;
    at += size;
    return at > str.len ? str.len : at;
}

// byte offset of the codepoint before 'at'.
function USize
String8_PrevOffset(String8 str, USize at)
{
    if(at == 0) return 0;
    if(at > str.len) at = str.len;

    at -= 1;
    while(at > 0 && (str.data[at] & 0xC0) == 0x80)
    {
        at -= 1;
    }
    return at;
}

function B8
String8_CpIsSpace(Codepoint cp)
{
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r';
}

function B8
String8_CpIsWord(Codepoint cp)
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
String8_NextWord(String8 str, USize at)
{
    if(at > str.len) at = str.len;

    // skip whitespace
    while(at < str.len)
    {
        USize size = 0;
        Codepoint cp = String8_DecodeAt(str, at, &size);
        if(!String8_CpIsSpace(cp)) break;
        at += size;
    }

    if(at >= str.len)
    {
        return str.len;
    }

    USize size = 0;
    B8 word = String8_CpIsWord(String8_DecodeAt(str, at, &size));

    while(at < str.len)
    {
        Codepoint cp = String8_DecodeAt(str, at, &size);

        if(word ? !String8_CpIsWord(cp) : (String8_CpIsSpace(cp) || String8_CpIsWord(cp)))
        {
            break;
        }

        at += size;
    }

    return at;
}

// start of the word before 'at' (like ctrl+left / ctrl+backspace).
function USize
String8_PrevWord(String8 str, USize at)
{
    if(at > str.len) at = str.len;

    // skip whitespace backwards
    while(at > 0)
    {
        USize size = 0;
        Codepoint cp = String8_DecodeAt(str, String8_PrevOffset(str, at), &size);
        if(!String8_CpIsSpace(cp)) break;
        at = String8_PrevOffset(str, at);
    }

    if(at == 0)
    {
        return 0;
    }

    USize size = 0;
    B8 word = String8_CpIsWord(String8_DecodeAt(str, String8_PrevOffset(str, at), &size));

    while(at > 0)
    {
        USize prev = String8_PrevOffset(str, at);
        Codepoint cp = String8_DecodeAt(str, prev, &size);

        if(word ? !String8_CpIsWord(cp) : (String8_CpIsSpace(cp) || String8_CpIsWord(cp)))
        {
            break;
        }

        at = prev;
    }

    return at;
}

function USize
String8_LineStart(String8 str, USize at)
{
    if(at > str.len) at = str.len;

    while(at > 0 && str.data[at - 1] != '\n')
    {
        at -= 1;
    }
    return at;
}

// index of the '\n' that ends the line, or str.len
function USize
String8_LineEnd(String8 str, USize at)
{
    if(at >= str.len) return str.len;

    while(at < str.len && str.data[at] != '\n')
    {
        at += 1;
    }
    return at;
}

function USize
String8_NextLine(String8 str, USize at)
{
    USize end = String8_LineEnd(str, at);
    return (end < str.len) ? end + 1 : str.len;
}

function USize
String8_PrevLine(String8 str, USize at)
{
    USize start = String8_LineStart(str, at);
    if(start == 0) return 0;
    return String8_LineStart(str, start - 1);
}

// number of codepoints between two offsets on the same line
function U32
String8_ColumnFromOffset(String8 str, USize line_start, USize at)
{
    if(at > str.len) at = str.len;

    U32 column = 0;
    USize i = line_start;

    while(i < at)
    {
        i = String8_NextOffset(str, i);
        column += 1;
    }
    return column;
}

function USize
String8_OffsetFromColumn(String8 str, USize line_start, U32 column)
{
    USize i = line_start;
    for(U32 c = 0; c < column && i < str.len && str.data[i] != '\n'; c += 1)
    {
        i = String8_NextOffset(str, i);
    }
    return i;
}

function USize
String8_EncodeCodepoint(Codepoint cp, U8 *out)
{
    if(cp >= 0xD800 && cp <= 0xDFFF)
    {
        return 0;
    }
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
// UTF-8 <-> UTF-16 CONVERSIONS (strict: invalid input fails)
//

function B8
String16_FromUTF8(Arena *arena, String8 src, String16 *out)
{
    if(!out) return false;
    *out = {};

    USize i = 0;
    USize units = 0;
    while(i < src.len)
    {
        Codepoint cp = 0;
        USize size = 0;
        if(!String8_DecodeAtEx(src, i, &cp, &size) || size == 0)
        {
            return false;
        }
        units += (cp > 0xFFFF) ? 2 : 1;
        i += size;
    }

    if(units == 0)
    {
        return true;
    }

    U16 *mem = (U16 *)Arena_Push(arena, units * sizeof(U16), 0);
    USize u = 0;
    i = 0;
    while(i < src.len)
    {
        Codepoint cp = 0;
        USize size = 0;
        String8_DecodeAtEx(src, i, &cp, &size);
        if(cp <= 0xFFFF)
        {
            mem[u++] = (U16)cp;
        }
        else
        {
            cp -= 0x10000;
            mem[u++] = (U16)(0xD800 + (cp >> 10));
            mem[u++] = (U16)(0xDC00 + (cp & 0x3FF));
        }
        i += size;
    }

    out->data = mem;
    out->len = units;
    return true;
}

function B8
String8_FromUTF16(Arena *arena, String16 src, String8 *out)
{
    if(!out) return false;
    *out = {};

    USize i = 0;
    USize bytes = 0;
    while(i < src.len)
    {
        U16 u = src.data[i++];
        Codepoint cp = 0;
        if(u >= 0xD800 && u <= 0xDBFF)
        {
            if(i >= src.len) return false;
            U16 lo = src.data[i];
            if(lo < 0xDC00 || lo > 0xDFFF) return false;
            i += 1;
            cp = 0x10000 + (((U32)(u - 0xD800)) << 10) + (lo - 0xDC00);
        }
        else if(u >= 0xDC00 && u <= 0xDFFF)
        {
            return false;
        }
        else
        {
            cp = u;
        }

        bytes += (cp <= 0x7F) ? 1 : (cp <= 0x7FF) ? 2 : (cp <= 0xFFFF) ? 3 : 4;
    }

    if(bytes == 0)
    {
        return true;
    }

    U8 *mem = (U8 *)Arena_Push(arena, bytes, 0);
    USize o = 0;
    i = 0;
    while(i < src.len)
    {
        U16 u = src.data[i++];
        Codepoint cp = 0;
        if(u >= 0xD800 && u <= 0xDBFF)
        {
            U16 lo = src.data[i++];
            cp = 0x10000 + (((U32)(u - 0xD800)) << 10) + (lo - 0xDC00);
        }
        else
        {
            cp = u;
        }
        o += String8_EncodeCodepoint(cp, mem + o);
    }

    out->data = mem;
    out->len = o;
    return true;
}

// strict conversion into a fixed caller buffer (no terminator written).
function B8
String8_FromUTF16Into(String16 src, U8 *dst, USize cap, USize *len_out)
{
    if(len_out) *len_out = 0;
    if(!dst) return false;

    USize i = 0;
    USize o = 0;
    while(i < src.len)
    {
        U16 u = src.data[i++];
        Codepoint cp = 0;
        if(u >= 0xD800 && u <= 0xDBFF)
        {
            if(i >= src.len) return false;
            U16 lo = src.data[i];
            if(lo < 0xDC00 || lo > 0xDFFF) return false;
            i += 1;
            cp = 0x10000 + (((U32)(u - 0xD800)) << 10) + (lo - 0xDC00);
        }
        else if(u >= 0xDC00 && u <= 0xDFFF)
        {
            return false;
        }
        else
        {
            cp = u;
        }

        U8 tmp[4];
        USize size = String8_EncodeCodepoint(cp, tmp);
        if(size == 0 || o + size > cap) return false;
        for(USize k = 0; k < size; ++k) dst[o + k] = tmp[k];
        o += size;
    }

    if(len_out) *len_out = o;
    return true;
}

//
// STRING BUFFER (length-based, always null terminated)
//

function String8Buffer
String8Buffer_Alloc(Arena *arena, USize cap)
{
    String8Buffer buffer = {};
    if(cap == 0) cap = 256;
    buffer.data = (U8 *)Arena_PushZero(arena, cap + 1, 0);
    buffer.len = 0;
    buffer.cap = cap;
    return buffer;
}

function String8Buffer
String8Buffer_Fixed(void *mem, USize cap)
{
    String8Buffer buffer = {};
    buffer.data = (U8 *)mem;
    buffer.len = 0;
    buffer.cap = cap;
    if(buffer.data && buffer.cap > 0)
    {
        buffer.data[0] = 0;
    }
    return buffer;
}

function B8
String8Buffer_Reserve(Arena *arena, String8Buffer *buffer, USize needed)
{
    if(!buffer) return false;

    if(needed <= buffer->cap)
    {
        if(buffer->data) buffer->data[buffer->len] = 0;
        return true;
    }

    if(!arena) return false;

    USize new_cap = buffer->cap ? buffer->cap : 256;
    while(new_cap < needed)
    {
        if(new_cap > USize_Max / 2)
        {
            new_cap = needed;
            break;
        }
        new_cap *= 2;
    }

    U8 *new_data = (U8 *)Arena_Push(arena, new_cap + 1, 0);
    if(buffer->len && buffer->data)
    {
        Platform_MemCopy(new_data, buffer->data, buffer->len);
    }
    new_data[buffer->len] = 0;

    buffer->data = new_data;
    buffer->cap = new_cap;
    return true;
}

function String8
String8Buffer_View(String8Buffer *buffer)
{
    String8 result = {};
    if(!buffer || !buffer->data) return result;

    if(buffer->len <= buffer->cap)
    {
        buffer->data[buffer->len] = 0;
    }
    result.data = buffer->data;
    result.len = buffer->len;
    return result;
}

function B8
String8Buffer_Set(String8Buffer *buffer, String8 text)
{
    if(!buffer || !buffer->data) return false;
    if(text.len > buffer->cap) return false;

    if(text.len && text.data)
    {
        Platform_MemCopy(buffer->data, text.data, text.len);
    }
    buffer->len = text.len;
    buffer->data[buffer->len] = 0;
    return true;
}

function B8
String8Buffer_Copy(String8Buffer *dst, String8Buffer *src)
{
    if(!dst || !src) return false;
    return String8Buffer_Set(dst, String8Buffer_View(src));
}

function B8
String8Buffer_Insert(String8Buffer *buffer, USize at, String8 text)
{
    if(!buffer || !buffer->data) return false;
    if(at > buffer->len) at = buffer->len;
    if(text.len == 0) return true;
    if(text.len > buffer->cap - buffer->len) return false;

    Platform_MemMove(buffer->data + at + text.len, buffer->data + at, buffer->len - at);
    if(text.data)
    {
        Platform_MemCopy(buffer->data + at, text.data, text.len);
    }
    else
    {
        Platform_MemZero(buffer->data + at, text.len);
    }
    buffer->len += text.len;
    buffer->data[buffer->len] = 0;
    return true;
}

function void
String8Buffer_Remove(String8Buffer *buffer, USize at, USize count)
{
    if(!buffer || !buffer->data) return;
    if(at >= buffer->len || count == 0) return;
    if(at + count > buffer->len) count = buffer->len - at;

    Platform_MemMove(buffer->data + at, buffer->data + at + count, buffer->len - at - count);
    buffer->len -= count;
    buffer->data[buffer->len] = 0;
}

function void
String8Buffer_Clear(String8Buffer *buffer)
{
    if(!buffer) return;
    buffer->len = 0;
    if(buffer->data && buffer->cap > 0) buffer->data[0] = 0;
}

function B8
String8Buffer_PushBytes(Arena *arena, String8Buffer *buffer, const void *src, USize len)
{
    if(!buffer) return false;
    if(len == 0)
    {
        if(buffer->data && buffer->len <= buffer->cap) buffer->data[buffer->len] = 0;
        return true;
    }
    if(len > USize_Max - buffer->len - 1) return false;

    if(!String8Buffer_Reserve(arena, buffer, buffer->len + len)) return false;

    if(src)
    {
        Platform_MemCopy(buffer->data + buffer->len, (void *)src, len);
    }
    else
    {
        Platform_MemZero(buffer->data + buffer->len, len);
    }
    buffer->len += len;
    buffer->data[buffer->len] = 0;
    return true;
}

function B8
String8Buffer_PushString(Arena *arena, String8Buffer *buffer, String8 text)
{
    return String8Buffer_PushBytes(arena, buffer, text.data, text.len);
}

function B8
String8Buffer_PushCString(Arena *arena, String8Buffer *buffer, const char *str)
{
    if(!str) return true;
    return String8Buffer_PushBytes(arena, buffer, str, String8_CStringLength(str));
}

function B8
String8Buffer_PushCodepoint(Arena *arena, String8Buffer *buffer, Codepoint cp)
{
    U8 bytes[4];
    USize size = String8_EncodeCodepoint(cp, bytes);
    if(size == 0) return false;
    return String8Buffer_PushBytes(arena, buffer, bytes, size);
}

function USize
String8_U64ToChars(U64 value, U32 base, B8 uppercase, char *out)
{
    const char *digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    char rev[65];
    USize n = 0;

    if(value == 0)
    {
        rev[n++] = '0';
    }
    while(value)
    {
        rev[n++] = digits[value % base];
        value /= base;
    }

    for(USize i = 0; i < n; ++i)
    {
        out[i] = rev[n - 1 - i];
    }
    return n;
}

// writes a padded field directly into the buffer. reserves capacity first so
// the operation is atomic.
function B8
String8Buffer_PushField(Arena *arena, String8Buffer *buffer, const char *text, USize len, U32 width, B8 zero_pad, B8 left_align)
{
    if(!buffer) return false;

    USize total = len < width ? width : len;
    if(total > USize_Max - buffer->len - 1) return false;
    if(!String8Buffer_Reserve(arena, buffer, buffer->len + total)) return false;

    USize pad = total - len;
    const char *sign = "";
    USize sign_len = 0;
    const char *body = text;
    USize body_len = len;

    if(zero_pad && !left_align && len > 0 && (text[0] == '-' || text[0] == '+'))
    {
        sign = text;
        sign_len = 1;
        body = text + 1;
        body_len = len - 1;
    }

    char pad_char = (zero_pad && !left_align) ? '0' : ' ';
    U8 *dst = buffer->data + buffer->len;

    if(left_align)
    {
        if(sign_len) { *dst++ = (U8)*sign; }
        if(body_len) { Platform_MemCopy(dst, (void *)body, body_len); dst += body_len; }
        if(pad) { Platform_MemSet(dst, ' ', pad); dst += pad; }
    }
    else if(pad_char == '0')
    {
        if(sign_len) { *dst++ = (U8)*sign; }
        if(pad) { Platform_MemSet(dst, '0', pad); dst += pad; }
        if(body_len) { Platform_MemCopy(dst, (void *)body, body_len); dst += body_len; }
    }
    else
    {
        if(pad) { Platform_MemSet(dst, ' ', pad); dst += pad; }
        if(sign_len) { *dst++ = (U8)*sign; }
        if(body_len) { Platform_MemCopy(dst, (void *)body, body_len); dst += body_len; }
    }

    buffer->len += total;
    buffer->data[buffer->len] = 0;
    return true;
}

function B8
String8Buffer_PushU64Padded(Arena *arena, String8Buffer *buffer, U64 value, U32 base, B8 uppercase, U32 width, B8 zero_pad, B8 left_align, U32 min_digits)
{
    char temp[65];
    USize len = String8_U64ToChars(value, base, uppercase, temp);

    // precision on integers acts as a minimum digit count.
    if(min_digits > len)
    {
        USize extra = min_digits - len;
        char padded[129];
        if(extra > 64) extra = 64;
        for(USize i = 0; i < extra; ++i) padded[i] = '0';
        for(USize i = 0; i < len; ++i) padded[extra + i] = temp[i];
        return String8Buffer_PushField(arena, buffer, padded, extra + len, width, zero_pad, left_align);
    }
    return String8Buffer_PushField(arena, buffer, temp, len, width, zero_pad, left_align);
}

function B8
String8Buffer_PushS64Padded(Arena *arena, String8Buffer *buffer, S64 value, U32 width, B8 zero_pad, B8 left_align, U32 min_digits)
{
    char temp[66];
    USize len = 0;
    U64 magnitude;
    if(value < 0)
    {
        temp[len++] = '-';
        magnitude = (U64)(-(value + 1)) + 1;
    }
    else
    {
        magnitude = (U64)value;
    }

    char digits[65];
    USize dlen = String8_U64ToChars(magnitude, 10, false, digits);

    if(min_digits > dlen)
    {
        USize extra = min_digits - dlen;
        if(extra > 64) extra = 64;
        for(USize i = 0; i < extra; ++i) temp[len++] = '0';
    }
    for(USize i = 0; i < dlen; ++i) temp[len++] = digits[i];

    return String8Buffer_PushField(arena, buffer, temp, len, width, zero_pad, left_align);
}

function B8
String8Buffer_PushU64(Arena *arena, String8Buffer *buffer, U64 value)
{
    return String8Buffer_PushU64Padded(arena, buffer, value, 10, false, 0, false, false, 0);
}

function B8
String8Buffer_PushU32(Arena *arena, String8Buffer *buffer, U32 value)
{
    return String8Buffer_PushU64(arena, buffer, (U64)value);
}

function B8
String8Buffer_PushU16(Arena *arena, String8Buffer *buffer, U16 value)
{
    return String8Buffer_PushU64(arena, buffer, (U64)value);
}

function B8
String8Buffer_PushU8(Arena *arena, String8Buffer *buffer, U8 value)
{
    return String8Buffer_PushU64(arena, buffer, (U64)value);
}

function B8
String8Buffer_PushS64(Arena *arena, String8Buffer *buffer, S64 value)
{
    return String8Buffer_PushS64Padded(arena, buffer, value, 0, false, false, 0);
}

function B8
String8Buffer_PushS32(Arena *arena, String8Buffer *buffer, S32 value)
{
    return String8Buffer_PushS64(arena, buffer, (S64)value);
}

function B8
String8Buffer_PushS16(Arena *arena, String8Buffer *buffer, S16 value)
{
    return String8Buffer_PushS64(arena, buffer, (S64)value);
}

function B8
String8Buffer_PushS8(Arena *arena, String8Buffer *buffer, S8 value)
{
    return String8Buffer_PushS64(arena, buffer, (S64)value);
}

function B8
String8Buffer_PushB8(Arena *arena, String8Buffer *buffer, B8 value)
{
    return String8Buffer_PushU64(arena, buffer, value ? 1 : 0);
}

// formats a float with an explicit number of decimals into temp.
function B8
String8_BuildFloat(F64 value, U32 precision, char *out, USize cap, USize *len_out)
{
    if(!out || cap == 0) return false;
    if(precision > 12) precision = 12;

    USize at = 0;

    if(value != value)
    {
        const char *nan = "nan";
        for(USize i = 0; i < 3; ++i) out[at++] = nan[i];
        out[at] = 0;
        if(len_out) *len_out = at;
        return true;
    }

    B8 neg = value < 0.0;
    F64 abs_value = neg ? -value : value;

    if(abs_value > 1.0e308)
    {
        if(neg) out[at++] = '-';
        const char *inf = "inf";
        for(USize i = 0; i < 3; ++i) out[at++] = inf[i];
        out[at] = 0;
        if(len_out) *len_out = at;
        return true;
    }

    if(neg && at + 1 < cap) out[at++] = '-';

    F64 int_part = floor(abs_value);
    F64 frac = abs_value - int_part;

    U64 scale = 1;
    for(U32 i = 0; i < precision; ++i) scale *= 10;

    U64 frac_digits = (U64)(frac * (F64)scale + 0.5);
    if(frac_digits >= scale)
    {
        int_part += 1.0;
        frac_digits -= scale;
    }

    // integer digits using powers of ten (works for doubles beyond U64 range).
    if(int_part == 0.0)
    {
        if(at + 1 >= cap) return false;
        out[at++] = '0';
    }
    else
    {
        F64 power = 1.0;
        while(power <= int_part / 10.0) power *= 10.0;

        while(power >= 1.0)
        {
            U32 digit = (U32)(int_part / power);
            if(digit > 9) digit = 9;
            int_part -= (F64)digit * power;

            if(at + 1 >= cap) return false;
            out[at++] = (char)('0' + digit);
            power /= 10.0;
        }
    }

    if(precision > 0)
    {
        if(at + 1 >= cap) return false;
        out[at++] = '.';

        U64 div = scale / 10;
        for(U32 i = 0; i < precision; ++i)
        {
            U32 digit = (U32)(frac_digits / div);
            if(digit > 9) digit = 9;
            frac_digits %= div;
            if(div > 1) div /= 10;

            if(at + 1 >= cap) return false;
            out[at++] = (char)('0' + digit);
        }
    }

    out[at] = 0;
    if(len_out) *len_out = at;
    return true;
}

function B8
String8Buffer_PushF64Padded(Arena *arena, String8Buffer *buffer, F64 value, U32 width, B8 zero_pad, B8 left_align, U32 precision)
{
    char temp[512];
    USize len = 0;
    if(!String8_BuildFloat(value, precision, temp, sizeof(temp), &len)) return false;
    return String8Buffer_PushField(arena, buffer, temp, len, width, zero_pad, left_align);
}

function B8
String8Buffer_PushF64(Arena *arena, String8Buffer *buffer, F64 value)
{
    return String8Buffer_PushF64Padded(arena, buffer, value, 0, false, false, 6);
}

function B8
String8Buffer_PushF32(Arena *arena, String8Buffer *buffer, F32 value)
{
    return String8Buffer_PushF64(arena, buffer, (F64)value);
}

//
// Printf-style formatting built on the pushes above (no vsnprintf).
// Supported: %% %c %s %.*s %d %i %u %x %X (with width/zero padding, ll/z),
// and %f (with precision and width). Unknown specifiers are emitted literally.
//

function B8
String8Buffer_PushVList(Arena *arena, String8Buffer *buffer, const char *fmt, va_list args)
{
    if(!fmt) return true;
    USize start_len = buffer ? buffer->len : 0;
    B8 ok = true;

    const char *at = fmt;
    while(*at)
    {
        if(*at != '%')
        {
            const char *start = at;
            while(*at && *at != '%') ++at;
            if(!String8Buffer_PushBytes(arena, buffer, start, (USize)(at - start))) ok = false;
            if(!ok) break;
            continue;
        }

        const char *spec_start = at++;
        if(*at == '%')
        {
            if(!String8Buffer_PushBytes(arena, buffer, "%", 1)) { ok = false; break; }
            ++at;
            continue;
        }

        B8 left_align = false;
        B8 zero_pad = false;
        U32 width = 0;
        B8 has_precision = false;
        U32 precision = 0;

        // flags
        for(;;)
        {
            if(*at == '-') { left_align = true; ++at; }
            else if(*at == '0') { zero_pad = true; ++at; }
            else if(*at == '+') { ++at; } // sign flag ignored for now
            else break;
        }

        // width
        while(*at >= '0' && *at <= '9')
        {
            width = width * 10 + (U32)(*at - '0');
            ++at;
        }

        // precision
        if(*at == '.')
        {
            ++at;
            has_precision = true;
            if(*at == '*')
            {
                int p = va_arg(args, int);
                precision = p < 0 ? 0 : (U32)p;
                if(p < 0) has_precision = false;
                ++at;
            }
            else
            {
                while(*at >= '0' && *at <= '9')
                {
                    precision = precision * 10 + (U32)(*at - '0');
                    ++at;
                }
            }
        }

        // length modifier
        U32 length = 0; // 0=int, 1=ll, 2=z
        if(*at == 'l')
        {
            ++at;
            if(*at == 'l')
            {
                ++at;
                length = 1;
            }
        }
        else if(*at == 'z')
        {
            ++at;
            length = 2;
        }

        int spec = *at;
        if(!spec)
        {
            if(!String8Buffer_PushBytes(arena, buffer, spec_start, (USize)(at - spec_start))) { ok = false; }
            break;
        }
        ++at;

        switch(spec)
        {
            case 'c':
            {
                char c = (char)va_arg(args, int);
                B8 success = String8Buffer_PushField(arena, buffer, &c, 1, width, false, left_align);
                if(!success) { ok = false; break; }
            } break;

            case 's':
            {
                const char *s = va_arg(args, const char *);
                if(!s) s = "(null)";
                USize len = String8_CStringLength(s);
                if(has_precision && len > precision) len = precision;
                if(!String8Buffer_PushField(arena, buffer, s, len, width, false, left_align)) { ok = false; }
            } break;

            case 'd':
            case 'i':
            {
                S64 value = 0;
                if(length == 1) value = va_arg(args, long long);
                else if(length == 2) value = (S64)va_arg(args, ptrdiff_t);
                else value = (S64)va_arg(args, int);
                U32 min_digits = has_precision ? precision : 0;
                if(!String8Buffer_PushS64Padded(arena, buffer, value, width, zero_pad, left_align, min_digits)) { ok = false; }
            } break;

            case 'u':
            case 'x':
            case 'X':
            {
                U64 value = 0;
                if(length == 1) value = va_arg(args, unsigned long long);
                else if(length == 2) value = (U64)va_arg(args, USize);
                else value = (U64)va_arg(args, unsigned int);
                U32 base = (spec == 'u') ? 10 : 16;
                B8 upper = (spec == 'X');
                U32 min_digits = has_precision ? precision : 0;
                if(!String8Buffer_PushU64Padded(arena, buffer, value, base, upper, width, zero_pad, left_align, min_digits)) { ok = false; }
            } break;

            case 'f':
            case 'F':
            {
                F64 value = va_arg(args, double);
                U32 decimals = has_precision ? precision : 6;
                if(!String8Buffer_PushF64Padded(arena, buffer, value, width, zero_pad, left_align, decimals)) { ok = false; }
            } break;

            default:
            {
                // safe fallback: emit the raw specifier text and keep going.
                if(!String8Buffer_PushBytes(arena, buffer, spec_start, (USize)(at - spec_start))) { ok = false; }
            } break;
        }

        if(!ok) break;
    }

    if(!ok && buffer)
    {
        // roll back to the state before this call.
        buffer->len = start_len;
        if(buffer->data && buffer->len <= buffer->cap) buffer->data[buffer->len] = 0;
    }
    return ok;
}

function B8
String8Buffer_PushV(Arena *arena, String8Buffer *buffer, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    B8 result = String8Buffer_PushVList(arena, buffer, fmt, args);
    va_end(args);
    return result;
}

function String8
String8_FormatV(Arena *arena, const char *fmt, va_list args)
{
    String8Buffer buffer = String8Buffer_Alloc(arena, 0);
    String8Buffer_PushVList(arena, &buffer, fmt, args);
    return String8Buffer_View(&buffer);
}

function String8
String8_Format(Arena *arena, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    String8 result = String8_FormatV(arena, fmt, args);
    va_end(args);
    return result;
}

//
//
// ERRORS AND LOGGING
//
//

typedef enum LogLevel
{
    LogLevel_Info,
    LogLevel_Warn,
    LogLevel_Error,
} LogLevel;

typedef U32 ErrorCode;
typedef enum ErrorFacility
{
    ErrorFacility_Base,
    ErrorFacility_Platform,
    ErrorFacility_Text,
    ErrorFacility_D3D11,
    ErrorFacility_UI,
} ErrorFacility;

#define ErrorCode_Make(facility, index) ((((ErrorCode)(facility)) << 16) | (ErrorCode)(index))

global_var const ErrorCode ErrorCode_Ok = 0;
global_var const ErrorCode ErrorCode_InvalidArgument = ErrorCode_Make(ErrorFacility_Base, 1);
global_var const ErrorCode ErrorCode_OutOfMemory = ErrorCode_Make(ErrorFacility_Base, 2);
global_var const ErrorCode ErrorCode_ConversionFailed = ErrorCode_Make(ErrorFacility_Base, 3);

global_var const ErrorCode ErrorCode_Platform_FileNotFound = ErrorCode_Make(ErrorFacility_Platform, 1);
global_var const ErrorCode ErrorCode_Platform_FileOpen = ErrorCode_Make(ErrorFacility_Platform, 2);
global_var const ErrorCode ErrorCode_Platform_FileRead = ErrorCode_Make(ErrorFacility_Platform, 3);
global_var const ErrorCode ErrorCode_Platform_FileWrite = ErrorCode_Make(ErrorFacility_Platform, 4);
global_var const ErrorCode ErrorCode_Platform_Clipboard = ErrorCode_Make(ErrorFacility_Platform, 5);
global_var const ErrorCode ErrorCode_Platform_AssetLoad = ErrorCode_Make(ErrorFacility_Platform, 6);
global_var const ErrorCode ErrorCode_Platform_AssetDecode = ErrorCode_Make(ErrorFacility_Platform, 7);
global_var const ErrorCode ErrorCode_Platform_Window = ErrorCode_Make(ErrorFacility_Platform, 8);

global_var const ErrorCode ErrorCode_Text_InvalidUtf8 = ErrorCode_Make(ErrorFacility_Text, 1);
global_var const ErrorCode ErrorCode_Text_InvalidUtf16 = ErrorCode_Make(ErrorFacility_Text, 2);
global_var const ErrorCode ErrorCode_Text_UnknownEncoding = ErrorCode_Make(ErrorFacility_Text, 3);
global_var const ErrorCode ErrorCode_Text_AmbiguousEncoding = ErrorCode_Make(ErrorFacility_Text, 4);

global_var const ErrorCode ErrorCode_D3D11_CreateDevice = ErrorCode_Make(ErrorFacility_D3D11, 1);
global_var const ErrorCode ErrorCode_D3D11_CreateSwapChain = ErrorCode_Make(ErrorFacility_D3D11, 2);
global_var const ErrorCode ErrorCode_D3D11_CreateDisplayTarget = ErrorCode_Make(ErrorFacility_D3D11, 3);
global_var const ErrorCode ErrorCode_D3D11_CreateInternalTarget = ErrorCode_Make(ErrorFacility_D3D11, 4);
global_var const ErrorCode ErrorCode_D3D11_CompileShader = ErrorCode_Make(ErrorFacility_D3D11, 5);
global_var const ErrorCode ErrorCode_D3D11_CreatePipeline = ErrorCode_Make(ErrorFacility_D3D11, 6);
global_var const ErrorCode ErrorCode_D3D11_CreateResource = ErrorCode_Make(ErrorFacility_D3D11, 7);
global_var const ErrorCode ErrorCode_D3D11_Map = ErrorCode_Make(ErrorFacility_D3D11, 8);
global_var const ErrorCode ErrorCode_D3D11_Resize = ErrorCode_Make(ErrorFacility_D3D11, 9);
global_var const ErrorCode ErrorCode_D3D11_DeviceLost = ErrorCode_Make(ErrorFacility_D3D11, 10);
global_var const ErrorCode ErrorCode_D3D11_Present = ErrorCode_Make(ErrorFacility_D3D11, 11);

typedef enum ErrorNativeKind
{
    ErrorNativeKind_None,
    ErrorNativeKind_Win32,
    ErrorNativeKind_HRESULT,
} ErrorNativeKind;

typedef struct ErrorStatus
{
    ErrorCode code;             // 0 == ok
    U32 native_code;            // HRESULT / Win32 DWORD if native_kind != None
    ErrorNativeKind native_kind;
    USize message_len;
    char message[1024];
} ErrorStatus;

// implemented by the platform layer (main.cpp)
function void Platform_LogWrite(LogLevel level, String8 message);
function void Platform_ErrorDialog(String8 title, String8 message);

function B8
ErrorStatus_IsNone(const ErrorStatus *err)
{
    return !err || err->code == ErrorCode_Ok;
}

function void
ErrorStatus_Clear(ErrorStatus *err)
{
    if(err) *err = {};
}

function String8
ErrorStatus_Message(ErrorStatus *err)
{
    String8 result = {};
    if(!err) return result;
    result.data = (U8 *)err->message;
    result.len = err->message_len;
    return result;
}

function void
ErrorStatus_AppendBytes(ErrorStatus *err, const char *text, USize len)
{
    if(!err || !text) return;

    USize cap = sizeof(err->message) - 1;
    USize remaining = len;
    while(remaining > 0 && err->message_len < cap)
    {
        err->message[err->message_len++] = *text++;
        remaining -= 1;
    }

    if(remaining > 0 && cap >= 3)
    {
        err->message[cap - 3] = '.';
        err->message[cap - 2] = '.';
        err->message[cap - 1] = '.';
        err->message_len = cap;
    }
    err->message[err->message_len] = 0;
}

function void
ErrorStatus_AppendV(ErrorStatus *err, const char *fmt, va_list args)
{
    if(!err || !fmt) return;

    char temp[2048];
    String8Buffer temp_buf = String8Buffer_Fixed(temp, sizeof(temp) - 1);
    if(!String8Buffer_PushVList(null, &temp_buf, fmt, args))
    {
        USize len = String8_CStringLength(fmt);
        if(len > sizeof(temp) - 1) len = sizeof(temp) - 1;
        Platform_MemCopy(temp, (void *)fmt, len);
        temp[len] = 0;
        temp_buf.len = len;
    }
    ErrorStatus_AppendBytes(err, temp, temp_buf.len);
}

function void
ErrorStatus_SetNativeV(ErrorStatus *err, ErrorCode code, ErrorNativeKind kind, U32 native_code, const char *fmt, va_list args)
{
    if(!err) return;
    if(err->code != ErrorCode_Ok) return; // sticky root cause

    err->code = code;
    err->native_kind = kind;
    err->native_code = native_code;
    err->message_len = 0;
    err->message[0] = 0;
    ErrorStatus_AppendV(err, fmt, args);
}

function void
ErrorStatus_Set(ErrorStatus *err, ErrorCode code, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    ErrorStatus_SetNativeV(err, code, ErrorNativeKind_None, 0, fmt, args);
    va_end(args);
}

function void
ErrorStatus_SetWin32(ErrorStatus *err, ErrorCode code, U32 win32_error, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    ErrorStatus_SetNativeV(err, code, ErrorNativeKind_Win32, win32_error, fmt, args);
    va_end(args);
}

function void
ErrorStatus_SetHRESULT(ErrorStatus *err, ErrorCode code, S32 hr, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    ErrorStatus_SetNativeV(err, code, ErrorNativeKind_HRESULT, (U32)hr, fmt, args);
    va_end(args);
}

function void
ErrorStatus_AddContextV(ErrorStatus *err, const char *fmt, va_list args)
{
    if(!err || err->code == ErrorCode_Ok) return;
    ErrorStatus_AppendBytes(err, " -> ", 4);
    ErrorStatus_AppendV(err, fmt, args);
}

function void
ErrorStatus_AddContext(ErrorStatus *err, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    ErrorStatus_AddContextV(err, fmt, args);
    va_end(args);
}

function void
Log_Write(LogLevel level, String8 message)
{
    Platform_LogWrite(level, message);
}

function void
Log_WriteF(LogLevel level, const char *fmt, ...)
{
    char temp[2048];
    String8Buffer buf = String8Buffer_Fixed(temp, sizeof(temp) - 1);

    va_list args;
    va_start(args, fmt);
    if(!String8Buffer_PushVList(null, &buf, fmt, args))
    {
        USize len = String8_CStringLength(fmt);
        if(len > sizeof(temp) - 1) len = sizeof(temp) - 1;
        Platform_MemCopy(temp, (void *)fmt, len);
        buf.len = len;
        temp[len] = 0;
    }
    va_end(args);

    String8 message = {buf.data, buf.len};
    Platform_LogWrite(level, message);
}

function void
ErrorStatus_Report(ErrorStatus *err)
{
    if(!err || err->code == ErrorCode_Ok) return;

    char line[3072];
    String8Buffer buf = String8Buffer_Fixed(line, sizeof(line) - 1);

    if(err->native_kind != ErrorNativeKind_None && err->native_code != 0)
    {
        String8Buffer_PushV(null, &buf, "[error 0x%08X native 0x%08X] ",
                            (U32)err->code, err->native_code);
    }
    else
    {
        String8Buffer_PushV(null, &buf, "[error 0x%08X] ", (U32)err->code);
    }

    if(err->message_len > 0)
    {
        String8Buffer_PushBytes(null, &buf, err->message, err->message_len);
    }
    else
    {
        String8Buffer_PushCString(null, &buf, "(no description)");
    }

    if(err->native_kind != ErrorNativeKind_None && err->native_code != 0)
    {
        WCHAR os_text[512];
        DWORD os_len = FormatMessageW(
            FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            null, err->native_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            os_text, ArrayCount(os_text), null);
        while(os_len > 0 && (os_text[os_len - 1] == '\r' || os_text[os_len - 1] == '\n'))
        {
            os_len -= 1;
        }

        if(os_len > 0)
        {
            U8 os_utf8[1024];
            USize utf8_len = 0;
            String16 os16 = {(U16 *)os_text, (USize)os_len};
            if(String8_FromUTF16Into(os16, os_utf8, sizeof(os_utf8), &utf8_len))
            {
                String8Buffer_PushCString(null, &buf, " (os: ");
                String8Buffer_PushBytes(null, &buf, os_utf8, utf8_len);
                String8Buffer_PushCString(null, &buf, ")");
            }
        }
    }

    Log_Write(LogLevel_Error, String8{buf.data, buf.len});
}

#if !APP_CONSOLE

function void
Assertion_ShowDialogV(const char *file, const char *func, int line, const char *expr, const char *detail)
{
    char message[4096];
    String8Buffer buf = String8Buffer_Fixed(message, sizeof(message) - 1);

    String8Buffer_PushV(null, &buf,
        "[ASSERTION FAILED]\n\n"
        "Expression: %s\n"
        "Location:   %s:%d\n"
        "Function:   %s\n",
        expr, file, line, func);

    if(detail && detail[0] != '\0')
    {
        String8Buffer_PushV(null, &buf, "\n%s", detail);
    }

    String8 message_text = {buf.data, buf.len};
    Platform_LogWrite(LogLevel_Error, message_text);
    Platform_ErrorDialog(S("Assertion failed"), message_text);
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
    String8Buffer buf = String8Buffer_Fixed(detail, sizeof(detail) - 1);

    va_list args;
    va_start(args, fmt);
    String8Buffer_PushVList(null, &buf, fmt, args);
    va_end(args);

    Assertion_ShowDialogV(file, func, line, expr, detail);
}

#endif

// implemented by the platform layer (main.cpp)
function String8 Platform_ClipboardGetText(Arena *arena, ErrorStatus *err);
function B8 Platform_ClipboardSetText(Arena *arena, String8 text, ErrorStatus *err);

//
//
// FILE HANDLING
//
//

typedef struct File
{
    USize size;
    U8 *content;
} File;

function B8
Platform_FileLoad(Arena *arena, String8 filepath, File *file, ErrorStatus *err)
{
    if(!arena || !file)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileLoad: invalid argument");
        return false;
    }

    *file = {};

    String16 wide_path = {};
    if(!String16_FromUTF8(arena, filepath, &wide_path))
    {
        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8, "File path is not valid UTF-8");
        return false;
    }

    U16 *wide_z = PushArray(arena, U16, wide_path.len + 1);
    if(wide_path.len)
    {
        Platform_MemCopy(wide_z, wide_path.data, wide_path.len * sizeof(U16));
    }
    wide_z[wide_path.len] = 0;

    HANDLE file_handle = CreateFileW(
        (LPCWSTR)wide_z,
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );

    if(file_handle == INVALID_HANDLE_VALUE)
    {
        U32 win_err = GetLastError();
        ErrorCode code = (win_err == ERROR_FILE_NOT_FOUND || win_err == ERROR_PATH_NOT_FOUND)
                             ? ErrorCode_Platform_FileNotFound
                             : ErrorCode_Platform_FileOpen;
        ErrorStatus_SetWin32(err, code, win_err, "Could not open file '%.*s'",
                            (int)filepath.len, (char *)filepath.data);
        return false;
    }

    B8 ok = false;
    LARGE_INTEGER file_size = {};
    if(!GetFileSizeEx(file_handle, &file_size))
    {
        U32 win_err = GetLastError();
        ErrorStatus_SetWin32(err, ErrorCode_Platform_FileRead, win_err,
                            "Could not get size of '%.*s'",
                            (int)filepath.len, (char *)filepath.data);
        goto cleanup;
    }

    file->size = (USize)file_size.QuadPart;
    file->content = (U8 *)Arena_PushZero(arena, file->size + 1, 0);

    // ReadFile takes a DWORD and may return short reads: loop in chunks.
    U64 at = 0;
    while(at < file->size)
    {
        U64 remaining = file->size - at;
        DWORD chunk = (DWORD)(remaining < 0x40000000 ? remaining : 0x40000000);
        DWORD bytes_read = 0;

        if(!ReadFile(file_handle, file->content + at, chunk, &bytes_read, NULL) || bytes_read == 0)
        {
            U32 win_err = GetLastError();
            if(win_err == 0) win_err = ERROR_HANDLE_EOF;
            ErrorStatus_SetWin32(err, ErrorCode_Platform_FileRead, win_err,
                                "Read failed for '%.*s' at byte %llu",
                                (int)filepath.len, (char *)filepath.data,
                                (unsigned long long)at);
            // undo exactly what was pushed, not just what was read.
            Arena_Pop(arena, file->size + 1, 0);
            *file = {};
            goto cleanup;
        }

        at += bytes_read;
    }

    // ensure null termination in case the buffer is printed as text
    file->content[at] = '\0';
    ok = true;

cleanup:
    CloseHandle(file_handle);
    return ok;
}

function String8
File_AsString8(File file)
{
	// this one isn't null-terminated and we can't ensure the file is.
	String8 str;
	str.data = file.content;
	str.len = file.size;
	return str;
}

//
// TEXT FILES
//

typedef enum TextEncoding
{
    TextEncoding_Auto,
    TextEncoding_Utf8,
    TextEncoding_Utf16LE,
    TextEncoding_Utf16BE,
} TextEncoding;

typedef struct TextFile
{
    String8 text;        // UTF-8 canonical, BOM stripped.
    TextEncoding source; // detected/original encoding.
    B8 had_bom;
} TextFile;

function B8
String8_ValidateUTF8(String8 str, USize *bad_offset)
{
    USize i = 0;
    while(i < str.len)
    {
        Codepoint cp = 0;
        USize size = 0;
        if(!String8_DecodeAtEx(str, i, &cp, &size) || size == 0)
        {
            if(bad_offset) *bad_offset = i;
            return false;
        }
        i += size;
    }
    return true;
}

function B8
String16_Validate(String16 str)
{
    USize i = 0;
    while(i < str.len)
    {
        U16 u = str.data[i++];
        if(u >= 0xD800 && u <= 0xDBFF)
        {
            if(i >= str.len) return false;
            U16 lo = str.data[i++];
            if(lo < 0xDC00 || lo > 0xDFFF) return false;
        }
        else if(u >= 0xDC00 && u <= 0xDFFF)
        {
            return false;
        }
    }
    return true;
}

function B8
Platform_TextFileLoad(Arena *arena, String8 path, TextEncoding hint, TextFile *out, ErrorStatus *err)
{
    if(!arena || !out)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_TextFileLoad: invalid argument");
        return false;
    }
    *out = {};

    File raw = {};
    if(!Platform_FileLoad(arena, path, &raw, err))
    {
        return false;
    }

    String8 bytes = {raw.content, raw.size};
    TextEncoding source = hint;
    B8 had_bom = false;
    USize bom_len = 0;
    TextEncoding bom_encoding = TextEncoding_Auto;

    if(bytes.len >= 3 && bytes.data[0] == 0xEF && bytes.data[1] == 0xBB && bytes.data[2] == 0xBF)
    {
        bom_encoding = TextEncoding_Utf8;
        bom_len = 3;
    }
    else if(bytes.len >= 2 && bytes.data[0] == 0xFF && bytes.data[1] == 0xFE)
    {
        bom_encoding = TextEncoding_Utf16LE;
        bom_len = 2;
    }
    else if(bytes.len >= 2 && bytes.data[0] == 0xFE && bytes.data[1] == 0xFF)
    {
        bom_encoding = TextEncoding_Utf16BE;
        bom_len = 2;
    }

    if(bom_len > 0)
    {
        if(hint != TextEncoding_Auto && hint != bom_encoding)
        {
            ErrorStatus_Set(err, ErrorCode_Text_UnknownEncoding,
                            "File '%.*s' has a BOM that conflicts with the requested encoding",
                            (int)path.len, (char *)path.data);
            return false;
        }
        source = bom_encoding;
        had_bom = true;
    }

    if(source == TextEncoding_Auto)
    {
        String8 body = {bytes.data + bom_len, bytes.len - bom_len};
        B8 detected_utf16 = false;

        // NUL bytes are unusual in UTF-8 text and are a strong signal for
        // ASCII-heavy UTF-16. Check that pattern before accepting UTF-8, which
        // otherwise considers NUL a valid codepoint.
        B8 has_nul = false;
        for(USize i = 0; i < body.len; ++i)
        {
            if(body.data[i] == 0)
            {
                has_nul = true;
                break;
            }
        }

        if(has_nul && body.len >= 2 && (body.len % 2) == 0)
        {
            USize units = body.len / 2;
            USize even_zero = 0;
            USize odd_zero = 0;
            for(USize i = 0; i < body.len; i += 2)
            {
                if(body.data[i] == 0) even_zero += 1;
                if(body.data[i + 1] == 0) odd_zero += 1;
            }

            TextEncoding guess = TextEncoding_Auto;
            if(odd_zero > units / 4 && even_zero < odd_zero)
            {
                guess = TextEncoding_Utf16LE;
            }
            else if(even_zero > units / 4 && odd_zero < even_zero)
            {
                guess = TextEncoding_Utf16BE;
            }

            if(guess != TextEncoding_Auto)
            {
                U16 *units_mem = PushArray(arena, U16, units);
                for(USize i = 0; i < units; ++i)
                {
                    U8 a = body.data[i * 2];
                    U8 b = body.data[i * 2 + 1];
                    units_mem[i] = (guess == TextEncoding_Utf16LE)
                                       ? (U16)((U16)a | ((U16)b << 8))
                                       : (U16)(((U16)a << 8) | (U16)b);
                }
                String16 trial = {units_mem, units};
                if(String16_Validate(trial))
                {
                    source = guess;
                    detected_utf16 = true;
                }
            }
        }

        if(!detected_utf16)
        {
            USize bad_offset = 0;
            if(String8_ValidateUTF8(body, &bad_offset))
            {
                source = TextEncoding_Utf8;
            }
            else
            {
                ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                                "File '%.*s' is not valid UTF-8 (byte %llu)",
                                (int)path.len, (char *)path.data,
                                (unsigned long long)bad_offset);
                return false;
            }
        }
    }

    if(source == TextEncoding_Utf8)
    {
        String8 body = {bytes.data + bom_len, bytes.len - bom_len};
        USize bad_offset = 0;
        if(!String8_ValidateUTF8(body, &bad_offset))
        {
            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                            "File '%.*s' is not valid UTF-8 (byte %llu)",
                            (int)path.len, (char *)path.data,
                            (unsigned long long)bad_offset);
            return false;
        }
        out->text = body;
    }
    else if(source == TextEncoding_Utf16LE || source == TextEncoding_Utf16BE)
    {
        USize body_len = bytes.len - bom_len;
        if(body_len % 2 != 0)
        {
            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                            "File '%.*s' has an odd byte count for UTF-16",
                            (int)path.len, (char *)path.data);
            return false;
        }

        USize units = body_len / 2;
        U16 *units_mem = PushArray(arena, U16, units);
        for(USize i = 0; i < units; ++i)
        {
            U8 a = bytes.data[bom_len + i * 2];
            U8 b = bytes.data[bom_len + i * 2 + 1];
            units_mem[i] = (source == TextEncoding_Utf16LE)
                               ? (U16)((U16)a | ((U16)b << 8))
                               : (U16)(((U16)a << 8) | (U16)b);
        }

        String16 s16 = {units_mem, units};
        if(!String16_Validate(s16))
        {
            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                            "File '%.*s' contains invalid UTF-16",
                            (int)path.len, (char *)path.data);
            return false;
        }

        String8 utf8 = {};
        if(!String8_FromUTF16(arena, s16, &utf8))
        {
            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                            "File '%.*s' could not be converted from UTF-16",
                            (int)path.len, (char *)path.data);
            return false;
        }
        out->text = utf8;
    }
    else
    {
        ErrorStatus_Set(err, ErrorCode_Text_UnknownEncoding,
                        "File '%.*s' requested an unsupported text encoding",
                        (int)path.len, (char *)path.data);
        return false;
    }

    out->source = source;
    out->had_bom = had_bom;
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

#define Stack_PopN(first, next) \
    ((first) = (first)->next)

// QUEUES

#define Queue_PushN(first, last, node, next) ((first) == null ? \
    ((first) = (last) = (node), (node)->next = null) : \
    ((last)->next = (node), (last) = (node), (node)->next = null))

#define Queue_PopN(first, last, next) ((first) == (last) ? \
    (first) = (last) = null : \
    (first) = (first)->next)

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
    String8 name;
    struct Employee *prev, *next;
};

struct EmployeeList
{
    Employee *first_employee, *last_employee;
};

function void
DLL_Demo()
{
    Arena arena = Arena_Alloc(0, 0);

    EmployeeList *list = PushStruct(&arena, EmployeeList);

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

#define _ArrayHeader_ struct { USize count; USize cap; }

typedef _ArrayHeader_ ArrayHeader;

#define ArrayHeader_Cast(a) ((ArrayHeader *)&(a))
#define Array_ItemSize(a)   (sizeof(*(a).v))

#define Array_Declare(type, name) struct name { _ArrayHeader_; type *v; }

function void *
Array_Grow(Arena *arena, ArrayHeader *header, void *array, USize item_size, USize count, B8 clear_to_zero)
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
Array_Shift(ArrayHeader *header, void *array, USize item_size, USize from_index)
{
    Assertion(header->count >= from_index);

    Platform_MemCopyBack((U8 *)array + (from_index + 1) * item_size, (U8 *)array + from_index * item_size, (header->count - from_index) * item_size);
}

#define ArrayHeader_Copy(a, result)  \
    ((result).count = (a).count, \
    (result).cap = (a).cap, \
    (result).v = (a).v)

#define Array_PushV(arena, a, value, v) \
    (*((void **)&(a).v) = Array_Grow((arena), ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), 1, false), \
    (a).v[(a).count++] = (value))

#define Array_Push(arena, a, value) Array_PushV((arena), (a), (value), v)

#define Array_Add(arena, a, n) \
    (*((void **)&(a).v) = Array_Grow((arena), ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), (n), false), \
    (a).count += (n), \
    &(a).v[(a).count - (n)])

#define Array_AddClear(arena, a, n) \
    ((a).v = Array_Grow((arena), ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), (n), true), \
    (a).count += (n), \
    &(a).v[(a).count - (n)])

#define Array_ReserveV(arena, a, n, v) \
    (*(void **)&(a).v = Array_Grow((arena), ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), (n), false))

#define Array_Reserve(arena, a, n) Array_ReserveV((arena), (a), (n), v)

#define Array_Insert(arena, a, i, value) \
    (*((void **)&(a).v) = Array_Grow((arena), ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), 1, false), \
    Array_Shift(ArrayHeader_Cast(a), (a).v, Array_ItemSize(a), i), \
    (a).count += 1, \
    (a).v[(i)] = value)

#define Array_Remove(a, i, n) \
    (Assertion((i) <= (a).count && (n) <= (a).count - (i)), \
    Platform_MemCopy((a).v + (i), (a).v + (i) + (n), Array_ItemSize(a) * ((a).count - (i) - (n))), \
    (a).count -= (n))

#define Array_Clear(a) Platform_MemZero((a).v, Array_ItemSize(a) * (a).count)

#define Array_Clone(arena, a, result) \
    ((result).count = (a).count, \
    Array_Reserve((arena), (result), (a).cap), \
    Platform_MemCopy((result).v, (a).v, Array_ItemSize(result) * (result).count))

#if 0

//struct Array_F32{ _ArrayHeader_; F32 *v; };
Array_Declare(F32, Array_F32);

function void
BumpArray_Demo()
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
