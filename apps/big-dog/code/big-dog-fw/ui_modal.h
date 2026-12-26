#pragma once

// Generic modal dialogs: scrim + centered panel shell, confirmation dialog and
// text prompt. Domain modals (crop, plant editor, etc.) use the shell helpers
// in this header and keep their own content/actions in the app.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

typedef enum UI_ModalResult
{
    UI_ModalResult_None,
    UI_ModalResult_Accept,
    UI_ModalResult_Cancel,
} UI_ModalResult;

typedef struct UI_ModalOpt
{
    F32 min_width;
    F32 max_width;
    F32 side_margin;
    F32 pad_x, pad_y;
    F32 gap;
    Vec4F32 dim_color;
} UI_ModalOpt;

function UI_ModalOpt
UI_ModalOptDefault(void)
{
    UI_ModalOpt opt = {};
    opt.min_width = 380.0f;
    opt.max_width = 760.0f;
    opt.side_margin = 90.0f;
    opt.pad_x = 18.0f;
    opt.pad_y = 16.0f;
    opt.gap = 8.0f;
    opt.dim_color = Theme_Alpha(Theme_Bg, 0.74f);
    return opt;
}

// Opens a fullscreen scrim with a centered panel and leaves the panel as the
// active parent. Always pair with UI_ModalEnd().
function UI_Box *
UI_ModalBegin(UI_Key key, UI_ModalOpt opt)
{
    F32 viewport_w = Rng2F32_Width(g_ui.viewport);
    F32 panel_w = Clamp(opt.min_width, viewport_w - opt.side_margin, opt.max_width);

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextLayoutKind(UI_Layout_Overlay);
    UI_SetNextAlign(Axis2_X, UI_Align_Center);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);
    UI_SetNextBg(opt.dim_color);
    UI_Key dim_key = UI_KeyFromString(key, S("###modal_dim"));
    UI_Box *dim = UI_BoxMakeFromKey(UI_BoxFlag_DrawBackground | UI_BoxFlag_Clickable, dim_key);
    UI_PushParent(dim);
    {
        UI_SetNextSelfAlign(Axis2_X, UI_Align_Center);
        UI_SetNextSelfAlign(Axis2_Y, UI_Align_Center);
        UI_SetNextPrefSize(Axis2_X, UI_Px(panel_w, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
        UI_SetNextPadding(UI_InsetsMake(opt.pad_x, opt.pad_y, opt.pad_x, opt.pad_y));
        UI_SetNextLayoutKind(UI_Layout_Column);
        UI_SetNextGap(opt.gap);
        UI_SetNextCornerRadius(Theme_Radius_Lg);
        UI_SetNextShadow(6.0f, 20.0f, 0.36f);
        UI_SetNextBg(Theme_Panel2);
        UI_SetNextBorderColor(Theme_Line);
        UI_Box *panel = UI_BoxMakeFromKey(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                              UI_BoxFlag_Clip,
                                          key);
        UI_PushParent(panel);
        return panel;
    }
}

function void
UI_ModalEnd(void)
{
    UI_PopParent(); // panel
    UI_PopParent(); // dim
}

function UI_ModalResult
UI_ConfirmDialog(UI_Key key, String8 title, String8 message, String8 confirm_label,
                 String8 cancel_label)
{
    UI_ModalOpt opt = UI_ModalOptDefault();
    opt.min_width = 400.0f;
    opt.max_width = 680.0f;
    opt.side_margin = 80.0f;
    opt.dim_color = Theme_Alpha(Theme_Bg, 0.72f);
    UI_ModalBegin(key, opt);
    UI_ModalResult result = UI_ModalResult_None;

    Ui_HeaderText(title, Theme_Text, 19.0f);
    Ui_HintText(message);

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextGap(8.0f);
    UI_SetNextPad(0.0f);
    UI_Box *buttons = UI_BoxMake(0, S("###modal_confirm_buttons"));
    UI_Parent(buttons)
    {
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(1.0f, 0.0f));
        UI_SetNextPad(0.0f);
        UI_BoxMake(0, S("###modal_confirm_fill"));

        String8 cancel = String8_Format(g_ui.frame_arena, "%.*s##modal_cancel",
                                        (int)cancel_label.len, (char *)cancel_label.data);
        if(UI_SigClicked(Theme_ButtonNeutral(cancel, false)))
        {
            result = UI_ModalResult_Cancel;
        }
        String8 confirm = String8_Format(g_ui.frame_arena, "%.*s##modal_accept",
                                         (int)confirm_label.len, (char *)confirm_label.data);
        if(UI_SigClicked(Theme_ButtonDanger(confirm, false)))
        {
            result = UI_ModalResult_Accept;
        }
    }

    UI_ModalEnd();
    return result;
}

// Text prompt: title + label + input + cancel/confirm, focused on first frame.
// The caller owns the UI_TextEdit (arena-backed) and builds/commits the result.
function UI_ModalResult
UI_TextPromptDialog(UI_Key key, String8 title, String8 label, UI_TextEdit *edit,
                    B8 *focus_pending, String8 confirm_label)
{
    UI_ModalOpt opt = UI_ModalOptDefault();
    opt.min_width = 380.0f;
    opt.max_width = 540.0f;
    opt.side_margin = 180.0f;
    UI_ModalBegin(key, opt);
    UI_ModalResult result = UI_ModalResult_None;

    Ui_HeaderText(title, Theme_Text, 18.0f);
    Ui_SectionLabel(label);
    UI_SetNextBorderColor(Theme_Line);
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_TextSize(14.0f)
    {
        UI_TextColor(Theme_Text)
        {
            UI_Signal sig = UI_TextInput(UI_KeyFromString(key, S("###prompt_input")), edit, 0,
                                         UI_Fill(1.0f, 0.0f), UI_Px(34.0f, 0.0f));
            if(focus_pending && *focus_pending && sig.box)
            {
                UI_FocusSet(sig.box->key, false);
                *focus_pending = false;
            }
        }
    }

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextGap(8.0f);
    UI_SetNextPad(0.0f);
    UI_Box *buttons = UI_BoxMake(0, S("###modal_prompt_buttons"));
    UI_Parent(buttons)
    {
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(1.0f, 0.0f));
        UI_SetNextPad(0.0f);
        UI_BoxMake(0, S("###modal_prompt_fill"));

        if(UI_SigClicked(Theme_ButtonNeutral(S("Cancelar##modal_prompt_cancel"), false)))
        {
            result = UI_ModalResult_Cancel;
        }
        String8 confirm = String8_Format(g_ui.frame_arena, "%.*s##modal_prompt_accept",
                                         (int)confirm_label.len, (char *)confirm_label.data);
        if(UI_SigClicked(Theme_ButtonPrimary(confirm, false)))
        {
            result = UI_ModalResult_Accept;
        }
    }

    UI_ModalEnd();
    return result;
}
