#pragma once

// 2D view helpers for image/canvas surfaces: a simple pan/zoom camera, screen
// <-> local transforms, aspect-fit contain rects and annotation band drawing.
// Domain code owns the content and hit testing; these helpers only handle the
// geometry shared by canvases, crop/cue editors and minimaps.

#include "base.h"
#include "font.h"
#include "render2d.h"
#include "ui.h"
#include "ui_theme.h"

typedef struct UI_View2D
{
    F32 scale, x, y;
    B8 ready;
} UI_View2D;

function void
UI_View2D_Fit(UI_View2D *view, Rng2F32 rect, F32 content_w, F32 content_h, F32 padding)
{
    if(!view || content_w <= 0.0f || content_h <= 0.0f) return;
    F32 w = Rng2F32_Width(rect);
    F32 h = Rng2F32_Height(rect);
    if(w <= 1.0f || h <= 1.0f) return;
    F32 scale = Min((w - padding * 2.0f) / content_w, (h - padding * 2.0f) / content_h);
    scale = Clamp(0.05f, scale, 8.0f);
    view->scale = scale;
    view->x = (w - content_w * scale) * 0.5f;
    view->y = (h - content_h * scale) * 0.5f;
    view->ready = true;
}

function Vec2F32
UI_View2D_ToScreen(Rng2F32 rect, UI_View2D view, Vec2F32 local)
{
    return V2(rect.p0.x + view.x + local.x * view.scale,
              rect.p0.y + view.y + local.y * view.scale);
}

function Vec2F32
UI_View2D_ToLocal(Rng2F32 rect, UI_View2D view, Vec2F32 screen)
{
    F32 scale = view.scale > 0.0001f ? view.scale : 1.0f;
    return V2((screen.x - rect.p0.x - view.x) / scale,
              (screen.y - rect.p0.y - view.y) / scale);
}

// Zooms keeping the local point under anchor fixed on screen.
function void
UI_View2D_ZoomAt(UI_View2D *view, Rng2F32 rect, Vec2F32 anchor, F32 factor,
                 F32 min_scale, F32 max_scale)
{
    if(!view || factor <= 0.0f) return;
    F32 old_scale = view->scale > 0.0001f ? view->scale : 1.0f;
    F32 next = Clamp(min_scale, old_scale * factor, max_scale);
    F32 mx = anchor.x - rect.p0.x;
    F32 my = anchor.y - rect.p0.y;
    F32 ix = (mx - view->x) / old_scale;
    F32 iy = (my - view->y) / old_scale;
    view->scale = next;
    view->x = mx - ix * next;
    view->y = my - iy * next;
}

// Largest rect of content_w x content_h that fits inside bounds, centered.
function Rng2F32
UI_RectContain(Rng2F32 bounds, F32 content_w, F32 content_h, F32 *out_scale)
{
    F32 scale = Min(Rng2F32_Width(bounds) / content_w,
                    Rng2F32_Height(bounds) / content_h);
    if(scale <= 0.0f) scale = 1.0f;
    if(out_scale) *out_scale = scale;
    F32 dw = content_w * scale;
    F32 dh = content_h * scale;
    F32 dx = bounds.p0.x + (Rng2F32_Width(bounds) - dw) * 0.5f;
    F32 dy = bounds.p0.y + (Rng2F32_Height(bounds) - dh) * 0.5f;
    return Rng2F32_FromXYWH(dx, dy, dw, dh);
}

// Semi-transparent band + border drawn in image/page pixel coordinates.
function void
UI_PushImageBand(R_DrawList *dl, Rng2F32 page, F32 scale, S32 x, S32 y, S32 w, S32 h,
                 Vec4F32 color, F32 thickness)
{
    F32 sx = page.p0.x + (F32)x * scale;
    F32 sy = page.p0.y + (F32)y * scale;
    F32 sw = Max(3.0f, (F32)w * scale);
    F32 sh = Max(3.0f, (F32)h * scale);
    Rng2F32 rect = Rng2F32_FromXYWH(sx, sy, sw, sh);
    Vec4F32 fill = color;
    fill.a = 0.22f;
    R_PushRect(dl, rect, fill);
    Vec4F32 border = color;
    border.a = 1.0f;
    R_PushRect(dl, Rng2F32_FromXYWH(sx, sy, sw, thickness), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sx, sy + sh - thickness, sw, thickness), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sx, sy, thickness, sh), border);
    R_PushRect(dl, Rng2F32_FromXYWH(sx + sw - thickness, sy, thickness, sh), border);
}

// Label pill placed above (or below, when there is no room) a band.
function void
UI_PushImageBandLabel(R_DrawList *dl, Rng2F32 bounds, Rng2F32 band, String8 label, Vec4F32 color)
{
    if(label.len == 0) return;
    Font *font = UI_FontAtSize(g_ui.font_atlas, 11);
    if(!font) return;
    Vec2F32 measured = TT_FontMeasureText(font, label);
    F32 w = Min(Rng2F32_Width(bounds) - 8.0f, measured.x + 10.0f);
    F32 h = 17.0f;
    if(w < 20.0f) return;
    F32 x = Clamp(bounds.p0.x + 4.0f, band.p0.x, Max(bounds.p0.x + 4.0f, bounds.p1.x - w - 4.0f));
    F32 y = band.p0.y > bounds.p0.y + 22.0f ? band.p0.y - h - 3.0f : Min(bounds.p1.y - h - 3.0f, band.p1.y + 3.0f);
    Rng2F32 pill = Rng2F32_FromXYWH(x, y, w, h);
    R_PushRoundRect(dl, pill, 3.0f, Theme_Alpha(Theme_Panel, 0.90f));
    R_PushRect(dl, Rng2F32_FromXYWH(x, y, 3.0f, h), color);
    F32 baseline = y + (h + (font->ascent - font->descent)) * 0.5f - 1.0f;
    R_PushTextClipped(dl, font, x + 6.0f, baseline, label, w - 9.0f, Theme_Text);
}
