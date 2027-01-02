#pragma once

// Framework host: Win32 window, D3D11 device, input pump, frame loop and
// entry point. Owns framework setup (deps, fonts, icons) and calls the app
// hooks declared in host.h. Applications include this once from their entry
// translation unit.

#include "fw.h"
#include <windowsx.h> // GET_X_LPARAM / GET_Y_LPARAM
#include <shellapi.h> // CommandLineToArgvW

#pragma comment(lib, "shell32.lib")

#define HOST_INPUT_KEYBOARD_KEYS_COUNT 256
#define HOST_INPUT_MOUSE_KEYS_COUNT 5

#define HOST_CLI_FIXED_DT_MIN 0.0001
#define HOST_CLI_FIXED_DT_MAX 10.0

struct HostInputState
{
    bool down[HOST_INPUT_KEYBOARD_KEYS_COUNT];
    bool pressed[HOST_INPUT_KEYBOARD_KEYS_COUNT];
    bool released[HOST_INPUT_KEYBOARD_KEYS_COUNT];
    int mouse_x, mouse_y;
    F32 wheel; // in notches: fractional for precision touchpads
    bool mouse_down[HOST_INPUT_MOUSE_KEYS_COUNT];
    bool mouse_pressed[HOST_INPUT_MOUSE_KEYS_COUNT];
    bool mouse_released[HOST_INPUT_MOUSE_KEYS_COUNT];
    bool focus_lost;
};

typedef struct HostSettings
{
    String8 window_title;
    S32 window_width;
    S32 window_height;
    S32 window_min_width;
    S32 window_min_height;
    HostMode mode;
    ThemeMode theme;
    B8 vsync;
    B8 console;
    B8 audio;
    U32 audio_voice_cap;
    U32 msaa_samples;
    B8 depth_stencil;
    F32 virtual_aspect_ratio;
    U32 virtual_reference_height;
    U32 game_frame_hz;
    U32 fallback_frame_cap;
    F32 auto_screenshot_seconds;
    F32 default_font_size;
    F32 font_sizes[APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP];
    U32 font_size_count;
    const AppFontOption *fonts;
    U32 font_count;
} HostSettings;

struct HostApp
{
    Arena persist;
    Arena frame;
    Arena assets;

    HostSettings settings;

    HostInputState input;
    UI_Event input_events[UI_MAX_EVENTS];
    U32 input_event_count;
    U16 pending_high_surrogate;

    Vec2F32 prev_mouse;

    S64 previous_frame;
    B8 in_frame;
    B8 input_changed; // user input arrived since the last frame
    B8 auto_screenshot_done;
};
global_var HostApp g_host = {};

// Deterministic/headless execution state. Zero-initialized means normal
// wall-clock GUI frames.
typedef struct HostDeterministicState
{
    B8 deterministic;
    B8 no_input;
    F64 fixed_dt;
    F64 fixed_elapsed;
    U32 frame_count;
    U64 frame_index;
} HostDeterministicState;

global_var HostDeterministicState g_host_det = {};

static const UINT HOST_FALLBACK_FRAME_CAP_LIMIT = 1000;
static const wchar_t HOST_WINDOW_CLASS_NAME[] = L"D3D11_C_API_Window";

//
// Configuration resolution
//

function B8
Host_ResolveToggle(HostToggle value, B8 default_value)
{
    if(value == HostToggle_On) return true;
    if(value == HostToggle_Off) return false;
    return default_value;
}

function S32
Host_ResolveInt(S32 value, S32 default_value, S32 min_value, S32 max_value, const char *name)
{
    if(value == 0)
    {
        return default_value;
    }
    if(value < min_value || value > max_value)
    {
        S32 clamped = value < min_value ? min_value : max_value;
        Log_WriteF(LogLevel_Warn, "config %s=%d out of range [%d..%d]; using %d",
                   name, value, min_value, max_value, clamped);
        return clamped;
    }
    return value;
}

function U32
Host_ResolveU32(U32 value, U32 default_value, U32 min_value, U32 max_value, const char *name)
{
    if(value == 0)
    {
        return default_value;
    }
    if(value < min_value || value > max_value)
    {
        U32 clamped = value < min_value ? min_value : max_value;
        Log_WriteF(LogLevel_Warn, "config %s=%u out of range [%u..%u]; using %u",
                   name, value, min_value, max_value, clamped);
        return clamped;
    }
    return value;
}

function F32
Host_ResolveF32(F32 value, F32 default_value, F32 min_value, F32 max_value, const char *name)
{
    if(value == 0.0f)
    {
        return default_value;
    }
    if(value < min_value || value > max_value)
    {
        F32 clamped = value < min_value ? min_value : max_value;
        Log_WriteF(LogLevel_Warn, "config %s=%f out of range [%f..%f]; using %f",
                   name, value, min_value, max_value, clamped);
        return clamped;
    }
    return value;
}

function void
Host_ResolveConfig(const AppConfig *cfg, HostSettings *out)
{
    *out = {};

    out->window_title = cfg->window_title;
    B8 has_title = cfg->window_title.data && cfg->window_title.len > 0;
    if(!has_title)
    {
        out->window_title = S(APP_CONF_WINDOW_TITLE_DEFAULT);
    }

    out->window_min_width = Host_ResolveInt(cfg->window_min_width, APP_CONF_WINDOW_WIDTH_MIN,
                                            APP_CONF_WINDOW_WIDTH_MIN, APP_CONF_WINDOW_WIDTH_MAX,
                                            "window_min_width");
    out->window_min_height = Host_ResolveInt(cfg->window_min_height, APP_CONF_WINDOW_HEIGHT_MIN,
                                             APP_CONF_WINDOW_HEIGHT_MIN, APP_CONF_WINDOW_HEIGHT_MAX,
                                             "window_min_height");
    out->window_width = Host_ResolveInt(cfg->window_width, APP_CONF_WINDOW_WIDTH_DEFAULT,
                                        APP_CONF_WINDOW_WIDTH_MIN, APP_CONF_WINDOW_WIDTH_MAX,
                                        "window_width");
    out->window_height = Host_ResolveInt(cfg->window_height, APP_CONF_WINDOW_HEIGHT_DEFAULT,
                                         APP_CONF_WINDOW_HEIGHT_MIN, APP_CONF_WINDOW_HEIGHT_MAX,
                                         "window_height");
    if(out->window_width < out->window_min_width) out->window_width = out->window_min_width;
    if(out->window_height < out->window_min_height) out->window_height = out->window_min_height;

    HostMode mode = cfg->mode;
    if(mode == HostMode_Default)
    {
        mode = (HostMode)APP_CONF_MODE_DEFAULT;
    }
    if(mode != HostMode_App && mode != HostMode_Game)
    {
        Log_WriteF(LogLevel_Warn, "config mode=%d invalid; using default", (int)mode);
        mode = (HostMode)APP_CONF_MODE_DEFAULT;
    }
    out->mode = mode;

    ThemeMode theme = cfg->theme;
    if(theme != ThemeMode_Light && theme != ThemeMode_Dark)
    {
        Log_WriteF(LogLevel_Warn, "config theme=%d invalid; using light", (int)theme);
        theme = ThemeMode_Light;
    }
    out->theme = theme;

    out->vsync = Host_ResolveToggle(cfg->vsync, (B8)APP_CONF_VSYNC_DEFAULT);
    out->console = Host_ResolveToggle(cfg->console, (B8)APP_CONF_CONSOLE_DEFAULT);
    out->audio = Host_ResolveToggle(cfg->audio, (B8)APP_CONF_AUDIO_DEFAULT);
    out->audio_voice_cap = Host_ResolveU32(cfg->audio_voice_cap,
                                           APP_CONF_AUDIO_VOICES_DEFAULT_CAP,
                                           APP_CONF_AUDIO_VOICES_MIN,
                                           APP_CONF_AUDIO_VOICES_MAX,
                                           "audio_voice_cap");

    out->msaa_samples = Host_ResolveU32(cfg->msaa_samples, APP_CONF_MSAA_DEFAULT,
                                        APP_CONF_MSAA_MIN, APP_CONF_MSAA_MAX, "msaa_samples");
    out->depth_stencil = Host_ResolveToggle(cfg->depth_stencil,
                                            (B8)APP_CONF_DEPTH_STENCIL_DEFAULT);
    out->virtual_aspect_ratio = Host_ResolveF32(cfg->virtual_aspect_ratio,
                                                APP_CONF_VIRTUAL_ASPECT_DEFAULT,
                                                APP_CONF_VIRTUAL_ASPECT_MIN,
                                                APP_CONF_VIRTUAL_ASPECT_MAX,
                                                "virtual_aspect_ratio");
    out->virtual_reference_height = Host_ResolveU32(cfg->virtual_reference_height,
                                                    APP_CONF_VIRTUAL_HEIGHT_DEFAULT,
                                                    APP_CONF_VIRTUAL_HEIGHT_MIN,
                                                    APP_CONF_VIRTUAL_HEIGHT_MAX,
                                                    "virtual_reference_height");
    out->game_frame_hz = Host_ResolveU32(cfg->game_frame_hz, APP_CONF_GAME_FRAME_HZ_DEFAULT,
                                         APP_CONF_GAME_FRAME_HZ_MIN, APP_CONF_GAME_FRAME_HZ_MAX,
                                         "game_frame_hz");
    out->fallback_frame_cap = Host_ResolveU32(cfg->fallback_frame_cap,
                                              APP_CONF_FALLBACK_FRAME_CAP_DEFAULT,
                                              APP_CONF_FALLBACK_FRAME_CAP_MIN,
                                              APP_CONF_FALLBACK_FRAME_CAP_MAX,
                                              "fallback_frame_cap");
    out->auto_screenshot_seconds = Host_ResolveF32(cfg->auto_screenshot_seconds,
                                                   APP_CONF_AUTO_SCREENSHOT_SECONDS_DEFAULT,
                                                   APP_CONF_AUTO_SCREENSHOT_SECONDS_MIN,
                                                   APP_CONF_AUTO_SCREENSHOT_SECONDS_MAX,
                                                   "auto_screenshot_seconds");

    out->fonts = cfg->fonts;
    if(!cfg->fonts || cfg->font_count == 0)
    {
        out->font_count = 0;
    }
    else
    {
        U32 font_count = cfg->font_count;
        if(font_count > APP_CONF_FONT_LIST_DEFAULT_CAP)
        {
            Log_WriteF(LogLevel_Warn, "config font_count=%u exceeds default cap %u; truncating",
                       font_count, (U32)APP_CONF_FONT_LIST_DEFAULT_CAP);
            font_count = APP_CONF_FONT_LIST_DEFAULT_CAP;
        }
        out->font_count = font_count;
    }

    if(cfg->font_sizes && cfg->font_size_count > 0)
    {
        U32 count = cfg->font_size_count;
        if(count > APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP)
        {
            Log_WriteF(LogLevel_Warn, "config font_size_count=%u exceeds cap %u; truncating",
                       count, (U32)APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP);
            count = APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP;
        }
        out->font_size_count = count;
        for(U32 i = 0; i < count; i += 1)
        {
            F32 size = cfg->font_sizes[i];
            if(size == 0.0f) size = APP_CONF_FONT_SIZE_DEFAULT;
            if(size < APP_CONF_FONT_SIZE_MIN) size = APP_CONF_FONT_SIZE_MIN;
            if(size > APP_CONF_FONT_SIZE_MAX) size = APP_CONF_FONT_SIZE_MAX;
            out->font_sizes[i] = size;
        }
    }
    else
    {
        out->font_size_count = 1;
        out->font_sizes[0] = APP_CONF_FONT_SIZE_DEFAULT;
    }

    F32 default_size = cfg->default_font_size;
    if(default_size <= 0.0f)
    {
        default_size = out->font_sizes[0];
    }
    if(default_size < APP_CONF_FONT_SIZE_MIN) default_size = APP_CONF_FONT_SIZE_MIN;
    if(default_size > APP_CONF_FONT_SIZE_MAX) default_size = APP_CONF_FONT_SIZE_MAX;
    out->default_font_size = default_size;
}

//
// Input
//

function void
Host_ResetInputTransitions(void)
{
    Platform_MemSet(g_host.input.pressed, 0, sizeof(g_host.input.pressed));
    Platform_MemSet(g_host.input.released, 0, sizeof(g_host.input.released));
    Platform_MemSet(g_host.input.mouse_pressed, 0, sizeof(g_host.input.mouse_pressed));
    Platform_MemSet(g_host.input.mouse_released, 0, sizeof(g_host.input.mouse_released));
    g_host.input.wheel = 0;
    g_host.input.focus_lost = false;
    g_host.input_event_count = 0;
    g_host.pending_high_surrogate = 0;
}

function void
Host_PushEvent(UI_Event event)
{
    if(g_host.input_event_count < UI_MAX_EVENTS)
    {
        g_host.input_events[g_host.input_event_count++] = event;
    }
    g_host.input_changed = true;
}

function UI_Mods
Host_CurrentMods(void)
{
    UI_Mods mods = 0;

    // GetKeyState() covers keys held before the window got focus; the tracked
    // state makes the modifiers consistent with the rest of the input model.
    if((GetKeyState(VK_CONTROL) & 0x8000) || g_host.input.down[VK_CONTROL]) mods |= UI_Mod_Ctrl;
    if((GetKeyState(VK_SHIFT) & 0x8000) || g_host.input.down[VK_SHIFT])     mods |= UI_Mod_Shift;
    if((GetKeyState(VK_MENU) & 0x8000) || g_host.input.down[VK_MENU])       mods |= UI_Mod_Alt;

    return mods;
}

function void
Host_SetKeyState(UINT key, bool is_down)
{
    if(key >= HOST_INPUT_KEYBOARD_KEYS_COUNT)
    {
        return;
    }

    bool was_down = g_host.input.down[key];
    if(is_down && !was_down)
    {
        g_host.input.pressed[key] = true;
        g_host.input_changed = true;
    }

    if(!is_down && was_down)
    {
        g_host.input.released[key] = true;
        g_host.input_changed = true;
    }

    g_host.input.down[key] = is_down;
}

function void
Host_SetMouseState(int button, bool is_down)
{
    if(button < 0 || button >= HOST_INPUT_MOUSE_KEYS_COUNT)
    {
        return;
    }

    bool was_down = g_host.input.mouse_down[button];
    if(is_down && !was_down)
    {
        g_host.input.mouse_pressed[button] = true;
        g_host.input_changed = true;
    }

    if(!is_down && was_down)
    {
        g_host.input.mouse_released[button] = true;
        g_host.input_changed = true;
    }

    g_host.input.mouse_down[button] = is_down;
}

// Keys delivered through WM_SYS* that belong to Windows/DefWindowProc instead
// of the app (Alt+F4 closes, Alt+Tab switches, Alt+Esc/Alt+Space system menu...).
function B8
Host_IsSystemAltComboKey(UINT key)
{
    B8 is_system = key == VK_F4 ||
                   key == VK_SPACE ||
                   key == VK_TAB ||
                   key == VK_ESCAPE ||
                   key == VK_SNAPSHOT ||
                   key == VK_F6;
    return is_system;
}

function B8
Host_IsAltLetterOrDigit(UINT key)
{
    B8 is_letter = key >= 'A' && key <= 'Z';
    B8 is_digit = key >= '0' && key <= '9';
    return (B8)(is_letter || is_digit);
}

function void Host_RenderFrame(B8 continuous_frame, B8 sync_present);

function B8
Host_IsInputMessage(UINT msg)
{
    B8 is_input = msg == WM_KEYDOWN ||
                  msg == WM_KEYUP ||
                  msg == WM_SYSKEYDOWN ||
                  msg == WM_SYSKEYUP ||
                  msg == WM_SYSCHAR ||
                  msg == WM_CHAR ||
                  msg == WM_KILLFOCUS ||
                  msg == WM_MOUSEMOVE ||
                  msg == WM_LBUTTONDOWN ||
                  msg == WM_LBUTTONUP ||
                  msg == WM_RBUTTONDOWN ||
                  msg == WM_RBUTTONUP ||
                  msg == WM_MBUTTONDOWN ||
                  msg == WM_MBUTTONUP ||
                  msg == WM_MOUSEWHEEL;
    return is_input;
}

function LRESULT CALLBACK
Host_WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    B8 drop_input = g_host_det.deterministic || g_host_det.no_input;
    if(drop_input && Host_IsInputMessage(msg))
    {
        return 0;
    }
    if(g_host_det.deterministic && msg == WM_DPICHANGED)
    {
        return 0;
    }

    switch(msg)
    {
    case WM_CLOSE:
    {
        if(App_OnCloseRequest())
        {
            DestroyWindow(hwnd);
        }
    } break;
    case WM_DESTROY:
    {
        g_platform.running = false;
        PostQuitMessage(0);
    } break;
    case WM_ERASEBKGND:
    {
        return 1;
    } break;
    case WM_PAINT:
    {
        // Drawing is done through D3D; validate so the invalid region does not
        // keep generating WM_PAINT, and schedule a redraw for the event.
        ValidateRect(hwnd, NULL);
    } break;
    case WM_SHOWWINDOW:
    case WM_ACTIVATE:
    {
        LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);
        Host_RequestFrame();
        return result;
    } break;
    case WM_DPICHANGED:
    {
        UINT new_dpi = HIWORD(wparam);
        const RECT *suggested = (const RECT *)lparam;
        if(new_dpi > 0)
        {
            g_render.ui_scale = (F32)new_dpi / 96.0f;
            TT_FontAtlasSetScale(&g_font.data, Render_UiScale());
        }
        if(suggested)
        {
            SetWindowPos(hwnd, NULL,
                         suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        Host_RequestFrame();
        return 0;
    } break;
    case WM_KEYDOWN:
    {
        UINT key = (UINT)wparam;

        // keep repeats flowing to the event queue (text editing needs them) but
        // `pressed[]` still only fires on the first press.
        Host_SetKeyState(key, true);

        B8 ctrl_down = ((GetKeyState(VK_CONTROL) & 0x8000) != 0) ||
                       g_host.input.down[VK_CONTROL];
        B8 telemetry_combo = key == VK_F10 && ctrl_down && !(lparam & (1LL << 30));
        if(telemetry_combo)
        {
            Tele_CaptureRequest(TELE_CAPTURE_MAX_FRAMES);
        }

        UI_Event event = {};
        event.kind = UI_EventKind_Key;
        event.key = key;
        event.mods = Host_CurrentMods();
        event.repeated = (lparam & (1LL << 30)) != 0;
        Host_PushEvent(event);
    } break;
    case WM_KEYUP:
    {
        Host_SetKeyState((UINT)wparam, false);
    } break;
    case WM_SYSKEYDOWN:
    {
        UINT key = (UINT)wparam;

        Host_SetKeyState(key, true);

        B8 alt_key = (B8)(key == VK_MENU);
        if(!alt_key)
        {
            UI_Mods mods = Host_CurrentMods();
            B8 alt_held = ((mods & UI_Mod_Alt) != 0) || ((lparam & (1LL << 29)) != 0);
            B8 ctrl_held = (mods & UI_Mod_Ctrl) != 0;
            B8 system_combo = (B8)(alt_held && Host_IsSystemAltComboKey(key));
            if(system_combo)
            {
                LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);
                // Menu/window switching can swallow the matching key-up; drop
                // the tracked state so a key doesn't stay stuck down.
                Host_SetKeyState(key, false);
                Host_RequestFrame();
                return result;
            }

            B8 alt_letter = (B8)(alt_held && Host_IsAltLetterOrDigit(key));
            B8 altgr_combo = (B8)(alt_letter && ctrl_held);
            if(altgr_combo)
            {
                // Ctrl+Alt is AltGr on Spanish/LatAm layouts: the character
                // still arrives through WM_CHAR; keep it away from menus.
            }
            else
            {
                UI_Event event = {};
                event.kind = UI_EventKind_Key;
                event.key = key;
                event.mods = mods;
                if(alt_letter)
                {
                    event.mods |= UI_Mod_Alt;
                }
                event.repeated = (lparam & (1LL << 30)) != 0;
                Host_PushEvent(event);
            }
        }
    } break;
    case WM_SYSKEYUP:
    {
        UINT key = (UINT)wparam;
        Host_SetKeyState(key, false);

        if(Host_IsSystemAltComboKey(key))
        {
            LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);
            Host_RequestFrame();
            return result;
        }
    } break;
    case WM_SYSCHAR:
    {
        // Alt+letter shouldn't beep or become text; regular WM_CHAR (AltGr
        // included) keeps feeding UI_EventKind_Text.
        return 0;
    } break;
    case WM_CHAR:
    {
        U32 codepoint = (U32)wparam;

        // control characters are handled as keys, not text
        if(codepoint >= 0x20 && codepoint != 0x7F)
        {
            if(codepoint >= 0xD800 && codepoint <= 0xDBFF)
            {
                // high surrogate: wait for the low half
                g_host.pending_high_surrogate = (U16)codepoint;
            }
            else if(codepoint >= 0xDC00 && codepoint <= 0xDFFF && g_host.pending_high_surrogate)
            {
                U32 combined = 0x10000 +
                               (((U32)g_host.pending_high_surrogate - 0xD800) << 10) +
                               (codepoint - 0xDC00);

                g_host.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = combined;
                Host_PushEvent(event);
            }
            else
            {
                g_host.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = codepoint;
                Host_PushEvent(event);
            }
        }
    } break;
    case WM_KILLFOCUS:
    {
        g_host.input.focus_lost = true;
        g_host.input_changed = true;

        // drop held keys so we don't leave anything "stuck down"
        Platform_MemSet(g_host.input.down, 0, sizeof(g_host.input.down));
        Platform_MemSet(g_host.input.mouse_down, 0, sizeof(g_host.input.mouse_down));
    } break;
    case WM_MOUSEMOVE:
    {
        int mx = GET_X_LPARAM(lparam);
        int my = GET_Y_LPARAM(lparam);
        if(mx != g_host.input.mouse_x || my != g_host.input.mouse_y)
        {
            g_host.input.mouse_x = mx;
            g_host.input.mouse_y = my;
            g_host.input_changed = true;
        }
    } break;
    case WM_LBUTTONDOWN:
    {
        Host_SetMouseState(0, true);
        SetCapture(hwnd);
    } break;
    case WM_LBUTTONUP:
    {
        Host_SetMouseState(0, false);
        ReleaseCapture();
    } break;
    case WM_RBUTTONDOWN:
    {
        Host_SetMouseState(1, true);
        SetCapture(hwnd);
    } break;
    case WM_RBUTTONUP:
    {
        Host_SetMouseState(1, false);
        ReleaseCapture();
    } break;
    case WM_MBUTTONDOWN:
    {
        Host_SetMouseState(2, true);
        SetCapture(hwnd);
    } break;
    case WM_MBUTTONUP:
    {
        Host_SetMouseState(2, false);
        ReleaseCapture();
    } break;
    case WM_MOUSEWHEEL:
    {
        // Precision touchpads send deltas smaller than WHEEL_DELTA: keep the
        // fractional notch instead of truncating the division to zero.
        F32 delta = (F32)GET_WHEEL_DELTA_WPARAM(wparam) / (F32)WHEEL_DELTA;
        if(delta != 0.0f)
        {
            // A fast swipe followed by a reversal can leave a batch of old
            // deltas queued before the first delta in the new direction. When
            // the sign flips, drop that pending backlog so the scroll reverses
            // immediately instead of draining the old direction first.
            F32 *wheel = &g_host.input.wheel;
            if(*wheel != 0.0f && ((delta > 0.0f) != (*wheel > 0.0f)))
            {
                *wheel = delta;
            }
            else
            {
                *wheel += delta;
            }
            g_host.input_changed = true;
        }
    } break;
    case WM_SETTINGCHANGE:
    {
        Platform_RefreshSystemTheme();
        Host_RequestFrame();
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    } break;
    case WM_SIZE:
    {
        if(g_host_det.deterministic)
        {
            return 0;
        }
        if(g_render.swap_chain && wparam != SIZE_MINIMIZED)
        {
            UINT width = LOWORD(lparam);
            UINT height = HIWORD(lparam);

            if(width && height)
            {
                // Record the size. If the app is already running, apply it and
                // render right away: interactive resizing runs inside Windows'
                // modal sizing loop, where the main frame loop is blocked.
                g_render.pending_width = width;
                g_render.pending_height = height;
                g_render.has_pending_resize = true;

                if(g_platform.running && !g_host.in_frame)
                {
                    D3D11_ApplyPendingResize();
                    // Consume the request set by the messages pumped so far;
                    // anything raised by the frame itself (e.g. an action) sets
                    // it again and gets its own follow-up frame.
                    g_host_loop.needs_frame = false;
                    Host_RenderFrame((B8)(g_host.settings.mode == HostMode_Game), false);
                    Host_ResetInputTransitions();
                    return 0;
                }
            }
        }
    } break;
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    // Every handled system/input event may change what is on screen.
    Host_RequestFrame();
    return 0;
}

//
// Fonts / framework assets
//

function B8
Host_LoadAssets(ErrorStatus *err)
{
    Tele_PushFunc();

    B8 ok = false;
    B8 atlas_loaded = false;
    ErrorStatus last_font_error = {};

    Tele_PushScope("Font.Load");
    for(U32 i = 0; i < g_host.settings.font_count; i += 1)
    {
        const AppFontOption *option = &g_host.settings.fonts[i];
        if(!option->path.data || option->path.len == 0)
        {
            continue;
        }

        ErrorStatus font_err = {};
        B8 font_ok = false;
        if(!atlas_loaded)
        {
            font_ok = TT_FontAtlasLoad(&g_host.assets, option->path, &g_font.data, &font_err);
        }
        else
        {
            font_ok = TT_FontAtlasAddFace(&g_font.data, option->path, &font_err);
        }

        if(font_ok)
        {
            atlas_loaded = true;
            continue;
        }

        Log_WriteF(LogLevel_Warn, "font '%.*s' failed: %s",
                   (int)option->path.len, (char *)option->path.data,
                   ErrorStatus_Message(&font_err));
        last_font_error = font_err;
    }
    Tele_PopScope();

    if(!atlas_loaded)
    {
        if(g_host.settings.font_count == 0)
        {
            ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode, "No fonts configured");
        }
        else if(!ErrorStatus_IsNone(&last_font_error))
        {
            *err = last_font_error;
            ErrorStatus_AddContext(err, "host: no font could be loaded");
        }
        else
        {
            ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode, "No valid font could be loaded");
        }
        ErrorStatus_AddContext(err, "Host_LoadAssets");
        goto cleanup;
    }

    TT_FontAtlasSetScale(&g_font.data, Render_UiScale());

    // Warm the configured font-size list so startup work happens here.
    for(U32 i = 0; i < g_host.settings.font_size_count; i += 1)
    {
        TT_FontAtSize(&g_font.data, g_host.settings.font_sizes[i]);
    }

    Tele_PushScope("Font.Upload");
    ok = D3D11_FontUpload(&g_font, err);
    Tele_PopScope();
    if(!ok)
    {
        ErrorStatus_AddContext(err, "Host_LoadAssets");
        goto cleanup;
    }

    Tele_PushScope("Icons.Init");
    ok = Icon_Init(&g_host.assets, err);
    Tele_PopScope();
    if(!ok)
    {
        ErrorStatus_AddContext(err, "Host_LoadAssets");
        goto cleanup;
    }

    g_font_texture.srv = g_font.srv;
    g_font_texture.sampler = g_render.blit_sampler;
    g_font_texture.width = (U32)g_font.data.width;
    g_font_texture.height = (U32)g_font.data.height;
    ok = true;

cleanup:
    Tele_PopFunc();
    return ok;
}

function void
Host_ShutdownResources(void)
{
    Tele_PushScope("Audio.Shutdown");
    Audio_Shutdown();
    Tele_PopScope();

    Tele_PushScope("D3D.FontShutdown");
    D3D11_FontRelease(&g_font);
    TT_FontAtlasShutdown(&g_font.data);
    Tele_PopScope();

    Tele_PushScope("D3D.Shutdown");
    D3D11_TextureRelease(&g_icon_texture);
    Platform_MemZero(&g_font_texture, sizeof(g_font_texture));
    D3D11_Shutdown();
    Tele_PopScope();

    Tele_PushScope("UI.Shutdown");
    UI_Shutdown();
    Tele_PopScope();

    Tele_PushScope("Arena.Shutdown");
    if(g_host.assets.base)
    {
        Arena_Release(&g_host.assets);
    }

    if(g_host.persist.base)
    {
        Arena_Release(&g_host.persist);
    }

    if(g_host.frame.base)
    {
        Arena_Release(&g_host.frame);
    }
    Tele_PopScope();
}

//
// Frame
//

function void
Host_DrawFrame(F64 elapsed_seconds, B8 sync_present, const HostFrame *frame)
{
    Tele_PushFunc();
    (void)elapsed_seconds;

    R3D_DrawList scene3d = {};
    App_DrawScene(&scene3d, frame);

    R_DrawList ui_list;
    F32 ui_scale = Render_UiScale();
    F32 ui_w = (F32)g_render.render_width / ui_scale;
    F32 ui_h = (F32)g_render.render_height / ui_scale;
    R_Begin(&ui_list, &g_host.frame, ui_w, ui_h, &g_font_texture);
    ui_list.pixel_scale = ui_scale;
    UI_Draw(&ui_list);
    App_DrawFrame(&ui_list, frame);

    D3D11_DrawAndPresent(&ui_list, &scene3d, sync_present);

    if(g_host.input.pressed[VK_F12])
    {
        char shot_path[HOST_CLI_PATH_CAP];
        Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
        if(!D3D11_SaveScreenshot(shot_path))
        {
            Log_WriteF(LogLevel_Error, "[capture] F12 screenshot failed: %s", shot_path);
        }
    }

    F32 auto_seconds = g_host.settings.auto_screenshot_seconds;
    B8 auto_screenshot_due = auto_seconds > 0.0f &&
                             !g_host.auto_screenshot_done &&
                             elapsed_seconds >= (F64)auto_seconds;
    if(auto_screenshot_due)
    {
        g_host.auto_screenshot_done = true;
        char shot_path[HOST_CLI_PATH_CAP];
        B8 use_cli_path = g_host_det.deterministic && g_host_cli.has_screenshot;
        if(use_cli_path)
        {
            Platform_MemCopy(shot_path, g_host_cli.screenshot,
                             String8_CStringLength(g_host_cli.screenshot) + 1);
        }
        else
        {
            Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
        }
        if(!D3D11_SaveScreenshot(shot_path))
        {
            Log_WriteF(LogLevel_Error, "[capture] auto screenshot failed: %s", shot_path);
        }
    }

    Tele_PopFunc();
}

function void
Host_RenderFrame(B8 continuous_frame, B8 sync_present)
{
    if(g_host.in_frame)
    {
        return;
    }

    g_host.in_frame = true;

    B8 deterministic = g_host_det.deterministic;
    B8 no_input = deterministic || g_host_det.no_input;
    F64 delta = 0.0;
    F64 elapsed = 0.0;
    if(deterministic)
    {
        // Deterministic frames ignore wall clock entirely: fixed step, no
        // sleep/waitable pacing and elapsed derived from the frame index.
        delta = g_host_det.fixed_dt;
        elapsed = (F64)(g_host_det.frame_index + 1) * g_host_det.fixed_dt;
        g_host_det.fixed_elapsed = elapsed;
        g_host_loop.now_ms = (U64)(elapsed * 1000.0 + 0.5);
    }
    else
    {
        // Smooth frame
        S64 now = Time_GetTicks();
        delta = Time_TicksToSeconds(now - g_host.previous_frame);
        B8 game_mode = (g_host.settings.mode == HostMode_Game);
        B8 use_fallback_cap = !game_mode &&
                              !g_host.settings.vsync &&
                              g_host.settings.fallback_frame_cap > 0;
        if(use_fallback_cap)
        {
            F64 target = 1.0 / (F64)g_host.settings.fallback_frame_cap;
            if(delta < target)
            {
                DWORD sleep_ms = (DWORD)((target - delta) * 1000.0);
                if(sleep_ms > 0)
                {
                    Sleep(sleep_ms);
                }

                do
                {
                    now = Time_GetTicks();
                    delta = Time_TicksToSeconds(now - g_host.previous_frame);
                } while(delta < target);
            }
        }

        g_host.previous_frame = now;
        elapsed = Time_TicksToSeconds(now - g_platform.start_time);
    }

    if(no_input)
    {
        // Headless deterministic and --no-input: zero input state, no mouse
        // hover/transitions and no OS key state reads.
        Platform_MemZero(&g_host.input, sizeof(g_host.input));
        g_host.input.mouse_x = -1;
        g_host.input.mouse_y = -1;
        g_host.input_changed = false;
        g_host.input_event_count = 0;
        g_host.pending_high_surrogate = 0;
    }

    // per-frame arena: strings, the box list and UI geometry all come from
    // here and are dropped once per frame.
    Arena_SetPos(&g_host.frame, 0);
    TT_FontAtlasBeginFrame(&g_font.data);

    Tele_PushScope("Input");
    // the UI lives in render space; APP mode maps 1:1 to the client area.
    UI_Input ui_input = {};
    if(no_input)
    {
        ui_input.mouse = V2(-1.0f, -1.0f);
        ui_input.mouse_delta = V2(0.0f, 0.0f);
        g_host.prev_mouse = ui_input.mouse;
    }
    else
    {
        ui_input.mouse = Render_DisplayToRender(V2((F32)g_host.input.mouse_x,
                                                     (F32)g_host.input.mouse_y));

        Vec2F32 mouse_delta = Vec2F32_Sub(ui_input.mouse, g_host.prev_mouse);
        ui_input.mouse_delta = V2(Clamp(-200.0f, mouse_delta.x, 200.0f),
                                  Clamp(-200.0f, mouse_delta.y, 200.0f));
        g_host.prev_mouse = ui_input.mouse;
    }

    ui_input.left_down = g_host.input.mouse_down[0];
    ui_input.left_pressed = g_host.input.mouse_pressed[0];
    ui_input.left_released = g_host.input.mouse_released[0];
    ui_input.right_pressed = g_host.input.mouse_pressed[1];
    ui_input.middle_pressed = g_host.input.mouse_pressed[2];
    ui_input.wheel = g_host.input.wheel;

    B8 alt_held = g_host.input.down[VK_MENU];
    B8 ctrl_held = no_input ? false : (((GetKeyState(VK_CONTROL) & 0x8000) != 0) ||
                                       g_host.input.down[VK_CONTROL]);
    ui_input.tab_pressed = g_host.input.pressed[VK_TAB] && !alt_held;
    ui_input.nav_prev_pressed = (g_host.input.pressed[VK_LEFT] ||
                                 g_host.input.pressed[VK_UP] ||
                                 (g_host.input.pressed[VK_TAB] && g_host.input.down[VK_SHIFT])) &&
                                !alt_held;
    ui_input.nav_next_pressed = (g_host.input.pressed[VK_RIGHT] ||
                                 g_host.input.pressed[VK_DOWN]) &&
                                !alt_held;
    ui_input.accept_pressed = (g_host.input.pressed[VK_RETURN] ||
                               g_host.input.pressed[VK_SPACE]) &&
                              !alt_held;
    ui_input.cancel_pressed = g_host.input.pressed[VK_ESCAPE] && !alt_held;
    ui_input.shift_down = no_input ? false :
                          (((GetKeyState(VK_SHIFT) & 0x8000) != 0) || g_host.input.down[VK_SHIFT]);
    ui_input.alt_down = alt_held;
    // Ctrl+Alt is AltGr on Spanish/LatAm layouts: it must not count as a clean
    // Alt tap even if the Alt key itself arrived as VK_MENU.
    ui_input.alt_pressed = g_host.input.pressed[VK_MENU] && !ctrl_held;
    ui_input.alt_released = g_host.input.released[VK_MENU];

    ui_input.events = g_host.input_events;
    ui_input.event_count = g_host.input_event_count;
    ui_input.focus_lost = g_host.input.focus_lost;
    Tele_PopScope();

    // Platform-independent input snapshot for the app; no-op hook for now.
    HostInput host_input = {};
    host_input.key_count = HOST_INPUT_KEYBOARD_KEYS_COUNT;
    host_input.keys_down = g_host.input.down;
    host_input.keys_pressed = g_host.input.pressed;
    host_input.keys_released = g_host.input.released;
    host_input.mouse_button_count = HOST_INPUT_MOUSE_KEYS_COUNT;
    host_input.mouse_down = g_host.input.mouse_down;
    host_input.mouse_pressed = g_host.input.mouse_pressed;
    host_input.mouse_released = g_host.input.mouse_released;
    host_input.mouse_x = g_host.input.mouse_x;
    host_input.mouse_y = g_host.input.mouse_y;
    host_input.wheel = g_host.input.wheel;
    host_input.focus_lost = g_host.input.focus_lost;
    App_ProcessInput(&host_input);

    //- per-frame budget. The UI displays the previous frame's numbers
    //  because the draw stats are only complete after Host_DrawFrame(); start a
    //  fresh accumulator for this frame.
    g_render.render_metrics = {};

    F32 delta_seconds = (F32)delta;

    // Animation step: a frame that resumes after idle would otherwise feed the
    // whole idle gap into the exponential approach and jump near the target in
    // one step. Event frames starting a transition use at most a nominal 60 Hz
    // step. Frames that belong to an animation already in flight use the real
    // delta, so a slower frame stretches nothing and the curve keeps its wall
    // clock duration (UI_Begin caps it to 0.1 s).
    const F32 anim_dt_nominal = 1.0f / 60.0f;
    F32 dt_anim = delta_seconds;
    if(dt_anim < 0.0f) dt_anim = 0.0f;
    if(!continuous_frame && dt_anim > anim_dt_nominal)
    {
        dt_anim = anim_dt_nominal;
    }

    Tele_PushScope("UI.Begin");
    // Wall-clock timers (double click, caret blink, tooltips) use the real
    // delta; animations use the idle-gap-free step.
    F32 ui_scale = Render_UiScale();
    F32 ui_w = (F32)g_render.render_width / ui_scale;
    F32 ui_h = (F32)g_render.render_height / ui_scale;
    UI_Begin(&g_font.data, g_host.settings.default_font_size,
             Rng2F32_FromXYWH(0.0f, 0.0f, ui_w, ui_h),
             ui_input,
             delta_seconds, dt_anim);
    Tele_PopScope();

    U64 app_now_ms = (U64)(elapsed * 1000.0 + 0.5);
    HostFrame frame = {};
    frame.now_ms = app_now_ms;
    frame.dt = delta;
    frame.elapsed_seconds = elapsed;
    frame.focus_lost = g_host.input.focus_lost;

    Tele_PushScope("App.UI");
    App_Update(&frame);
    Tele_PopScope();

    Tele_PushScope("Audio.Update");
    Audio_Update();
    Tele_PopScope();

    Tele_PushScope("UI.End");
    UI_End();
    Tele_PopScope();

    Host_DrawFrame(elapsed, sync_present, &frame);

    if(g_render.device_lost)
    {
        Log_WriteF(LogLevel_Error, "[d3d] device lost; exiting");
        g_platform.running = false;
    }

    if(deterministic)
    {
        g_host_det.frame_index += 1;
    }

    g_host.in_frame = false;
}

//
// Entry point
//

function B8
Host_ConvertTitleToWide(Arena *arena, String8 utf8, WCHAR *out, int cap)
{
    if(!out || cap <= 0) return false;
    String16 wide = {};
    if(!utf8.data || utf8.len == 0)
    {
        out[0] = 0;
        return true;
    }
    if(!String16_FromUTF8(arena, utf8, &wide))
    {
        out[0] = 0;
        return false;
    }
    int len = (int)wide.len;
    if(len > cap - 1) len = cap - 1;
    if(len > 0) Platform_MemCopy(out, wide.data, (USize)len * sizeof(WCHAR));
    out[len] = 0;
    return true;
}

//
// CLI parsing / logging / headless capture
//

function B8
Host_StrEqNoCase(const char *a, const char *b)
{
    if(!a || !b)
    {
        return false;
    }
    while(*a && *b)
    {
        char ca = *a;
        char cb = *b;
        if(ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if(cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if(ca != cb)
        {
            return false;
        }
        a += 1;
        b += 1;
    }
    B8 equal = (*a == 0 && *b == 0);
    return equal;
}

function B8
Host_CliArgToString(Arena *arena, const WCHAR *wide, String8 *out)
{
    USize len = 0;
    while(wide[len] != 0) len += 1;
    String16 src = {(U16 *)wide, len};
    String8 utf8 = {};
    if(!String8_FromUTF16(arena, src, &utf8))
    {
        return false;
    }
    String8 z = String8_CloneZ(arena, utf8);
    if(!z.data)
    {
        return false;
    }
    *out = z;
    return true;
}

function B8
Host_CliNextArg(Arena *arena, int argc, LPWSTR *argv, int *index,
                const char *option, String8 *out, ErrorStatus *err)
{
    if(*index + 1 >= argc)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "missing value for %s", option);
        return false;
    }
    *index += 1;
    if(!Host_CliArgToString(arena, argv[*index], out))
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "invalid UTF-8 in value for %s", option);
        return false;
    }
    return true;
}

function B8
Host_CliCopyField(char *dst, USize cap, String8 src, const char *option, ErrorStatus *err)
{
    if(src.len == 0)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "%s requires a non-empty value", option);
        return false;
    }
    if(src.len >= cap)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "value for %s is too long", option);
        return false;
    }
    Platform_MemCopy(dst, src.data, src.len);
    dst[src.len] = 0;
    return true;
}

function B8
Host_CliParseU64Range(const char *s, USize len, U64 *out)
{
    if(len == 0 || !s)
    {
        return false;
    }
    U64 value = 0;
    for(USize i = 0; i < len; i += 1)
    {
        char c = s[i];
        if(c < '0' || c > '9')
        {
            return false;
        }
        U64 digit = (U64)(c - '0');
        if(value > (0xFFFFFFFFFFFFFFFFULL - digit) / 10ULL)
        {
            return false;
        }
        value = value * 10ULL + digit;
    }
    *out = value;
    return true;
}

function B8
Host_CliParseF64(const char *s, USize len, F64 *out)
{
    if(len == 0 || !s)
    {
        return false;
    }
    USize i = 0;
    B8 negative = false;
    if(s[i] == '+' || s[i] == '-')
    {
        negative = (s[i] == '-');
        i += 1;
    }

    B8 any_digit = false;
    F64 value = 0.0;
    while(i < len && s[i] >= '0' && s[i] <= '9')
    {
        value = value * 10.0 + (F64)(s[i] - '0');
        any_digit = true;
        i += 1;
    }
    if(i < len && s[i] == '.')
    {
        i += 1;
        F64 scale = 0.1;
        while(i < len && s[i] >= '0' && s[i] <= '9')
        {
            value += (F64)(s[i] - '0') * scale;
            scale *= 0.1;
            any_digit = true;
            i += 1;
        }
    }
    if(!any_digit)
    {
        return false;
    }
    if(i < len && (s[i] == 'e' || s[i] == 'E'))
    {
        i += 1;
        B8 exp_negative = false;
        if(i < len && (s[i] == '+' || s[i] == '-'))
        {
            exp_negative = (s[i] == '-');
            i += 1;
        }
        U64 exponent = 0;
        B8 exp_digit = false;
        while(i < len && s[i] >= '0' && s[i] <= '9')
        {
            exp_digit = true;
            if(exponent < 1000ULL)
            {
                exponent = exponent * 10ULL + (U64)(s[i] - '0');
            }
            i += 1;
        }
        if(!exp_digit || exponent > 400ULL)
        {
            return false;
        }
        for(U64 e = 0; e < exponent; e += 1)
        {
            if(exp_negative) value /= 10.0;
            else value *= 10.0;
        }
    }
    if(i != len)
    {
        return false;
    }
    if(negative)
    {
        value = -value;
    }
    if(!isfinite(value))
    {
        return false;
    }
    *out = value;
    return true;
}

function S32
Host_CliHexDigit(char c)
{
    if(c >= '0' && c <= '9') return (S32)(c - '0');
    if(c >= 'a' && c <= 'f') return (S32)(c - 'a') + 10;
    if(c >= 'A' && c <= 'F') return (S32)(c - 'A') + 10;
    return -1;
}

function B8
Host_CliParseProbe(const char *s, USize len, HostCliProbe *out, ErrorStatus *err)
{
    USize c1 = 0;
    while(c1 < len && s[c1] != ',') c1 += 1;
    if(c1 == len)
    {
        goto invalid;
    }
    USize c2 = c1 + 1;
    while(c2 < len && s[c2] != ',') c2 += 1;
    if(c2 == len)
    {
        goto invalid;
    }

    USize color_start = c2 + 1;
    USize c3 = color_start;
    while(c3 < len && s[c3] != ',') c3 += 1;
    USize color_len = c3 - color_start;

    U64 x = 0;
    U64 y = 0;
    if(!Host_CliParseU64Range(s, c1, &x) || x > 0x7FFFFFFFULL)
    {
        goto invalid;
    }
    if(!Host_CliParseU64Range(s + c1 + 1, c2 - (c1 + 1), &y) || y > 0x7FFFFFFFULL)
    {
        goto invalid;
    }
    if(color_len != 7 || s[color_start] != '#')
    {
        goto invalid;
    }

    U8 rgb[3] = {};
    for(U32 i = 0; i < 3; i += 1)
    {
        S32 hi = Host_CliHexDigit(s[color_start + 1 + i * 2]);
        S32 lo = Host_CliHexDigit(s[color_start + 2 + i * 2]);
        if(hi < 0 || lo < 0)
        {
            goto invalid;
        }
        rgb[i] = (U8)((hi << 4) | lo);
    }

    U64 tolerance = 2;
    if(c3 < len)
    {
        if(!Host_CliParseU64Range(s + c3 + 1, len - (c3 + 1), &tolerance) || tolerance > 255ULL)
        {
            goto invalid;
        }
    }

    out->x = (S32)x;
    out->y = (S32)y;
    out->r = rgb[0];
    out->g = rgb[1];
    out->b = rgb[2];
    out->tolerance = (U32)tolerance;
    return true;

invalid:
    ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                    "invalid --probe '%.*s' (expected x,y,#RRGGBB[,tol])", (int)len, s);
    return false;
}

function B8
Host_CliParseCommandLine(HostCli *out, ErrorStatus *err)
{
    if(!out)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "Host_CliParseCommandLine: invalid output");
        return false;
    }
    Platform_MemZero(out, sizeof(*out));
    out->fixed_dt = 1.0 / 60.0;

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if(!argv)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "CommandLineToArgvW failed");
        return false;
    }
    if(argc > 1)
    {
        out->any = true;
    }

    Arena temp = Arena_Alloc(Mebibyte(8), 8);
    B8 ok = true;

    for(int i = 1; i < argc && ok; i += 1)
    {
        String8 arg = {};
        if(!Host_CliArgToString(&temp, argv[i], &arg))
        {
            ErrorStatus_Set(err, ErrorCode_InvalidArgument, "invalid UTF-8 in argument");
            ok = false;
            break;
        }

        if(String8_Equal(arg, S("--headless")))
        {
            out->has_headless = true;
            out->headless = true;
        }
        else if(String8_Equal(arg, S("--tab")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--tab", &val, err))
            {
                ok = false;
                break;
            }
            if(!Host_CliCopyField(out->tab, sizeof(out->tab), val, "--tab", err))
            {
                ok = false;
                break;
            }
            out->has_tab = true;
        }
        else if(String8_Equal(arg, S("--frames")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--frames", &val, err))
            {
                ok = false;
                break;
            }
            U64 frames = 0;
            B8 valid = Host_CliParseU64Range((const char *)val.data, val.len, &frames) &&
                       frames >= 1ULL && frames <= 0xFFFFFFFFULL;
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "--frames expects an integer frame count >= 1");
                ok = false;
                break;
            }
            out->has_frames = true;
            out->frames = (U32)frames;
        }
        else if(String8_Equal(arg, S("--fixed-dt")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--fixed-dt", &val, err))
            {
                ok = false;
                break;
            }
            F64 dt = 0.0;
            B8 valid = Host_CliParseF64((const char *)val.data, val.len, &dt) &&
                       dt >= HOST_CLI_FIXED_DT_MIN && dt <= HOST_CLI_FIXED_DT_MAX;
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "--fixed-dt must be between %.4f and %.1f seconds",
                                (double)HOST_CLI_FIXED_DT_MIN, (double)HOST_CLI_FIXED_DT_MAX);
                ok = false;
                break;
            }
            out->has_fixed_dt = true;
            out->fixed_dt = dt;
        }
        else if(String8_Equal(arg, S("--exit-after")) || String8_Equal(arg, S("--exit-after-ms")))
        {
            const char *opt_name = String8_Equal(arg, S("--exit-after"))
                                       ? "--exit-after" : "--exit-after-ms";
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, opt_name, &val, err))
            {
                ok = false;
                break;
            }
            U64 ms = 0;
            if(!Host_CliParseU64Range((const char *)val.data, val.len, &ms) ||
               ms < 1ULL || ms > 0xFFFFFFFFULL)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "%s expects an integer millisecond count >= 1", opt_name);
                ok = false;
                break;
            }
            out->has_exit_after_ms = true;
            out->exit_after_ms = (U32)ms;
        }
        else if(String8_Equal(arg, S("--auto-screenshot")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--auto-screenshot", &val, err))
            {
                ok = false;
                break;
            }
            F64 seconds = 0.0;
            F64 min_seconds = (F64)APP_CONF_AUTO_SCREENSHOT_SECONDS_MIN;
            F64 max_seconds = (F64)APP_CONF_AUTO_SCREENSHOT_SECONDS_MAX;
            B8 valid = Host_CliParseF64((const char *)val.data, val.len, &seconds) &&
                       seconds >= min_seconds && seconds <= max_seconds;
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "--auto-screenshot must be between %.0f and %.0f seconds",
                                (double)min_seconds, (double)max_seconds);
                ok = false;
                break;
            }
            out->has_auto_screenshot = true;
            out->auto_screenshot_seconds = (F32)seconds;
        }
        else if(String8_Equal(arg, S("--screenshot")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--screenshot", &val, err))
            {
                ok = false;
                break;
            }
            if(!Host_CliCopyField(out->screenshot, sizeof(out->screenshot), val, "--screenshot", err))
            {
                ok = false;
                break;
            }
            out->has_screenshot = true;
        }
        else if(String8_Equal(arg, S("--probe")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--probe", &val, err))
            {
                ok = false;
                break;
            }
            if(out->probe_count >= HOST_CLI_MAX_PROBES)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "too many --probe arguments (max %u)", (unsigned)HOST_CLI_MAX_PROBES);
                ok = false;
                break;
            }
            HostCliProbe probe = {};
            if(!Host_CliParseProbe((const char *)val.data, val.len, &probe, err))
            {
                ok = false;
                break;
            }
            out->probes[out->probe_count] = probe;
            out->probe_count += 1;
        }
        else if(String8_Equal(arg, S("--msaa")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--msaa", &val, err))
            {
                ok = false;
                break;
            }
            U64 samples = 0;
            B8 valid = Host_CliParseU64Range((const char *)val.data, val.len, &samples) &&
                       samples >= (U64)APP_CONF_MSAA_MIN && samples <= (U64)APP_CONF_MSAA_MAX;
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument, "--msaa must be between %d and %d",
                                (int)APP_CONF_MSAA_MIN, (int)APP_CONF_MSAA_MAX);
                ok = false;
                break;
            }
            out->has_msaa = true;
            out->msaa_samples = (U32)samples;
        }
        else if(String8_Equal(arg, S("--size")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--size", &val, err))
            {
                ok = false;
                break;
            }
            USize sep = 0;
            while(sep < val.len && val.data[sep] != 'x' && val.data[sep] != 'X') sep += 1;
            U64 width = 0;
            U64 height = 0;
            B8 valid = sep < val.len &&
                       Host_CliParseU64Range((const char *)val.data, sep, &width) &&
                       Host_CliParseU64Range((const char *)val.data + sep + 1, val.len - sep - 1, &height) &&
                       width >= (U64)APP_CONF_WINDOW_WIDTH_MIN && width <= (U64)APP_CONF_WINDOW_WIDTH_MAX &&
                       height >= (U64)APP_CONF_WINDOW_HEIGHT_MIN && height <= (U64)APP_CONF_WINDOW_HEIGHT_MAX;
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "--size expects WxH with W in [%d..%d], H in [%d..%d]",
                                (int)APP_CONF_WINDOW_WIDTH_MIN, (int)APP_CONF_WINDOW_WIDTH_MAX,
                                (int)APP_CONF_WINDOW_HEIGHT_MIN, (int)APP_CONF_WINDOW_HEIGHT_MAX);
                ok = false;
                break;
            }
            out->has_size = true;
            out->window_width = (S32)width;
            out->window_height = (S32)height;
        }
        else if(String8_Equal(arg, S("--d3d-driver")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--d3d-driver", &val, err))
            {
                ok = false;
                break;
            }
            const char *driver_name = (const char *)val.data;
            if(Host_StrEqNoCase(driver_name, "auto"))
            {
                out->d3d_driver = HostCliDriver_Auto;
            }
            else if(Host_StrEqNoCase(driver_name, "hardware"))
            {
                out->d3d_driver = HostCliDriver_Hardware;
            }
            else if(Host_StrEqNoCase(driver_name, "warp"))
            {
                out->d3d_driver = HostCliDriver_Warp;
            }
            else
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                                "--d3d-driver must be auto, hardware or warp");
                ok = false;
                break;
            }
            out->has_driver = true;
        }
        else if(String8_Equal(arg, S("--audio")) || String8_Equal(arg, S("--vsync")))
        {
            B8 is_audio = String8_Equal(arg, S("--audio"));
            const char *opt_name = is_audio ? "--audio" : "--vsync";
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, opt_name, &val, err))
            {
                ok = false;
                break;
            }
            B8 valid = val.len == 1 && (val.data[0] == '0' || val.data[0] == '1');
            if(!valid)
            {
                ErrorStatus_Set(err, ErrorCode_InvalidArgument, "%s must be 0 or 1", opt_name);
                ok = false;
                break;
            }
            B8 enabled = val.data[0] == '1';
            if(is_audio)
            {
                out->has_audio = true;
                out->audio = enabled;
            }
            else
            {
                out->has_vsync = true;
                out->vsync = enabled;
            }
        }
        else if(String8_Equal(arg, S("--log-file")))
        {
            String8 val = {};
            if(!Host_CliNextArg(&temp, argc, argv, &i, "--log-file", &val, err))
            {
                ok = false;
                break;
            }
            if(!Host_CliCopyField(out->log_file, sizeof(out->log_file), val, "--log-file", err))
            {
                ok = false;
                break;
            }
            out->has_log_file = true;
        }
        else if(String8_Equal(arg, S("--no-input")))
        {
            out->no_input = true;
        }
        else
        {
            ErrorStatus_Set(err, ErrorCode_InvalidArgument, "unknown argument '%.*s'",
                            (int)arg.len, (char *)arg.data);
            ok = false;
            break;
        }
    }

    Arena_Release(&temp);
    LocalFree(argv);
    return ok;
}

function B8
Host_CliIsAutomation(const HostCli *cli)
{
    if(!cli) return false;
    B8 automation = cli->headless ||
                    cli->has_frames ||
                    cli->has_exit_after_ms ||
                    cli->has_screenshot ||
                    cli->probe_count > 0;
    return automation;
}

function void
Host_ApplyCliOverrides(const HostCli *cli, HostSettings *settings)
{
    if(!cli || !settings)
    {
        return;
    }
    if(cli->has_size)
    {
        settings->window_width = cli->window_width;
        settings->window_height = cli->window_height;
    }
    if(cli->has_msaa)
    {
        settings->msaa_samples = cli->msaa_samples;
    }
    if(cli->has_auto_screenshot)
    {
        settings->auto_screenshot_seconds = cli->auto_screenshot_seconds;
    }
    if(cli->has_audio)
    {
        settings->audio = cli->audio;
    }
    if(cli->has_vsync)
    {
        settings->vsync = cli->vsync;
    }
    if(cli->headless)
    {
        settings->vsync = false;
        if(!cli->has_audio)
        {
            settings->audio = false;
        }
    }
}

global_var B8 g_host_log_redirected = false;

function B8
Host_RedirectLogFile(const char *path)
{
    if(g_host_log_redirected)
    {
        return true;
    }
    if(!path || path[0] == '\0')
    {
        return false;
    }
    FILE *out = freopen(path, "w", stdout);
    if(!out)
    {
        return false;
    }
    FILE *err_stream = freopen(path, "a", stderr);
    if(!err_stream)
    {
        return false;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    g_host_log_redirected = true;
    return true;
}

function B8
Host_SetupLogging(const HostCli *cli)
{
    if(cli && cli->has_log_file)
    {
        return Host_RedirectLogFile(cli->log_file);
    }
    if(g_host.settings.console)
    {
        char log_path[MAX_PATH];
        Platform_Path(log_path, sizeof(log_path), "app_log.txt");
        return Host_RedirectLogFile(log_path);
    }
    return true;
}

function void
Host_CloseLog(void)
{
    if(!g_host_log_redirected)
    {
        return;
    }
    fflush(stdout);
    fflush(stderr);
    fclose(stdout);
    fclose(stderr);
    g_host_log_redirected = false;
}

function const char *
Host_CliDriverName(U32 driver)
{
    if(driver == (U32)HostCliDriver_Warp) return "warp";
    if(driver == (U32)HostCliDriver_Hardware) return "hardware";
    return "auto";
}

function int
Host_CliFinalize(const HostCli *cli, int exit_code)
{
    if(!cli)
    {
        return exit_code;
    }
    B8 need_capture = cli->has_screenshot ? true : false;
    B8 has_probes = cli->probe_count > 0 ? true : false;
    if(!need_capture && !has_probes)
    {
        return exit_code;
    }

    int result = exit_code;
    Arena temp = Arena_Alloc(0, 0);
    U32 width = 0;
    U32 height = 0;
    U8 *rgba = null;
    ErrorStatus err = {};
    B8 readback_ok = D3D11_ReadbackInternal(&temp, &width, &height, &rgba, &err);
    if(!readback_ok)
    {
        ErrorStatus_AddContext(&err, "Host_CliFinalize");
        ErrorStatus_Report(&err);
        Log_WriteF(LogLevel_Error, "[capture] readback failed");
        if(result == 0)
        {
            result = 4;
        }
        Arena_Release(&temp);
        return result;
    }

    if(need_capture)
    {
        int written = stbi_write_png(cli->screenshot, (int)width, (int)height, 4,
                                     rgba, (int)((USize)width * 4));
        if(!written)
        {
            Log_WriteF(LogLevel_Error, "[capture] failed to write '%s'", cli->screenshot);
            if(result == 0)
            {
                result = 4;
            }
        }
        else
        {
            U64 hash = Hash_FNV1A(rgba, (USize)width * (USize)height * 4, 0);
            Log_WriteF(LogLevel_Info, "[capture] wrote %s %ux%u hash=%016llX",
                       cli->screenshot, (unsigned)width, (unsigned)height,
                       (unsigned long long)hash);
        }
    }

    if(has_probes)
    {
        B8 probe_failed = false;
        for(U32 i = 0; i < cli->probe_count; i += 1)
        {
            const HostCliProbe *probe = &cli->probes[i];
            B8 in_bounds = probe->x >= 0 && probe->y >= 0 &&
                           (U32)probe->x < width && (U32)probe->y < height;
            if(!in_bounds)
            {
                Log_WriteF(LogLevel_Error,
                           "[probe] %d,%d expected=#%02X%02X%02X actual=OOB tol=%u FAIL",
                           (int)probe->x, (int)probe->y,
                           (unsigned)probe->r, (unsigned)probe->g, (unsigned)probe->b,
                           (unsigned)probe->tolerance);
                probe_failed = true;
                continue;
            }

            USize offset = ((USize)probe->y * (USize)width + (USize)probe->x) * 4;
            U8 ar = rgba[offset + 0];
            U8 ag = rgba[offset + 1];
            U8 ab = rgba[offset + 2];

            S32 dr = (S32)ar - (S32)probe->r;
            if(dr < 0) dr = -dr;
            S32 dg = (S32)ag - (S32)probe->g;
            if(dg < 0) dg = -dg;
            S32 db = (S32)ab - (S32)probe->b;
            if(db < 0) db = -db;
            U32 diff = (U32)dr;
            if((U32)dg > diff) diff = (U32)dg;
            if((U32)db > diff) diff = (U32)db;

            B8 pass = diff <= probe->tolerance;
            LogLevel level = pass ? LogLevel_Info : LogLevel_Error;
            Log_WriteF(level,
                       "[probe] %d,%d expected=#%02X%02X%02X actual=#%02X%02X%02X tol=%u %s",
                       (int)probe->x, (int)probe->y,
                       (unsigned)probe->r, (unsigned)probe->g, (unsigned)probe->b,
                       (unsigned)ar, (unsigned)ag, (unsigned)ab,
                       (unsigned)probe->tolerance,
                       pass ? "PASS" : "FAIL");
            if(!pass)
            {
                probe_failed = true;
            }
        }
        if(probe_failed && result == 0)
        {
            result = 3;
        }
    }

    Arena_Release(&temp);
    return result;
}

function void
Host_RunDeterministicLoop(HWND hwnd, const HostCli *cli, int *exit_code)
{
    F64 fixed_dt = (cli->has_fixed_dt && cli->fixed_dt > 0.0) ? cli->fixed_dt : (1.0 / 60.0);
    U32 frame_count = 1;
    if(cli->has_frames)
    {
        frame_count = cli->frames;
    }
    else if(cli->has_exit_after_ms)
    {
        F64 ms_per_frame = fixed_dt * 1000.0;
        F64 derived = ceil((F64)cli->exit_after_ms / ms_per_frame);
        if(derived < 1.0) derived = 1.0;
        if(derived > (F64)0xFFFFFFFFu) derived = (F64)0xFFFFFFFFu;
        frame_count = (U32)derived;
    }

    g_host_det = {};
    g_host_det.deterministic = true;
    g_host_det.no_input = true;
    g_host_det.fixed_dt = fixed_dt;
    g_host_det.frame_count = frame_count;
    g_host_det.frame_index = 0;
    g_host_det.fixed_elapsed = 0.0;

    g_platform.running = true;
    g_platform.start_time = Time_GetTicks();
    g_host.previous_frame = g_platform.start_time;
    g_platform.next_game_frame = g_platform.start_time;
    g_host_loop.needs_frame = true;

    Log_WriteF(LogLevel_Info, "[headless] frames=%u fixed_dt=%.6f",
               (unsigned)frame_count, (double)fixed_dt);

    B8 device_failure = false;
    for(U32 i = 0; i < frame_count; i += 1)
    {
        MSG msg = {};
        if(!Platform_PumpMessages(&msg))
        {
            break;
        }
        if(Host_TakeQuitRequest())
        {
            break;
        }

        Tele_FrameBegin();
        Host_RenderFrame(true, false);
        Tele_FrameSetCounters(g_render.render_metrics.draw_calls,
                              g_render.render_metrics.commands,
                              g_render.render_metrics.vertices);
        Tele_FrameEnd();

        if(g_render.device_lost)
        {
            device_failure = true;
            break;
        }
        if(Host_TakeQuitRequest())
        {
            break;
        }
    }

    if(hwnd)
    {
        DestroyWindow(hwnd);
    }
    g_platform.running = false;
    if(device_failure && exit_code && *exit_code == 0)
    {
        *exit_code = 1;
    }
}

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_cmd)
{
    Tele_Init();
    Tele_StartupBegin();

    Platform_ResolveExeDir();
    Platform_EnableDpiAwareness();

    ErrorStatus cli_err = {};
    if(!Host_CliParseCommandLine(&g_host_cli, &cli_err))
    {
        if(g_host_cli.has_log_file)
        {
            Host_RedirectLogFile(g_host_cli.log_file);
        }
        String8 cli_msg = ErrorStatus_Message(&cli_err);
        Log_WriteF(LogLevel_Error, "[cli] %.*s", (int)cli_msg.len, (char *)cli_msg.data);
        Host_CloseLog();
        return 2;
    }

    AppConfig app_config = App_Config();
    Host_ResolveConfig(&app_config, &g_host.settings);
    Host_ApplyCliOverrides(&g_host_cli, &g_host.settings);

    B8 automation = Host_CliIsAutomation(&g_host_cli);
    B8 suppress_dialogs = (automation || g_host_cli.any) ? true : false;
    if(suppress_dialogs)
    {
        g_platform_suppress_dialogs = true;
    }
    if(suppress_dialogs)
    {
        g_assert_console = true;
    }
    else
    {
        g_assert_console = g_host.settings.console;
    }

    if(!Host_SetupLogging(&g_host_cli))
    {
        fprintf(stderr, "[cli] could not open log file '%s'\n",
                g_host_cli.has_log_file ? g_host_cli.log_file : "app_log.txt");
        Host_CloseLog();
        return 1;
    }
    Log_WriteF(LogLevel_Info,
               "[cli] any=%d headless=%d tab=%s frames=%u fixed_dt=%.6f "
               "exit_after_ms=%u auto_screenshot=%.3f msaa=%u "
               "size=%dx%d d3d_driver=%s audio=%d vsync=%d probes=%u screenshot=%s log_file=%s",
               (int)g_host_cli.any, (int)g_host_cli.headless,
               g_host_cli.has_tab ? g_host_cli.tab : "default",
               (unsigned)g_host_cli.frames, (double)g_host_cli.fixed_dt,
               (unsigned)g_host_cli.exit_after_ms,
               (double)g_host_cli.auto_screenshot_seconds,
               (unsigned)g_host.settings.msaa_samples,
               (int)g_host.settings.window_width, (int)g_host.settings.window_height,
               Host_CliDriverName((U32)g_host_cli.d3d_driver),
               g_host_cli.has_audio ? (int)g_host_cli.audio : -1,
               g_host_cli.has_vsync ? (int)g_host_cli.vsync : -1,
               (unsigned)g_host_cli.probe_count,
               g_host_cli.has_screenshot ? g_host_cli.screenshot : "",
               g_host_cli.has_log_file ? g_host_cli.log_file : "");

    g_host_det = {};
    g_host_det.no_input = g_host_cli.no_input;
    g_host_det.deterministic = false;

    Theme_SetMode(g_host.settings.theme);

    if(g_host_cli.headless)
    {
        g_render.ui_scale = 1.0f;
    }
    else
    {
        g_render.ui_scale = (F32)Platform_GetSystemDpi() / 96.0f;
        if(g_render.ui_scale <= 0.0f)
        {
            g_render.ui_scale = 1.0f;
        }
    }
    Render_Configure(g_host.settings.mode, g_host.settings.vsync,
                     g_host.settings.msaa_samples, g_host.settings.depth_stencil,
                     g_host.settings.virtual_aspect_ratio,
                     g_host.settings.virtual_reference_height);
    Render_SetHeadless(g_host_cli.headless ? true : false);
    Render_SetDriver((RenderDriver)g_host_cli.d3d_driver);

    Time_Init();

    g_host.persist = Arena_Alloc(0, 0);
    g_host.frame = Arena_Alloc(0, 0);
    g_platform.scratch = Arena_Alloc(0, 0);
    g_host.assets = Arena_Alloc(0, 0);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = Host_WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = HOST_WINDOW_CLASS_NAME;

    Tele_PushScope("Window.RegisterClass");
    B8 register_ok = (RegisterClassW(&wc) != 0);
    Tele_PopScope();

    B8 startup_ok = register_ok;
    ErrorStatus startup_err = {};
    const char *startup_error_title = null;
    HWND hwnd = NULL;
    B8 app_touched = false;

    if(!register_ok)
    {
        ErrorStatus_SetWin32(&startup_err, ErrorCode_Platform_Window, GetLastError(),
                             "RegisterClassW failed for window class");
        startup_error_title = "Window initialization failed";
    }

    if(startup_ok)
    {
        ArenaTemp title_temp = ArenaTemp_Begin(&g_platform.scratch);
        WCHAR window_title[512];
        Host_ConvertTitleToWide(&g_platform.scratch, g_host.settings.window_title,
                                window_title, (int)ArrayCount(window_title));
        ArenaTemp_End(&title_temp);

        // Initial window keeps the configured logical size scaled to physical pixels.
        F32 window_scale = g_render.ui_scale > 0.0f ? g_render.ui_scale : 1.0f;
        RECT rect = {0, 0, (LONG)((F32)g_host.settings.window_width * window_scale + 0.5f),
                           (LONG)((F32)g_host.settings.window_height * window_scale + 0.5f)};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

        Tele_PushScope("Window.Create");
        hwnd = CreateWindowExW(0,
            HOST_WINDOW_CLASS_NAME, window_title,
            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
            rect.right - rect.left, rect.bottom - rect.top,
            NULL, NULL, instance, NULL);
        Tele_PopScope();

        if(!hwnd)
        {
            ErrorStatus_SetWin32(&startup_err, ErrorCode_Platform_Window, GetLastError(),
                                 "CreateWindowExW failed");
            startup_error_title = "Window initialization failed";
            startup_ok = false;
        }
        else
        {
            g_platform.hwnd = hwnd;
            if(g_host_cli.headless)
            {
                RECT client = {};
                GetClientRect(hwnd, &client);
                LONG client_w = client.right - client.left;
                LONG client_h = client.bottom - client.top;
                B8 client_matches = client_w == (LONG)g_host.settings.window_width &&
                                    client_h == (LONG)g_host.settings.window_height;
                if(!client_matches)
                {
                    RECT fixed_rect = {0, 0,
                                       (LONG)g_host.settings.window_width,
                                       (LONG)g_host.settings.window_height};
                    AdjustWindowRect(&fixed_rect, WS_OVERLAPPEDWINDOW, FALSE);
                    SetWindowPos(hwnd, NULL, 0, 0,
                                 fixed_rect.right - fixed_rect.left,
                                 fixed_rect.bottom - fixed_rect.top,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
    }

    if(startup_ok)
    {
        Tele_PushScope("D3D.Init");
        B8 d3d_ok = D3D11_Init(hwnd, &startup_err);
        Tele_PopScope();
        if(!d3d_ok)
        {
            startup_error_title = "Direct3D 11 initialization failed";
            startup_ok = false;
        }
    }

    if(startup_ok)
    {
        Tele_PushScope("Host.LoadAssets");
        B8 assets_ok = Host_LoadAssets(&startup_err);
        Tele_PopScope();
        if(!assets_ok)
        {
            startup_error_title = "Asset initialization failed";
            startup_ok = false;
        }
    }

    if(startup_ok && g_host.settings.audio)
    {
        ErrorStatus audio_err = {};
        Tele_PushScope("Audio.Init");
        B8 audio_ok = Audio_Init(&g_host.persist, g_host.settings.audio_voice_cap, &audio_err);
        Tele_PopScope();
        if(!audio_ok)
        {
            String8 audio_msg = ErrorStatus_Message(&audio_err);
            Log_WriteF(LogLevel_Warn,
                       "[audio] initialization failed; audio disabled: %.*s (native=0x%08X)",
                       (int)audio_msg.len, (char *)audio_msg.data,
                       (unsigned)audio_err.native_code);
        }
        else
        {
            Log_WriteF(LogLevel_Info, "[audio] XAudio2 ready, voices=%u",
                       (unsigned)g_host.settings.audio_voice_cap);
        }
    }

    if(startup_ok)
    {
        app_touched = true;
        Tele_PushScope("App.Init");
        B8 app_ok = App_Init(&startup_err);
        Tele_PopScope();
        if(!app_ok)
        {
            startup_error_title = "Application initialization failed";
            startup_ok = false;
        }
    }

    if(startup_ok && !g_host_cli.headless)
    {
        Tele_PushScope("Window.Show");
        ShowWindow(hwnd, show_cmd);
        Tele_PopScope();
    }

    Tele_StartupEnd();

    MSG msg = {};
    int exit_code = startup_ok ? 0 : 1;
    if(!startup_ok)
    {
        ErrorStatus_Report(&startup_err);
        String8 title = String8_FromCString(startup_error_title);
        Platform_ErrorDialog(title, ErrorStatus_Message(&startup_err));
    }

    if(startup_ok)
    {
    if(g_host_cli.headless)
    {
        Host_RunDeterministicLoop(hwnd, &g_host_cli, &exit_code);
    }
    else
    {
    g_platform.running = true;
    g_platform.start_time = Time_GetTicks();
    g_host.previous_frame = g_platform.start_time;
    g_platform.next_game_frame = g_platform.start_time;
    g_host_loop.needs_frame = true;

    U32 frame_limit = g_host_cli.has_frames ? g_host_cli.frames : 0;
    U32 frames_rendered = 0;
    B8 has_ms_limit = g_host_cli.has_exit_after_ms ? true : false;
    F64 ms_limit = (F64)g_host_cli.exit_after_ms;

    B8 game_mode = (g_host.settings.mode == HostMode_Game);

    while(g_platform.running)
    {
        if(has_ms_limit && (F64)Time_GetElapsedMilliseconds() >= ms_limit)
        {
            g_platform.running = false;
            DestroyWindow(hwnd);
            break;
        }
        if(game_mode)
        {
            // GAME mode: continuous frames at the configured rate. Clear the
            // previous frame's edge flags before pumping, then wait for the
            // next frame deadline while pumping input. While minimized there is
            // nothing to draw: wait for messages only.
            Host_ResetInputTransitions();
            if(IsIconic(hwnd))
            {
                MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
            else if(!Platform_WaitForGameFrame(&msg))
            {
                break;
            }

            g_host_loop.now_ms = Time_GetElapsedMilliseconds();
            if(!Platform_PumpMessages(&msg))
            {
                break;
            }

            if(IsIconic(hwnd))
            {
                g_host_loop.needs_frame = false;
                continue;
            }
        }
        else
        {
            // APP mode: sleep until input arrives or the next timer deadline
            // (autosave, toast expiry, UI animation/caret/tooltip). While
            // minimized there is nothing to draw: only wait for messages.
            if(!g_host_loop.needs_frame)
            {
                U64 now_ms = Time_GetElapsedMilliseconds();
                DWORD remaining_wait = INFINITE;
                if(has_ms_limit)
                {
                    F64 remaining = ms_limit - (F64)now_ms;
                    if(remaining <= 0.0)
                    {
                        remaining_wait = 0;
                    }
                    else if(remaining >= 4294967294.0)
                    {
                        remaining_wait = 0xFFFFFFFEu;
                    }
                    else
                    {
                        remaining_wait = (DWORD)(remaining + 0.999);
                    }
                }

                if(IsIconic(hwnd))
                {
                    MsgWaitForMultipleObjectsEx(0, NULL, remaining_wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                }
                else
                {
                    U32 wake_ms = App_NextWakeMs(now_ms);
                    if(wake_ms == HOST_WAKE_NEVER_MS)
                    {
                        MsgWaitForMultipleObjectsEx(0, NULL, remaining_wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                    }
                    else if(wake_ms == 0)
                    {
                        g_host_loop.needs_frame = true;
                    }
                    else
                    {
                        DWORD wait_ms = (DWORD)wake_ms;
                        if(has_ms_limit && remaining_wait < wait_ms)
                        {
                            wait_ms = remaining_wait;
                        }
                        DWORD wait_result = MsgWaitForMultipleObjectsEx(0, NULL, wait_ms,
                                                                        QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                        if(wait_result == WAIT_TIMEOUT)
                        {
                            g_host_loop.needs_frame = true;
                        }
                    }
                }
            }

            // Keep the cached timestamp fresh for platform callbacks such as
            // WM_CLOSE, which can run while no frame has been built recently.
            g_host_loop.now_ms = Time_GetElapsedMilliseconds();
            if(has_ms_limit && (F64)g_host_loop.now_ms >= ms_limit)
            {
                g_platform.running = false;
                DestroyWindow(hwnd);
                break;
            }

            // Input transitions belong to the frame that consumes them: clear
            // them only right before pumping, never while idling or after the
            // event that woke the loop would already have been recorded.
            Host_ResetInputTransitions();
            if(!Platform_PumpMessages(&msg))
            {
                break;
            }

            if(IsIconic(hwnd))
            {
                g_host_loop.needs_frame = false;
                continue;
            }

            if(!g_host_loop.needs_frame)
            {
                // A message that does not change the visible state; go back to sleep.
                continue;
            }
        }

        // Wait for the swap chain slot while pumping input so Present below is
        // non-blocking and always gets the freshest mouse/keyboard state.
        if(!Platform_WaitForFrameSlot(&msg, g_render.frame_latency_waitable))
        {
            break;
        }
        if(!Platform_PumpMessages(&msg))
        {
            break;
        }

        if(IsIconic(hwnd))
        {
            g_host_loop.needs_frame = false;
            continue;
        }

        g_host_loop.needs_frame = false;

        // Apply a resize requested by WM_SIZE before touching any render target.
        D3D11_ApplyPendingResize();

        B8 input_driven = g_host.input_changed;
        g_host.input_changed = false;

        B8 capturing = Tele_IsCaptureBusy();
        B8 continuous = (B8)(UI_IsAnimating() || capturing || game_mode);
        // The waitable is the pacer when available, so Present always runs with
        // sync_interval=0. Without a waitable, continuous frames fall back to
        // Present(1) vsync pacing.
        B8 sync_present = (B8)(continuous && !input_driven && !g_render.frame_latency_waitable);

        Tele_FrameBegin();
        Host_RenderFrame(continuous, sync_present);
        frames_rendered += 1;
        if(frame_limit > 0 && frames_rendered >= frame_limit)
        {
            Host_RequestQuit();
        }
        if(Host_TakeQuitRequest())
        {
            DestroyWindow(hwnd);
        }

        Tele_FrameSetCounters(g_render.render_metrics.draw_calls,
                              g_render.render_metrics.commands,
                              g_render.render_metrics.vertices);
        Tele_FrameEnd();

        g_render.render_metrics.fps = (F32)Tele_GetAvgFps();
        g_render.render_metrics.build_ms = (F32)Tele_GetLastInclusiveMs("App.UI");
        g_render.render_metrics.layout_ms = (F32)Tele_GetLastInclusiveMs("UI.End");
        g_render.render_metrics.draw_ms = (F32)Tele_GetLastInclusiveMs("D3D11_DrawDrawList");
        g_render.last_metrics = g_render.render_metrics;

        // Continuous animation and telemetry capture run back-to-back frames;
        // discrete UI deadlines (caret/tooltip) are picked up by App_NextWakeMs.
        if(UI_IsAnimating() || Tele_IsCaptureBusy())
        {
            g_host_loop.needs_frame = true;
        }
        if(frame_limit > 0 && frames_rendered < frame_limit)
        {
            g_host_loop.needs_frame = true;
        }

        if(game_mode)
        {
            // Advance the game frame deadline. If the frame overran its budget,
            // skip the missed slots instead of bursting to catch up.
            U32 hz = g_host.settings.game_frame_hz ? g_host.settings.game_frame_hz : 1;
            S64 interval = (S64)((F64)g_platform.tick_freq / (F64)hz + 0.5);
            if(interval < 1) interval = 1;
            g_platform.next_game_frame += interval;
            S64 now_ticks = Time_GetTicks();
            if(g_platform.next_game_frame < now_ticks)
            {
                g_platform.next_game_frame = now_ticks + interval;
            }
        }
    }

    if(exit_code == 0 && msg.message == WM_QUIT)
    {
        exit_code = (int)msg.wParam;
    }
    if(exit_code == 0 && g_render.device_lost)
    {
        exit_code = 1;
    }
    }
    }

    if(startup_ok && exit_code == 0 &&
       (g_host_cli.has_screenshot || g_host_cli.probe_count > 0))
    {
        exit_code = Host_CliFinalize(&g_host_cli, exit_code);
    }

    Tele_ShutdownBegin();

    if(app_touched)
    {
        Tele_PushScope("Shutdown.App");
        App_Shutdown();
        Tele_PopScope();
    }

    Tele_PushScope("Shutdown.Host");
    Host_ShutdownResources();
    Tele_PopScope();

    Tele_PushScope("Shutdown.Platform");
    Platform_Shutdown();
    Tele_PopScope();

    B8 destroy_on_failure = !startup_ok && hwnd != null;
    if(destroy_on_failure)
    {
        Tele_PushScope("Window.Destroy");
        DestroyWindow(hwnd);
        Tele_PopScope();
    }

    Tele_ShutdownEnd();
    Host_CloseLog();
    return exit_code;
}
