#pragma once

// Host/app contract: runtime configuration, lifecycle hooks and frame-loop
// control. The host implementation (Win32/D3D11/input) lives in fw_host.h;
// applications only include this header (or fw_host.h in their entry file).

#include "base.h"
#include "config.h"
#include "ui_palette.h"

#define HOST_WAKE_NEVER_MS 0xFFFFFFFFu

//
// Frame loop control
//

typedef struct HostLoop
{
    U64 now_ms;
    B8 quit_requested;
    B8 needs_frame; // set by input or app actions; cleared before a frame
} HostLoop;

global_var HostLoop g_host_loop = {};

function void
Host_RequestFrame(void)
{
    g_host_loop.needs_frame = true;
}

function void
Host_RequestQuit(void)
{
    g_host_loop.quit_requested = true;
}

function B8
Host_TakeQuitRequest(void)
{
    B8 result = g_host_loop.quit_requested;
    g_host_loop.quit_requested = false;
    return result;
}

//
// Runtime configuration
//

typedef struct AppFontOption
{
    String8 path;
} AppFontOption;

typedef struct AppConfig
{
    String8 window_title;
    S32 window_width;       // 0 = APP_CONF_WINDOW_WIDTH_DEFAULT
    S32 window_height;      // 0 = APP_CONF_WINDOW_HEIGHT_DEFAULT
    S32 window_min_width;   // 0 = APP_CONF_WINDOW_WIDTH_MIN
    S32 window_min_height;  // 0 = APP_CONF_WINDOW_HEIGHT_MIN

    HostMode mode;          // 0 = APP_CONF_MODE_DEFAULT
    ThemeMode theme;        // 0 = ThemeMode_Light (default)
    HostToggle vsync;       // 0 = APP_CONF_VSYNC_DEFAULT
    HostToggle console;     // 0 = APP_CONF_CONSOLE_DEFAULT
    HostToggle audio;       // 0 = APP_CONF_AUDIO_DEFAULT; failure degrades with warning
    U32 audio_voice_cap;    // 0 = APP_CONF_AUDIO_VOICES_DEFAULT_CAP

    U32 msaa_samples;       // 0 = APP_CONF_MSAA_DEFAULT
    HostToggle depth_stencil; // 0 = APP_CONF_DEPTH_STENCIL_DEFAULT (off)
    F32 virtual_aspect_ratio; // 0 = APP_CONF_VIRTUAL_ASPECT_DEFAULT
    U32 virtual_reference_height; // 0 = APP_CONF_VIRTUAL_HEIGHT_DEFAULT

    U32 game_frame_hz;      // 0 = APP_CONF_GAME_FRAME_HZ_DEFAULT
    U32 fallback_frame_cap; // 0 = APP_CONF_FALLBACK_FRAME_CAP_DEFAULT
    F32 auto_screenshot_seconds; // 0 = disabled

    F32 default_font_size;  // 0 = first configured font size or APP_CONF_FONT_SIZE_DEFAULT
    const AppFontOption *fonts;
    U32 font_count;         // tried in order; failed entries are skipped
    const F32 *font_sizes;
    U32 font_size_count;
} AppConfig;

//
// Per-frame data passed to app hooks
//

typedef struct HostInput
{
    U32 key_count;
    const bool *keys_down;
    const bool *keys_pressed;
    const bool *keys_released;
    U32 mouse_button_count;
    const bool *mouse_down;
    const bool *mouse_pressed;
    const bool *mouse_released;
    S32 mouse_x;
    S32 mouse_y;
    F32 wheel;
    B8 focus_lost;
} HostInput;

typedef struct HostFrame
{
    U64 now_ms;
    F64 dt;
    F64 elapsed_seconds;
    B8 focus_lost;
} HostFrame;

struct R_DrawList;

//
// Application hooks (direct symbols, defined by the application entry file)
//

function AppConfig App_Config(void);
function B8 App_Init(ErrorStatus *err);
function void App_ProcessInput(const HostInput *input);
function void App_Update(const HostFrame *frame);
function void App_DrawFrame(R_DrawList *draw_list, const HostFrame *frame);
function B8 App_OnCloseRequest(void);
function U32 App_NextWakeMs(U64 now_ms);
function void App_Shutdown(void);
