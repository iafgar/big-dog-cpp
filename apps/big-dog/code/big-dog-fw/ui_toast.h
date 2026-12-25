#pragma once

// Toast notifications: fixed-capacity queue + floating stack rendered at the
// bottom center of the viewport. The app pushes messages and ticks/draws it.

#include "base.h"
#include "ui_legacy.h"
#include "ui_theme.h"

#define UI_TOAST_CAP 8
#define UI_TOAST_TEXT_CAP 220

typedef enum UI_ToastKind
{
    UI_Toast_Info,
    UI_Toast_Success,
    UI_Toast_Warn,
    UI_Toast_Error,
} UI_ToastKind;

typedef struct UI_Toast
{
    UI_ToastKind kind;
    U32 text_len;
    char text[UI_TOAST_TEXT_CAP];
    U64 created_ms;
    U64 expire_ms;
} UI_Toast;

typedef struct UI_ToastQueue
{
    UI_Toast items[UI_TOAST_CAP];
    U32 count;
} UI_ToastQueue;

function U32
UI_Toast_DurationMs(UI_ToastKind kind)
{
    switch(kind)
    {
        case UI_Toast_Success: return 3200;
        case UI_Toast_Warn: return 4500;
        case UI_Toast_Error: return 6500;
        default: return 3500;
    }
}

function void
UI_ToastQueue_Prune(UI_ToastQueue *queue, U64 now_ms)
{
    U32 write = 0;
    for(U32 i = 0; i < queue->count; i += 1)
    {
        if(queue->items[i].expire_ms > now_ms)
        {
            if(write != i) queue->items[write] = queue->items[i];
            write += 1;
        }
    }
    queue->count = write;
}

function void
UI_ToastQueue_Push(UI_ToastQueue *queue, UI_ToastKind kind, String8 text, U64 now_ms)
{
    UI_ToastQueue_Prune(queue, now_ms);
    if(queue->count == UI_TOAST_CAP)
    {
        Platform_MemMove(&queue->items[0], &queue->items[1], sizeof(UI_Toast) * (UI_TOAST_CAP - 1));
        queue->count -= 1;
    }
    UI_Toast *toast = &queue->items[queue->count++];
    *toast = {};
    toast->kind = kind;

    USize len = text.len < (USize)UI_TOAST_TEXT_CAP - 1 ? text.len : (USize)UI_TOAST_TEXT_CAP - 1;
    // Do not leave an incomplete UTF-8 sequence at the truncation point.
    if(len < text.len && len > 0 && text.data)
    {
        USize trail = 0;
        while(trail < 4 && trail < len && ((U8)text.data[len - 1 - trail] & 0xC0) == 0x80) trail += 1;
        if(trail < len)
        {
            U8 lead = (U8)text.data[len - 1 - trail];
            USize need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if(trail + 1 < need) len -= trail + 1;
        }
    }
    if(len && text.data)
    {
        Platform_MemCopy(toast->text, text.data, len);
    }
    toast->text[len] = 0;
    toast->text_len = (U32)len;
    toast->created_ms = now_ms;
    toast->expire_ms = now_ms + UI_Toast_DurationMs(kind);
}

function void
UI_ToastQueue_Draw(UI_ToastQueue *queue, U64 now_ms)
{
    (void)now_ms;
    if(!queue || queue->count == 0) return;

    UI_SetNextFlags(UI_BoxFlag_Floating | UI_BoxFlag_PointerPassthrough);
    UI_SetNextAttachViewport(UI_Anchor_BottomCenter, UI_Anchor_BottomCenter, V2(0.0f, -18.0f));
    UI_SetNextLayoutKind(UI_Layout_Column);
    UI_SetNextAlign(Axis2_X, UI_Align_Center);
    UI_SetNextGap(6.0f);
    UI_SetNextPad(0.0f);
    UI_Box *stack = UI_BoxMake(0, S("###toast_stack"));
    UI_Parent(stack)
    {
        for(U32 i = 0; i < queue->count; i += 1)
        {
            UI_Toast *toast = &queue->items[i];
            Vec4F32 accent = Theme_Accent;
            switch(toast->kind)
            {
                case UI_Toast_Success: accent = Theme_Ok; break;
                case UI_Toast_Warn: accent = Theme_Amber; break;
                case UI_Toast_Error: accent = Theme_Danger; break;
                default: break;
            }

            UI_SetNextFlags(UI_BoxFlag_PointerPassthrough);
            UI_SetNextPadding(UI_InsetsMake(14.0f, 9.0f, 14.0f, 9.0f));
            UI_SetNextCornerRadius(Theme_Radius_Md);
            UI_SetNextShadow(4.0f, 14.0f, 0.28f);
            UI_SetNextBg(Theme_Panel2);
            UI_SetNextBorderColor(accent);
            UI_SetNextTextColor(Theme_Text);
            UI_TextSize(13.0f)
            {
                String8 label = String8_Format(g_ui.frame_arena, "%.*s###toast_%llu_%u",
                                               (int)toast->text_len, toast->text,
                                               (unsigned long long)toast->created_ms, i);
                UI_BoxMake(UI_BoxFlag_DrawBackground | UI_BoxFlag_DrawBorder |
                               UI_BoxFlag_DrawText | UI_BoxFlag_TextCenter | UI_BoxFlag_Clip,
                           label);
            }
        }
    }
}
