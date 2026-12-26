#pragma once

// Runtime UI palette (light default, dark alternative). Every token is mutable
// state switched by Theme_SetMode so toggling repaints on the next frame; the
// light values are the canonical "paper" theme.
//
// Include this before ui.h/ui_theme.h so both the UI core defaults and the
// theme-aware helpers read the live tokens.

#include "base.h"

typedef enum ThemeMode
{
    ThemeMode_Light = 0,
    ThemeMode_Dark = 1,
} ThemeMode;

global_var ThemeMode g_theme_mode = ThemeMode_Light;

// Core surfaces / semantic colors.
global_var Vec4F32 Theme_Bg;          // window / page background (sRGB)
global_var Vec4F32 Theme_BgLinear;    // same color in linear space (render clear)
global_var Vec4F32 Theme_Panel;       // sidebar / floating panels
global_var Vec4F32 Theme_Panel2;      // inputs, slider tracks, secondary surfaces
global_var Vec4F32 Theme_Line;        // borders / separators
global_var Vec4F32 Theme_Text;        // primary text
global_var Vec4F32 Theme_Muted;       // secondary text / hints
global_var Vec4F32 Theme_Accent;
global_var Vec4F32 Theme_Ok;
global_var Vec4F32 Theme_Amber;
global_var Vec4F32 Theme_Danger;
global_var Vec4F32 Theme_Page;        // image frames
global_var Vec4F32 Theme_Dim;         // modal scrim

// Widget surfaces (kept separate so light mode preserves its exact palette).
global_var Vec4F32 Theme_InputBg;
global_var Vec4F32 Theme_Surface;     // popups, tooltips, menus
global_var Vec4F32 Theme_MenuItemBg;
global_var Vec4F32 Theme_MenuDisabledText;
global_var Vec4F32 Theme_Separator;
global_var Vec4F32 Theme_TableBg;
global_var Vec4F32 Theme_TableHeaderBg;
global_var Vec4F32 Theme_TableHeaderText;
global_var Vec4F32 Theme_TableRowOdd;
global_var Vec4F32 Theme_TableRowEven;
global_var Vec4F32 Theme_TableCellText;
global_var Vec4F32 Theme_Selection;
global_var Vec4F32 Theme_SliderTrack;
global_var Vec4F32 Theme_SliderThumb;

// Widget accent used by the immediate-mode core (check marks, focus rings...).
global_var Vec4F32 g_ui_accent;

function Vec4F32
Theme_Alpha(Vec4F32 color, F32 alpha)
{
    color.a = alpha;
    return color;
}

function void
Theme_SetMode(ThemeMode mode)
{
    g_theme_mode = mode;

    if(mode == ThemeMode_Dark)
    {
        Theme_Bg     = V4(0.027451f, 0.047059f, 0.086275f, 1.0f); // #070c16
        Theme_BgLinear = V4(0.002125f, 0.003679f, 0.008013f, 1.0f);
        Theme_Panel  = V4(0.043137f, 0.070588f, 0.125490f, 1.0f); // #0b1220
        Theme_Panel2 = V4(0.058824f, 0.098039f, 0.168627f, 1.0f); // #0f192b
        Theme_Line   = V4(0.133333f, 0.200000f, 0.329412f, 1.0f); // #223354
        Theme_Text   = V4(0.909804f, 0.933333f, 0.976471f, 1.0f); // #e8eef9
        Theme_Muted  = V4(0.560784f, 0.635294f, 0.768627f, 1.0f); // #8fa2c4
        Theme_Accent = V4(0.219608f, 0.741176f, 0.972549f, 1.0f); // #38bdf8
        Theme_Ok     = V4(0.203922f, 0.827451f, 0.600000f, 1.0f); // #34d399
        Theme_Amber  = V4(0.984314f, 0.749020f, 0.141176f, 1.0f); // #fbbf24
        Theme_Danger = V4(0.984314f, 0.443137f, 0.521569f, 1.0f); // #fb7185
        Theme_Page   = V4(1.0f, 1.0f, 1.0f, 1.0f);
        Theme_Dim    = V4(0.030f, 0.043f, 0.070f, 0.72f);

        Theme_InputBg          = V4(0.055f, 0.065f, 0.085f, 1.0f);
        Theme_Surface          = V4(0.080f, 0.090f, 0.110f, 1.0f);
        Theme_MenuItemBg       = V4(0.110f, 0.120f, 0.145f, 1.0f);
        Theme_MenuDisabledText = V4(0.45f, 0.48f, 0.55f, 1.0f);
        Theme_Separator        = V4(0.20f, 0.22f, 0.26f, 1.0f);
        Theme_TableBg          = V4(0.075f, 0.085f, 0.105f, 1.0f);
        Theme_TableHeaderBg    = V4(0.130f, 0.145f, 0.175f, 1.0f);
        Theme_TableHeaderText  = V4(0.78f, 0.82f, 0.88f, 1.0f);
        Theme_TableRowOdd      = V4(0.090f, 0.100f, 0.122f, 1.0f);
        Theme_TableRowEven     = V4(0.100f, 0.112f, 0.138f, 1.0f);
        Theme_TableCellText    = V4(0.82f, 0.85f, 0.90f, 1.0f);
        Theme_Selection        = V4(0.24f, 0.44f, 0.72f, 0.85f);
        Theme_SliderTrack      = V4(0.058824f, 0.098039f, 0.168627f, 1.0f);
        Theme_SliderThumb      = V4(0.95f, 0.97f, 1.0f, 1.0f);
    }
    else
    {
        Theme_Bg     = V4(0.914f, 0.929f, 0.953f, 1.0f); // #e9edf3
        Theme_BgLinear = V4(0.815f, 0.846f, 0.897f, 1.0f);
        Theme_Panel  = V4(0.973f, 0.976f, 0.984f, 1.0f); // #f8f9fb
        Theme_Panel2 = V4(0.906f, 0.922f, 0.945f, 1.0f); // #e7ebf1
        Theme_Line   = V4(0.725f, 0.765f, 0.824f, 1.0f); // #b9c3d2
        Theme_Text   = V4(0.106f, 0.141f, 0.188f, 1.0f); // #1b2430
        Theme_Muted  = V4(0.361f, 0.416f, 0.490f, 1.0f); // #5c6a7d
        Theme_Accent = V4(0.122f, 0.435f, 0.867f, 1.0f); // #1f6fdd
        Theme_Ok     = V4(0.063f, 0.529f, 0.357f, 1.0f); // #10875b
        Theme_Amber  = V4(0.663f, 0.416f, 0.000f, 1.0f); // #a96a00
        Theme_Danger = V4(0.776f, 0.165f, 0.267f, 1.0f); // #c62a44
        Theme_Page   = V4(1.0f, 1.0f, 1.0f, 1.0f);
        Theme_Dim    = V4(0.030f, 0.043f, 0.070f, 0.60f);

        Theme_InputBg          = V4(0.995f, 0.997f, 1.000f, 1.0f);
        Theme_Surface          = V4(0.985f, 0.988f, 0.994f, 1.0f);
        Theme_MenuItemBg       = V4(0.941f, 0.953f, 0.969f, 1.0f);
        Theme_MenuDisabledText = V4(0.62f, 0.67f, 0.73f, 1.0f);
        Theme_Separator        = V4(0.800f, 0.835f, 0.886f, 1.0f);
        Theme_TableBg          = V4(0.985f, 0.988f, 0.994f, 1.0f);
        Theme_TableHeaderBg    = V4(0.902f, 0.922f, 0.949f, 1.0f);
        Theme_TableHeaderText  = V4(0.235f, 0.286f, 0.361f, 1.0f);
        Theme_TableRowOdd      = V4(0.973f, 0.978f, 0.988f, 1.0f);
        Theme_TableRowEven     = V4(0.945f, 0.956f, 0.973f, 1.0f);
        Theme_TableCellText    = V4(0.106f, 0.141f, 0.188f, 1.0f);
        Theme_Selection        = V4(0.71f, 0.82f, 0.98f, 0.90f);
        Theme_SliderTrack      = V4(0.906f, 0.922f, 0.945f, 1.0f);
        Theme_SliderThumb      = V4(0.106f, 0.141f, 0.188f, 1.0f);
    }

    g_ui_accent = Theme_Accent;
}

function void
Theme_Toggle(void)
{
    Theme_SetMode(g_theme_mode == ThemeMode_Light ? ThemeMode_Dark : ThemeMode_Light);
}
