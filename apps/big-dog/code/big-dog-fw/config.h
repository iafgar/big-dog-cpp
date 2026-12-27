#pragma once

// Compile-time configuration defaults, bounds and capacities.
//
// Values in AppConfig are runtime configuration; these macros only provide the
// defaults used when a field is zero-initialized and the limits used to
// validate/clamp explicit values. Naming: APP_CONF_<AREA>_<MIN|MAX|DEFAULT|DEFAULT_CAP>.

//
// Console / assertions
//
#ifndef APP_CONF_CONSOLE_DEFAULT
#define APP_CONF_CONSOLE_DEFAULT 1
#endif

//
// Window
//
#define APP_CONF_WINDOW_TITLE_DEFAULT "big-dog"
#define APP_CONF_WINDOW_WIDTH_MIN 320
#define APP_CONF_WINDOW_WIDTH_MAX 16384
#define APP_CONF_WINDOW_WIDTH_DEFAULT 1280
#define APP_CONF_WINDOW_HEIGHT_MIN 240
#define APP_CONF_WINDOW_HEIGHT_MAX 16384
#define APP_CONF_WINDOW_HEIGHT_DEFAULT 720

//
// Frame loop / display mode
//
#define APP_CONF_MODE_DEFAULT 1 // HostMode_App
#define APP_CONF_VSYNC_DEFAULT 1
#define APP_CONF_GAME_FRAME_HZ_MIN 1
#define APP_CONF_GAME_FRAME_HZ_MAX 1000
#define APP_CONF_GAME_FRAME_HZ_DEFAULT 60
#define APP_CONF_FALLBACK_FRAME_CAP_MIN 0
#define APP_CONF_FALLBACK_FRAME_CAP_MAX 1000
#define APP_CONF_FALLBACK_FRAME_CAP_DEFAULT 60

//
// Renderer
//
#define APP_CONF_MSAA_MIN 1
#define APP_CONF_MSAA_MAX 8
#define APP_CONF_MSAA_DEFAULT 1
#define APP_CONF_DEPTH_STENCIL_DEFAULT 0
#define APP_CONF_VIRTUAL_ASPECT_MIN 0.1f
#define APP_CONF_VIRTUAL_ASPECT_MAX 10.0f
#define APP_CONF_VIRTUAL_ASPECT_DEFAULT (16.0f / 9.0f)
#define APP_CONF_VIRTUAL_HEIGHT_MIN 1
#define APP_CONF_VIRTUAL_HEIGHT_MAX 16384
#define APP_CONF_VIRTUAL_HEIGHT_DEFAULT 720

//
// Fonts
//
#define APP_CONF_FONT_SIZE_MIN 6.0f
#define APP_CONF_FONT_SIZE_MAX 128.0f
#define APP_CONF_FONT_SIZE_DEFAULT 17.0f
#define APP_CONF_FONT_LIST_DEFAULT_CAP 8
#define APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP 16

//
// Audio
//
#define APP_CONF_AUDIO_DEFAULT 1
#define APP_CONF_AUDIO_VOICES_MIN 1
#define APP_CONF_AUDIO_VOICES_MAX 256
#define APP_CONF_AUDIO_VOICES_DEFAULT_CAP 32
#define APP_CONF_AUDIO_VOLUME_DB_MIN (-96.0f)
#define APP_CONF_AUDIO_VOLUME_DB_MAX 6.0f
#define APP_CONF_AUDIO_PITCH_SEMITONES_MIN (-24.0f)
#define APP_CONF_AUDIO_PITCH_SEMITONES_MAX 24.0f

//
// Development scaffolding
//
#define APP_CONF_AUTO_SCREENSHOT_SECONDS_MIN 0.0f
#define APP_CONF_AUTO_SCREENSHOT_SECONDS_MAX 3600.0f
#define APP_CONF_AUTO_SCREENSHOT_SECONDS_DEFAULT 0.0f

// Runtime configuration enums. Zero is always "use the default" so a
// zero-initialized AppConfig is valid.
typedef enum HostMode
{
    HostMode_Default = 0,
    HostMode_App = 1,
    HostMode_Game = 2,
} HostMode;

typedef enum HostToggle
{
    HostToggle_Default = 0,
    HostToggle_On = 1,
    HostToggle_Off = 2,
} HostToggle;
