#pragma once

// Compatibility layer for the pre-refactor UI API.
//
// New builder code should use the CSS-like properties declared in ui.h
// (UI_SetNextWidth/Height, UI_SetNextFlexDirection, UI_SetNextBorders, ...).
// These aliases/wrappers keep unmigrated call sites compiling while the app and
// framework headers are migrated incrementally.
//
// Clip / Scroll / AllowOverflow and the scrollbar flags intentionally stay here
// for now: their replacement is the pending overflow API.

#include "ui.h"

//
// LEGACY BOX FLAGS
//

#define UI_BoxFlag_DrawBackground    UI_BoxFlag_InternalDrawBackground
#define UI_BoxFlag_DrawBorder        UI_BoxFlag_InternalDrawBorder
#define UI_BoxFlag_DrawText          UI_BoxFlag_InternalDrawText
#define UI_BoxFlag_DrawDropShadow    UI_BoxFlag_InternalDrawDropShadow
#define UI_BoxFlag_DrawHotEffects    UI_BoxFlag_InternalDrawHotEffects
#define UI_BoxFlag_DrawActiveEffects UI_BoxFlag_InternalDrawActiveEffects
#define UI_BoxFlag_DrawImage         UI_BoxFlag_InternalDrawImage

#define UI_BoxFlag_AllowOverflowX    UI_BoxFlag_InternalAllowOverflowX
#define UI_BoxFlag_AllowOverflowY    UI_BoxFlag_InternalAllowOverflowY
#define UI_BoxFlag_Overflow          UI_BoxFlag_InternalOverflow

#define UI_BoxFlag_ScrollX           UI_BoxFlag_InternalScrollX
#define UI_BoxFlag_ScrollY           UI_BoxFlag_InternalScrollY
#define UI_BoxFlag_Scroll            UI_BoxFlag_InternalScroll

#define UI_BoxFlag_Clip              UI_BoxFlag_InternalClip
#define UI_BoxFlag_LayoutRow         UI_BoxFlag_InternalLayoutRow
#define UI_BoxFlag_TextCenter        UI_BoxFlag_InternalTextCenter
#define UI_BoxFlag_TextRight         UI_BoxFlag_InternalTextRight

#define UI_BoxFlag_ScrollbarX        UI_BoxFlag_InternalScrollbarX
#define UI_BoxFlag_ScrollbarY        UI_BoxFlag_InternalScrollbarY
#define UI_BoxFlag_Scrollbar         UI_BoxFlag_InternalScrollbar
#define UI_BoxFlag_ScrollbarGutter   UI_BoxFlag_InternalScrollbarGutter

//
// LEGACY NEXT-BOX SETTERS
//

function void
UI_SetNextPrefSize(Axis2 axis, UI_Size size)
{
    g_ui.next.pref_size[axis] = size;
    g_ui.next.has_pref_size[axis] = true;
}

function void
UI_SetNextChildLayoutAxis(Axis2 axis)
{
    g_ui.next.child_layout_axis = axis;
    g_ui.next.layout = (axis == Axis2_X) ? UI_Layout_Row : UI_Layout_Column;
}

function void
UI_SetNextLayoutKind(UI_LayoutKind layout)
{
    g_ui.next.layout = layout;
}

function void
UI_SetNextAlign(Axis2 axis, UI_Align align)
{
    g_ui.next.align[axis] = align;
    g_ui.next.has_align[axis] = true;
}

function void
UI_SetNextSelfAlign(Axis2 axis, UI_Align align)
{
    g_ui.next.self_align[axis] = align;
    g_ui.next.has_self_align[axis] = true;
}

//
// LEGACY SCOPED STYLE MACROS
//

#define UI_ChildLayoutAxis(v) DeferLoop((UI_PushStyle(), UI_TopStyle()->child_layout_axis = (v), UI_TopStyle()->layout = ((v) == Axis2_X ? UI_Layout_Row : UI_Layout_Column)), UI_PopStyle())
#define UI_PrefWidth(v)       DeferLoop((UI_PushStyle(), UI_TopStyle()->pref_size[Axis2_X] = (v)), UI_PopStyle())
#define UI_PrefHeight(v)      DeferLoop((UI_PushStyle(), UI_TopStyle()->pref_size[Axis2_Y] = (v)), UI_PopStyle())

#define UI_WidthFill  UI_PrefWidth(UI_Pct(1.0f, 0.0f))
#define UI_HeightFill UI_PrefHeight(UI_Pct(1.0f, 0.0f))
