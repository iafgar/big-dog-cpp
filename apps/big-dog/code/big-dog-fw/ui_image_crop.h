#pragma once

// Generic image crop modal: shows an image (optional GPU preview) and lets the
// user drag a rectangular selection in image pixels. The caller owns the file
// bytes, validation and commit; on accept out_crop receives the rounded/clamped
// pixel rectangle.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"
#include "ui_modal.h"

typedef struct UI_ImageCropState
{
    U32 image_w, image_h;
    F32 sel_x, sel_y, sel_w, sel_h;
    B8 dragging;
    F32 drag_x, drag_y;
    R_Texture preview_tex;
    B8 preview_ok;
} UI_ImageCropState;

function void
UI_ImageCropState_Init(UI_ImageCropState *state, U32 image_w, U32 image_h)
{
    if(!state) return;
    *state = {};
    state->image_w = image_w;
    state->image_h = image_h;
    state->sel_x = 0.0f;
    state->sel_y = 0.0f;
    state->sel_w = (F32)image_w;
    state->sel_h = (F32)image_h;
}

function void
UI_ImageCropDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    UI_ImageCropState *crop = (UI_ImageCropState *)user;
    if(!crop) return;

    R_SetClip(dl, clip);
    R_PushRect(dl, rect, V4(0.02f, 0.03f, 0.055f, 1.0f));
    if(crop->image_w == 0 || crop->image_h == 0) return;

    F32 scale = Min(Rng2F32_Width(rect) / (F32)crop->image_w,
                    Rng2F32_Height(rect) / (F32)crop->image_h);
    if(scale <= 0.0f) return;
    F32 dw = (F32)crop->image_w * scale;
    F32 dh = (F32)crop->image_h * scale;
    F32 dx = rect.p0.x + (Rng2F32_Width(rect) - dw) * 0.5f;
    F32 dy = rect.p0.y + (Rng2F32_Height(rect) - dh) * 0.5f;
    Rng2F32 page = Rng2F32_FromXYWH(dx, dy, dw, dh);
    R_PushRect(dl, page, Theme_Page);
    if(crop->preview_ok && crop->preview_tex.srv)
    {
        Rng2F32 uv = Rng2F32_FromXYWH(0.0f, 0.0f, 1.0f, 1.0f);
        R_PushImage(dl, &crop->preview_tex, page, uv, V4(1.0f, 1.0f, 1.0f, 1.0f));
    }
    else
    {
        R_PushRect(dl, Rng2F32_FromXYWH(dx + dw * 0.5f - 80.0f, dy + dh * 0.5f - 10.0f, 160.0f, 20.0f),
                   Theme_Alpha(Theme_Panel2, 0.90f));
    }

    F32 x0 = dx + Clamp(0.0f, crop->sel_x, (F32)crop->image_w) * scale;
    F32 y0 = dy + Clamp(0.0f, crop->sel_y, (F32)crop->image_h) * scale;
    F32 x1 = dx + Clamp(0.0f, crop->sel_x + crop->sel_w, (F32)crop->image_w) * scale;
    F32 y1 = dy + Clamp(0.0f, crop->sel_y + crop->sel_h, (F32)crop->image_h) * scale;
    if(x1 < x0) { F32 t = x0; x0 = x1; x1 = t; }
    if(y1 < y0) { F32 t = y0; y0 = y1; y1 = t; }

    Vec4F32 dim = V4(0.02f, 0.03f, 0.06f, 0.62f);
    if(x0 > dx) R_PushRect(dl, Rng2F32_FromXYWH(dx, dy, x0 - dx, dh), dim);
    if(x1 < dx + dw) R_PushRect(dl, Rng2F32_FromXYWH(x1, dy, dx + dw - x1, dh), dim);
    if(y0 > dy) R_PushRect(dl, Rng2F32_FromXYWH(dx, dy, dw, y0 - dy), dim);
    if(y1 < dy + dh) R_PushRect(dl, Rng2F32_FromXYWH(dx, y1, dw, dy + dh - y1), dim);

    Rng2F32 sel = Rng2F32_FromXYWH(x0, y0, Max(1.0f, x1 - x0), Max(1.0f, y1 - y0));
    Vec4F32 border = Theme_Accent;
    R_PushRect(dl, Rng2F32_FromXYWH(sel.p0.x, sel.p0.y, sel.p1.x - sel.p0.x, 2.0f), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sel.p0.x, sel.p1.y - 2.0f, sel.p1.x - sel.p0.x, 2.0f), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sel.p0.x, sel.p0.y, 2.0f, sel.p1.y - sel.p0.y), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sel.p1.x - 2.0f, sel.p0.y, 2.0f, sel.p1.y - sel.p0.y), border);
    R_SetClip(dl, clip);
}

function UI_ModalResult
UI_ImageCropModal(UI_Key key, UI_ImageCropState *crop, String8 title, String8 hint,
                  String8 confirm_label, RectPx *out_crop)
{
    if(out_crop) *out_crop = {};
    UI_ModalOpt opt = UI_ModalOptDefault();
    opt.min_width = 560.0f;
    opt.max_width = 920.0f;
    opt.side_margin = 90.0f;
    UI_ModalBegin(key, opt);
    UI_ModalResult result = UI_ModalResult_None;

    Ui_HeaderText(title, Theme_Text, 19.0f);
    Ui_HintText(hint);

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Px(420.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_Box *stage = UI_BoxMake(UI_BoxFlag_Clickable |
                               UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                               UI_BoxFlag_Clip,
                               S("###image_crop_stage"));
    stage->custom_draw = UI_ImageCropDraw;
    stage->custom_draw_user = crop;
    UI_Signal sig = UI_SignalFromBox(stage);
    Rng2F32 stage_rect = stage->rect;
    F32 sw = Rng2F32_Width(stage_rect);
    F32 sh = Rng2F32_Height(stage_rect);
    if(crop && sw > 0.0f && sh > 0.0f && crop->image_w && crop->image_h)
    {
        F32 scale = Min(sw / (F32)crop->image_w, sh / (F32)crop->image_h);
        F32 dx = stage_rect.p0.x + (sw - (F32)crop->image_w * scale) * 0.5f;
        F32 dy = stage_rect.p0.y + (sh - (F32)crop->image_h * scale) * 0.5f;
        F32 mx = Clamp(0.0f, (g_ui.input.mouse.x - dx) / scale, (F32)crop->image_w);
        F32 my = Clamp(0.0f, (g_ui.input.mouse.y - dy) / scale, (F32)crop->image_h);
        if(UI_SigPressed(sig) && g_ui.input.left_pressed && stage->hovered)
        {
            crop->dragging = true;
            crop->drag_x = mx;
            crop->drag_y = my;
            crop->sel_x = mx;
            crop->sel_y = my;
            crop->sel_w = 1.0f;
            crop->sel_h = 1.0f;
        }
        if(crop->dragging && g_ui.input.left_down)
        {
            crop->sel_x = Min(crop->drag_x, mx);
            crop->sel_y = Min(crop->drag_y, my);
            crop->sel_w = Max(1.0f, Abs(mx - crop->drag_x));
            crop->sel_h = Max(1.0f, Abs(my - crop->drag_y));
        }
        if(!g_ui.input.left_down || g_ui.input.left_released)
        {
            crop->dragging = false;
        }
    }

    if(crop)
    {
        RectPx rounded = RectPx_RoundAndClamp(crop->sel_x, crop->sel_y, crop->sel_w,
                                              crop->sel_h, (S32)crop->image_w,
                                              (S32)crop->image_h);
        UI_TextSize(12.0f)
        {
            UI_TextColor(Theme_Muted)
            {
                UI_Text(String8_Format(g_ui.frame_arena,
                                       "Selección: %d, %d  ·  %d x %d px   |   Imagen original: %u x %u px###image_crop_info",
                                       rounded.x, rounded.y, rounded.w, rounded.h,
                                       crop->image_w, crop->image_h));
            }
        }
    }

    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_SizeAuto());
    UI_SetNextLayoutKind(UI_Layout_Row);
    UI_SetNextGap(8.0f);
    UI_SetNextPad(0.0f);
    UI_Box *buttons = UI_BoxMake(0, S("###image_crop_buttons"));
    UI_Parent(buttons)
    {
        if(UI_SigClicked(Ui_SmallButtonGhost(S("Imagen completa##image_crop_full"), false)))
        {
            if(crop)
            {
                crop->sel_x = 0.0f;
                crop->sel_y = 0.0f;
                crop->sel_w = (F32)crop->image_w;
                crop->sel_h = (F32)crop->image_h;
            }
        }
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(1.0f, 0.0f));
        UI_SetNextPad(0.0f);
        UI_BoxMake(0, S("###image_crop_buttons_fill"));
        if(UI_SigClicked(Theme_ButtonNeutral(S("Cancelar##image_crop_cancel"), false)))
        {
            result = UI_ModalResult_Cancel;
        }
        String8 confirm = String8_Format(g_ui.frame_arena, "%.*s##image_crop_accept",
                                         (int)confirm_label.len, (char *)confirm_label.data);
        if(UI_SigClicked(Theme_ButtonPrimary(confirm, false)))
        {
            result = UI_ModalResult_Accept;
            if(crop && out_crop)
            {
                *out_crop = RectPx_RoundAndClamp(crop->sel_x, crop->sel_y, crop->sel_w,
                                                 crop->sel_h, (S32)crop->image_w,
                                                 (S32)crop->image_h);
            }
        }
    }

    UI_ModalEnd();
    return result;
}
