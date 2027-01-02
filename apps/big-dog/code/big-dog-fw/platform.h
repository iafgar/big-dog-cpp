#pragma once

// Platform layer (Win32): memory primitives, logging/dialogs, files, native
// file dialogs, clipboard, timers and message pumping. Depends on base.h only;
// never touches D3D or the application model.

#include <windows.h>
#include <commdlg.h>
#include "base.h"
#include "telemetry.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "advapi32.lib")

#if TELE_ENABLE && TELE_TRACE_PLATFORM
#define PLATFORM_TELE_PUSH(name) Tele_PushScope(name)
#define PLATFORM_TELE_POP() Tele_PopScope()
#else
#define PLATFORM_TELE_PUSH(name) ((void)0)
#define PLATFORM_TELE_POP() ((void)0)
#endif

typedef struct PlatformState
{
    HWND hwnd;
    bool running;
    Arena scratch;
    S64 start_time;
    F64 tick_freq;
    S64 next_game_frame;
} PlatformState;

global_var PlatformState g_platform;
// Automation/CLI mode: error dialogs must never block a headless process.
global_var B8 g_platform_suppress_dialogs = false;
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
// Tests can define PLATFORM_CUSTOM_LOG before including platform.h to provide
// their own Platform_LogWrite/Platform_ErrorDialog stubs.
#ifndef PLATFORM_CUSTOM_LOG
function void
Platform_LogWrite(LogLevel level, String8 message)
{
    const char *level_name = "info";
    if(level == LogLevel_Warn) level_name = "warn";
    else if(level == LogLevel_Error) level_name = "error";

    printf("[%s] %.*s\n", level_name, (int)message.len, (char *)message.data);
    fflush(stdout);

    if(g_platform.scratch.base)
    {
        ArenaTemp temp = ArenaTemp_Begin(&g_platform.scratch);
        String8 line = String8_Format(&g_platform.scratch, "[%s] %.*s\n",
                                      level_name, (int)message.len, (char *)message.data);
        String16 wide = {};
        if(String16_FromUTF8(&g_platform.scratch, line, &wide))
        {
            U16 *wide_z = PushArray(&g_platform.scratch, U16, wide.len + 1);
            if(wide.len)
            {
                Platform_MemCopy(wide_z, wide.data, wide.len * sizeof(U16));
            }
            wide_z[wide.len] = 0;
            OutputDebugStringW((LPCWSTR)wide_z);
        }
        ArenaTemp_End(&temp);
    }
}

function void
Platform_ErrorDialog(String8 title, String8 message)
{
    if(g_platform_suppress_dialogs)
    {
        return;
    }
    if(!g_platform.scratch.base)
    {
        return;
    }

    ArenaTemp temp = ArenaTemp_Begin(&g_platform.scratch);
    String16 wide_title = {};
    String16 wide_message = {};

    if(String16_FromUTF8(&g_platform.scratch, title, &wide_title) &&
       String16_FromUTF8(&g_platform.scratch, message, &wide_message))
    {
        U16 *title_z = PushArray(&g_platform.scratch, U16, wide_title.len + 1);
        U16 *message_z = PushArray(&g_platform.scratch, U16, wide_message.len + 1);
        if(wide_title.len) Platform_MemCopy(title_z, wide_title.data, wide_title.len * sizeof(U16));
        if(wide_message.len) Platform_MemCopy(message_z, wide_message.data, wide_message.len * sizeof(U16));
        title_z[wide_title.len] = 0;
        message_z[wide_message.len] = 0;

        MessageBoxW(g_platform.hwnd, (LPCWSTR)message_z, (LPCWSTR)title_z,
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }

    ArenaTemp_End(&temp);
}
#endif // PLATFORM_CUSTOM_LOG


//
// TIMERS
//

function void
Time_Init()
{
    LARGE_INTEGER li;
    QueryPerformanceFrequency(&li);
    g_platform.tick_freq = (F64)li.QuadPart;
    Assertion(g_platform.tick_freq > 0.0);
}

function S64
Time_GetTicks()
{
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

function S64
Time_GetTicksSince(S64 mark)
{
    S64 result = Time_GetTicks() - mark;
    return result;
}

function F64
Time_TicksToSeconds(S64 count)
{
    return (F64)count / g_platform.tick_freq;
}

function F64
Time_TicksToMilliseconds(S64 count)
{
    return Time_TicksToSeconds(count) * 1000.0;
}

function F64
Time_TicksToMicroseconds(S64 count)
{
    return Time_TicksToSeconds(count) * 1000.0 * 1000.0;
}

function F64
Time_GetSecondsSince(S64 count)
{
    return Time_TicksToSeconds(Time_GetTicks() - count);
}

function F64
Time_GetMillisecondsSince(S64 count)
{
    return Time_GetSecondsSince(count) * 1000.0;
}

function F64
Time_GetMicrosecondsSince(S64 count)
{
    return Time_GetSecondsSince(count) * 1000.0 * 1000.0;
}

function U64
Time_GetElapsedMilliseconds(void)
{
    if(g_platform.start_time == 0)
    {
        return 0;
    }
    F64 seconds = Time_TicksToSeconds(Time_GetTicks() - g_platform.start_time);
    if(seconds <= 0.0) return 0;
    return (U64)(seconds * 1000.0 + 0.5);
}


function B8
Platform_FileLoad(Arena *arena, String8 filepath, File *file, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileLoad");

    B8 ok = false;
    B8 args_valid = (arena != null) && (file != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileLoad: invalid argument");
    }
    else
    {
        *file = {};

        String16 wide_path = {};
        B8 path_valid = String16_FromUTF8(arena, filepath, &wide_path);
        if(!path_valid)
        {
            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8, "File path is not valid UTF-8");
        }
        else
        {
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

            B8 open_ok = (file_handle != INVALID_HANDLE_VALUE);
            if(!open_ok)
            {
                U32 win_err = GetLastError();
                ErrorCode code = (win_err == ERROR_FILE_NOT_FOUND || win_err == ERROR_PATH_NOT_FOUND)
                                     ? ErrorCode_Platform_FileNotFound
                                     : ErrorCode_Platform_FileOpen;
                ErrorStatus_SetWin32(err, code, win_err, "Could not open file '%.*s'",
                                    (int)filepath.len, (char *)filepath.data);
            }
            else
            {
                LARGE_INTEGER file_size = {};
                B8 size_ok = (GetFileSizeEx(file_handle, &file_size) != 0);
                if(!size_ok)
                {
                    U32 win_err = GetLastError();
                    ErrorStatus_SetWin32(err, ErrorCode_Platform_FileRead, win_err,
                                        "Could not get size of '%.*s'",
                                        (int)filepath.len, (char *)filepath.data);
                }
                else
                {
                    file->size = (USize)file_size.QuadPart;
                    file->content = (U8 *)Arena_PushZero(arena, file->size + 1, 0);

                    // ReadFile takes a DWORD and may return short reads: loop in chunks.
                    U64 at = 0;
                    B8 read_ok = true;
                    while(read_ok && at < file->size)
                    {
                        U64 remaining = file->size - at;
                        DWORD chunk = (DWORD)(remaining < 0x40000000 ? remaining : 0x40000000);
                        DWORD bytes_read = 0;

                        B8 chunk_ok = ReadFile(file_handle, file->content + at, chunk, &bytes_read, NULL) &&
                                      bytes_read != 0;
                        if(!chunk_ok)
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
                            read_ok = false;
                        }
                        else
                        {
                            at += bytes_read;
                        }
                    }

                    if(read_ok)
                    {
                        // ensure null termination in case the buffer is printed as text
                        file->content[at] = '\0';
                        ok = true;
                    }
                }

                CloseHandle(file_handle);
            }
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}


// Platform file primitives implemented by this header. Paths are UTF-8 in the
// app; the platform converts to UTF-16. All fallible operations return true on
// success and fill ErrorStatus on failure. A cancel in a file dialog returns
// false with ErrorStatus still empty.
typedef struct PlatformFileInfo
{
    B8 exists;
    U64 size;
    U64 mtime;
} PlatformFileInfo;

typedef struct PlatformFileHandle
{
    void *handle; // null == closed
} PlatformFileHandle;

typedef enum PlatformFileDialogKind
{
    PlatformFileDialog_Projects, // *.cbor;*.json
    PlatformFileDialog_Images,   // *.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tga
    PlatformFileDialog_Audio,    // *.mp3;*.wav
} PlatformFileDialogKind;

typedef struct PlatformPathList
{
    String8 *paths;
    U32 count;
} PlatformPathList;

function B8 Platform_FileGetInfo(String8 path, PlatformFileInfo *info, ErrorStatus *err);
function B8 Platform_FileDelete(String8 path, ErrorStatus *err);
function B8 Platform_FileWriteAtomic(String8 path, const void *bytes, USize size, ErrorStatus *err);
function B8 Platform_FileOpenAppend(String8 path, PlatformFileHandle *out, ErrorStatus *err);
function B8 Platform_FileWrite(PlatformFileHandle *file, const void *bytes, USize size, ErrorStatus *err);
function B8 Platform_FileFlush(PlatformFileHandle *file, ErrorStatus *err);
function B8 Platform_FileTruncate(PlatformFileHandle *file, U64 size, ErrorStatus *err);
function void Platform_FileClose(PlatformFileHandle *file);
function B8 Platform_DialogOpenFile(Arena *arena, PlatformFileDialogKind kind, B8 multi, PlatformPathList *out, ErrorStatus *err);
function B8 Platform_DialogSaveFile(Arena *arena, String8 default_name, PlatformFileDialogKind kind, String8 *out_path, ErrorStatus *err);

function B8
Platform_WidePathZ(Arena *arena, String8 path, U16 **out_z, ErrorStatus *err)
{
    *out_z = null;
    if(!arena || path.len == 0 || !path.data)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Invalid file path");
        return false;
    }

    String16 wide = {};
    if(!String16_FromUTF8(arena, path, &wide))
    {
        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8, "File path is not valid UTF-8");
        return false;
    }
    U16 *wide_z = PushArrayZero(arena, U16, wide.len + 1);
    if(wide.len) Platform_MemCopy(wide_z, wide.data, wide.len * sizeof(U16));
    wide_z[wide.len] = 0;
    *out_z = wide_z;
    return true;
}

function B8
Platform_FileGetInfo(String8 path, PlatformFileInfo *info, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileGetInfo");

    B8 ok = false;
    if(info)
    {
        *info = {};

        Arena temp = Arena_Alloc(Kibibyte(32), 8);
        U16 *wide_z = null;
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        B8 path_ok = Platform_WidePathZ(&temp, path, &wide_z, err);
        if(path_ok)
        {
            B8 attrs_ok = (GetFileAttributesExW((LPCWSTR)wide_z, GetFileExInfoStandard, &data) != 0);
            if(!attrs_ok)
            {
                U32 win_err = GetLastError();
                B8 not_found = (win_err == ERROR_FILE_NOT_FOUND || win_err == ERROR_PATH_NOT_FOUND);
                if(not_found)
                {
                    info->exists = false;
                    ok = true;
                }
                else
                {
                    ErrorStatus_SetWin32(err, ErrorCode_Platform_FileOpen, win_err,
                                         "Could not inspect '%.*s'", (int)path.len, (char *)path.data);
                }
            }
            else
            {
                info->exists = true;
                info->size = ((U64)data.nFileSizeHigh << 32) | (U64)data.nFileSizeLow;
                info->mtime = ((U64)data.ftLastWriteTime.dwHighDateTime << 32) | (U64)data.ftLastWriteTime.dwLowDateTime;
                ok = true;
            }
        }
        Arena_Release(&temp);
    }

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_FileDelete(String8 path, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileDelete");

    B8 ok = false;
    Arena temp = Arena_Alloc(Kibibyte(32), 8);
    U16 *wide_z = null;
    B8 path_ok = Platform_WidePathZ(&temp, path, &wide_z, err);
    if(path_ok)
    {
        B8 deleted = (DeleteFileW((LPCWSTR)wide_z) != 0);
        if(deleted)
        {
            ok = true;
        }
        else
        {
            U32 win_err = GetLastError();
            B8 not_found = (win_err == ERROR_FILE_NOT_FOUND || win_err == ERROR_PATH_NOT_FOUND);
            if(not_found)
            {
                ok = true;
            }
            else
            {
                ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                                     "Could not delete '%.*s'", (int)path.len, (char *)path.data);
            }
        }
    }
    Arena_Release(&temp);

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_FileOpenAppend(String8 path, PlatformFileHandle *out, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileOpenAppend");

    B8 ok = false;
    if(!out)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileOpenAppend: invalid output");
    }
    else
    {
        *out = {};

        Arena temp = Arena_Alloc(Kibibyte(32), 8);
        U16 *wide_z = null;
        HANDLE handle = INVALID_HANDLE_VALUE;
        LARGE_INTEGER zero = {};
        B8 path_ok = Platform_WidePathZ(&temp, path, &wide_z, err);
        if(path_ok)
        {
            handle = CreateFileW((LPCWSTR)wide_z,
                                 GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ,
                                 NULL,
                                 OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL,
                                 NULL);
            B8 handle_ok = (handle != INVALID_HANDLE_VALUE);
            if(!handle_ok)
            {
                U32 win_err = GetLastError();
                ErrorStatus_SetWin32(err, ErrorCode_Platform_FileOpen, win_err,
                                     "Could not open '%.*s' for append", (int)path.len, (char *)path.data);
            }
            else
            {
                B8 seek_ok = (SetFilePointerEx(handle, zero, NULL, FILE_END) != 0);
                if(!seek_ok)
                {
                    U32 win_err = GetLastError();
                    CloseHandle(handle);
                    ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                                         "Could not seek to end of '%.*s'", (int)path.len, (char *)path.data);
                }
                else
                {
                    out->handle = (void *)handle;
                    ok = true;
                }
            }
        }
        Arena_Release(&temp);
    }

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_FileWrite(PlatformFileHandle *file, const void *bytes, USize size, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileWrite");

    B8 ok = false;
    B8 args_valid = (file != null) && (file->handle != null) && (size == 0 || bytes != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileWrite: invalid argument");
    }
    else if(size == 0)
    {
        ok = true;
    }
    else
    {
        HANDLE handle = (HANDLE)file->handle;
        const U8 *src = (const U8 *)bytes;
        USize at = 0;
        ok = true;
        while(ok && at < size)
        {
            USize remaining = size - at;
            DWORD chunk = (DWORD)(remaining < 0x40000000 ? remaining : 0x40000000);
            DWORD written = 0;
            B8 write_ok = WriteFile(handle, src + at, chunk, &written, NULL) && written != 0;
            if(!write_ok)
            {
                U32 win_err = GetLastError();
                if(win_err == 0) win_err = ERROR_WRITE_FAULT;
                ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                                     "Write failed at byte %llu", (unsigned long long)at);
                ok = false;
            }
            else
            {
                at += written;
            }
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_FileFlush(PlatformFileHandle *file, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileFlush");

    B8 ok = false;
    B8 args_valid = (file != null) && (file->handle != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileFlush: invalid argument");
    }
    else
    {
        B8 flushed = (FlushFileBuffers((HANDLE)file->handle) != 0);
        if(!flushed)
        {
            U32 win_err = GetLastError();
            ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err, "Flush failed");
        }
        else
        {
            ok = true;
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_FileTruncate(PlatformFileHandle *file, U64 size, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileTruncate");

    B8 ok = false;
    B8 args_valid = (file != null) && (file->handle != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileTruncate: invalid argument");
    }
    else
    {
        HANDLE handle = (HANDLE)file->handle;
        LARGE_INTEGER pos = {};
        pos.QuadPart = (LONGLONG)size;
        B8 truncated = SetFilePointerEx(handle, pos, NULL, FILE_BEGIN) &&
                       SetEndOfFile(handle) &&
                       SetFilePointerEx(handle, pos, NULL, FILE_BEGIN) &&
                       FlushFileBuffers(handle);
        if(!truncated)
        {
            U32 win_err = GetLastError();
            ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                                 "Could not truncate file to %llu bytes", (unsigned long long)size);
        }
        else
        {
            ok = true;
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}

function void
Platform_FileClose(PlatformFileHandle *file)
{
    if(!file) return;
    if(file->handle) CloseHandle((HANDLE)file->handle);
    file->handle = null;
}

function B8
Platform_FileWriteAtomic(String8 path, const void *bytes, USize size, ErrorStatus *err)
{
    if(path.len == 0 || !path.data || (size > 0 && !bytes))
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_FileWriteAtomic: invalid argument");
        return false;
    }

    Arena temp = Arena_Alloc(Kibibyte(32), 8);
    U16 *wide_z = null;
    U16 *tmp_z = null;
    B8 ok = false;
    if(!Platform_WidePathZ(&temp, path, &wide_z, err)) goto cleanup;

    USize wide_len = 0;
    while(wide_z[wide_len] != 0) wide_len += 1;
    tmp_z = PushArrayZero(&temp, U16, wide_len + 5);
    if(wide_len) Platform_MemCopy(tmp_z, wide_z, wide_len * sizeof(U16));
    tmp_z[wide_len + 0] = L'.';
    tmp_z[wide_len + 1] = L't';
    tmp_z[wide_len + 2] = L'm';
    tmp_z[wide_len + 3] = L'p';
    tmp_z[wide_len + 4] = 0;

    HANDLE handle = CreateFileW((LPCWSTR)tmp_z,
                                GENERIC_WRITE,
                                0,
                                NULL,
                                CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL,
                                NULL);
    if(handle == INVALID_HANDLE_VALUE)
    {
        U32 win_err = GetLastError();
        ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                             "Could not create temporary file for '%.*s'", (int)path.len, (char *)path.data);
        goto cleanup;
    }

    B8 write_ok = true;
    U32 write_err = 0;
    const U8 *src = (const U8 *)bytes;
    USize at = 0;
    while(at < size)
    {
        USize remaining = size - at;
        DWORD chunk = (DWORD)(remaining < 0x40000000 ? remaining : 0x40000000);
        DWORD written = 0;
        if(!WriteFile(handle, src + at, chunk, &written, NULL) || written == 0)
        {
            write_err = GetLastError();
            if(write_err == 0) write_err = ERROR_WRITE_FAULT;
            write_ok = false;
            break;
        }
        at += written;
    }
    if(write_ok && !FlushFileBuffers(handle))
    {
        write_err = GetLastError();
        write_ok = false;
    }
    CloseHandle(handle);

    if(!write_ok)
    {
        DeleteFileW((LPCWSTR)tmp_z);
        ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, write_err,
                             "Could not write temporary file for '%.*s'", (int)path.len, (char *)path.data);
        goto cleanup;
    }

    if(!MoveFileExW((LPCWSTR)tmp_z, (LPCWSTR)wide_z, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        U32 win_err = GetLastError();
        DeleteFileW((LPCWSTR)tmp_z);
        ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, win_err,
                             "Could not replace '%.*s'", (int)path.len, (char *)path.data);
        goto cleanup;
    }
    ok = true;

cleanup:
    Arena_Release(&temp);
    return ok;
}

function String8
Platform_DialogPathClone(Arena *arena, const WCHAR *wide, USize len, ErrorStatus *err)
{
    String8 result = {};
    String16 s16 = {(U16 *)wide, len};
    if(!String8_FromUTF16(arena, s16, &result))
    {
        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8, "Dialog path could not be converted from UTF-16");
        return String8{};
    }
    return result;
}

// The app process is per-monitor DPI aware (Platform_EnableDpiAwareness). File
// dialogs are still opened under a per-monitor aware thread context so they
// render crisp even if the process awareness could not be raised.
typedef HANDLE (WINAPI *PlatformSetThreadDpiAwarenessContextFn)(HANDLE);

typedef struct PlatformDialogDpiScope
{
    PlatformSetThreadDpiAwarenessContextFn set_fn;
    HANDLE previous_context;
} PlatformDialogDpiScope;

function PlatformDialogDpiScope
Platform_DialogDpiAwarenessBegin(void)
{
    PlatformDialogDpiScope scope = {};
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if(!user32)
    {
        return scope;
    }

    PlatformSetThreadDpiAwarenessContextFn set_fn =
        (PlatformSetThreadDpiAwarenessContextFn)GetProcAddress(user32, "SetThreadDpiAwarenessContext");
    if(!set_fn)
    {
        return scope;
    }

    // DPI_AWARENESS_CONTEXT handles are negative pseudo-values:
    // -4 = PER_MONITOR_AWARE_V2 (Win10 1703+), -3 = PER_MONITOR_AWARE,
    // -2 = SYSTEM_AWARE. Try the sharpest one available on this OS.
    HANDLE previous = set_fn((HANDLE)(LONG_PTR)-4);
    if(!previous) previous = set_fn((HANDLE)(LONG_PTR)-3);
    if(!previous) previous = set_fn((HANDLE)(LONG_PTR)-2);
    if(previous)
    {
        scope.set_fn = set_fn;
        scope.previous_context = previous;
    }
    return scope;
}

function void
Platform_DialogDpiAwarenessEnd(PlatformDialogDpiScope *scope)
{
    if(scope->set_fn && scope->previous_context)
    {
        scope->set_fn(scope->previous_context);
    }
    *scope = {};
}

function B8
Platform_DialogOpenFile(Arena *arena, PlatformFileDialogKind kind, B8 multi, PlatformPathList *out, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_DialogOpenFile");

    B8 ok = false;
    B8 args_valid = (arena != null) && (out != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_DialogOpenFile: invalid argument");
    }
    else
    {
        *out = {};

        static const WCHAR filter_projects[] = L"Proyectos (*.cbor; *.json)\0*.cbor;*.json\0Todos (*.*)\0*.*\0";
        static const WCHAR filter_images[] = L"Im\u00e1genes (*.png; *.jpg; *.jpeg; *.bmp; *.gif; *.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tga\0Todos (*.*)\0*.*\0";
        static const WCHAR filter_audio[] = L"Audio (*.mp3; *.wav)\0*.mp3;*.wav\0Todos (*.*)\0*.*\0";

        const WCHAR *filter = filter_projects;
        if(kind == PlatformFileDialog_Images) filter = filter_images;
        else if(kind == PlatformFileDialog_Audio) filter = filter_audio;

        WCHAR file_buf[32768] = {};
        OPENFILENAMEW ofn = {};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_platform.hwnd;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = (DWORD)ArrayCount(file_buf);
        ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                    (multi ? OFN_ALLOWMULTISELECT : 0);

        PlatformDialogDpiScope dpi_scope = Platform_DialogDpiAwarenessBegin();
        BOOL dialog_ok = GetOpenFileNameW(&ofn);
        Platform_DialogDpiAwarenessEnd(&dpi_scope);

        if(!dialog_ok)
        {
            DWORD dialog_err = CommDlgExtendedError();
            if(dialog_err != 0)
            {
                ErrorStatus_SetWin32(err, ErrorCode_Platform_FileOpen, (U32)dialog_err,
                                     "Open file dialog failed (0x%X)", (unsigned)dialog_err);
            }
        }
        else
        {
            USize first_len = 0;
            while(first_len < ArrayCount(file_buf) && file_buf[first_len] != 0) first_len += 1;
            B8 single_select = !multi || first_len + 1 >= ArrayCount(file_buf) || file_buf[first_len + 1] == 0;
            if(single_select)
            {
                String8 path = Platform_DialogPathClone(arena, file_buf, first_len, err);
                B8 clone_ok = ErrorStatus_IsNone(err);
                if(clone_ok)
                {
                    out->paths = PushArray(arena, String8, 1);
                    out->paths[0] = path;
                    out->count = (path.len > 0) ? 1 : 0;
                    ok = (out->count > 0);
                }
            }
            else
            {
                // Multi-select: directory\0file1\0file2\0\0
                USize dir_len = first_len;
                USize scan = dir_len + 1;
                U32 count = 0;
                while(scan < ArrayCount(file_buf) && file_buf[scan] != 0)
                {
                    count += 1;
                    while(scan < ArrayCount(file_buf) && file_buf[scan] != 0) scan += 1;
                    scan += 1;
                }

                if(count > 0)
                {
                    out->paths = PushArrayZero(arena, String8, count);
                    out->count = count;
                    scan = dir_len + 1;
                    WCHAR combined[32768];
                    B8 all_paths_ok = true;
                    for(U32 i = 0; i < count && all_paths_ok; i += 1)
                    {
                        USize name_len = 0;
                        while(scan + name_len < ArrayCount(file_buf) && file_buf[scan + name_len] != 0) name_len += 1;
                        USize at = 0;
                        for(USize k = 0; k < dir_len && at + 1 < ArrayCount(combined); k += 1) combined[at++] = file_buf[k];
                        if(at > 0 && combined[at - 1] != L'\\' && combined[at - 1] != L'/')
                        {
                            if(at + 1 < ArrayCount(combined)) combined[at++] = L'\\';
                        }
                        for(USize k = 0; k < name_len && at + 1 < ArrayCount(combined); k += 1) combined[at++] = file_buf[scan + k];
                        combined[at] = 0;
                        String8 path = Platform_DialogPathClone(arena, combined, at, err);
                        B8 clone_ok = ErrorStatus_IsNone(err);
                        if(!clone_ok)
                        {
                            all_paths_ok = false;
                        }
                        else
                        {
                            out->paths[i] = path;
                            scan += name_len + 1;
                        }
                    }
                    ok = all_paths_ok;
                }
            }
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}

function B8
Platform_DialogSaveFile(Arena *arena, String8 default_name, PlatformFileDialogKind kind, String8 *out_path, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_DialogSaveFile");

    B8 ok = false;
    B8 args_valid = (arena != null) && (out_path != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_DialogSaveFile: invalid argument");
    }
    else
    {
        *out_path = {};

        static const WCHAR filter_projects[] = L"Proyectos (*.cbor)\0*.cbor\0Todos (*.*)\0*.*\0";
        static const WCHAR filter_images[] = L"Im\u00e1genes PNG (*.png)\0*.png\0Todos (*.*)\0*.*\0";
        static const WCHAR filter_audio[] = L"Audio (*.mp3; *.wav)\0*.mp3;*.wav\0Todos (*.*)\0*.*\0";

        const WCHAR *filter = filter_projects;
        const WCHAR *def_ext = L"cbor";
        if(kind == PlatformFileDialog_Images) { filter = filter_images; def_ext = L"png"; }
        else if(kind == PlatformFileDialog_Audio) { filter = filter_audio; def_ext = L"mp3"; }

        WCHAR file_buf[32768] = {};
        if(default_name.len > 0 && default_name.data)
        {
            Arena temp = Arena_Alloc(Kibibyte(32), 8);
            String16 wide = {};
            if(String16_FromUTF8(&temp, default_name, &wide))
            {
                USize copy_len = wide.len;
                if(copy_len >= ArrayCount(file_buf)) copy_len = ArrayCount(file_buf) - 1;
                for(USize i = 0; i < copy_len; i += 1) file_buf[i] = (WCHAR)wide.data[i];
                file_buf[copy_len] = 0;
            }
            Arena_Release(&temp);
        }

        OPENFILENAMEW ofn = {};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_platform.hwnd;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = (DWORD)ArrayCount(file_buf);
        ofn.lpstrDefExt = def_ext;
        ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

        PlatformDialogDpiScope dpi_scope = Platform_DialogDpiAwarenessBegin();
        BOOL dialog_ok = GetSaveFileNameW(&ofn);
        Platform_DialogDpiAwarenessEnd(&dpi_scope);

        if(!dialog_ok)
        {
            DWORD dialog_err = CommDlgExtendedError();
            if(dialog_err != 0)
            {
                ErrorStatus_SetWin32(err, ErrorCode_Platform_FileWrite, (U32)dialog_err,
                                     "Save file dialog failed (0x%X)", (unsigned)dialog_err);
            }
        }
        else
        {
            USize len = 0;
            while(len < ArrayCount(file_buf) && file_buf[len] != 0) len += 1;
            String8 path = Platform_DialogPathClone(arena, file_buf, len, err);
            B8 clone_ok = ErrorStatus_IsNone(err);
            if(clone_ok)
            {
                *out_path = path;
                ok = (path.len > 0);
            }
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}


function B8
Platform_TextFileLoad(Arena *arena, String8 path, TextEncoding hint, TextFile *out, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_TextFileLoad");

    B8 ok = false;
    B8 args_valid = (arena != null) && (out != null);
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_TextFileLoad: invalid argument");
    }
    else
    {
        *out = {};

        File raw = {};
        B8 loaded = Platform_FileLoad(arena, path, &raw, err);
        if(loaded)
        {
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

            B8 encoding_ok = true;
            if(bom_len > 0)
            {
                B8 hint_conflict = (hint != TextEncoding_Auto) && (hint != bom_encoding);
                if(hint_conflict)
                {
                    ErrorStatus_Set(err, ErrorCode_Text_UnknownEncoding,
                                    "File '%.*s' has a BOM that conflicts with the requested encoding",
                                    (int)path.len, (char *)path.data);
                    encoding_ok = false;
                }
                else
                {
                    source = bom_encoding;
                    had_bom = true;
                }
            }

            if(encoding_ok && source == TextEncoding_Auto)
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
                    B8 valid_utf8 = String8_ValidateUTF8(body, &bad_offset);
                    if(valid_utf8)
                    {
                        source = TextEncoding_Utf8;
                    }
                    else
                    {
                        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                                        "File '%.*s' is not valid UTF-8 (byte %llu)",
                                        (int)path.len, (char *)path.data,
                                        (unsigned long long)bad_offset);
                        encoding_ok = false;
                    }
                }
            }

            if(encoding_ok)
            {
                if(source == TextEncoding_Utf8)
                {
                    String8 body = {bytes.data + bom_len, bytes.len - bom_len};
                    USize bad_offset = 0;
                    B8 valid_utf8 = String8_ValidateUTF8(body, &bad_offset);
                    if(!valid_utf8)
                    {
                        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                                        "File '%.*s' is not valid UTF-8 (byte %llu)",
                                        (int)path.len, (char *)path.data,
                                        (unsigned long long)bad_offset);
                        encoding_ok = false;
                    }
                    else
                    {
                        out->text = body;
                    }
                }
                else if(source == TextEncoding_Utf16LE || source == TextEncoding_Utf16BE)
                {
                    USize body_len = bytes.len - bom_len;
                    B8 even_length = (body_len % 2) == 0;
                    if(!even_length)
                    {
                        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                                        "File '%.*s' has an odd byte count for UTF-16",
                                        (int)path.len, (char *)path.data);
                        encoding_ok = false;
                    }
                    else
                    {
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
                        B8 valid_utf16 = String16_Validate(s16);
                        if(!valid_utf16)
                        {
                            ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                                            "File '%.*s' contains invalid UTF-16",
                                            (int)path.len, (char *)path.data);
                            encoding_ok = false;
                        }
                        else
                        {
                            String8 utf8 = {};
                            B8 converted = String8_FromUTF16(arena, s16, &utf8);
                            if(!converted)
                            {
                                ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                                                "File '%.*s' could not be converted from UTF-16",
                                                (int)path.len, (char *)path.data);
                                encoding_ok = false;
                            }
                            else
                            {
                                out->text = utf8;
                            }
                        }
                    }
                }
                else
                {
                    ErrorStatus_Set(err, ErrorCode_Text_UnknownEncoding,
                                    "File '%.*s' requested an unsupported text encoding",
                                    (int)path.len, (char *)path.data);
                    encoding_ok = false;
                }
            }

            if(encoding_ok)
            {
                out->source = source;
                out->had_bom = had_bom;
                ok = true;
            }
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}


function B8
Platform_PumpMessages(MSG *msg)
{
    PLATFORM_TELE_PUSH("Platform_PumpMessages");

    B8 keep_pumping = true;
    while(keep_pumping && PeekMessageW(msg, NULL, 0, 0, PM_REMOVE))
    {
        if(msg->message == WM_QUIT)
        {
            g_platform.running = false;
            keep_pumping = false;
        }
        else
        {
            TranslateMessage(msg);
            DispatchMessageW(msg);
        }
    }

    PLATFORM_TELE_POP();
    return g_platform.running;
}

// Waits for the swap chain to accept a new frame while still pumping messages,
// so input never sits behind the presentation throttle. Call before rendering
// and present with sync_interval=0; this avoids Present(0) blocking the UI
// thread with queued mouse/keyboard messages.
function B8
Platform_WaitForFrameSlot(MSG *msg, HANDLE frame_latency_waitable)
{
    PLATFORM_TELE_PUSH("Platform_WaitForFrameSlot");

    B8 result = g_platform.running;
    B8 keep_waiting = (frame_latency_waitable != null);
    HANDLE waits[1] = {frame_latency_waitable};
    while(keep_waiting)
    {
        DWORD wait_result = MsgWaitForMultipleObjectsEx(1, waits, 100, QS_ALLINPUT,
                                                        MWMO_INPUTAVAILABLE);
        if(wait_result == WAIT_OBJECT_0)
        {
            result = g_platform.running;
            keep_waiting = false;
        }
        else if(wait_result == WAIT_OBJECT_0 + 1)
        {
            B8 pumped = Platform_PumpMessages(msg);
            if(!pumped)
            {
                result = false;
                keep_waiting = false;
            }
        }
        else
        {
            // Timeout, failure or device loss: proceed; the present path reports
            // the actual error.
            result = g_platform.running;
            keep_waiting = false;
        }
    }

    PLATFORM_TELE_POP();
    return result;
}

// GAME mode: waits for the next 60 Hz frame deadline while pumping input.
// Returns false when the app should exit.
function B8
Platform_WaitForGameFrame(MSG *msg)
{
    PLATFORM_TELE_PUSH("Platform_WaitForGameFrame");

    B8 result = g_platform.running;
    B8 keep_waiting = true;
    while(keep_waiting)
    {
        S64 now = Time_GetTicks();
        S64 remaining = g_platform.next_game_frame - now;
        if(remaining <= 0)
        {
            result = g_platform.running;
            keep_waiting = false;
        }
        else
        {
            F64 remaining_s = Time_TicksToSeconds(remaining);
            DWORD wait_ms = (DWORD)(remaining_s * 1000.0 + 0.999);
            if(wait_ms == 0) wait_ms = 1;

            DWORD wait_result = MsgWaitForMultipleObjectsEx(0, NULL, wait_ms,
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if(wait_result == WAIT_OBJECT_0)
            {
                B8 pumped = Platform_PumpMessages(msg);
                if(!pumped)
                {
                    result = false;
                    keep_waiting = false;
                }
                // Input arrived; keep waiting until the frame deadline so frames
                // stay paced at 60 Hz instead of firing once per message.
            }
            else
            {
                // Timeout, failure or unexpected wake: proceed; the frame loop and
                // present path report real errors.
                result = g_platform.running;
                keep_waiting = false;
            }
        }
    }

    PLATFORM_TELE_POP();
    return result;
}


//
// CLIPBOARD
//

function String8
Platform_ClipboardGetText(Arena *arena, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_ClipboardGetText");

    String8 result = {};
    if(!arena)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_ClipboardGetText: invalid arena");
    }
    else
    {
        B8 clipboard_open = (OpenClipboard(g_platform.hwnd) != 0);
        if(!clipboard_open)
        {
            U32 win_err = GetLastError();
            ErrorStatus_SetWin32(err, ErrorCode_Platform_Clipboard, win_err,
                                "Could not open clipboard");
        }
        else
        {
            HANDLE handle = GetClipboardData(CF_UNICODETEXT);
            if(handle)
            {
                const wchar_t *wide = (const wchar_t *)GlobalLock(handle);
                if(wide)
                {
                    USize wide_len = 0;
                    while(wide[wide_len]) wide_len += 1;

                    String16 source = {(U16 *)wide, wide_len};
                    String8 converted = {};
                    B8 converted_ok = String8_FromUTF16(arena, source, &converted);
                    if(converted_ok)
                    {
                        result = converted;
                    }
                    else
                    {
                        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf16,
                                        "Clipboard text contains invalid UTF-16");
                    }

                    GlobalUnlock(handle);
                }
                else
                {
                    U32 win_err = GetLastError();
                    ErrorStatus_SetWin32(err, ErrorCode_Platform_Clipboard, win_err,
                                        "Could not lock clipboard text");
                }
            }

            CloseClipboard();
        }
    }

    PLATFORM_TELE_POP();
    return result;
}

function B8
Platform_ClipboardSetText(Arena *arena, String8 text, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_ClipboardSetText");

    B8 ok = false;
    if(!arena)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Platform_ClipboardSetText: invalid arena");
    }
    else
    {
        B8 clipboard_open = (OpenClipboard(g_platform.hwnd) != 0);
        if(!clipboard_open)
        {
            U32 win_err = GetLastError();
            ErrorStatus_SetWin32(err, ErrorCode_Platform_Clipboard, win_err,
                                "Could not open clipboard");
        }
        else
        {
            EmptyClipboard();

            String16 wide = {};
            B8 convert_ok = String16_FromUTF8(arena, text, &wide);
            if(!convert_ok)
            {
                ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                                "Clipboard text is not valid UTF-8");
            }
            else
            {
                HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(U16) * (wide.len + 1));
                if(!memory)
                {
                    ErrorStatus_Set(err, ErrorCode_OutOfMemory, "GlobalAlloc failed for clipboard text");
                }
                else
                {
                    U16 *dst = (U16 *)GlobalLock(memory);
                    if(dst)
                    {
                        if(wide.len)
                        {
                            Platform_MemCopy(dst, wide.data, wide.len * sizeof(U16));
                        }
                        dst[wide.len] = 0;

                        GlobalUnlock(memory);

                        // on success the clipboard owns the memory
                        B8 clipboard_set = (SetClipboardData(CF_UNICODETEXT, memory) != 0);
                        if(clipboard_set)
                        {
                            ok = true;
                        }
                        else
                        {
                            U32 win_err = GetLastError();
                            ErrorStatus_SetWin32(err, ErrorCode_Platform_Clipboard, win_err,
                                                "SetClipboardData failed");
                            GlobalFree(memory);
                        }
                    }
                    else
                    {
                        U32 win_err = GetLastError();
                        ErrorStatus_SetWin32(err, ErrorCode_Platform_Clipboard, win_err,
                                            "Could not lock clipboard memory");
                        GlobalFree(memory);
                    }
                }
            }

            CloseClipboard();
        }
    }

    PLATFORM_TELE_POP();
    return ok;
}


// Per-monitor DPI awareness. Call once before creating any window; the app
// renders at physical device pixels and scales its UI layout logically.
function void
Platform_EnableDpiAwareness(void)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if(!user32)
    {
        return;
    }

    // DPI_AWARENESS_CONTEXT handles are negative pseudo-values:
    // -4 = PER_MONITOR_AWARE_V2 (Win10 1703+), -3 = PER_MONITOR_AWARE.
    typedef BOOL (WINAPI *SetProcessDpiAwarenessContextFn)(HANDLE);
    SetProcessDpiAwarenessContextFn set_ctx =
        (SetProcessDpiAwarenessContextFn)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if(set_ctx)
    {
        if(set_ctx((HANDLE)(LONG_PTR)-4)) return;
        if(set_ctx((HANDLE)(LONG_PTR)-3)) return;
    }

    typedef BOOL (WINAPI *SetProcessDPIAwareFn)(void);
    SetProcessDPIAwareFn set_aware =
        (SetProcessDPIAwareFn)GetProcAddress(user32, "SetProcessDPIAware");
    if(set_aware)
    {
        set_aware();
    }
}

function U32
Platform_GetSystemDpi(void)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if(user32)
    {
        typedef UINT (WINAPI *GetDpiForSystemFn)(void);
        GetDpiForSystemFn get_dpi =
            (GetDpiForSystemFn)GetProcAddress(user32, "GetDpiForSystem");
        if(get_dpi)
        {
            UINT dpi = get_dpi();
            if(dpi) return (U32)dpi;
        }
    }

    // GetDpiForSystem exists on Windows 10 1607+; 96 is the safe legacy DPI.
    return 96;
}

function U32
Platform_GetDpiForWindow(HWND hwnd)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if(user32)
    {
        typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
        GetDpiForWindowFn get_dpi =
            (GetDpiForWindowFn)GetProcAddress(user32, "GetDpiForWindow");
        if(get_dpi && hwnd)
        {
            UINT dpi = get_dpi(hwnd);
            if(dpi) return (U32)dpi;
        }
    }

    U32 system_dpi = Platform_GetSystemDpi();
    return system_dpi ? system_dpi : 96;
}

// executable directory, always ending in a separator.
global_var char g_platform_exe_dir[MAX_PATH];

function void
Platform_ResolveExeDir(void)
{
    WCHAR wide_path[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, wide_path, (DWORD)ArrayCount(wide_path));
    if(len == 0 || len >= ArrayCount(wide_path))
    {
        g_platform_exe_dir[0] = '\0';
        return;
    }

    g_platform_exe_dir[0] = '\0';

    Arena temp = Arena_Alloc(Kibibyte(64), 8);
    String16 src = {(U16 *)wide_path, (USize)len};
    String8 utf8 = {};
    if(String8_FromUTF16(&temp, src, &utf8))
    {
        USize copy_len = utf8.len;
        if(copy_len > sizeof(g_platform_exe_dir) - 1)
        {
            copy_len = sizeof(g_platform_exe_dir) - 1;
        }
        Platform_MemCopy(g_platform_exe_dir, utf8.data, copy_len);
        g_platform_exe_dir[copy_len] = '\0';

        while(copy_len > 0 && g_platform_exe_dir[copy_len - 1] != '\\' && g_platform_exe_dir[copy_len - 1] != '/')
        {
            copy_len -= 1;
        }
        g_platform_exe_dir[copy_len] = '\0';
    }
    Arena_Release(&temp);
}

// joins the executable directory with a relative path. Keeps resources
// (assets, log, screenshots) working no matter the process' working directory.
function char *
Platform_Path(char *buffer, USize cap, const char *relative)
{
    if(!buffer || cap == 0)
    {
        return buffer;
    }

    String8Buffer result = String8Buffer_Fixed(buffer, cap - 1);
    String8Buffer_PushCString(null, &result, g_platform_exe_dir);
    String8Buffer_PushCString(null, &result, relative);
    return buffer;
}

// Windows app theme preference (Settings > Personalization > Colors). Cached;
// Platform_RefreshSystemTheme invalidates it when WM_SETTINGCHANGE arrives.
global_var B8 g_platform_system_theme_valid = false;
global_var B8 g_platform_system_prefers_dark = false;

function B8
Platform_SystemPrefersDark(void)
{
    if(!g_platform_system_theme_valid)
    {
        g_platform_system_theme_valid = true;
        g_platform_system_prefers_dark = false;

        DWORD apps_use_light = 1;
        DWORD size = sizeof(apps_use_light);
        LONG result = RegGetValueW(HKEY_CURRENT_USER,
                                   L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                   L"AppsUseLightTheme",
                                   RRF_RT_REG_DWORD, NULL, &apps_use_light, &size);
        if(result == ERROR_SUCCESS)
        {
            g_platform_system_prefers_dark = (apps_use_light == 0);
        }
    }
    return g_platform_system_prefers_dark;
}

function void
Platform_RefreshSystemTheme(void)
{
    g_platform_system_theme_valid = false;
}



function void
Platform_Shutdown(void)
{
    if(g_platform.scratch.base)
    {
        Arena_Release(&g_platform.scratch);
    }
    g_platform.scratch = {};
}