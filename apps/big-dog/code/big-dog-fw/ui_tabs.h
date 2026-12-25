#pragma once

// Document-style tab strip: framed row with a horizontally scrollable tab
// column and generic tab items (label, active state, dirty/error dot and close
// button). The app supplies item data and handles the returned events; extra
// trailing controls can be built between the scroll end and the strip end.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

typedef struct UI_TabItemOpt
{
    String8 label;
    B8 active;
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
// UI_TabStripEnd().
function UI_Box *
UI_TabStripBegin(UI_Key key, UI_TabStripOpt opt)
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
    return strip;
}

function void
UI_TabStripEnd(void)
{
    UI_PopParent();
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

    UI_SetNextPrefSize(Axis2_X, UI_SizeAuto());
    UI_SetNextPrefSize(Axis2_Y, UI_Px(28.0f, 1.0f));
    UI_SetNextPadding(UI_InsetsMake(8.0f, 0.0f, 5.0f, 0.0f));
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextAlign(Axis2_Y, UI_Align_Center);
    UI_SetNextGap(6.0f);
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(opt.active ? Theme_Panel2 : Theme_Alpha(Theme_Panel, 0.0f));
    UI_SetNextBorderColor(opt.active ? Theme_Line : Theme_Alpha(Theme_Line, 0.0f));

    UI_Box *tab = UI_BoxMakeFromKey(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                        UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                        UI_BoxFlag_DrawHotEffects | UI_BoxFlag_Clip,
                                    key);
    tab->string = String8_CloneZ(g_ui.frame_arena, opt.label);
    result.sig = UI_SignalFromBox(tab);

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
            UI_Box *close_box = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                               UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                               UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                               UI_BoxFlag_TextCenter,
                                           S("x###tab_close"));
            UI_Signal close_sig = UI_SignalFromBox(close_box);
            if(UI_SigClicked(close_sig))
            {
                result.close_clicked = true;
            }
        }
    }
    UI_PopParent();

    return result;
}
