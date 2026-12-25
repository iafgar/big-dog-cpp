#define APP_CONSOLE 1
#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"

static int g_checks = 0;
static int g_failures = 0;
static LogLevel g_last_log_level = LogLevel_Info;
static char g_last_log[4096];

function void
Platform_LogWrite(LogLevel level, String8 message)
{
    g_last_log_level = level;
    USize len = message.len;
    if(len > sizeof(g_last_log) - 1) len = sizeof(g_last_log) - 1;
    if(len && message.data) Platform_MemCopy(g_last_log, message.data, len);
    g_last_log[len] = 0;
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
CheckBytes(String8 actual, const char *expected)
{
    String8 exp = String8_FromCString(expected);
    B8 ok = String8_Equal(actual, exp);
    if(!ok)
    {
        printf("  expected [%s] got [%.*s]\n", expected, (int)actual.len, (char *)actual.data);
    }
    return ok;
}

function void
TestStringBasics(Arena *arena)
{
    String8 hello = S("hello");
    Check(hello.len == 5);
    Check(String8_Equal(hello, S("hello")));
    Check(String8_Equal(String8_FromCString("hello"), hello));
    Check(!String8_Equal(hello, S("hell")));
    Check(String8_Equal(S(""), String8_FromCString("")));
    Check(!String8_Equal(String8_FromCString(null), hello));
    Check(String8_Hash(hello) == String8_Hash(String8_FromCString("hello")));

    Check(String8_Equal(String8_Skip(hello, 2), S("llo")));
    Check(String8_Equal(String8_Skip(hello, 99), S("")));
    Check(String8_Equal(String8_Prefix(hello, 3), S("hel")));
    Check(String8_Equal(String8_Prefix(hello, 99), S("hello")));

    String8 abcdef = S("abcdef");
    Check(String8_Find(abcdef, S("cd"), 0) == 2);
    Check(String8_Find(abcdef, S("cd"), 3) == 6);
    Check(String8_Find(abcdef, S("zz"), 0) == 6);
    Check(String8_Find(abcdef, S(""), 0) == 6);
    Check(String8_Find(abcdef, S("ab"), 7) == 6);

    String8 clone = String8_Clone(arena, hello);
    Check(clone.data != hello.data);
    Check(String8_Equal(clone, hello));

    String8 clone_z = String8_CloneZ(arena, hello);
    Check(String8_Equal(clone_z, hello));
    Check(clone_z.data[clone_z.len] == 0);

    String8 allocated = String8_Alloc(arena, "xyz", 3);
    Check(String8_Equal(allocated, S("xyz")));

    String8 empty_clone = String8_Clone(arena, S(""));
    Check(empty_clone.len == 0);
}

function void
TestUtf8Decode(void)
{
    String8 a = S("A");
    USize size = 0;
    Check(String8_DecodeAt(a, 0, &size) == 'A');
    Check(size == 1);

    String8 e_acute = S("\xC3\xA9");
    Check(String8_DecodeAt(e_acute, 0, &size) == 0xE9);
    Check(size == 2);

    String8 emoji = S("\xF0\x9F\x98\x80");
    Check(String8_DecodeAt(emoji, 0, &size) == 0x1F600);
    Check(size == 4);

    U8 bad_cont[] = {0x80};
    U8 bad_overlong[] = {0xC0, 0xAF};
    U8 bad_truncated[] = {0xE2, 0x82};
    U8 bad_lead[] = {0xFF};

    String8 s = {bad_cont, 1};
    Check(String8_DecodeAt(s, 0, &size) == 0xFFFD && size == 1);
    s.data = bad_overlong; s.len = 2;
    Check(String8_DecodeAt(s, 0, &size) == 0xFFFD && size == 1);
    s.data = bad_truncated; s.len = 2;
    Check(String8_DecodeAt(s, 0, &size) == 0xFFFD && size == 1);
    s.data = bad_lead; s.len = 1;
    Check(String8_DecodeAt(s, 0, &size) == 0xFFFD && size == 1);

    Check(String8_DecodeAt(S(""), 0, &size) == 0 && size == 0);

    U8 out[4] = {};
    Check(String8_EncodeCodepoint(0x1F600, out) == 4);
    Check(out[0] == 0xF0 && out[1] == 0x9F && out[2] == 0x98 && out[3] == 0x80);
    Check(String8_EncodeCodepoint(0xD800, out) == 0);
    Check(String8_EncodeCodepoint(0x110000, out) == 0);
}

function void
TestIterator(void)
{
    String8 s = S("a\xC3\xA9\xF0\x9F\x98\x80");

    String8Iter it = {};
    Check(it.next == 0 && it.cp == 0);
    Check(String8_NextCodepoint(s, &it));
    Check(it.cp == 'a' && it.next == 1);
    Check(String8_NextCodepoint(s, &it));
    Check(it.cp == 0xE9 && it.next == 3);
    Check(String8_NextCodepoint(s, &it));
    Check(it.cp == 0x1F600 && it.next == 7);
    Check(!String8_NextCodepoint(s, &it));
    Check(it.cp == 0 && it.next == 7);
    Check(!String8_NextCodepoint(s, &it));

    String8 empty = S("");
    String8Iter empty_it = {};
    Check(!String8_NextCodepoint(empty, &empty_it));
    Check(empty_it.next == 0);

    // offsets
    Check(String8_NextOffset(s, 0) == 1);
    Check(String8_NextOffset(s, 1) == 3);
    Check(String8_NextOffset(s, 3) == 7);
    Check(String8_NextOffset(s, 7) == 7);
    Check(String8_PrevOffset(s, 7) == 3);
    Check(String8_PrevOffset(s, 3) == 1);
    Check(String8_PrevOffset(s, 1) == 0);
    Check(String8_PrevOffset(s, 0) == 0);
}

function void
TestString16Conversions(Arena *arena)
{
    String8 original = S("Hola \xC3\xA9 \xF0\x9F\x98\x80");
    String16 utf16 = {};
    Check(String16_FromUTF8(arena, original, &utf16));
    Check(utf16.len == 9); // 5 + 1 + 1 + 2
    Check(utf16.data[5] == 0xE9);
    Check(utf16.data[7] == 0xD83D);
    Check(utf16.data[8] == 0xDE00);

    String8 roundtrip = {};
    Check(String8_FromUTF16(arena, utf16, &roundtrip));
    Check(String8_Equal(roundtrip, original));

    String16 wide = SW(L"abc");
    Check(wide.len == 3);
    String8 from_wide = {};
    Check(String8_FromUTF16(arena, wide, &from_wide));
    Check(String8_Equal(from_wide, S("abc")));

    // invalid inputs
    String8 invalid_utf8 = {(U8 *)"\xC3\x28", 2};
    String16 out16 = {};
    Check(!String16_FromUTF8(arena, invalid_utf8, &out16));
    Check(out16.len == 0);

    U16 lone_high[] = {0xD83D};
    U16 lone_low[] = {0xDE00};
    U16 bad_pair[] = {0xD83D, 'A'};
    String16 bad1 = {lone_high, 1};
    String16 bad2 = {lone_low, 1};
    String16 bad3 = {bad_pair, 2};
    String8 out8 = {};
    Check(!String8_FromUTF16(arena, bad1, &out8));
    Check(!String8_FromUTF16(arena, bad2, &out8));
    Check(!String8_FromUTF16(arena, bad3, &out8));
    Check(out8.len == 0);

    String16 empty16 = {};
    String8 empty8 = {};
    Check(String16_FromUTF8(arena, S(""), &empty16) && empty16.len == 0);
    Check(String8_FromUTF16(arena, empty16, &empty8) && empty8.len == 0);
}

function void
TestBufferBasics(Arena *arena)
{
    String8Buffer buf = String8Buffer_Alloc(arena, 0);
    Check(buf.cap == 256);
    Check(buf.len == 0);
    Check(buf.data[0] == 0);

    Check(String8Buffer_PushString(arena, &buf, S("hello")));
    Check(buf.len == 5);
    Check(buf.data[buf.len] == 0);
    Check(CheckBytes(String8Buffer_View(&buf), "hello"));

    Check(String8Buffer_PushCodepoint(arena, &buf, 0xE9));
    Check(buf.len == 7);
    Check(buf.data[buf.len] == 0);

    String8Buffer numbers = String8Buffer_Alloc(arena, 0);
    Check(String8Buffer_PushU8(arena, &numbers, 255));
    Check(String8Buffer_PushS32(arena, &numbers, -42));
    Check(String8Buffer_PushF32(arena, &numbers, 3.5f));
    Check(CheckBytes(String8Buffer_View(&numbers), "255-423.500000"));

    // growth in arena
    String8Buffer big = String8Buffer_Alloc(arena, 0);
    for(U32 i = 0; i < 300; i += 1)
    {
        Check(String8Buffer_PushBytes(arena, &big, "x", 1));
    }
    Check(big.len == 300);
    Check(big.cap >= 300);
    Check(big.data[300] == 0);
    String8 big_view = String8Buffer_View(&big);
    Check(big_view.len == 300);
    Check(big_view.data[0] == 'x' && big_view.data[299] == 'x');

    // fixed buffer: failures are atomic and preserve the terminator.
    char mem[8] = {};
    String8Buffer fixed = String8Buffer_Fixed(mem, 7);
    Check(String8Buffer_PushString(null, &fixed, S("abcdef")));
    Check(fixed.len == 6 && mem[6] == 0);
    Check(!String8Buffer_PushString(null, &fixed, S("gh")));
    Check(fixed.len == 6 && mem[6] == 0);
    Check(!String8Buffer_Set(&fixed, S("12345678")));
    Check(fixed.len == 6 && CheckBytes(String8Buffer_View(&fixed), "abcdef"));
    Check(!String8Buffer_Insert(&fixed, 0, S("xy")));
    Check(fixed.len == 6 && CheckBytes(String8Buffer_View(&fixed), "abcdef"));
    Check(String8Buffer_Insert(&fixed, 0, S("X")));
    Check(CheckBytes(String8Buffer_View(&fixed), "Xabcdef"));
    String8Buffer_Remove(&fixed, 0, 1);
    Check(CheckBytes(String8Buffer_View(&fixed), "abcdef"));
    String8Buffer_Clear(&fixed);
    Check(fixed.len == 0 && mem[0] == 0);

    String8Buffer copy = String8Buffer_Alloc(arena, 16);
    Check(!String8Buffer_Copy(&copy, &big));
    Check(String8Buffer_Copy(&copy, &numbers));
    Check(CheckBytes(String8Buffer_View(&copy), "255-423.500000"));
}

function void
TestPushV(Arena *arena)
{
    String8 formatted = String8_Format(arena,
        "x=%d y=%u hex=%08X s=%.*s f=%.2f",
        -42, 7u, 0xABu, 5, "hello world", 3.14159);
    Check(CheckBytes(formatted, "x=-42 y=7 hex=000000AB s=hello f=3.14"));

    String8 long_value = String8_Format(arena, "%llu", (unsigned long long)1234567890123ull);
    Check(CheckBytes(long_value, "1234567890123"));

    String8 padded = String8_Format(arena, "[%5d][%-5d][%05d]", 42, 42, 42);
    Check(CheckBytes(padded, "[   42][42   ][00042]"));

    String8 floats = String8_Format(arena, "%.0f %.3f %.2f", 2.5, 1.2344, -0.5);
    Check(CheckBytes(floats, "3 1.234 -0.50"));

    String8 percent = String8_Format(arena, "%d%%", 75);
    Check(CheckBytes(percent, "75%"));

    String8 cstring = String8_Format(arena, "%s %c", "abc", 'Z');
    Check(CheckBytes(cstring, "abc Z"));

    // null %s is handled.
    String8 null_str = String8_Format(arena, "%s", (const char *)null);
    Check(CheckBytes(null_str, "(null)"));

    // unknown specifiers are emitted literally without failing the push.
    String8Buffer probe = String8Buffer_Alloc(arena, 16);
    Check(String8Buffer_PushString(arena, &probe, S("pre")));
    Check(String8Buffer_PushV(arena, &probe, "bad %q end"));
    Check(CheckBytes(String8Buffer_View(&probe), "prebad %q end"));

    // formatting into an arena buffer grows past the default 256 bytes.
    String8 big_fmt = String8_Format(arena, "%300s", "x");
    Check(big_fmt.len == 300);
    Check(big_fmt.data[0] == ' ' && big_fmt.data[299] == 'x');

    // fixed buffer overflow rolls the whole formatting call back.
    char small_mem[8] = {};
    String8Buffer small_buf = String8Buffer_Fixed(small_mem, 7);
    Check(String8Buffer_PushString(null, &small_buf, S("ok")));
    Check(!String8Buffer_PushV(null, &small_buf, "tail %s", "too-long"));
    Check(CheckBytes(String8Buffer_View(&small_buf), "ok"));
}

function void
TestErrorStatus(Arena *arena)
{
    (void)arena;

    ErrorStatus err = {};
    Check(ErrorStatus_IsNone(&err));
    Check(ErrorStatus_IsNone(null));

    ErrorStatus_Set(&err, ErrorCode_InvalidArgument, "bad %d", 7);
    Check(!ErrorStatus_IsNone(&err));
    Check(err.code == ErrorCode_InvalidArgument);
    Check(err.native_kind == ErrorNativeKind_None && err.native_code == 0);
    Check(CheckBytes(ErrorStatus_Message(&err), "bad 7"));

    // sticky root cause: a later Set does not overwrite it.
    ErrorStatus_Set(&err, ErrorCode_Platform_FileOpen, "ignored");
    Check(err.code == ErrorCode_InvalidArgument);
    Check(CheckBytes(ErrorStatus_Message(&err), "bad 7"));

    ErrorStatus_AddContext(&err, "layer %s", "A");
    Check(CheckBytes(ErrorStatus_Message(&err), "bad 7 -> layer A"));

    ErrorStatus win = {};
    ErrorStatus_SetWin32(&win, ErrorCode_Platform_FileNotFound, 2, "missing");
    Check(win.native_kind == ErrorNativeKind_Win32 && win.native_code == 2);

    ErrorStatus hr = {};
    ErrorStatus_SetHRESULT(&hr, ErrorCode_D3D11_CreateDevice, (S32)0x8007000E, "device failed");
    Check(hr.native_kind == ErrorNativeKind_HRESULT && hr.native_code == 0x8007000E);
    Check(CheckBytes(ErrorStatus_Message(&hr), "device failed"));

    // message truncation is bounded and marked.
    ErrorStatus big = {};
    char blob[1501];
    for(int i = 0; i < 1500; ++i) blob[i] = 'x';
    blob[1500] = 0;
    ErrorStatus_Set(&big, ErrorCode_InvalidArgument, "%.*s", 1500, blob);
    Check(big.message_len == sizeof(big.message) - 1);
    Check(big.message[big.message_len - 1] == '.' &&
          big.message[big.message_len - 2] == '.' &&
          big.message[big.message_len - 3] == '.');

    g_last_log[0] = 0;
    g_last_log_level = LogLevel_Info;
    ErrorStatus report = {};
    ErrorStatus_SetHRESULT(&report, ErrorCode_Platform_FileOpen, (S32)0x80070002, "open failed");
    ErrorStatus_Report(&report);
    Check(g_last_log_level == LogLevel_Error);
    Check(strstr(g_last_log, "native 0x80070002") != null);
    Check(strstr(g_last_log, "open failed") != null);

    ErrorStatus_Clear(&err);
    Check(ErrorStatus_IsNone(&err) && err.message_len == 0);

    g_last_log[0] = 0;
    Log_WriteF(LogLevel_Warn, "warn value %d", 5);
    Check(g_last_log_level == LogLevel_Warn);
    Check(CheckBytes(String8_FromCString(g_last_log), "warn value 5"));
}

function void
WriteTestFile(const char *path, const void *data, USize len)
{
    FILE *file = fopen(path, "wb");
    if(file)
    {
        fwrite(data, 1, len, file);
        fclose(file);
    }
}

function void
TestTextFiles(Arena *arena)
{
    const char *utf8_bom_path = "base_test_utf8bom.tmp";
    const char *utf8_path = "base_test_utf8.tmp";
    const char *utf16le_path = "base_test_utf16le.tmp";
    const char *utf16be_path = "base_test_utf16be.tmp";
    const char *utf16le_nobom_path = "base_test_utf16le_nobom.tmp";
    const char *invalid_utf8_path = "base_test_invalid_utf8.tmp";
    const char *invalid_utf16_path = "base_test_invalid_utf16.tmp";

    U8 utf8_bom[] = {0xEF, 0xBB, 0xBF, 'h', 'o', 'l', 'a', '\n'};
    WriteTestFile(utf8_bom_path, utf8_bom, sizeof(utf8_bom));

    U8 utf8_crlf[] = {'h', 'o', 'l', 'a', '\r', '\n'};
    WriteTestFile(utf8_path, utf8_crlf, sizeof(utf8_crlf));

    U8 utf16le[] = {0xFF, 0xFE, 'H', 0, 'i', 0};
    WriteTestFile(utf16le_path, utf16le, sizeof(utf16le));

    U8 utf16be[] = {0xFE, 0xFF, 0, 'H', 0, 'i'};
    WriteTestFile(utf16be_path, utf16be, sizeof(utf16be));

    U8 utf16le_nobom[] = {'H', 0, 'i', 0};
    WriteTestFile(utf16le_nobom_path, utf16le_nobom, sizeof(utf16le_nobom));

    U8 invalid_utf8[] = {0xC3, 0x28};
    WriteTestFile(invalid_utf8_path, invalid_utf8, sizeof(invalid_utf8));

    U8 invalid_utf16[] = {0xFF, 0xFE, 0x3D, 0xD8};
    WriteTestFile(invalid_utf16_path, invalid_utf16, sizeof(invalid_utf16));

    ErrorStatus err = {};

    TextFile tf = {};
    Check(Platform_TextFileLoad(arena, String8_FromCString(utf8_bom_path), TextEncoding_Auto, &tf, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(tf.source == TextEncoding_Utf8 && tf.had_bom);
    Check(CheckBytes(tf.text, "hola\n"));

    err = {};
    tf = {};
    Check(Platform_TextFileLoad(arena, String8_FromCString(utf8_path), TextEncoding_Auto, &tf, &err));
    Check(tf.source == TextEncoding_Utf8 && !tf.had_bom);
    Check(CheckBytes(tf.text, "hola\r\n")); // line endings preserved

    err = {};
    tf = {};
    Check(Platform_TextFileLoad(arena, String8_FromCString(utf16le_path), TextEncoding_Utf16LE, &tf, &err));
    Check(tf.source == TextEncoding_Utf16LE && tf.had_bom);
    Check(CheckBytes(tf.text, "Hi"));

    err = {};
    tf = {};
    Check(Platform_TextFileLoad(arena, String8_FromCString(utf16be_path), TextEncoding_Utf16BE, &tf, &err));
    Check(tf.source == TextEncoding_Utf16BE && tf.had_bom);
    Check(CheckBytes(tf.text, "Hi"));

    err = {};
    tf = {};
    Check(Platform_TextFileLoad(arena, String8_FromCString(utf16le_nobom_path), TextEncoding_Auto, &tf, &err));
    Check(tf.source == TextEncoding_Utf16LE && !tf.had_bom);
    Check(CheckBytes(tf.text, "Hi"));

    err = {};
    Check(!Platform_TextFileLoad(arena, String8_FromCString(invalid_utf8_path), TextEncoding_Auto, &tf, &err));
    Check(err.code == ErrorCode_Text_InvalidUtf8);
    Check(strstr(err.message, "byte 0") != null);

    err = {};
    Check(!Platform_TextFileLoad(arena, String8_FromCString(invalid_utf16_path), TextEncoding_Utf16LE, &tf, &err));
    Check(err.code == ErrorCode_Text_InvalidUtf16);

    err = {};
    Check(!Platform_TextFileLoad(arena, String8_FromCString(utf16le_path), TextEncoding_Utf8, &tf, &err));
    Check(err.code == ErrorCode_Text_UnknownEncoding);

    // UTF-8 path resolving through CreateFileW (non-ASCII filename).
    const wchar_t *wide_path = L"base_test_\u00E1\u00E9.tmp";
    FILE *wide_file = _wfopen(wide_path, L"wb");
    if(wide_file)
    {
        fwrite("ok", 1, 2, wide_file);
        fclose(wide_file);
    }
    err = {};
    tf = {};
    Check(Platform_TextFileLoad(arena, S("base_test_\xC3\xA1\xC3\xA9.tmp"), TextEncoding_Auto, &tf, &err));
    Check(CheckBytes(tf.text, "ok"));
    _wremove(wide_path);

    err = {};
    Check(!Platform_TextFileLoad(arena, S("base_test_does_not_exist.tmp"), TextEncoding_Auto, &tf, &err));
    Check(err.code == ErrorCode_Platform_FileNotFound);
    Check(err.native_kind == ErrorNativeKind_Win32 && err.native_code == ERROR_FILE_NOT_FOUND);

    remove(utf8_bom_path);
    remove(utf8_path);
    remove(utf16le_path);
    remove(utf16be_path);
    remove(utf16le_nobom_path);
    remove(invalid_utf8_path);
    remove(invalid_utf16_path);
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(4), 8);

    TestStringBasics(&arena);
    TestUtf8Decode();
    TestIterator();
    TestString16Conversions(&arena);
    TestBufferBasics(&arena);
    TestPushV(&arena);
    TestErrorStatus(&arena);
    TestTextFiles(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }

    printf("all %d checks passed\n", g_checks);
    return 0;
}
