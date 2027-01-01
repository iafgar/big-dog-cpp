#pragma once

// Framework host: Win32 window, D3D11 device, input pump, frame loop and
// entry point. Owns framework setup (deps, fonts, icons) and calls the app
// hooks declared in host.h. Applications include this once from their entry
// translation unit.

#include "fw.h"
#include <windowsx.h> // GET_X_LPARAM / GET_Y_LPARAM

#define HOST_INPUT_KEYBOARD_KEYS_COUNT 256
#define HOST_INPUT_MOUSE_KEYS_COUNT 5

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

function LRESULT CALLBACK
Host_WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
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

    R_DrawList ui_list;
    F32 ui_scale = Render_UiScale();
    F32 ui_w = (F32)g_render.render_width / ui_scale;
    F32 ui_h = (F32)g_render.render_height / ui_scale;
    R_Begin(&ui_list, &g_host.frame, ui_w, ui_h, &g_font_texture);
    ui_list.pixel_scale = ui_scale;
    UI_Draw(&ui_list);
    App_DrawFrame(&ui_list, frame);

    D3D11_DrawAndPresent(&ui_list, sync_present);

    if(g_host.input.pressed[VK_F12])
    {
        char shot_path[MAX_PATH];
        Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
        D3D11_SaveScreenshot(shot_path);
    }

    F32 auto_seconds = g_host.settings.auto_screenshot_seconds;
    B8 auto_screenshot_due = auto_seconds > 0.0f &&
                             !g_host.auto_screenshot_done &&
                             elapsed_seconds >= auto_seconds;
    if(auto_screenshot_due)
    {
        g_host.auto_screenshot_done = true;
        char shot_path[MAX_PATH];
        Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
        D3D11_SaveScreenshot(shot_path);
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

    // Smooth frame
    S64 now = Time_GetTicks();
    F64 delta = Time_TicksToSeconds(now - g_host.previous_frame);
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
    F64 elapsed = Time_TicksToSeconds(now - g_platform.start_time);

    // per-frame arena: strings, the box list and UI geometry all come from
    // here and are dropped once per frame.
    Arena_SetPos(&g_host.frame, 0);
    TT_FontAtlasBeginFrame(&g_font.data);

    Tele_PushScope("Input");
    // the UI lives in render space; APP mode maps 1:1 to the client area.
    UI_Input ui_input = {};
    ui_input.mouse = Render_DisplayToRender(V2((F32)g_host.input.mouse_x,
                                                 (F32)g_host.input.mouse_y));

    Vec2F32 mouse_delta = Vec2F32_Sub(ui_input.mouse, g_host.prev_mouse);
    ui_input.mouse_delta = V2(Clamp(-200.0f, mouse_delta.x, 200.0f),
                              Clamp(-200.0f, mouse_delta.y, 200.0f));
    g_host.prev_mouse = ui_input.mouse;

    ui_input.left_down = g_host.input.mouse_down[0];
    ui_input.left_pressed = g_host.input.mouse_pressed[0];
    ui_input.left_released = g_host.input.mouse_released[0];
    ui_input.right_pressed = g_host.input.mouse_pressed[1];
    ui_input.middle_pressed = g_host.input.mouse_pressed[2];
    ui_input.wheel = g_host.input.wheel;

    B8 alt_held = g_host.input.down[VK_MENU];
    B8 ctrl_held = ((GetKeyState(VK_CONTROL) & 0x8000) != 0) ||
                   g_host.input.down[VK_CONTROL];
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
    ui_input.shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0 || g_host.input.down[VK_SHIFT];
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

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_cmd)
{
    Tele_Init();
    Tele_StartupBegin();

    Platform_ResolveExeDir();
    Platform_EnableDpiAwareness();

    AppConfig app_config = App_Config();
    Host_ResolveConfig(&app_config, &g_host.settings);
    g_assert_console = g_host.settings.console;

    Theme_SetMode(g_host.settings.theme);

    g_render.ui_scale = (F32)Platform_GetSystemDpi() / 96.0f;
    if(g_render.ui_scale <= 0.0f)
    {
        g_render.ui_scale = 1.0f;
    }
    Render_Configure(g_host.settings.mode, g_host.settings.vsync,
                     g_host.settings.msaa_samples, g_host.settings.depth_stencil,
                     g_host.settings.virtual_aspect_ratio,
                     g_host.settings.virtual_reference_height);

    Time_Init();

    if(g_host.settings.console)
    {
        // No console window: assertions and diagnostics go to a log file next
        // to the executable (the process' working directory). With console off,
        // assertion failures are shown in a Windows dialog instead.
        char log_path[MAX_PATH];
        Platform_Path(log_path, sizeof(log_path), "app_log.txt");
        freopen(log_path, "w", stdout);
        freopen(log_path, "a", stderr);
        setvbuf(stdout, NULL, _IONBF, 0);
    }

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

    if(startup_ok)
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
    g_platform.running = true;
    g_platform.start_time = Time_GetTicks();
    g_host.previous_frame = g_platform.start_time;
    g_platform.next_game_frame = g_platform.start_time;
    g_host_loop.needs_frame = true;

    B8 game_mode = (g_host.settings.mode == HostMode_Game);

    while(g_platform.running)
    {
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
                if(IsIconic(hwnd))
                {
                    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                }
                else
                {
                    U64 now_ms = Time_GetElapsedMilliseconds();
                    U32 wake_ms = App_NextWakeMs(now_ms);
                    if(wake_ms == HOST_WAKE_NEVER_MS)
                    {
                        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                    }
                    else if(wake_ms == 0)
                    {
                        g_host_loop.needs_frame = true;
                    }
                    else
                    {
                        DWORD wait_result = MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)wake_ms,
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

    exit_code = (int)msg.wParam;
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
    return exit_code;
}
