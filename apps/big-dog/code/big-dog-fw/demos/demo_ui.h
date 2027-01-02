#pragma once

// Demo UI del framework. Se incluye desde main.cpp dentro del único TU, después
// de los helpers de texturas e iconos que usa.

#include "demo_audio_viz.h"
#include "demo_3d.h"

#define DEMO_TAB_COUNT 3

//
// PANEL TEMPORAL DE WIDGETS (movido desde main.cpp)
//

global_var UI_TextEdit g_demo_edit;
global_var B32 g_demo_check = true;
global_var F32 g_demo_slider = 0.35f;
global_var U32 g_demo_clicks = 0;

function void
DemoUI_BuildLegacyPanel(void)
{
    UI_SetNextFixedPos(V2(348.0f, 48.0f));
    UI_SetNextPrefSize(Axis2_X, UI_EmSize(18.5f, 1.0f));
    UI_SetNextPad(UI_Em(0.8f));
    UI_SetNextGap(UI_Em(0.4f));
    UI_SetNextBg(Theme_Alpha(Theme_Panel, 0.96f));
    UI_SetNextBorderColor(Theme_Line);

    UI_Box *panel = UI_BoxMake(UI_BoxFlag_Floating |
                               UI_BoxFlag_DrawBackground |
                               UI_BoxFlag_DrawBorder |
                               UI_BoxFlag_Clip,
                               S("###demo_panel"));

    UI_Parent(panel)
    {
        UI_Text(S("cpp-tools framework"));

        // iconos embebidos
        UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.6f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *icons = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###icons"));
        UI_Parent(icons)
        {
            for(U32 i = 0; i < Icon_Count; i += 1)
            {
                UI_SetNextPrefSize(Axis2_X, UI_EmSize(1.5f, 1.0f));
                UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.5f, 1.0f));
                UI_ImageBox(&g_icon_texture, Icon_UV((Icon_Kind)i), UI_ImageFit_Stretch);
            }
        }

        if(UI_SigClicked(UI_Button(S("Button"))))
        {
            g_demo_clicks += 1;
        }

        UI_Text(String8_Format(g_ui.frame_arena, "clicks: %u", g_demo_clicks));

        UI_Checkbox(&g_demo_check, S("Checkbox"));
        UI_Slider(&g_demo_slider, 0.0f, 1.0f, S("slider"));

        UI_TextInput(UI_KeyFromString(UI_Root()->key, S("###demo_text")),
                     &g_demo_edit, 0,
                     UI_Pct(1.0f, 1.0f), UI_EmSize(1.6f, 1.0f));

        // lista con scroll
        UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(120.0f, 1.0f));
        UI_Box *list = UI_BoxMake(UI_BoxFlag_ScrollY |
                                  UI_BoxFlag_AllowOverflowY |
                                  UI_BoxFlag_Clip,
                                  S("###demo_list"));
        UI_Parent(list)
        {
            for(U32 i = 0; i < 40; i += 1)
            {
                UI_Text(String8_Format(g_ui.frame_arena, "row %u", i));
            }
        }
        UI_Scrollbar(list, Axis2_Y);
    }
}

//
// DEMO ACTUAL: POLÍGONOS 2D
//

#define DEMO_MAX_POLYS        64
#define DEMO_MAX_POINTS       2048
#define DEMO_MAX_POLY_VERTS   64
#define DEMO_WORLD_WIDTH      640.0f
#define DEMO_WORLD_HEIGHT     427.0f

typedef struct DemoPoly
{
    U32 first;
    U32 count;
    Vec4F32 color;
} DemoPoly;

typedef enum DemoNotice
{
    DemoNotice_None,
    DemoNotice_NeedMore,
    DemoNotice_Degenerate,
    DemoNotice_SelfIntersect,
    DemoNotice_Full,
} DemoNotice;

global_var B32 g_demo_show_legacy = false;
global_var B32 g_demo_dark_mode = false;

// Fonts available to the type panel dropdown (filled by the app entry).
typedef struct DemoFontChoice
{
    const char *name;
    U32 face_index;
} DemoFontChoice;

global_var DemoFontChoice g_demo_fonts[FONT_MAX_FACES];
global_var U32 g_demo_font_count;
global_var U32 g_demo_font_face;
global_var B32 g_demo_use_image_bg = true;
global_var Vec4F32 g_demo_color = {0.95f, 0.45f, 0.15f, 1.0f};
global_var UI_ColorPickerState g_demo_color_state;
global_var R_Texture g_demo_image;
global_var UI_CanvasState g_demo_canvas;

global_var DemoPoly g_demo_polys[DEMO_MAX_POLYS];
global_var U32 g_demo_poly_count;
global_var Vec2F32 g_demo_points[DEMO_MAX_POINTS];
global_var U32 g_demo_point_count;

global_var Vec2F32 g_demo_active_points[DEMO_MAX_POLY_VERTS];
global_var U32 g_demo_active_count;
global_var Vec4F32 g_demo_active_color;
global_var DemoNotice g_demo_notice;

global_var Vec2F32 g_demo_mouse_world;
global_var B8 g_demo_mouse_over;
global_var B8 g_demo_close_hint;

// 3D tab content rect (UI logical coordinates) cached across frames so
// App_ProcessInput can gate camera drag/wheel/pick against UI widgets.
global_var Rng2F32 g_demo3d_view_rect = {};
global_var UI_Key g_demo3d_view_key;
global_var B32 g_demo3d_view_active;
global_var B8 g_demo3d_view_hovered;

global_var AudioClip g_demo_audio_tone;
global_var AudioHandle g_demo_audio_loop = AUDIO_HANDLE_INVALID;
global_var U32 g_demo_main_tab = 0; // 0 = polígonos, 1 = audio, 2 = escena 3D
global_var U32 g_demo_tab_order[DEMO_TAB_COUNT] = {0, 1, 2};
global_var UI_TabStripState g_demo_tab_strip_state;

function String8
DemoUI_TabLabel(U32 tab_id)
{
    switch(tab_id)
    {
        case 1: return S("Visualizador MP3");
        case 2: return S("Escena 3D");
        default: return S("Polígonos");
    }
}

function String8
DemoUI_TabTitle(U32 tab_id)
{
    switch(tab_id)
    {
        case 1: return S("Audio");
        case 2: return S("Escena 3D");
        default: return S("Polígonos 2D");
    }
}

function F32
DemoUI_Cross(Vec2F32 a, Vec2F32 b, Vec2F32 c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

function B8
DemoUI_PointInWorld(Vec2F32 p)
{
    return p.x >= 0.0f && p.x <= DEMO_WORLD_WIDTH &&
           p.y >= 0.0f && p.y <= DEMO_WORLD_HEIGHT;
}

function B8
DemoUI_PointOnSegment(Vec2F32 a, Vec2F32 b, Vec2F32 p)
{
    if(Abs(DemoUI_Cross(a, b, p)) > 0.001f)
    {
        return false;
    }
    return p.x >= Min(a.x, b.x) - 0.001f && p.x <= Max(a.x, b.x) + 0.001f &&
           p.y >= Min(a.y, b.y) - 0.001f && p.y <= Max(a.y, b.y) + 0.001f;
}

function S32
DemoUI_Sign(F32 value)
{
    return value > 0.001f ? 1 : (value < -0.001f ? -1 : 0);
}

function B8
DemoUI_SegmentsIntersect(Vec2F32 a, Vec2F32 b, Vec2F32 c, Vec2F32 d)
{
    F32 c1 = DemoUI_Cross(a, b, c);
    F32 c2 = DemoUI_Cross(a, b, d);
    F32 c3 = DemoUI_Cross(c, d, a);
    F32 c4 = DemoUI_Cross(c, d, b);

    S32 s1 = DemoUI_Sign(c1);
    S32 s2 = DemoUI_Sign(c2);
    S32 s3 = DemoUI_Sign(c3);
    S32 s4 = DemoUI_Sign(c4);

    if(s1 * s2 < 0 && s3 * s4 < 0)
    {
        return true;
    }

    if(s1 == 0 && DemoUI_PointOnSegment(a, b, c)) return true;
    if(s2 == 0 && DemoUI_PointOnSegment(a, b, d)) return true;
    if(s3 == 0 && DemoUI_PointOnSegment(c, d, a)) return true;
    if(s4 == 0 && DemoUI_PointOnSegment(c, d, b)) return true;
    return false;
}

// simple polygon check: nonzero area and no crossings between non-adjacent
// edges. concave and both windings are fine.
function DemoNotice
DemoUI_CheckPolygon(Vec2F32 *pts, U32 count)
{
    if(count < 3)
    {
        return DemoNotice_NeedMore;
    }

    F32 area2 = 0.0f;
    for(U32 i = 0; i < count; i += 1)
    {
        U32 j = (i + 1) % count;
        area2 += pts[i].x * pts[j].y - pts[j].x * pts[i].y;
    }
    if(Abs(area2) < 0.05f)
    {
        return DemoNotice_Degenerate;
    }

    for(U32 i = 0; i < count; i += 1)
    {
        Vec2F32 a = pts[i];
        Vec2F32 b = pts[(i + 1) % count];

        for(U32 j = i + 1; j < count; j += 1)
        {
            if(j == i + 1) continue;
            if(i == 0 && j == count - 1) continue;

            Vec2F32 c = pts[j];
            Vec2F32 d = pts[(j + 1) % count];
            if(DemoUI_SegmentsIntersect(a, b, c, d))
            {
                return DemoNotice_SelfIntersect;
            }
        }
    }

    return DemoNotice_None;
}

function String8
DemoUI_NoticeText(void)
{
    switch(g_demo_notice)
    {
        case DemoNotice_NeedMore:      return S("Faltan vértices (mín. 3).");
        case DemoNotice_Degenerate:    return S("Polígono degenerado.");
        case DemoNotice_SelfIntersect: return S("El polígono se cruza.");
        case DemoNotice_Full:          return S("Sin espacio para más polígonos.");
        default:                       return S("");
    }
}

function B8
DemoUI_AppendPoly(Vec2F32 *pts, U32 count, Vec4F32 color)
{
    if(count < 3 || count > DEMO_MAX_POLY_VERTS ||
       g_demo_poly_count >= DEMO_MAX_POLYS ||
       g_demo_point_count + count > DEMO_MAX_POINTS)
    {
        g_demo_notice = DemoNotice_Full;
        return false;
    }

    U32 first = g_demo_point_count;
    for(U32 i = 0; i < count; i += 1)
    {
        g_demo_points[g_demo_point_count++] = pts[i];
    }

    DemoPoly *poly = &g_demo_polys[g_demo_poly_count++];
    poly->first = first;
    poly->count = count;
    poly->color = color;
    return true;
}

function void
DemoUI_ResetDoc(void)
{
    g_demo_poly_count = 0;
    g_demo_point_count = 0;
    g_demo_active_count = 0;
    g_demo_notice = DemoNotice_None;
}

function void
DemoUI_AddSample(Vec2F32 *pts, U32 count, Vec4F32 color)
{
    if(DemoUI_CheckPolygon(pts, count) == DemoNotice_None)
    {
        DemoUI_AppendPoly(pts, count, color);
    }
}

function void
DemoUI_AddVertex(Vec2F32 p)
{
    if(g_demo_active_count == 0)
    {
        if(g_demo_poly_count >= DEMO_MAX_POLYS ||
           g_demo_point_count + 3 > DEMO_MAX_POINTS)
        {
            g_demo_notice = DemoNotice_Full;
            return;
        }
        g_demo_active_color = g_demo_color;
        g_demo_notice = DemoNotice_None;
    }

    if(g_demo_active_count >= DEMO_MAX_POLY_VERTS)
    {
        g_demo_notice = DemoNotice_Full;
        return;
    }

    if(g_demo_active_count > 0)
    {
        Vec2F32 last = g_demo_active_points[g_demo_active_count - 1];
        Vec2F32 d = Vec2F32_Sub(p, last);
        F32 zoom = g_demo_canvas.zoom > 0.0001f ? g_demo_canvas.zoom : 1.0f;
        if((d.x * d.x + d.y * d.y) * zoom * zoom < 16.0f)
        {
            return;
        }
    }

    g_demo_active_points[g_demo_active_count++] = p;
    g_demo_notice = DemoNotice_None;
}

function B8
DemoUI_TryClosePolygon(void)
{
    DemoNotice check = DemoUI_CheckPolygon(g_demo_active_points, g_demo_active_count);
    if(check != DemoNotice_None)
    {
        g_demo_notice = check;
        return false;
    }

    if(!DemoUI_AppendPoly(g_demo_active_points, g_demo_active_count, g_demo_active_color))
    {
        return false;
    }

    g_demo_active_count = 0;
    g_demo_notice = DemoNotice_None;
    return true;
}

function void
DemoUI_UndoLastPoly(void)
{
    if(g_demo_poly_count == 0)
    {
        return;
    }

    DemoPoly *last = &g_demo_polys[g_demo_poly_count - 1];
    g_demo_point_count = last->first;
    g_demo_poly_count -= 1;
    g_demo_notice = DemoNotice_None;
}

function void
DemoUI_Clear(void)
{
    DemoUI_ResetDoc();
}

function void
DemoUI_DrawCanvas(R_DrawList *dl, UI_CanvasView view, Rng2F32 clip, void *user)
{
    (void)clip;
    (void)user;

    //- closed polygons
    for(U32 p = 0; p < g_demo_poly_count; p += 1)
    {
        DemoPoly *poly = &g_demo_polys[p];
        U32 count = poly->count;
        if(count < 3 || count > DEMO_MAX_POLY_VERTS) continue;

        Vec2F32 screen[DEMO_MAX_POLY_VERTS];
        for(U32 i = 0; i < count; i += 1)
        {
            screen[i] = UI_CanvasWorldToScreen(view, g_demo_points[poly->first + i]);
        }

        R_PushPolygonFill(dl, screen, count, poly->color);
        R_PushPolyline(dl, screen, count, true, 1.5f, V4(0.02f, 0.02f, 0.03f, 0.70f));
    }

    //- polygon being edited
    if(g_demo_active_count > 0)
    {
        Vec2F32 screen[DEMO_MAX_POLY_VERTS];
        for(U32 i = 0; i < g_demo_active_count; i += 1)
        {
            screen[i] = UI_CanvasWorldToScreen(view, g_demo_active_points[i]);
        }

        if(g_demo_active_count >= 3 &&
           DemoUI_CheckPolygon(g_demo_active_points, g_demo_active_count) == DemoNotice_None)
        {
            Vec4F32 fill = g_demo_active_color;
            fill.a *= 0.35f;
            R_PushPolygonFill(dl, screen, g_demo_active_count, fill);
        }

        R_PushPolyline(dl, screen, g_demo_active_count, false, 1.5f,
                       V4(1.0f, 1.0f, 1.0f, 0.85f));

        if(g_demo_mouse_over)
        {
            Vec2F32 mouse_screen = UI_CanvasWorldToScreen(view, g_demo_mouse_world);
            R_PushLine(dl, screen[g_demo_active_count - 1], mouse_screen, 1.5f,
                       V4(1.0f, 1.0f, 1.0f, 0.75f));
            if(g_demo_active_count >= 2)
            {
                R_PushLine(dl, mouse_screen, screen[0], 1.5f,
                           V4(1.0f, 1.0f, 1.0f, 0.45f));
            }
        }

        for(U32 i = 0; i < g_demo_active_count; i += 1)
        {
            Vec2F32 p = screen[i];
            B8 hot = (B8)(i == 0 && g_demo_close_hint);
            F32 outer = hot ? 13.0f : 9.0f;
            F32 inner = hot ? 8.0f : 5.0f;

            R_PushRect(dl, Rng2F32_FromXYWH(p.x - outer * 0.5f, p.y - outer * 0.5f, outer, outer),
                       V4(0.0f, 0.0f, 0.0f, 0.90f));
            R_PushRect(dl, Rng2F32_FromXYWH(p.x - inner * 0.5f, p.y - inner * 0.5f, inner, inner),
                       hot ? g_ui_accent : V4(1.0f, 1.0f, 1.0f, 1.0f));
        }
    }
}

function void
DemoUI_InitAudio(Arena *arena)
{
    const U32 sample_rate = 44100;
    const U32 frame_count = sample_rate;
    S16 *samples = PushArray(arena, S16, frame_count * 2);
    const F32 two_pi = 6.28318530718f;
    for(U32 i = 0; i < frame_count; i += 1)
    {
        F32 t = (F32)i / (F32)sample_rate;
        F32 envelope = 1.0f;
        U32 fade = sample_rate / 100; // 10 ms anti-click fade
        if(i < fade) envelope = (F32)i / (F32)fade;
        if(i + fade > frame_count) envelope = (F32)(frame_count - 1 - i) / (F32)fade;
        F32 value = (sinf(two_pi * 440.0f * t) * 0.22f +
                     sinf(two_pi * 660.0f * t) * 0.10f) * envelope;
        S16 sample = (S16)(value * 32767.0f);
        samples[i * 2 + 0] = sample;
        samples[i * 2 + 1] = sample;
    }
    g_demo_audio_tone.samples = samples;
    g_demo_audio_tone.frame_count = frame_count;
    g_demo_audio_tone.sample_rate = sample_rate;
    g_demo_audio_tone.channels = 2;
    g_demo_audio_loop = AUDIO_HANDLE_INVALID;
}

function void
DemoUI_Init(Arena *arena)
{
    DemoUI_InitAudio(arena);
    DemoAudioViz_Init();

    char image_path[MAX_PATH];
    Platform_Path(image_path, sizeof(image_path), "..\\assets\\images\\mc.jpg");
    String8 image_path8 = String8_FromCString(image_path);
    ErrorStatus image_err = {};
    if(!D3D11_TextureLoadImage(arena, image_path8, false, &g_demo_image, &image_err))
    {
        ErrorStatus_AddContext(&image_err, "DemoUI_Init");
        ErrorStatus_Report(&image_err);
        Log_WriteF(LogLevel_Warn, "[demo] no se pudo cargar mc.jpg; el fondo usara solo color");
    }

    DemoUI_ResetDoc();

    Vec2F32 tri[] = {V2(50.0f, 50.0f), V2(170.0f, 40.0f), V2(110.0f, 150.0f)};
    DemoUI_AddSample(tri, ArrayCount(tri), V4(0.95f, 0.45f, 0.15f, 0.55f));

    Vec2F32 concave[] = {
        V2(420.0f, 50.0f), V2(540.0f, 70.0f), V2(580.0f, 130.0f),
        V2(520.0f, 120.0f), V2(500.0f, 190.0f), V2(450.0f, 140.0f),
        V2(400.0f, 120.0f)
    };
    DemoUI_AddSample(concave, ArrayCount(concave), V4(0.20f, 0.55f, 0.95f, 0.65f));

    Vec2F32 quad[] = {V2(480.0f, 300.0f), V2(610.0f, 280.0f),
                      V2(600.0f, 390.0f), V2(500.0f, 400.0f)};
    DemoUI_AddSample(quad, ArrayCount(quad), V4(0.25f, 0.75f, 0.45f, 0.55f));

    g_demo_notice = DemoNotice_None;
}

function void
DemoUI_Shutdown(void)
{
    DemoAudioViz_Shutdown();
    D3D11_TextureRelease(&g_demo_image);
}

// Panel de muestra de texto a distintos tamaños (siempre visible en el demo).
function void
DemoUI_BuildTypePanel(void)
{
    const F32 sizes[] = {9.0f, 10.0f, 11.0f, 12.0f, 14.0f, 16.0f, 18.0f, 20.0f, 24.0f, 28.0f, 32.0f};

    UI_SetNextFixedPos(V2(780.0f, 72.0f));
    UI_SetNextPrefSize(Axis2_X, UI_Px(480.0f, 1.0f));
    UI_SetNextPad(UI_Em(0.7f));
    UI_SetNextGap(UI_Em(0.25f));
    UI_SetNextBg(Theme_Alpha(Theme_Panel, 0.94f));
    UI_SetNextBorderColor(Theme_Line);

    UI_Box *panel = UI_BoxMake(UI_BoxFlag_Floating |
                               UI_BoxFlag_DrawBackground |
                               UI_BoxFlag_DrawBorder |
                               UI_BoxFlag_Clip,
                               S("###demo_type_panel"));
    UI_Parent(panel)
    {
        UI_TextSize(15.0f)
        {
            UI_Text(S("Texto · tamaños"));
        }

        // selector de fuente: las muestras de abajo usan la cara elegida
        if(g_demo_font_count > 0)
        {
            UI_SelectOption options[FONT_MAX_FACES] = {};
            const char *selected_name = g_demo_fonts[0].name;
            for(U32 i = 0; i < g_demo_font_count; i += 1)
            {
                options[i].label = String8_FromCString(g_demo_fonts[i].name);
                options[i].value = (U64)g_demo_fonts[i].face_index;
                if(g_demo_fonts[i].face_index == g_demo_font_face)
                {
                    selected_name = g_demo_fonts[i].name;
                }
            }

            UI_SelectOpt sel_opt = UI_SelectOptDefault();
            sel_opt.width = 240.0f;
            sel_opt.font_size = 13.0f;

            UI_SelectResult sel = UI_Select(
                UI_KeyFromString(panel->key, S("###type_font")),
                String8_FromCString(selected_name),
                options, g_demo_font_count, (U64)g_demo_font_face, sel_opt);
            if(sel.changed)
            {
                g_demo_font_face = (U32)sel.value;
            }
        }

        UI_FontFace(g_demo_font_face)
        {
            for(U32 i = 0; i < ArrayCount(sizes); i += 1)
            {
                F32 size = sizes[i];
                UI_TextSize(size)
                {
                    UI_Text(String8_Format(g_ui.frame_arena, "%u · Quick brown fox", (U32)size));
                }
            }

            UI_TextSize(14.0f)
            {
                UI_Text(S("ÁÉÍÓÚÜÑ áéíóúüñ ¿¡«» 0123456789"));
            }
        }
    }
}

function void
DemoUI_Build(void)
{
    g_demo3d_view_active = false;

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextGap(0.0f);

    UI_Box *shell = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###demo_shell"));
    UI_Parent(shell)
    {
        //- barra lateral: selector de color y controles del documento
        UI_SetNextPrefSize(Axis2_X, UI_Px(340.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(UI_Em(0.9f));
        UI_SetNextGap(UI_Em(0.6f));
        UI_SetNextBg(Theme_Panel);
        UI_SetNextBorderColor(Theme_Line);

        UI_Box *sidebar = UI_BoxMake(UI_BoxFlag_DrawBackground |
                                     UI_BoxFlag_DrawBorder |
                                     UI_BoxFlag_Clip |
                                     UI_BoxFlag_ScrollY |
                                     UI_BoxFlag_AllowOverflowY,
                                     S("###demo_sidebar"));
        UI_Parent(sidebar)
        {
            UI_TextSize(22.0f)
            {
                UI_Text(DemoUI_TabTitle(g_demo_main_tab));
            }

            if(g_demo_main_tab == 0)
            {
            UI_ColorPicker(UI_KeyFromString(sidebar->key, S("###color_picker")),
                           &g_demo_color_state, &g_demo_color, true);

            UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.1f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextBackground(UI_BackgroundColor(g_demo_color));
            UI_BoxMake(UI_BoxFlag_DrawBorder, S("###current_color"));

            UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.4f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextGap(UI_Em(0.5f));
            UI_Box *audio_row = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###demo_audio"));
            UI_Parent(audio_row)
            {
                if(UI_SigClicked(UI_Button(S("Play"))))
                {
                    AudioPlayDesc desc = {};
                    Audio_Play(&g_demo_audio_tone, desc);
                }
                if(UI_SigClicked(UI_Button(S("Loop"))))
                {
                    B8 loop_playing = Audio_IsPlaying(g_demo_audio_loop);
                    if(!loop_playing)
                    {
                        AudioPlayDesc desc = {};
                        desc.loop = true;
                        desc.volume_db = -6.0f;
                        g_demo_audio_loop = Audio_Play(&g_demo_audio_tone, desc);
                    }
                }
                if(UI_SigClicked(UI_Button(S("Stop"))))
                {
                    Audio_Stop(g_demo_audio_loop);
                    g_demo_audio_loop = AUDIO_HANDLE_INVALID;
                    Audio_StopAll();
                }
            }
            UI_TextSize(13.0f)
            {
                B8 audio_available = Audio_IsAvailable();
                UI_Text(audio_available ? S("audio: on") : S("audio: off"));
            }

            UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.4f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextGap(UI_Em(0.5f));
            UI_Box *options = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###demo_options"));
            UI_Parent(options)
            {
                UI_Checkbox(&g_demo_use_image_bg, S("Fondo imagen"));
                UI_Checkbox(&g_demo_show_legacy, S("Widgets"));
            }

            B32 was_dark = g_demo_dark_mode;
            UI_Checkbox(&g_demo_dark_mode, S("Modo oscuro"));
            if(g_demo_dark_mode != was_dark)
            {
                Theme_SetMode(g_demo_dark_mode ? ThemeMode_Dark : ThemeMode_Light);
                Host_RequestFrame();
            }

            UI_TextSize(15.0f)
            {
                UI_Text(S("Clic: vértice · Enter: cerrar"));
                UI_Text(S("Esc cancela · Retroceso borra"));
                UI_Text(S("Arrastra: pan · Rueda: zoom"));
            }

            UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.5f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextGap(UI_Em(0.5f));
            UI_Box *actions = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###demo_actions"));
            UI_Parent(actions)
            {
                if(UI_SigClicked(UI_Button(S("Deshacer"))))
                {
                    DemoUI_UndoLastPoly();
                }
                if(UI_SigClicked(UI_Button(S("Limpiar"))))
                {
                    DemoUI_Clear();
                }
            }

            if(g_demo_notice != DemoNotice_None)
            {
                UI_Text(DemoUI_NoticeText());
            }
            else
            {
                UI_Text(String8_Format(g_ui.frame_arena, "polígonos: %u", g_demo_poly_count));
            }
            }
            else if(g_demo_main_tab == 1)
            {
                DemoAudioViz_BuildSidebar();
            }
            else
            {
                UI_Checkbox(&g_demo3d.animating, S("Animar"));
                UI_Checkbox(&g_demo3d.elephant_walk, S("Animar elefante"));
                UI_Checkbox(&g_demo3d.use_point_lights, S("Point lights"));
                UI_Checkbox(&g_demo3d.use_noise, S("Perlin noise"));
                UI_Checkbox(&g_demo3d.use_specular, S("Specular"));
                UI_Checkbox(&g_demo3d.use_normal_debug, S("Normal debug"));
                UI_Checkbox(&g_demo3d.use_fog, S("Niebla"));
                UI_Checkbox(&g_demo3d.show_grid, S("Grilla"));
                UI_Checkbox(&g_demo3d.show_axes, S("Ejes"));
                UI_Checkbox(&g_demo3d.show_edges, S("Aristas"));
                UI_Checkbox(&g_demo3d.show_wireframe, S("Wireframe"));
                B8 was_auto_orbit = g_demo3d.cam_auto_orbit != 0;
                UI_Checkbox(&g_demo3d.cam_auto_orbit, S("Auto-orbit"));
                Demo3D_SyncAutoOrbitAngle(was_auto_orbit);
                if(UI_SigClicked(UI_Button(S("Reset cámara"))))
                {
                    Demo3D_ResetCamera();
                }

                UI_TextSize(14.0f)
                {
                    const char *selected = g_demo3d.selected_name;
                    B8 has_selected_name = selected != null;
                    if(!has_selected_name)
                    {
                        selected = "Nada";
                    }
                    UI_Text(String8_Format(g_ui.frame_arena, "Selección: %s", selected));
                    if(g_demo3d.has_selection)
                    {
                        UI_Text(String8_Format(g_ui.frame_arena, "Punto: %.2f, %.2f, %.2f",
                                               (double)g_demo3d.selection_point.x,
                                               (double)g_demo3d.selection_point.y,
                                               (double)g_demo3d.selection_point.z));
                        UI_Text(String8_Format(g_ui.frame_arena, "Distancia: %.2f",
                                               (double)g_demo3d.selection_distance));
                    }
                    UI_Text(S("GLB: árbol y elefante."));
                    UI_Text(S("3 point lights orbitando."));
                    UI_Text(S("Texturas moduladas por Perlin."));
                }
                UI_TextSize(13.0f)
                {
                    UI_TextColor(Theme_Muted)
                    {
                        UI_Text(S("Click izq.: seleccionar"));
                        UI_Text(S("Botón der.: orbitar · medio: pan"));
                        UI_Text(S("Rueda: zoom"));
                        UI_Text(S("Cámara orbital, paso fijo."));
                        UI_Text(S("El 3D se dibuja antes de la UI."));
                    }
                }
            }
        }
        UI_Scrollbar(sidebar, Axis2_Y);

        //- columna derecha: pestañas (polígonos / visualizador de audio) + contenido
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextGap(0.0f);
        UI_SetNextLayoutKind(UI_Layout_Column);
        UI_Box *right = UI_BoxMake(0, S("###demo_right"));
        UI_Parent(right)
        {
            UI_TabStripOpt strip_opt = UI_TabStripOptDefault();
            UI_Box *strip = UI_TabStripBegin(UI_KeyFromString(right->key, S("###demo_main_tabs")),
                                             strip_opt, &g_demo_tab_strip_state);

            for(U32 tab_i = 0; tab_i < DEMO_TAB_COUNT; tab_i += 1)
            {
                U32 tab_id = g_demo_tab_order[tab_i];

                UI_TabItemOpt tab_opt = {};
                tab_opt.label = DemoUI_TabLabel(tab_id);
                tab_opt.active = (g_demo_main_tab == tab_id);
                tab_opt.closable = false;

                const char *key_suffix = "###tab_polygons";
                if(tab_id == 1) key_suffix = "###tab_audio";
                if(tab_id == 2) key_suffix = "###tab_3d";
                UI_Key tab_key = UI_KeyFromString(strip->key, String8_FromCString(key_suffix));
                UI_TabItemResult tab = UI_TabItem(tab_key, tab_opt);
                if(UI_SigClicked(tab.sig))
                {
                    g_demo_main_tab = tab_id;
                }
            }

            UI_TabStripResult strip_result = UI_TabStripEnd();
            if(strip_result.activate_index >= 0 && strip_result.activate_index < (S32)DEMO_TAB_COUNT)
            {
                g_demo_main_tab = g_demo_tab_order[strip_result.activate_index];
            }
            if(strip_result.move_from >= 0 && strip_result.move_to >= 0)
            {
                S32 from = strip_result.move_from;
                S32 to = strip_result.move_to;
                if(from < (S32)DEMO_TAB_COUNT && to < (S32)DEMO_TAB_COUNT && from != to)
                {
                    U32 moved = g_demo_tab_order[from];
                    if(from < to)
                    {
                        for(S32 i = from; i < to; i += 1)
                        {
                            g_demo_tab_order[i] = g_demo_tab_order[i + 1];
                        }
                    }
                    else
                    {
                        for(S32 i = from; i > to; i -= 1)
                        {
                            g_demo_tab_order[i] = g_demo_tab_order[i - 1];
                        }
                    }
                    g_demo_tab_order[to] = moved;
                }
            }

            UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_Fill(1.0f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextGap(0.0f);
            UI_SetNextLayoutKind(UI_Layout_Column);
            UI_Box *content = UI_BoxMake(0, S("###demo_tab_content"));
            UI_Parent(content)
            {
            if(g_demo_main_tab == 1)
            {
                DemoAudioViz_BuildMain();
            }
            else if(g_demo_main_tab == 2)
            {
                UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
                UI_SetNextPrefSize(Axis2_Y, UI_Fill(1.0f, 1.0f));
                UI_SetNextPad(0.0f);
                UI_Box *view_box = UI_BoxMake(0, S("###demo_3d_content"));
                g_demo3d_view_key = view_box->key;
                g_demo3d_view_active = true;
            }
            else
            {
        //- área principal: canvas con la imagen como fondo en espacio del mundo
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *canvas_host = UI_BoxMake(0, S("###demo_canvas_host"));
        UI_Parent(canvas_host)
        {
            UI_CanvasOpt opt = {};
            opt.world_bounds = Rng2F32_FromXYWH(0.0f, 0.0f, DEMO_WORLD_WIDTH, DEMO_WORLD_HEIGHT);

            Vec4F32 fallback = V4(0.045f, 0.050f, 0.065f, 1.0f);
            if(g_demo_use_image_bg)
            {
                opt.background = UI_BackgroundColorImage(
                    fallback,
                    UI_ImageMake(&g_demo_image,
                                 Rng2F32_FromXYWH(0.0f, 0.0f, 1.0f, 1.0f),
                                 V4(1.0f, 1.0f, 1.0f, 1.0f),
                                 UI_ImageFit_Contain));
            }
            else
            {
                opt.background = UI_BackgroundColor(fallback);
            }
            opt.fit_on_init = true;
            opt.zoom_enabled = true;

            UI_CanvasInput canvas_in = UI_Canvas(
                UI_KeyFromString(canvas_host->key, S("###canvas")),
                &g_demo_canvas, opt, DemoUI_DrawCanvas, null);

            g_demo_mouse_world = canvas_in.mouse_world;
            g_demo_mouse_over = (B8)(canvas_in.hovered && DemoUI_PointInWorld(canvas_in.mouse_world));

            F32 zoom = g_demo_canvas.zoom > 0.0001f ? g_demo_canvas.zoom : 1.0f;
            F32 close_radius = 10.0f / zoom;
            B8 near_first = false;
            if(canvas_in.hovered && g_demo_active_count >= 1)
            {
                Vec2F32 d = Vec2F32_Sub(canvas_in.mouse_world, g_demo_active_points[0]);
                near_first = (d.x * d.x + d.y * d.y) <= close_radius * close_radius;
            }
            g_demo_close_hint = (B8)(near_first && g_demo_active_count >= 3);

            if(canvas_in.clicked)
            {
                if(near_first)
                {
                    if(g_demo_active_count >= 3)
                    {
                        DemoUI_TryClosePolygon();
                    }
                    else
                    {
                        g_demo_notice = DemoNotice_NeedMore;
                    }
                }
                else if(DemoUI_PointInWorld(canvas_in.mouse_world))
                {
                    DemoUI_AddVertex(canvas_in.mouse_world);
                }
            }

            if(canvas_in.focused)
            {
                for(U32 i = 0; i < g_ui.event_count; i += 1)
                {
                    if(g_ui.event_eaten[i]) continue;

                    UI_Event *ev = &g_ui.events[i];
                    if(ev->kind != UI_EventKind_Key) continue;

                    B8 handled = true;
                    switch(ev->key)
                    {
                        case VK_RETURN:
                        {
                            if(g_demo_active_count > 0)
                            {
                                DemoUI_TryClosePolygon();
                            }
                            else
                            {
                                handled = false;
                            }
                        } break;

                        case VK_ESCAPE:
                        {
                            if(g_demo_active_count > 0)
                            {
                                g_demo_active_count = 0;
                                g_demo_notice = DemoNotice_None;
                            }
                            else
                            {
                                handled = false;
                            }
                        } break;

                        case VK_BACK:
                        {
                            if(g_demo_active_count > 0)
                            {
                                g_demo_active_count -= 1;
                                g_demo_notice = DemoNotice_None;
                            }
                            else
                            {
                                handled = false;
                            }
                        } break;

                        default: handled = false; break;
                    }

                    if(handled)
                    {
                        g_ui.event_eaten[i] = true;
                        g_ui.key_events_eaten += 1;
                    }
                }
            }
        }
            }
            }
        }
    }

    if(g_demo_main_tab == 0)
    {
        DemoUI_BuildTypePanel();

        if(g_demo_show_legacy)
        {
            DemoUI_BuildLegacyPanel();
        }
    }
}
