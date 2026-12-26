#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

// Compile-time application mode. The mode cannot change at runtime.
//
//   APP  (0): adaptive resolution (internal target follows the window client
//             area, 1:1 blit) and on-demand frames (redraw only on input,
//             timers, animations or telemetry capture).
//   GAME (1): fixed virtual resolution derived from the runtime aspect ratio
//             and reference height, stretched to the window, and continuous
//             60 Hz frames.
//
// Change APP_MODE here or compile with /DAPP_MODE=1 for GAME.
#define APP_MODE_APP 0
#define APP_MODE_GAME 1
#ifndef APP_MODE
#define APP_MODE APP_MODE_APP
#endif
#if APP_MODE != APP_MODE_APP && APP_MODE != APP_MODE_GAME
#error "APP_MODE must be APP_MODE_APP (0) or APP_MODE_GAME (1)"
#endif
#define APP_IS_APP (APP_MODE == APP_MODE_APP)
#define APP_IS_GAME (APP_MODE == APP_MODE_GAME)

#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#define COBJMACROS
#define D3D11_NO_HELPERS
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

// development scaffolding
#ifndef APP_CONSOLE
#define APP_CONSOLE 1
#endif
// MSAA x4 on the internal render target. Define as 0 to render at 1x.
#ifndef APP_MSAA_4
#define APP_MSAA_4 1
#endif
#ifndef APP_AUTO_SCREENSHOT
#define APP_AUTO_SCREENSHOT 0
#endif
#ifndef APP_AUTO_SCREENSHOT_SECONDS
#define APP_AUTO_SCREENSHOT_SECONDS 3.0
#endif

#include "big-dog-fw\base.h"
#include "big-dog-fw\platform.h"
#include "big-dog-fw\telemetry.h"

// FreeType, single-object implementation inside this translation unit.
#include "big-dog-fw/deps/freetype/ft_impl.h"
#define STB_IMAGE_IMPLEMENTATION
#include "big-dog-fw\\deps\\stb\\stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "big-dog-fw\\deps\\stb\\stb_image_write.h"
#undef STB_IMAGE_WRITE_IMPLEMENTATION

#include "big-dog-fw\font.h"
#include "big-dog-fw\render2d.h"
#include "big-dog-fw\ui.h"
#include "big-dog-fw\ui_legacy.h"
#include "big-dog-fw\icons.h"
#include "big-dog-fw\render_d3d11.h"
#include "big-dog-fw\ui_theme.h"
#include "big-dog-fw\ui_form.h"
#include "big-dog-fw\ui_select.h"
#include "big-dog-fw\ui_tabs.h"
#include "big-dog-fw\ui_view2d.h"
#include "big-dog-fw\ui_toast.h"
#include "big-dog-fw\ui_modal.h"
#include "big-dog-fw\ui_image_crop.h"
#include "big-dog-fw\ui_tree.h"
#include "big-dog-fw\app.h"
#include "big-dog-fw\\demos\\demo_ui.h"

#define INPUT_KEYBOARD_KEYS_COUNT 256
#define INPUT_MOUSE_KEYS_COUNT 5

struct InputState
{
    bool down[INPUT_KEYBOARD_KEYS_COUNT];
    bool pressed[INPUT_KEYBOARD_KEYS_COUNT];
    bool released[INPUT_KEYBOARD_KEYS_COUNT];
    int mouse_x, mouse_y;
    F32 wheel; // in notches: fractional for precision touchpads
    bool mouse_down[INPUT_MOUSE_KEYS_COUNT];
    bool mouse_pressed[INPUT_MOUSE_KEYS_COUNT];
    bool mouse_released[INPUT_MOUSE_KEYS_COUNT];
    bool focus_lost;
};

struct PlatformApp
{
    Arena persist;
    Arena frame;
    Arena assets;

    InputState input;
    UI_Event input_events[UI_MAX_EVENTS];
    U32 input_event_count;
    U16 pending_high_surrogate;

    Vec2F32 prev_mouse;

    S64 previous_frame;
    B8 in_frame;
    B8 input_changed; // user input arrived since the last frame
};
static PlatformApp g_app = {};


static const U32 APP_GAME_FRAME_HZ = 60;
static const UINT FALLBACK_FRAME_CAP = 60; // Used only when R_USE_VSYNC == false (APP mode).
static const wchar_t WINDOW_CLASS_NAME[] = L"D3D11_C_API_Window";


//
// UI DRAWING
//

// (the UI vertex layout lives in render2d.h)

// uploads the batched geometry once and issues one draw per scissor/texture
// change. Solid geometry carries tex_weight 0, so it does not care which
// texture is bound.
function void
App_DrawFrame(F64 elapsed_seconds, B8 sync_present)
{
    Tele_PushFunc();
    (void)elapsed_seconds;

    R_DrawList ui_list;
    F32 ui_scale = Render_UiScale();
    F32 ui_w = (F32)g_render.render_width / ui_scale;
    F32 ui_h = (F32)g_render.render_height / ui_scale;
    R_Begin(&ui_list, &g_app.frame, ui_w, ui_h, &g_font_texture);
    ui_list.pixel_scale = ui_scale;
    UI_Draw(&ui_list);

    D3D11_DrawAndPresent(&ui_list, sync_present);

    if(g_app.input.pressed[VK_F12])
    {
        char shot_path[MAX_PATH];
        Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
        D3D11_SaveScreenshot(shot_path);
    }

#if APP_AUTO_SCREENSHOT
    {
        global_var B8 auto_screenshot_done = false;
        if(!auto_screenshot_done && elapsed_seconds >= APP_AUTO_SCREENSHOT_SECONDS)
        {
            auto_screenshot_done = true;
            char shot_path[MAX_PATH];
            Platform_Path(shot_path, sizeof(shot_path), "screenshot.png");
            D3D11_SaveScreenshot(shot_path);
        }
    }
#endif

    Tele_PopFunc();
}
function void
Input_ResetTransitions()
{
    Platform_MemSet(g_app.input.pressed, 0, sizeof(g_app.input.pressed));
    Platform_MemSet(g_app.input.released, 0, sizeof(g_app.input.released));
    Platform_MemSet(g_app.input.mouse_pressed, 0, sizeof(g_app.input.mouse_pressed));
    Platform_MemSet(g_app.input.mouse_released, 0, sizeof(g_app.input.mouse_released));
    g_app.input.wheel = 0;
    g_app.input.focus_lost = false;
    g_app.input_event_count = 0;
    g_app.pending_high_surrogate = 0;
}

function void
Input_PushEvent(UI_Event event)
{
    if(g_app.input_event_count < UI_MAX_EVENTS)
    {
        g_app.input_events[g_app.input_event_count++] = event;
    }
    g_app.input_changed = true;
}

function UI_Mods
Input_CurrentMods(void)
{
    UI_Mods mods = 0;

    // GetKeyState() covers keys held before the window got focus; the tracked
    // state makes the modifiers consistent with the rest of the input model.
    if((GetKeyState(VK_CONTROL) & 0x8000) || g_app.input.down[VK_CONTROL]) mods |= UI_Mod_Ctrl;
    if((GetKeyState(VK_SHIFT) & 0x8000) || g_app.input.down[VK_SHIFT])     mods |= UI_Mod_Shift;
    if((GetKeyState(VK_MENU) & 0x8000) || g_app.input.down[VK_MENU])       mods |= UI_Mod_Alt;

    return mods;
}

function void
Input_SetKeyState(UINT key, bool is_down)
{
    if (key >= 256)
    {
        return;
    }

    bool was_down = g_app.input.down[key];
    if (is_down && !was_down)
    {
        g_app.input.pressed[key] = true;
        g_app.input_changed = true;
    }

    if (!is_down && was_down)
    {
        g_app.input.released[key] = true;
        g_app.input_changed = true;
    }

    g_app.input.down[key] = is_down;
}

function void
Input_SetMouseState(int button, bool is_down)
{
    if (button < 0 || button >= 5)
    {
        return;
    }

    bool was_down = g_app.input.mouse_down[button];
    if (is_down && !was_down)
    {
        g_app.input.mouse_pressed[button] = true;
        g_app.input_changed = true;
    }

    if (!is_down && was_down)
    {
        g_app.input.mouse_released[button] = true;
        g_app.input_changed = true;
    }

    g_app.input.mouse_down[button] = is_down;
}

function void App_RenderFrame(B8 continuous_frame, B8 sync_present);

function LRESULT CALLBACK
WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg)
    {
    case WM_CLOSE:
    {
        if(App_RequestWindowClose())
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
        App_RequestFrame();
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
        App_RequestFrame();
        return 0;
    } break;
    case WM_KEYDOWN:
    //case WM_SYSKEYDOWN:
    {
        UINT key = (UINT)wparam;

        // keep repeats flowing to the event queue (text editing needs them) but
        // `pressed[]` still only fires on the first press (see Input_SetKeyState).
        Input_SetKeyState(key, true);

        if(key == VK_F10 && !(lparam & (1LL << 30)))
        {
            Tele_CaptureRequest(TELE_CAPTURE_MAX_FRAMES);
        }

        UI_Event event = {};
        event.kind = UI_EventKind_Key;
        event.key = key;
        event.mods = Input_CurrentMods();
        event.repeated = (lparam & (1LL << 30)) != 0;
        Input_PushEvent(event);
    } break;
    case WM_KEYUP:
    //case WM_SYSKEYUP:
    {
        Input_SetKeyState((UINT)wparam, false);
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
                g_app.pending_high_surrogate = (U16)codepoint;
            }
            else if(codepoint >= 0xDC00 && codepoint <= 0xDFFF && g_app.pending_high_surrogate)
            {
                U32 combined = 0x10000 +
                               (((U32)g_app.pending_high_surrogate - 0xD800) << 10) +
                               (codepoint - 0xDC00);

                g_app.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = combined;
                Input_PushEvent(event);
            }
            else
            {
                g_app.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = codepoint;
                Input_PushEvent(event);
            }
        }
    } break;
    case WM_KILLFOCUS:
    {
        g_app.input.focus_lost = true;
        g_app.input_changed = true;

        // drop held keys so we don't leave anything "stuck down"
        Platform_MemSet(g_app.input.down, 0, sizeof(g_app.input.down));
        Platform_MemSet(g_app.input.mouse_down, 0, sizeof(g_app.input.mouse_down));
    } break;
    case WM_MOUSEMOVE:
    {
        int mx = GET_X_LPARAM(lparam);
        int my = GET_Y_LPARAM(lparam);
        if(mx != g_app.input.mouse_x || my != g_app.input.mouse_y)
        {
            g_app.input.mouse_x = mx;
            g_app.input.mouse_y = my;
            g_app.input_changed = true;
        }
    } break;
    case WM_LBUTTONDOWN:
    {
        Input_SetMouseState(0, true);
        SetCapture(hwnd);
    } break;
    case WM_LBUTTONUP:
    {
        Input_SetMouseState(0, false);
        ReleaseCapture();
    } break;
    case WM_RBUTTONDOWN:
    {
        Input_SetMouseState(1, true);
        SetCapture(hwnd);
    } break;
    case WM_RBUTTONUP:
    {
        Input_SetMouseState(1, false);
        ReleaseCapture();
    } break;
    case WM_MBUTTONDOWN:
    {
        Input_SetMouseState(2, true);
        SetCapture(hwnd);
    } break;
    case WM_MBUTTONUP:
    {
        Input_SetMouseState(2, false);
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
            F32 *wheel = &g_app.input.wheel;
            if(*wheel != 0.0f && ((delta > 0.0f) != (*wheel > 0.0f)))
            {
                *wheel = delta;
            }
            else
            {
                *wheel += delta;
            }
            g_app.input_changed = true;
        }
    } break;
    case WM_SIZE:
    {
        if (g_render.swap_chain && wparam != SIZE_MINIMIZED)
        {
            UINT width = LOWORD(lparam);
            UINT height = HIWORD(lparam);

            if (width && height)
            {
                // Record the size. If the app is already running, apply it and
                // render right away: interactive resizing runs inside Windows'
                // modal sizing loop, where the main frame loop is blocked. Without
                // this the stale back buffer would be stretched by DXGI until the
                // user releases the window border.
                g_render.pending_width = width;
                g_render.pending_height = height;
                g_render.has_pending_resize = true;

                if(g_platform.running && !g_app.in_frame)
                {
                    D3D11_ApplyPendingResize();
                    // Consume the request set by the messages pumped so far;
                    // anything raised by the frame itself (e.g. an action) sets
                    // it again and gets its own follow-up frame.
                    g_app_loop.needs_frame = false;
                    App_RenderFrame((B8)APP_IS_GAME, false);
                    Input_ResetTransitions();
                    return 0;
                }
            }
        }
    } break;
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    // Every handled system/input event may change what is on screen.
    App_RequestFrame();
    return 0;
}

function B8
App_LoadAssets(ErrorStatus *err)
{
    Tele_PushFunc();

    B8 ok = false;

    Tele_PushScope("Font.Load");
    char font_path[MAX_PATH];
    Platform_Path(font_path, sizeof(font_path), "..\\assets\\fonts\\JetBrainsMono-2.304\\fonts\\ttf\\JetBrainsMono-Regular.ttf");
    ok = TT_FontAtlasLoad(&g_app.assets, String8_FromCString(font_path), &g_font.data, err);
    Tele_PopScope();
    if(!ok)
    {
        ErrorStatus_AddContext(err, "App_LoadAssets");
        goto cleanup;
    }
    TT_FontAtlasSetScale(&g_font.data, Render_UiScale());

    // Fonts offered by the text panel dropdown: primary bundled font plus
    // system UI faces that exist on this machine (missing ones are skipped).
    g_demo_font_count = 0;
    g_demo_font_face = 0;
    g_demo_fonts[g_demo_font_count].name = "JetBrains Mono";
    g_demo_fonts[g_demo_font_count].face_index = 0;
    g_demo_font_count += 1;
    {
        char win_dir[MAX_PATH];
        if(GetWindowsDirectoryA(win_dir, (UINT)sizeof(win_dir)))
        {
            static const char *system_files[] =
            {
                "segoeui.ttf", "arial.ttf", "calibri.ttf", "consola.ttf",
                "georgia.ttf", "times.ttf", "verdana.ttf", "CascadiaMono.ttf",
            };
            static const char *system_names[] =
            {
                "Segoe UI", "Arial", "Calibri", "Consolas",
                "Georgia", "Times New Roman", "Verdana", "Cascadia Mono",
            };
            for(U32 i = 0; i < ArrayCount(system_files); i += 1)
            {
                if(g_font.data.face_count >= FONT_MAX_FACES)
                {
                    break;
                }
                String8Buffer path_buf = {};
                String8Buffer_PushV(&g_app.assets, &path_buf, "%s\\Fonts\\%s",
                                    win_dir, system_files[i]);
                ErrorStatus face_err = {};
                if(TT_FontAtlasAddFace(&g_font.data, String8Buffer_View(&path_buf), &face_err))
                {
                    g_demo_fonts[g_demo_font_count].name = system_names[i];
                    g_demo_fonts[g_demo_font_count].face_index = g_font.data.face_count - 1;
                    g_demo_font_count += 1;
                }
            }
        }
    }
    Log_WriteF(LogLevel_Info, "[font] %u faces loaded, ui_scale=%.2f",
               (unsigned)g_demo_font_count, (double)Render_UiScale());

    Tele_PushScope("Font.Upload");
    ok = D3D11_FontUpload(&g_font, err);
    Tele_PopScope();
    if(!ok)
    {
        ErrorStatus_AddContext(err, "App_LoadAssets");
        goto cleanup;
    }

    Tele_PushScope("Icons.Init");
    ok = Icon_Init(&g_app.assets, err);
    Tele_PopScope();
    if(!ok)
    {
        ErrorStatus_AddContext(err, "App_LoadAssets");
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
Main_ShutdownResources(void)
{
    DemoUI_Shutdown();
    D3D11_FontRelease(&g_font);
    TT_FontAtlasShutdown(&g_font.data);
    D3D11_TextureRelease(&g_icon_texture);
    Platform_MemZero(&g_font_texture, sizeof(g_font_texture));
    D3D11_Shutdown();
    UI_Shutdown();

    if(g_app.assets.base)
    {
        Arena_Release(&g_app.assets);
    }

    if(g_app.persist.base)
    {
        Arena_Release(&g_app.persist);
    }

    if(g_app.frame.base)
    {
        Arena_Release(&g_app.frame);
    }

}

function void
App_RenderFrame(B8 continuous_frame, B8 sync_present)
{
    if(g_app.in_frame)
    {
        return;
    }

    g_app.in_frame = true;

    // Smooth frame
    S64 now = Time_GetTicks();
    F64 delta = Time_TicksToSeconds(now - g_app.previous_frame);
#if APP_IS_APP
#pragma warning(suppress : 4127) // R_USE_VSYNC/FALLBACK_FRAME_CAP are compile-time switches
    if (!R_USE_VSYNC && FALLBACK_FRAME_CAP > 0)
    {
        F64 target = 1.0 / (F64)FALLBACK_FRAME_CAP;
        if (delta < target)
        {
            DWORD sleep_ms = (DWORD)((target - delta) * 1000.0);
            if (sleep_ms > 0)
            {
                Sleep(sleep_ms);
            }

            do
            {
                now = Time_GetTicks();
                delta = Time_TicksToSeconds(now - g_app.previous_frame);
            } while (delta < target);
        }
    }
#endif

    g_app.previous_frame = now;
    F64 elapsed = Time_TicksToSeconds(now - g_platform.start_time);

    // per-frame arena: strings, the box list and UI geometry all come from
    // here and are dropped once per frame.
    Arena_SetPos(&g_app.frame, 0);
    TT_FontAtlasBeginFrame(&g_font.data);

    Tele_PushScope("Input");
    // the UI lives in render space; APP mode maps 1:1 to the client area.
    UI_Input ui_input = {};
    ui_input.mouse = Render_DisplayToRender(V2((F32)g_app.input.mouse_x,
                                           (F32)g_app.input.mouse_y));

    Vec2F32 mouse_delta = Vec2F32_Sub(ui_input.mouse, g_app.prev_mouse);
    ui_input.mouse_delta = V2(Clamp(-200.0f, mouse_delta.x, 200.0f),
                              Clamp(-200.0f, mouse_delta.y, 200.0f));
    g_app.prev_mouse = ui_input.mouse;

    ui_input.left_down = g_app.input.mouse_down[0];
    ui_input.left_pressed = g_app.input.mouse_pressed[0];
    ui_input.left_released = g_app.input.mouse_released[0];
    ui_input.right_pressed = g_app.input.mouse_pressed[1];
    ui_input.wheel = g_app.input.wheel;

    ui_input.tab_pressed = g_app.input.pressed[VK_TAB];
    ui_input.nav_prev_pressed = g_app.input.pressed[VK_LEFT] ||
                                g_app.input.pressed[VK_UP] ||
                                (g_app.input.pressed[VK_TAB] && g_app.input.down[VK_SHIFT]);
    ui_input.nav_next_pressed = g_app.input.pressed[VK_RIGHT] || g_app.input.pressed[VK_DOWN];
    ui_input.accept_pressed = g_app.input.pressed[VK_RETURN] || g_app.input.pressed[VK_SPACE];
    ui_input.cancel_pressed = g_app.input.pressed[VK_ESCAPE];
    ui_input.shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0 || g_app.input.down[VK_SHIFT];

    ui_input.events = g_app.input_events;
    ui_input.event_count = g_app.input_event_count;
    ui_input.focus_lost = g_app.input.focus_lost;
    Tele_PopScope();

    //- per-frame budget. The UI displays the previous frame's numbers
    //  because the draw stats are only complete after App_DrawFrame(); start a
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
    UI_Begin(&g_font.data, UI_FONT_SIZE_DEFAULT,
             Rng2F32_FromXYWH(0.0f, 0.0f, ui_w, ui_h),
             ui_input,
             delta_seconds, dt_anim);
    Tele_PopScope();

    Tele_PushScope("Demo.UI");
    DemoUI_Build();
    Tele_PopScope();

    Tele_PushScope("UI.End");
    UI_End();
    Tele_PopScope();

    App_DrawFrame(elapsed, sync_present);

    if(g_render.device_lost)
    {
        Log_WriteF(LogLevel_Error, "[d3d] device lost; exiting");
        g_platform.running = false;
    }

    g_app.in_frame = false;
}

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_cmd)
{
    Platform_ResolveExeDir();
    Platform_EnableDpiAwareness();
    Theme_SetMode(ThemeMode_Light);

    g_render.aspect_ratio = R_DEFAULT_ASPECT_RATIO;
    g_render.reference_height = R_DEFAULT_REFERENCE_HEIGHT;
    g_render.ui_scale = (F32)Platform_GetSystemDpi() / 96.0f;
    if(g_render.ui_scale <= 0.0f)
    {
        g_render.ui_scale = 1.0f;
    }

    Time_Init();

#if APP_CONSOLE
    // No console window: assertions and diagnostics go to a log file next to
    // the executable (the process' working directory). With APP_CONSOLE 0,
    // assertion failures are shown in a Windows dialog instead.
    char log_path[MAX_PATH];
    Platform_Path(log_path, sizeof(log_path), "app_log.txt");
    freopen(log_path, "w", stdout);
    freopen(log_path, "a", stderr);
    setvbuf(stdout, NULL, _IONBF, 0);
#endif

    Tele_Init();
    Tele_StartupBegin();

    g_app.persist = Arena_Alloc(0, 0);
    g_app.frame = Arena_Alloc(0, 0);
    g_platform.scratch = Arena_Alloc(0, 0);
    g_app.assets = Arena_Alloc(0, 0);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = WINDOW_CLASS_NAME;

    Tele_PushScope("Window.RegisterClass");
    B8 register_ok = (RegisterClassW(&wc) != 0);
    Tele_PopScope();

    if (!register_ok)
    {
        Tele_StartupEnd();
        ErrorStatus err = {};
        ErrorStatus_SetWin32(&err, ErrorCode_Platform_Window, GetLastError(),
                             "RegisterClassW failed for window class");
        ErrorStatus_Report(&err);
        Platform_ErrorDialog(S("Window initialization failed"), ErrorStatus_Message(&err));
        Main_ShutdownResources();
        Platform_Shutdown();
        return 1;
    }

    // Initial window keeps the 1280x720 logical size scaled to physical pixels.
    F32 window_scale = g_render.ui_scale > 0.0f ? g_render.ui_scale : 1.0f;
    RECT rect = {0, 0, (LONG)(1280.0f * window_scale + 0.5f),
                       (LONG)(720.0f * window_scale + 0.5f)};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    Tele_PushScope("Window.Create");
    HWND hwnd = CreateWindowExW(0,
        WINDOW_CLASS_NAME, L"big-dog framework",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        NULL, NULL, instance, NULL);
    Tele_PopScope();

    if (!hwnd)
    {
        Tele_StartupEnd();
        ErrorStatus err = {};
        ErrorStatus_SetWin32(&err, ErrorCode_Platform_Window, GetLastError(),
                             "CreateWindowExW failed");
        ErrorStatus_Report(&err);
        Platform_ErrorDialog(S("Window initialization failed"), ErrorStatus_Message(&err));
        Main_ShutdownResources();
        Platform_Shutdown();
        return 1;
    }

    g_platform.hwnd = hwnd;

    {
        ErrorStatus err = {};
        if (!D3D11_Init(hwnd, &err))
        {
            Tele_StartupEnd();
            ErrorStatus_Report(&err);
            Platform_ErrorDialog(S("Direct3D 11 initialization failed"), ErrorStatus_Message(&err));
            Main_ShutdownResources();
        Platform_Shutdown();
            DestroyWindow(hwnd);
            return 1;
        }
    }

    {
        ErrorStatus err = {};
        if (!App_LoadAssets(&err))
        {
            Tele_StartupEnd();
            ErrorStatus_Report(&err);
            Platform_ErrorDialog(S("Asset initialization failed"), ErrorStatus_Message(&err));
            Main_ShutdownResources();
        Platform_Shutdown();
            DestroyWindow(hwnd);
            return 1;
        }
    }

    DemoUI_Init(&g_app.assets);
    Tele_StartupEnd();

    ShowWindow(hwnd, show_cmd);

    MSG msg = {};

    g_platform.running = true;
    g_platform.start_time = Time_GetTicks();
    g_app.previous_frame = g_platform.start_time;
    g_platform.next_game_frame = g_platform.start_time;
    g_app_loop.needs_frame = true;

    while (g_platform.running)
    {
#if APP_IS_GAME
        // GAME mode: continuous 60 Hz frames. Clear the previous frame's edge
        // flags before pumping, then wait for the next frame deadline while
        // pumping input. While minimized there is nothing to draw: wait for
        // messages only.
        Input_ResetTransitions();
        if(IsIconic(hwnd))
        {
            MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        else if(!Platform_WaitForGameFrame(&msg))
        {
            break;
        }

        g_app_loop.now_ms = Time_GetElapsedMilliseconds();
        if(!Platform_PumpMessages(&msg))
        {
            break;
        }

        if(IsIconic(hwnd))
        {
            g_app_loop.needs_frame = false;
            continue;
        }
#else
        // APP mode: sleep until input arrives or the next UI deadline
        // (animation/caret/tooltip). While minimized there is nothing to draw:
        // only wait for messages.
        if (!g_app_loop.needs_frame)
        {
            if (IsIconic(hwnd))
            {
                MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
            else
            {
                U32 wake_ms = UI_NextWakeMs();
                if (wake_ms == UI_WAKE_NEVER_MS)
                {
                    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                }
                else if (wake_ms == 0)
                {
                    g_app_loop.needs_frame = true;
                }
                else
                {
                    DWORD wait_result = MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)wake_ms,
                                                                    QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                    if (wait_result == WAIT_TIMEOUT)
                    {
                        g_app_loop.needs_frame = true;
                    }
                }
            }
        }

        // Keep the cached timestamp fresh for platform callbacks such as
        // WM_CLOSE, which can run while no frame has been built recently.
        g_app_loop.now_ms = Time_GetElapsedMilliseconds();

        // Input transitions belong to the frame that consumes them: clear them
        // only right before pumping, never while idling or after the event that
        // woke the loop would already have been recorded.
        Input_ResetTransitions();
        if(!Platform_PumpMessages(&msg))
        {
            break;
        }

        if (IsIconic(hwnd))
        {
            g_app_loop.needs_frame = false;
            continue;
        }

        if (!g_app_loop.needs_frame)
        {
            // A message that does not change the visible state; go back to sleep.
            continue;
        }
#endif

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

        if (IsIconic(hwnd))
        {
            g_app_loop.needs_frame = false;
            continue;
        }

        g_app_loop.needs_frame = false;

        // Apply a resize requested by WM_SIZE before touching any render target.
        D3D11_ApplyPendingResize();

        B8 input_driven = g_app.input_changed;
        g_app.input_changed = false;

        B8 capturing = (g_tele.capture_pending || g_tele.capture_active) ? true : false;
        B8 continuous = (B8)(UI_IsAnimating() || capturing);
#if APP_IS_GAME
        continuous = true;
#endif
        // The waitable is the pacer when available, so Present always runs with
        // sync_interval=0. Without a waitable, continuous frames fall back to
        // Present(1) vsync pacing.
        B8 sync_present = (B8)(continuous && !input_driven && !g_render.frame_latency_waitable);

        Tele_FrameBegin();
        App_RenderFrame(continuous, sync_present);
        if (App_TakeQuitRequest())
        {
            DestroyWindow(hwnd);
        }

        Tele_FrameSetCounters(g_render.render_metrics.draw_calls,
                              g_render.render_metrics.commands,
                              g_render.render_metrics.vertices);
        Tele_FrameEnd();

        g_render.render_metrics.fps = (F32)Tele_GetAvgFps();
        g_render.render_metrics.build_ms = (F32)Tele_GetLastInclusiveMs("Demo.UI");
        g_render.render_metrics.layout_ms = (F32)Tele_GetLastInclusiveMs("UI.End");
        g_render.render_metrics.draw_ms = (F32)Tele_GetLastInclusiveMs("D3D11_DrawDrawList");
        g_render.last_metrics = g_render.render_metrics;

        // Continuous animation and telemetry capture run back-to-back frames;
        // discrete UI deadlines (caret/tooltip) are picked up by UI_NextWakeMs().
        if (UI_IsAnimating() || g_tele.capture_pending || g_tele.capture_active)
        {
            g_app_loop.needs_frame = true;
        }

#if APP_IS_GAME
        // Advance the 60 Hz deadline. If the frame overran its budget, skip the
        // missed slots instead of bursting to catch up.
        {
            S64 interval = (S64)((F64)g_platform.tick_freq / (F64)APP_GAME_FRAME_HZ + 0.5);
            if(interval < 1) interval = 1;
            g_platform.next_game_frame += interval;
            S64 now_ticks = Time_GetTicks();
            if(g_platform.next_game_frame < now_ticks)
            {
                g_platform.next_game_frame = now_ticks + interval;
            }
        }
#endif
    }

    Main_ShutdownResources();
    Platform_Shutdown();

    return (int)msg.wParam;
}
