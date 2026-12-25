#pragma once

// Dropdown select: a full-width trigger button that opens a popup list of
// options. The caller supplies an opaque U64 value per option and gets the
// chosen value back; popup open/close lifecycle stays in the UI core.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

typedef struct UI_SelectOption
{
    String8 label;
    U64 value;
} UI_SelectOption;

typedef struct UI_SelectOpt
{
    F32 width;
    F32 pad_x;
    F32 pad_y;
    F32 font_size;
} UI_SelectOpt;

typedef struct UI_SelectResult
{
    B8 changed;
    U64 value;
    S32 index;
} UI_SelectResult;

function UI_SelectOpt
UI_SelectOptDefault(void)
{
    UI_SelectOpt opt = {};
    opt.width = 266.0f;
    opt.pad_x = 8.0f;
    opt.pad_y = 5.0f;
    opt.font_size = 13.0f;
    return opt;
}

// `key` must be unique and nonzero for the widget; options may repeat labels
// because each row is keyed by index as well.
function UI_SelectResult
UI_Select(UI_Key key, String8 trigger_label, const UI_SelectOption *options,
          U32 option_count, U64 selected_value, UI_SelectOpt opt)
{
    UI_SelectResult result = {};

    String8 trigger_key = String8_Format(g_ui.frame_arena,
                                         "%.*s###select_trigger_%llx",
                                         (int)trigger_label.len, (char *)trigger_label.data,
                                         (unsigned long long)key.v);
    UI_Signal trigger = Ui_FullSelectButton(trigger_key, false);
    if(!trigger.box || !UI_DropdownToggle(trigger)) return result;

    Vec2F32 anchor = V2(trigger.box->rect.p0.x, trigger.box->rect.p1.y + 2.0f);
    UI_Key popup_key = UI_KeyFromString(trigger.box->key, S("###popup"));
    UI_Box *popup = UI_PopupBegin(popup_key, anchor);
    UI_Parent(popup)
    {
        UI_SetNextPrefSize(Axis2_X, UI_SizeAuto());
        UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
        UI_SetNextPadding(UI_InsetsMake(7.0f, 7.0f, 7.0f, 7.0f));
        UI_SetNextLayoutKind(UI_Layout_Column);
        UI_SetNextGap(3.0f);
        UI_Box *list = UI_BoxMake(0, S("###select_list"));
        UI_Parent(list)
        {
            for(U32 i = 0; i < option_count; i += 1)
            {
                UI_SelectOption option = options[i];
                B8 selected = (option.value == selected_value);

                UI_SetNextPrefSize(Axis2_X, UI_Px(opt.width, 0.0f));
                UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
                UI_SetNextPadding(UI_InsetsMake(opt.pad_x, opt.pad_y, opt.pad_x, opt.pad_y));
                UI_SetNextCornerRadius(Theme_Radius_Sm);
                UI_SetNextBg(selected ? Theme_Alpha(Theme_Accent, 0.16f)
                                      : Theme_Alpha(Theme_Panel, 0.0f));
                UI_SetNextBorderColor(selected ? Theme_Alpha(Theme_Accent, 0.55f)
                                               : Theme_Alpha(Theme_Line, 0.0f));
                UI_SetNextTextColor(selected ? Theme_Text : Theme_Muted);
                UI_TextSize(opt.font_size)
                {
                    UI_Box *row = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                                 UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                                 UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                                 UI_BoxFlag_Clip,
                                             String8_Format(g_ui.frame_arena,
                                                            "%.*s###select_opt_%u",
                                                            (int)option.label.len,
                                                            (char *)option.label.data, i));
                    UI_Signal row_sig = UI_SignalFromBox(row);
                    if(UI_SigClicked(row_sig))
                    {
                        result.changed = true;
                        result.value = option.value;
                        result.index = (S32)i;
                        g_ui.open_popup_key = UI_KeyZero();
                    }
                }
            }
        }
    }
    UI_PopupEnd();

    return result;
}
