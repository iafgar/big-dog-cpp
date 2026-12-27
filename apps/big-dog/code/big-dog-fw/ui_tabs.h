#pragma once

// Document-style tab strip: framed row with a horizontally scrollable tab
// column and generic tab items (label, active state, dirty/error dot and an
// optional close button). The app supplies item data and owns tab order and
// active state; reorder/activation gestures are returned as events. Extra
// trailing controls can be built between the scroll end and the strip end.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

typedef struct UI_TabItemOpt
{
    String8 label;
    B8 active;
    B8 closable;
    B8 show_dot;
    Vec4F32 dot_color;
} UI_TabItemOpt;

typedef struct UI_TabItemResult
{
    UI_Signal sig;
    B8 close_clicked;
} UI_TabItemResult;

typedef struct UI_TabStripOpt
{
    F32 height;
    F32 pad_x;
    F32 gap;
} UI_TabStripOpt;

// Persistent drag state for one tab strip. Zero-initialize before first use.
typedef struct UI_TabStripState
{
    UI_Key press_key;
    F32 press_x;
    UI_Key drag_key;
    S32 drop_index;
    B8 dragging;
    B8 drop_valid;
} UI_TabStripState;

// Returned by UI_TabStripEnd. Indices refer to build order (the order in which
// UI_TabItem was called); -1 means no event on that field.
typedef struct UI_TabStripResult
{
    S32 activate_index;
    S32 move_from;
    S32 move_to;
} UI_TabStripResult;

typedef struct UI_TabStripEntry
{
    UI_Key key;
    Rng2F32 rect;
    B8 active;
} UI_TabStripEntry;

typedef struct UI_TabStripBuild
{
    UI_TabStripState *state;
    UI_Key strip_key;
    UI_TabStripEntry *entries;
    U32 count;
    U32 cap;
} UI_TabStripBuild;

#define UI_TAB_STRIP_BUILD_STACK_CAP 8
#define UI_TAB_DRAG_THRESHOLD 4.0f

global_var UI_TabStripBuild g_ui_tab_strip_builds[UI_TAB_STRIP_BUILD_STACK_CAP];
global_var S32 g_ui_tab_strip_build_top = -1;

function UI_TabStripBuild *
UI_TabStripBuildTop(void)
{
    if(g_ui_tab_strip_build_top < 0)
    {
        return null;
    }
    return &g_ui_tab_strip_builds[g_ui_tab_strip_build_top];
}

function void
UI_TabStripBuildPush(UI_TabStripState *state, UI_Key strip_key)
{
    S32 next_top = g_ui_tab_strip_build_top + 1;
    if(next_top >= UI_TAB_STRIP_BUILD_STACK_CAP)
    {
        return;
    }

    g_ui_tab_strip_build_top = next_top;
    UI_TabStripBuild *build = &g_ui_tab_strip_builds[next_top];
    Platform_MemZero(build, sizeof(*build));
    build->state = state;
    build->strip_key = strip_key;
    build->cap = 8;
    build->entries = PushArray(g_ui.frame_arena, UI_TabStripEntry, build->cap);
}

function void
UI_TabStripBuildRecord(UI_TabStripBuild *build, UI_Key key, Rng2F32 rect, B8 active)
{
    if(build->count + 1 > build->cap)
    {
        U32 new_cap = build->cap ? build->cap * 2 : 8;
        UI_TabStripEntry *new_entries = PushArray(g_ui.frame_arena, UI_TabStripEntry, new_cap);
        Platform_MemCopy(new_entries, build->entries, build->count * sizeof(UI_TabStripEntry));
        build->entries = new_entries;
        build->cap = new_cap;
    }

    UI_TabStripEntry *entry = &build->entries[build->count];
    build->count += 1;
    entry->key = key;
    entry->rect = rect;
    entry->active = active;
}

function UI_TabStripOpt
UI_TabStripOptDefault(void)
{
    UI_TabStripOpt opt = {};
    opt.height = 46.0f;
    opt.pad_x = 8.0f;
    opt.gap = 6.0f;
    return opt;
}

// Builds the framed strip row and leaves it as the active parent. Pair with
// UI_TabStripEnd(). Pass a persistent state to enable drag reordering.
function UI_Box *
UI_TabStripBegin(UI_Key key, UI_TabStripOpt opt, UI_TabStripState *state)
{
    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Px(opt.height, 1.0f));
    UI_SetNextPadding(UI_InsetsMake(opt.pad_x, 0.0f, opt.pad_x, 0.0f));
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);
    UI_SetNextGap(opt.gap);
    UI_SetNextBg(Theme_Panel);
    UI_SetNextBorderColor(Theme_Line);

    UI_Box *strip = UI_BoxMakeFromKey(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                          UI_BoxFlag_Clip,
                                      key);
    UI_PushParent(strip);
    UI_TabStripBuildPush(state, key);
    return strip;
}

function UI_TabStripResult
UI_TabStripEnd(void)
{
    UI_TabStripResult result = {};
    result.activate_index = -1;
    result.move_from = -1;
    result.move_to = -1;

    UI_TabStripBuild *build = UI_TabStripBuildTop();
    if(build)
    {
        U32 tab_count = build->count;
        UI_TabStripEntry *entries = build->entries;
        UI_TabStripState *state = build->state;

        S32 active_index = -1;
        for(U32 i = 0; i < tab_count; i += 1)
        {
            if(entries[i].active)
            {
                active_index = (S32)i;
                break;
            }
        }

        //- keyboard: Ctrl+PgUp/PgDn activates, Ctrl+Shift+PgUp/PgDn reorders
        B8 state_dragging = state && state->dragging;
        B8 can_process_keys = !UI_WantsKeyboard() && !state_dragging;
        if(can_process_keys && tab_count > 0 && active_index >= 0)
        {
            S32 next_activate = active_index;
            S32 reorder_target = active_index;
            B8 has_activate = false;
            B8 has_reorder = false;

            for(U32 i = 0; i < g_ui.event_count; i += 1)
            {
                if(g_ui.event_eaten[i]) continue;

                UI_Event *ev = &g_ui.events[i];
                if(ev->kind != UI_EventKind_Key) continue;

                B8 ctrl = (ev->mods & UI_Mod_Ctrl) != 0;
                B8 shift = (ev->mods & UI_Mod_Shift) != 0;
                if(!ctrl) continue;

                S32 dir = 0;
                if(ev->key == VK_NEXT)
                {
                    dir = 1;
                }
                else if(ev->key == VK_PRIOR)
                {
                    dir = -1;
                }
                if(dir == 0) continue;

                if(shift)
                {
                    S32 next_target = reorder_target + dir;
                    if(next_target < 0) next_target = 0;
                    if(next_target > (S32)tab_count - 1) next_target = (S32)tab_count - 1;
                    reorder_target = next_target;
                    has_reorder = true;
                }
                else
                {
                    S32 count = (S32)tab_count;
                    next_activate = (next_activate + dir) % count;
                    if(next_activate < 0) next_activate += count;
                    has_activate = true;
                }

                g_ui.event_eaten[i] = true;
                g_ui.key_events_eaten += 1;
            }

            if(has_activate)
            {
                result.activate_index = next_activate;
            }
            if(has_reorder && reorder_target != active_index)
            {
                result.move_from = active_index;
                result.move_to = reorder_target;
            }
        }

        //- drag reorder: target is the tab whose center is closest to the mouse
        S32 drag_from = -1;
        S32 drop_target = -1;
        B8 drop_valid = false;
        if(state && state->dragging)
        {
            for(U32 i = 0; i < tab_count; i += 1)
            {
                if(UI_KeyMatch(entries[i].key, state->drag_key))
                {
                    drag_from = (S32)i;
                    break;
                }
            }

            if(drag_from >= 0)
            {
                F32 mouse_x = g_ui.input.mouse.x;
                F32 best_dist = 0.0f;
                for(U32 i = 0; i < tab_count; i += 1)
                {
                    Rng2F32 rect = entries[i].rect;
                    F32 width = Rng2F32_Width(rect);
                    if(width <= 0.0f) continue;

                    F32 center_x = (rect.p0.x + rect.p1.x) * 0.5f;
                    F32 dist = Abs(center_x - mouse_x);
                    if(!drop_valid || dist < best_dist)
                    {
                        drop_valid = true;
                        best_dist = dist;
                        drop_target = (S32)i;
                    }
                }
            }

            state->drop_index = drop_target;
            state->drop_valid = drop_valid;

            B8 drag_released = g_ui.input.left_released ||
                               !g_ui.input.left_down ||
                               g_ui.input.focus_lost;
            if(drag_released && drag_from >= 0 && drop_valid && drop_target != drag_from)
            {
                result.move_from = drag_from;
                result.move_to = drop_target;
            }
        }

        //- insertion marker while dragging over a different slot
        B8 show_marker = state && state->dragging && state->drop_valid &&
                         drop_target >= 0 && drop_target != drag_from;
        if(show_marker)
        {
            Rng2F32 target_rect = entries[drop_target].rect;
            F32 gap = 3.0f;
            F32 line_x = (drag_from < drop_target)
                             ? target_rect.p1.x + gap * 0.5f
                             : target_rect.p0.x - gap * 0.5f;

            UI_Box *parent = UI_TopParent();
            Rng2F32 parent_rect = {};
            if(parent)
            {
                parent_rect = parent->rect;
            }

            F32 marker_width = 2.0f;
            F32 marker_height = Min(24.0f, Rng2F32_Height(parent_rect));
            F32 local_x = line_x - parent_rect.p0.x - marker_width * 0.5f;
            F32 local_y = (Rng2F32_Height(parent_rect) - marker_height) * 0.5f;

            UI_SetNextFlags(UI_BoxFlag_Floating | UI_BoxFlag_SkipViewOff |
                            UI_BoxFlag_DrawBackground);
            UI_SetNextFixedPos(V2(local_x, local_y));
            UI_SetNextPrefSize(Axis2_X, UI_Px(marker_width, 0.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_Px(marker_height, 0.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextBg(Theme_Accent);
            UI_SetNextCornerRadius(1.0f);

            UI_Key marker_key = UI_KeyFromString(build->strip_key, S("###tab_drop_indicator"));
            UI_BoxMakeFromKey(UI_BoxFlag_DrawBackground, marker_key);
        }

        if(state)
        {
            B8 drag_done = g_ui.input.left_released ||
                           !g_ui.input.left_down ||
                           g_ui.input.focus_lost;
            if(drag_done)
            {
                state->press_key = UI_KeyZero();
                state->drag_key = UI_KeyZero();
                state->dragging = false;
                state->drop_valid = false;
            }
        }

        g_ui_tab_strip_build_top -= 1;
    }

    UI_PopParent();
    return result;
}

// Builds the scrollable tab column inside the strip and leaves it as the active
// parent. Pair with UI_TabStripScrollEnd().
function UI_Box *
UI_TabStripScrollBegin(UI_Key key)
{
    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextGap(3.0f);
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);

    UI_Box *tabs = UI_BoxMakeFromKey(UI_BoxFlag_ScrollX | UI_BoxFlag_AllowOverflowX |
                                         UI_BoxFlag_Clip | UI_BoxFlag_LayoutRow |
                                         UI_BoxFlag_ScrollbarGutter,
                                     key);
    UI_PushParent(tabs);
    return tabs;
}

function void
UI_TabStripScrollEnd(UI_Box *tabs)
{
    UI_Scrollbar(tabs, Axis2_X);
    UI_PopParent();
}

// Builds one tab item under the current parent.
function UI_TabItemResult
UI_TabItem(UI_Key key, UI_TabItemOpt opt)
{
    UI_TabItemResult result = {};

    UI_TabStripBuild *build = UI_TabStripBuildTop();
    UI_TabStripState *state = build ? build->state : null;
    B8 is_drag_source = state && state->dragging && UI_KeyMatch(state->drag_key, key);

    UI_SetNextPrefSize(Axis2_X, UI_SizeAuto());
    UI_SetNextPrefSize(Axis2_Y, UI_Px(28.0f, 1.0f));
    UI_SetNextPadding(UI_InsetsMake(8.0f, 0.0f, 5.0f, 0.0f));
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);
    UI_SetNextGap(6.0f);
    UI_SetNextCornerRadius(Theme_Radius_Sm);

    Vec4F32 tab_bg = opt.active ? Theme_Panel2 : Theme_Alpha(Theme_Panel, 0.0f);
    Vec4F32 tab_border = opt.active ? Theme_Line : Theme_Alpha(Theme_Line, 0.0f);
    if(is_drag_source)
    {
        tab_bg = Theme_Alpha(Theme_Accent, 0.16f);
        tab_border = Theme_Accent;
    }
    UI_SetNextBg(tab_bg);
    UI_SetNextBorderColor(tab_border);

    UI_Box *tab = UI_BoxMakeFromKey(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                        UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                        UI_BoxFlag_DrawHotEffects | UI_BoxFlag_Clip,
                                    key);
    tab->string = String8_CloneZ(g_ui.frame_arena, opt.label);
    result.sig = UI_SignalFromBox(tab);

    UI_Signal close_sig = {};
    UI_Box *close_box = null;

    UI_PushParent(tab);
    {
        UI_TextSize(13.0f)
        {
            UI_TextColor(opt.active ? Theme_Text : Theme_Muted)
            {
                UI_Text(String8_Format(g_ui.frame_arena, "%.*s###tab_label",
                                       (int)opt.label.len, (char *)opt.label.data));
            }
        }

        UI_SetNextPrefSize(Axis2_X, UI_Px(7.0f, 0.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(7.0f, 0.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextBg(Theme_Alpha(opt.dot_color, opt.show_dot ? 1.0f : 0.0f));
        UI_BoxMake(UI_BoxFlag_DrawBackground, S("###tab_state_dot"));

        if(opt.closable)
        {
            UI_SetNextPrefSize(Axis2_X, UI_Px(18.0f, 0.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_Px(18.0f, 0.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextCornerRadius(Theme_Radius_Sm);
            UI_SetNextBg(Theme_Alpha(Theme_Panel2, 0.0f));
            UI_SetNextBorderColor(Theme_Alpha(Theme_Line, 0.0f));
            UI_SetNextTextColor(Theme_Muted);
            UI_SetNextHoverText(S("Cerrar pestaña"));
            UI_TextSize(12.0f)
            {
                close_box = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                           UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                           UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                           UI_BoxFlag_TextCenter,
                                       S("x###tab_close"));
                close_sig = UI_SignalFromBox(close_box);
                if(UI_SigClicked(close_sig))
                {
                    result.close_clicked = true;
                }
            }
        }
    }
    UI_PopParent();

    if(build)
    {
        UI_TabStripBuildRecord(build, key, tab->rect, opt.active);
    }

    if(opt.closable)
    {
        B8 middle_on_tab = UI_SigMiddleClicked(result.sig);
        B8 middle_on_close = close_box && UI_SigMiddleClicked(close_sig);
        if(middle_on_tab || middle_on_close)
        {
            result.close_clicked = true;
        }
    }

    if(state)
    {
        B8 over_close = opt.closable && UI_SigMouseOver(close_sig);
        B8 left_press_on_tab = UI_SigPressed(result.sig) &&
                               g_ui.input.left_pressed &&
                               !over_close;
        if(left_press_on_tab)
        {
            state->press_key = key;
            state->press_x = g_ui.input.mouse.x;
        }

        B8 press_key_matches = (B8)UI_KeyMatch(state->press_key, key);
        B8 can_start_drag = press_key_matches && !state->dragging &&
                            g_ui.input.left_down && !over_close;
        if(can_start_drag)
        {
            F32 moved_x = Abs(g_ui.input.mouse.x - state->press_x);
            if(moved_x >= UI_TAB_DRAG_THRESHOLD)
            {
                state->dragging = true;
                state->drag_key = key;
                state->drop_valid = false;
            }
        }

        B8 is_current_drag = state->dragging && UI_KeyMatch(state->drag_key, key);
        if(is_current_drag)
        {
            result.sig.f &= ~(UI_SignalFlag_Clicked | UI_SignalFlag_Released);
        }
    }

    return result;
}
