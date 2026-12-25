#pragma once

// Dark theme tokens and small reusable styled controls (PLAN.md §8.4).

#include "base.h"
#include "ui_legacy.h"

global_var const Vec4F32 Theme_Bg     = {0.027451f, 0.047059f, 0.086275f, 1.0f}; // #070c16
global_var const Vec4F32 Theme_Panel  = {0.043137f, 0.070588f, 0.125490f, 1.0f}; // #0b1220
global_var const Vec4F32 Theme_Panel2 = {0.058824f, 0.098039f, 0.168627f, 1.0f}; // #0f192b
global_var const Vec4F32 Theme_Line   = {0.133333f, 0.200000f, 0.329412f, 1.0f}; // #223354
global_var const Vec4F32 Theme_Text   = {0.909804f, 0.933333f, 0.976471f, 1.0f}; // #e8eef9
global_var const Vec4F32 Theme_Muted  = {0.560784f, 0.635294f, 0.768627f, 1.0f}; // #8fa2c4
global_var const Vec4F32 Theme_Accent = {0.219608f, 0.741176f, 0.972549f, 1.0f}; // #38bdf8
global_var const Vec4F32 Theme_Ok     = {0.203922f, 0.827451f, 0.600000f, 1.0f}; // #34d399
global_var const Vec4F32 Theme_Amber  = {0.984314f, 0.749020f, 0.141176f, 1.0f}; // #fbbf24
global_var const Vec4F32 Theme_Danger = {0.984314f, 0.443137f, 0.521569f, 1.0f}; // #fb7185
global_var const Vec4F32 Theme_Page   = {1.0f, 1.0f, 1.0f, 1.0f};               // #ffffff

// Rounded corner tokens (kept subtle on purpose).
global_var const F32 Theme_Radius_Sm = 4.0f;
global_var const F32 Theme_Radius_Md = 6.0f;
global_var const F32 Theme_Radius_Lg = 8.0f;

function Vec4F32
Theme_Alpha(Vec4F32 color, F32 alpha)
{
    color.a = alpha;
    return color;
}

function UI_Signal
Theme_Button(String8 label, Vec4F32 bg, Vec4F32 border, Vec4F32 text_color, B8 disabled)
{
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(bg);
    UI_SetNextBorderColor(border);
    UI_SetNextTextColor(text_color);
    if(disabled) UI_SetNextFlags(UI_BoxFlag_Disabled);
    return UI_Button(label);
}

function UI_Signal
Theme_ButtonPrimary(String8 label, B8 disabled)
{
    return Theme_Button(label, Theme_Alpha(Theme_Accent, 0.16f), Theme_Alpha(Theme_Accent, 0.70f),
                        Theme_Accent, disabled);
}

function UI_Signal
Theme_ButtonNeutral(String8 label, B8 disabled)
{
    return Theme_Button(label, Theme_Panel2, Theme_Line, Theme_Text, disabled);
}

function UI_Signal
Theme_ButtonDanger(String8 label, B8 disabled)
{
    return Theme_Button(label, Theme_Alpha(Theme_Danger, 0.14f), Theme_Alpha(Theme_Danger, 0.70f),
                        Theme_Danger, disabled);
}

function UI_Signal
Theme_ButtonGhost(String8 label, B8 disabled)
{
    return Theme_Button(label, Theme_Panel, Theme_Alpha(Theme_Line, 0.60f), Theme_Muted, disabled);
}

// Toggle button: accent styling while active, ghost otherwise.
function UI_Signal
Theme_ButtonToggle(String8 label, B8 active, B8 disabled)
{
    if(active)
    {
        return Theme_Button(label, Theme_Alpha(Theme_Accent, 0.18f),
                            Theme_Alpha(Theme_Accent, 0.70f), Theme_Accent, disabled);
    }
    return Theme_ButtonGhost(label, disabled);
}

function UI_Key
UI_KeyFromCString(const char *name)
{
    return UI_KeyFromString(UI_KeyZero(), String8_FromCString(name));
}

// Framed image box (white page behind transparent images, border, contain fit).
function UI_Signal
UI_ImagePanel(R_Texture *tex, Rng2F32 uv, UI_Size width, UI_Size height)
{
    UI_SetNextPrefSize(Axis2_X, width);
    UI_SetNextPrefSize(Axis2_Y, height);
    UI_SetNextCornerRadius(Theme_Radius_Md);
    UI_SetNextFlags(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder | UI_BoxFlag_DrawImage);
    UI_SetNextBg(Theme_Page);
    UI_SetNextBorderColor(Theme_Line);
    if(!tex) return UI_Signal{};
    return UI_ImageBox(tex, uv, UI_ImageFit_Contain);
}

// Framed image thumbnail with contain fit and a muted placeholder fallback.
// The caller computes the UV rect (e.g. crop/bbox) and passes a keyed label for
// the placeholder (use a '###...' suffix if several can share one parent).
function void
Ui_ImageThumb(R_Texture *tex, Rng2F32 uv, UI_Size width, UI_Size height, String8 placeholder)
{
    UI_SetNextPrefSize(Axis2_X, width);
    UI_SetNextPrefSize(Axis2_Y, height);
    UI_SetNextCornerRadius(Theme_Radius_Md);
    if(tex && uv.p1.x > uv.p0.x && uv.p1.y > uv.p0.y)
    {
        UI_SetNextFlags(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder | UI_BoxFlag_DrawImage);
        UI_SetNextBg(Theme_Page);
        UI_SetNextBorderColor(Theme_Line);
        UI_ImageBox(tex, uv, UI_ImageFit_Contain);
    }
    else
    {
        UI_SetNextBg(Theme_Panel);
        UI_SetNextBorderColor(Theme_Line);
        UI_SetNextTextColor(Theme_Muted);
        UI_TextSize(13.0f)
        {
            UI_BoxMake(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                           UI_BoxFlag_DrawText | UI_BoxFlag_TextCenter | UI_BoxFlag_Clip,
                       placeholder);
        }
    }
}

function UI_Signal
Ui_SmallButton(String8 label, Vec4F32 bg, Vec4F32 border, Vec4F32 text_color, B8 disabled)
{
    UI_SetNextPrefSize(Axis2_X, UI_TextContent(0.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Px(23.0f, 0.0f));
    UI_SetNextPadding(UI_InsetsMake(7.0f, 2.0f, 7.0f, 2.0f));
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(bg);
    UI_SetNextBorderColor(border);
    UI_SetNextTextColor(text_color);
    UI_Signal result = {};
    UI_TextSize(12.0f)
    {
        if(disabled) UI_SetNextFlags(UI_BoxFlag_Disabled);
        UI_Box *box = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                 UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                 UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                 UI_BoxFlag_DrawActiveEffects | UI_BoxFlag_TextCenter |
                                 UI_BoxFlag_Clip,
                                 label);
        result = UI_SignalFromBox(box);
    }
    return result;
}

function UI_Signal
Ui_SmallButtonNeutral(String8 label, B8 disabled)
{
    return Ui_SmallButton(label, Theme_Panel2, Theme_Line, Theme_Text, disabled);
}

function UI_Signal
Ui_SmallButtonGhost(String8 label, B8 disabled)
{
    return Ui_SmallButton(label, Theme_Panel, Theme_Alpha(Theme_Line, 0.60f), Theme_Muted, disabled);
}

function UI_Signal
Ui_SmallButtonPrimary(String8 label, B8 disabled)
{
    return Ui_SmallButton(label, Theme_Alpha(Theme_Accent, 0.16f),
                          Theme_Alpha(Theme_Accent, 0.70f), Theme_Accent, disabled);
}

function UI_Signal
Ui_SmallButtonDanger(String8 label, B8 disabled)
{
    return Ui_SmallButton(label, Theme_Alpha(Theme_Danger, 0.12f),
                          Theme_Alpha(Theme_Danger, 0.55f), Theme_Danger, disabled);
}

function UI_Signal
Ui_SmallButtonToggle(String8 label, B8 active, B8 disabled)
{
    if(active)
    {
        return Ui_SmallButton(label, Theme_Alpha(Theme_Accent, 0.18f),
                              Theme_Alpha(Theme_Accent, 0.70f), Theme_Accent, disabled);
    }
    return Ui_SmallButtonGhost(label, disabled);
}

function UI_Signal
Ui_FullSelectButton(String8 label, B8 disabled)
{
    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Px(32.0f, 0.0f));
    UI_SetNextPadding(UI_InsetsMake(10.0f, 4.0f, 8.0f, 4.0f));
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(Theme_Panel2);
    UI_SetNextBorderColor(Theme_Line);
    UI_SetNextTextColor(Theme_Text);
    UI_Signal result = {};
    UI_TextSize(13.0f)
    {
        if(disabled) UI_SetNextFlags(UI_BoxFlag_Disabled);
        UI_Box *box = UI_BoxMake(UI_BoxFlag_Clickable | UI_BoxFlag_Focusable |
                                 UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                                 UI_BoxFlag_DrawText | UI_BoxFlag_DrawHotEffects |
                                 UI_BoxFlag_DrawActiveEffects | UI_BoxFlag_Clip,
                                 label);
        result = UI_SignalFromBox(box);
    }
    return result;
}

function void
Ui_HeaderText(String8 title, Vec4F32 color, F32 size)
{
    UI_TextSize(size)
    {
        UI_TextColor(color)
        {
            UI_SetNextPrefSize(Axis2_X, UI_TextContent(0.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
            UI_Text(String8_Format(g_ui.frame_arena, "%.*s", (int)title.len, (char *)title.data));
        }
    }
}

function void
Ui_SectionLabel(String8 text)
{
    UI_TextSize(12.0f)
    {
        UI_TextColor(Theme_Muted)
        {
            UI_SetNextPrefSize(Axis2_X, UI_TextContent(0.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
            UI_Text(String8_Format(g_ui.frame_arena, "%.*s", (int)text.len, (char *)text.data));
        }
    }
}

function F32
Ui_TextWidthAt(String8 text, F32 font_size)
{
    Font *font = UI_FontAtSize(g_ui.font_atlas, (U32)font_size);
    if(!font || text.len == 0) return 0.0f;
    return TT_FontMeasureText(font, text).x;
}

function F32
Ui_CurrentParentContentWidth(F32 fallback)
{
    if(g_ui.parent_stack_top >= 0)
    {
        UI_Box *parent = g_ui.parent_stack[g_ui.parent_stack_top];
        if(parent)
        {
            F32 w = Rng2F32_Width(parent->rect) - parent->padding.l - parent->padding.r -
                    parent->border_width.l - parent->border_width.r;
            if(w > 60.0f) return w;
        }
    }
    return fallback;
}

function void
Ui_WrappedText(String8 text, F32 max_width, F32 font_size, Vec4F32 color, String8 key_prefix)
{
    if(text.len == 0) return;
    if(max_width < 60.0f) max_width = 240.0f;

    UI_SetNextPrefSize(Axis2_X, UI_Px(max_width, 0.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextLayoutKind(UI_Layout_Column);
    UI_SetNextGap(1.0f);
    UI_SetNextPad(0.0f);
    UI_Box *wrapper = UI_BoxMake(0, String8_Format(g_ui.frame_arena, "###wrapblock_%.*s",
                                                   (int)key_prefix.len, (char *)key_prefix.data));
    UI_Parent(wrapper)
    {
    USize start = 0;
    U32 line_no = 0;
    while(start <= text.len)
    {
        USize end = start;
        while(end < text.len && text.data[end] != '\n') end += 1;
        String8 para = {text.data + start, end - start};
        String8Buffer line = String8Buffer_Alloc(g_ui.frame_arena, 256);
        USize at = 0;
        while(at < para.len)
        {
            if(para.data[at] == '\r') { at += 1; continue; }
            Codepoint cp = 0;
            USize size = 0;
            if(!String8_DecodeAtEx(para, at, &cp, &size) || size == 0)
            {
                cp = '?';
                size = 1;
            }
            USize cp_start = at;
            at += size;
            String8Buffer_PushBytes(g_ui.frame_arena, &line, para.data + cp_start, size);
            F32 w = Ui_TextWidthAt(String8Buffer_View(&line), font_size);
            if(w > max_width && line.len > size)
            {
                String8Buffer_Remove(&line, (U32)(line.len - size), (U32)size);
                String8 current = String8Buffer_View(&line);
                USize split = current.len;
                for(USize k = current.len; k > 0; k -= 1)
                {
                    if(current.data[k - 1] == ' ')
                    {
                        split = k - 1;
                        break;
                    }
                }
                String8 emit = current;
                if(split > 0 && split < current.len)
                {
                    emit.len = split;
                }
                String8 emit_copy = String8_Alloc(g_ui.frame_arena, (const char *)emit.data, emit.len);
                if(split > 0 && split < current.len)
                {
                    String8Buffer_Remove(&line, 0, (U32)(split + 1));
                }
                else
                {
                    String8Buffer_Clear(&line);
                }
                UI_TextSize(font_size)
                {
                    UI_TextColor(color)
                    {
                        UI_SetNextPad(0.0f);
                        UI_SetNextPrefSize(Axis2_X, UI_Px(max_width, 0.0f));
                        UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
                        UI_BoxMake(UI_BoxFlag_DrawText | UI_BoxFlag_Clip,
                                   String8_Format(g_ui.frame_arena, "%.*s###wrap_%.*s_%u",
                                                  (int)emit_copy.len, (char *)emit_copy.data,
                                                  (int)key_prefix.len, (char *)key_prefix.data,
                                                  line_no++));
                    }
                }
                if(cp == ' ') continue;
                String8Buffer_PushBytes(g_ui.frame_arena, &line, para.data + cp_start, size);
            }
        }
        String8 current = String8Buffer_View(&line);
        if(current.len > 0 || para.len == 0)
        {
            UI_TextSize(font_size)
            {
                UI_TextColor(color)
                {
                    UI_SetNextPad(0.0f);
                    UI_SetNextPrefSize(Axis2_X, UI_Px(max_width, 0.0f));
                    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
                    UI_BoxMake(UI_BoxFlag_DrawText | UI_BoxFlag_Clip,
                               String8_Format(g_ui.frame_arena, "%.*s###wrap_%.*s_%u",
                                              (int)current.len, (char *)current.data,
                                              (int)key_prefix.len, (char *)key_prefix.data,
                                              line_no++));
                }
            }
        }
        if(end >= text.len) break;
        start = end + 1;
    }
    }
}

function void
Ui_HintText(String8 text)
{
    F32 max_w = Ui_CurrentParentContentWidth(240.0f) - 2.0f;
    F32 text_w = Ui_TextWidthAt(text, 12.0f);
    if(text_w > max_w)
    {
        String8 prefix = String8_Format(g_ui.frame_arena, "hint_%llx",
                                        (unsigned long long)String8_Hash(text));
        Ui_WrappedText(text, max_w, 12.0f, Theme_Muted, prefix);
        return;
    }
    UI_TextSize(12.0f)
    {
        UI_TextColor(Theme_Muted)
        {
            UI_SetNextPrefSize(Axis2_X, UI_TextContent(0.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
            UI_Text(String8_Format(g_ui.frame_arena, "%.*s", (int)text.len, (char *)text.data));
        }
    }
}

function void
Ui_AlertBox(String8 text, Vec4F32 color)
{
    F32 max_w = Ui_CurrentParentContentWidth(280.0f) - 20.0f;
    UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextPadding(UI_InsetsMake(8.0f, 6.0f, 8.0f, 6.0f));
    UI_SetNextLayoutKind(UI_Layout_Column);
    UI_SetNextPad(0.0f);
    UI_SetNextGap(3.0f);
    UI_SetNextCornerRadius(Theme_Radius_Sm);
    UI_SetNextBg(Theme_Alpha(color, 0.10f));
    UI_SetNextBorderColor(Theme_Alpha(color, 0.55f));
    String8 prefix = String8_Format(g_ui.frame_arena, "alert_%llx",
                                    (unsigned long long)String8_Hash(text));
    UI_Box *box = UI_BoxMake(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder | UI_BoxFlag_Clip,
                             String8_Format(g_ui.frame_arena, "###%.*s", (int)prefix.len,
                                            (char *)prefix.data));
    UI_Parent(box)
    {
        Ui_WrappedText(text, max_w > 80.0f ? max_w : 220.0f, 12.0f, color, prefix);
    }
}
