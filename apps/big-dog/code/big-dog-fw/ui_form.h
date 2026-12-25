#pragma once

// Labeled text input field: label with optional required marker, muted state
// for optional labels and error border on invalid. The caller owns the
// UI_TextEdit, validates and syncs the edit buffer into its model.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

typedef struct UI_FieldOpt
{
    String8 label;
    B8 required;
    B8 invalid;
    F32 label_size;
    F32 input_size;
    F32 input_height;
    F32 gap;
} UI_FieldOpt;

function UI_FieldOpt
UI_FieldOptDefault(void)
{
    UI_FieldOpt opt = {};
    opt.label_size = 12.0f;
    opt.input_size = 14.0f;
    opt.input_height = 32.0f;
    opt.gap = 4.0f;
    return opt;
}

// `key` identifies the field wrapper and the inner text input; it must be
// unique among sibling fields so focus and edit state stay stable.
function UI_Signal
UI_LabeledTextInput(UI_Key key, UI_TextEdit *edit, UI_FieldOpt opt)
{
    UI_Signal result = {};

    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextLayoutKind(UI_Layout_Column);
    UI_SetNextGap(opt.gap);
    UI_SetNextPad(0.0f);
    UI_Box *wrap = UI_BoxMakeFromKey(0, UI_KeyFromString(key, S("###field")));
    UI_Parent(wrap)
    {
        UI_TextSize(opt.label_size)
        {
            UI_TextColor(opt.required ? Theme_Text : Theme_Muted)
            {
                UI_Text(String8_Format(g_ui.frame_arena, "%.*s%s",
                                       (int)opt.label.len, (char *)opt.label.data,
                                       opt.required ? " *" : ""));
            }
        }
        UI_SetNextBorderColor(opt.invalid ? Theme_Danger : Theme_Line);
        UI_SetNextCornerRadius(Theme_Radius_Sm);
        UI_TextSize(opt.input_size)
        {
            UI_TextColor(Theme_Text)
            {
                result = UI_TextInput(key, edit, 0, UI_Fill(1.0f, 0.0f),
                                      UI_Px(opt.input_height, 0.0f));
            }
        }
    }
    return result;
}
