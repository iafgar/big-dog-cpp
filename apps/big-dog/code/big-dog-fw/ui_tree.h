#pragma once

// Generic tree view primitives: selectable rows with hover wash, indented
// children column with a vertical guide line, muted add row and inline rename
// row. The caller owns the tree data, expansion, selection and context menus.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

// Hover/pressed overlay for tree rows. Rows without selection have a fully
// transparent background, so the core hot tint has no alpha to modulate; this
// draws a themed accent wash driven by the animated hot/active values.
function void
UI_TreeRowDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)user;
    F32 hot = Clamp(0.0f, box->hot_t, 1.0f);
    F32 active = Clamp(0.0f, box->active_t, 1.0f);
    if(hot <= 0.001f && active <= 0.001f) return;

    Vec4F32 wash = Theme_Alpha(Theme_Accent, 0.09f * hot + 0.11f * active);
    wash = UI_ColorOpacity(wash, box->opacity);
    R_SetClip(dl, clip);
    R_PushRoundRect(dl, rect, box->corner_radius, wash);
    R_SetClip(dl, clip);
}

function UI_Signal
UI_TreeRow(String8 label, B8 selected, F32 pad_left, F32 font_size,
           F32 selected_bg_alpha, F32 selected_border_alpha)
{
    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextPadding(UI_InsetsMake(pad_left, 6.0f, 8.0f, 6.0f));
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(selected ? Theme_Alpha(Theme_Accent, selected_bg_alpha)
                          : Theme_Alpha(Theme_Panel, 0.0f));
    UI_SetNextBorderColor(selected ? Theme_Alpha(Theme_Accent, selected_border_alpha)
                                   : Theme_Alpha(Theme_Line, 0.0f));
    UI_SetNextTextColor(selected ? Theme_Text : Theme_Muted);
    UI_SetNextCustomDraw(UI_TreeRowDraw, null);
    UI_Signal sig = {};
    UI_TextSize(font_size)
    {
        UI_Box *row = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                 UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                 UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                 UI_BoxFlag_Clip, label);
        sig = UI_SignalFromBox(row);
    }
    return sig;
}

function UI_Signal
UI_TreeAddRow(String8 label, F32 pad_left)
{
    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextPadding(UI_InsetsMake(pad_left, 5.0f, 8.0f, 5.0f));
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(Theme_Alpha(Theme_Panel2, 0.45f));
    UI_SetNextBorderColor(Theme_Alpha(Theme_Line, 0.45f));
    UI_SetNextTextColor(Theme_Alpha(Theme_Muted, 0.75f));
    UI_Signal sig = {};
    UI_TextSize(12.0f)
    {
        UI_Box *box = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                 UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                 UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                 UI_BoxFlag_DrawActiveEffects | UI_BoxFlag_Clip, label);
        sig = UI_SignalFromBox(box);
    }
    return sig;
}

typedef struct UI_TreeRename
{
    B8 active;
    UI_TextEdit edit;
    B8 focus_pending;
    B8 click_inside;
    B8 built_this_frame;
} UI_TreeRename;

// Inline rename editor that replaces the node label in place, keeping the
// node's indentation and selection background. Only one node edits at a time.
// Caller builds it when state->active; identity (which node) stays in the app.
function void
UI_TreeRenameRow(UI_TreeRename *state, UI_Key input_key, F32 pad_left, F32 font_size,
                 F32 bg_alpha, F32 border_alpha)
{
    if(!state || !state->active) return;
    state->built_this_frame = true;

    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextPadding(UI_InsetsMake(pad_left, 1.0f, 8.0f, 1.0f));
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);
    UI_SetNextGap(0.0f);
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(Theme_Alpha(Theme_Accent, bg_alpha));
    UI_SetNextBorderColor(Theme_Alpha(Theme_Accent, border_alpha));
    UI_Key row_key = UI_KeyFromString(input_key, S("###tree_inline_row"));
    UI_Box *row = UI_BoxMakeFromKey(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                    UI_BoxFlag_Clip, row_key);
    UI_Parent(row)
    {
        UI_TextColor(Theme_Text)
        {
            UI_SetNextBorderColor(Theme_Alpha(Theme_Accent, 0.75f));
            UI_SetNextCornerRadius(Theme_Radius_Sm);
            UI_TextSize(font_size)
            {
                UI_Signal sig = UI_TextInput(input_key, &state->edit, 0,
                                             UI_Fill(1.0f, 0.0f), UI_Px(28.0f, 0.0f));
                if(state->focus_pending && sig.box)
                {
                    UI_FocusSet(sig.box->key, false);
                    state->focus_pending = false;
                }
                if(sig.box && (UI_SigPressed(sig) ||
                               (UI_SigMouseOver(sig) &&
                                (g_ui.input.left_pressed || g_ui.input.right_pressed))))
                {
                    state->click_inside = true;
                }
            }
        }
    }
}

// Builds a child group with a vertical guide line and returns the inner column
// (already parented under the container, NOT pushed as current parent) so the
// caller can UI_PushParent it and lay out the child rows inside.
function UI_Box *
UI_TreeChildrenBegin(String8 container_label, String8 line_label, String8 column_label, F32 pad_left)
{
    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextPadding(UI_InsetsMake(pad_left, 0.0f, 0.0f, 0.0f));
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextGap(6.0f);
    UI_Box *container = UI_BoxMake(0, container_label);
    UI_PushParent(container);
    {
        UI_SetNextPrefSize(Axis2_X, UI_Px(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Fill(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextBg(Theme_Alpha(Theme_Line, 0.85f));
        UI_BoxMake(UI_BoxFlag_DrawBackground, line_label);

        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
        UI_SetNextLayoutKind(UI_Layout_Column);
        UI_SetNextGap(3.0f);
        UI_SetNextPad(0.0f);
        UI_Box *column = UI_BoxMake(0, column_label);
        UI_PopParent();
        return column;
    }
}
