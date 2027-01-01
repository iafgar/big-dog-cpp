#pragma once

// Immediate-mode UI core, following Ryan Fleury's "UI" series (Digital Grove).
//
// Layout of a frame:
//   UI_Begin(...)        -> root box, fresh build state
//   <builder code>       -> UI_BoxMake / widget helpers (uses last frame's rects
//                           for interaction, like the articles describe)
//   UI_End()             -> scroll, autolayout, hot/active, animation, prune
//   UI_Draw(&draw_list)  -> emits geometry with up-to-date rects
//
// Boxes persist across frames in a key-addressed cache (immediate build +
// cache). Everything a builder sets per frame is rebuilt; only hot_t/active_t
// and scroll offsets survive.

#include "base.h"
#include "font.h"
#include "render2d.h"
#include "ui_palette.h"

//
// KEYS
//

typedef struct UI_Key
{
    U64 v;
} UI_Key;

function UI_Key
UI_KeyZero(void)
{
    UI_Key result = {};
    return result;
}

function B32
UI_KeyMatch(UI_Key a, UI_Key b)
{
    return a.v == b.v;
}

function String8
UI_HashPartFromString(String8 string)
{
    // '###' replaces the whole hashed part; '##' hides everything after it.
    USize pos = String8_Find(string, S("###"), 0);
    if(pos < string.len)
    {
        return String8_Skip(string, pos);
    }
    return string;
}

function String8
UI_DisplayPartFromString(String8 string)
{
    USize pos = String8_Find(string, S("##"), 0);
    return String8_Prefix(string, pos);
}

function UI_Key
UI_KeyFromString(UI_Key seed, String8 string)
{
    UI_Key result = {};

    // NOTE: keys are 64-bit hashes. Two different strings could collide and
    // silently share a box across frames; same-frame duplicates are asserted
    // in UI_BoxMakeFromKey.
    if(string.len != 0)
    {
        String8 hash_part = UI_HashPartFromString(string);
        result.v = Hash_Mem(hash_part.data, hash_part.len, seed.v);
    }

    return result;
}

//
// SIZES
//

typedef enum UI_SizeKind
{
    UI_SizeKind_Null,        // auto: hug children, else hug text, else 0
    UI_SizeKind_Pixels,      // fixed pixel value
    UI_SizeKind_TextContent, // dimensions of the box's rendered string
    UI_SizeKind_ParentPct,   // percentage of the nearest sized ancestor
    UI_SizeKind_ChildrenSum, // sum of children (along the layout axis)
    UI_SizeKind_Fill,        // share the parent's content box (flex)
} UI_SizeKind;

typedef struct UI_Size
{
    UI_SizeKind kind;
    F32 value;
    F32 strictness; // how much of the computed size we refuse to give up
    F32 min;        // explicit minimum (< 0 => derive from strictness)
    F32 max;        // explicit maximum (< 0 => unbounded)
    F32 weight;     // flex weight, only used by UI_SizeKind_Fill
} UI_Size;

function UI_Size
UI_SizeMake(UI_SizeKind kind, F32 value, F32 strictness)
{
    UI_Size result;
    result.kind = kind;
    result.value = value;
    result.strictness = strictness;
    result.min = -1.0f;
    result.max = -1.0f;
    result.weight = 1.0f;
    return result;
}

function UI_Size UI_Px(F32 value, F32 strictness)          { return UI_SizeMake(UI_SizeKind_Pixels, value, strictness); }
function UI_Size UI_TextContent(F32 extra, F32 strictness) { return UI_SizeMake(UI_SizeKind_TextContent, extra, strictness); }
function UI_Size UI_Pct(F32 value, F32 strictness)         { return UI_SizeMake(UI_SizeKind_ParentPct, value, strictness); }
function UI_Size UI_ChildrenSum(F32 strictness)            { return UI_SizeMake(UI_SizeKind_ChildrenSum, 0.0f, strictness); }
function UI_Size UI_SizeAuto(void)                         { return UI_SizeMake(UI_SizeKind_Null, 0.0f, 0.0f); }

function UI_Size
UI_Fill(F32 weight, F32 strictness)
{
    UI_Size result = UI_SizeMake(UI_SizeKind_Fill, 0.0f, strictness);
    result.weight = weight > 0.0f ? weight : 1.0f;
    result.min = 0.0f;
    return result;
}

function UI_Size
UI_SizeMinMax(UI_Size size, F32 min, F32 max)
{
    size.min = min;
    size.max = max;
    return size;
}

//
// INSETS / ALIGNMENT / LAYOUT MODES
//

typedef struct UI_Insets
{
    F32 l, t, r, b;
} UI_Insets;

function UI_Insets UI_InsetsMake(F32 l, F32 t, F32 r, F32 b) { UI_Insets result = {l, t, r, b}; return result; }
function UI_Insets UI_PaddingAll(F32 v)                     { return UI_InsetsMake(v, v, v, v); }
function UI_Insets UI_PaddingXY(F32 x, F32 y)                { return UI_InsetsMake(x, y, x, y); }

function B32
UI_InsetsHasPositive(UI_Insets insets)
{
    return insets.l > 0.0f || insets.t > 0.0f || insets.r > 0.0f || insets.b > 0.0f;
}

typedef enum UI_Align
{
    UI_Align_Start,
    UI_Align_Center,
    UI_Align_End,
    UI_Align_Stretch, // cross/overlay only: fill the axis
    UI_Align_COUNT
} UI_Align;

typedef enum UI_VAlign
{
    UI_VAlign_Top,
    UI_VAlign_Center,
    UI_VAlign_Bottom,
    UI_VAlign_COUNT
} UI_VAlign;

typedef enum UI_LayoutKind
{
    UI_Layout_Column,
    UI_Layout_Row,
    UI_Layout_Overlay,
    UI_Layout_COUNT
} UI_LayoutKind;

// CSS-like flex-direction. Overlay remains available as a UI extension through
// UI_SetNextOverlay().
typedef enum UI_FlexDirection
{
    UI_FlexDirection_Column,
    UI_FlexDirection_Row,
    UI_FlexDirection_COUNT
} UI_FlexDirection;

// CSS-like justify-content for the main axis. Only Start/Center/End are
// implemented for now; SpaceBetween/Around/Evenly are intentionally pending.
typedef enum UI_Justify
{
    UI_Justify_Start,
    UI_Justify_Center,
    UI_Justify_End,
    UI_Justify_COUNT
} UI_Justify;

// anchor bits: 0 = start, 1 = center, 2 = end, per axis
typedef enum UI_AnchorPoint
{
    UI_Anchor_TopLeft,      UI_Anchor_TopCenter,      UI_Anchor_TopRight,
    UI_Anchor_LeftCenter,   UI_Anchor_Center,         UI_Anchor_RightCenter,
    UI_Anchor_BottomLeft,   UI_Anchor_BottomCenter,   UI_Anchor_BottomRight,
    UI_Anchor_COUNT
} UI_AnchorPoint;

typedef struct UI_Attach
{
    UI_AnchorPoint self;
    UI_AnchorPoint parent;
    Vec2F32 offset;
    B8 to_viewport;
} UI_Attach;

typedef enum UI_ImageFit
{
    UI_ImageFit_Stretch,
    UI_ImageFit_Contain,
    UI_ImageFit_Cover,
    UI_ImageFit_Tile,
    UI_ImageFit_NineSlice,
    UI_ImageFit_COUNT
} UI_ImageFit;

typedef struct UI_Image
{
    R_Texture *texture;
    Rng2F32 uv;       // normalized sub-rect; default 0..1
    Vec4F32 tint;     // white = untinted
    UI_ImageFit fit;
    R_NineSlice slice; // used by UI_ImageFit_NineSlice, in source texels
} UI_Image;

function UI_Image
UI_ImageMake(R_Texture *texture, Rng2F32 uv, Vec4F32 tint, UI_ImageFit fit)
{
    UI_Image image = {};
    image.texture = texture;
    image.uv = uv;
    image.tint = tint;
    image.fit = fit;
    return image;
}

// a box/canvas background can be a solid color, an image, or both (color
// first, image over it). image.tint is the tint used when drawing the image.
typedef struct UI_Background
{
    B8 has_color;
    Vec4F32 color;
    B8 has_image;
    UI_Image image;
} UI_Background;

function UI_Image
UI_ImageTintNormalize(UI_Image image)
{
    if(image.tint.r == 0.0f && image.tint.g == 0.0f &&
       image.tint.b == 0.0f && image.tint.a == 0.0f)
    {
        image.tint = V4(1.0f, 1.0f, 1.0f, 1.0f);
    }
    return image;
}

function UI_Background
UI_BackgroundColor(Vec4F32 color)
{
    UI_Background background = {};
    background.has_color = true;
    background.color = color;
    return background;
}

function UI_Background
UI_BackgroundImage(UI_Image image)
{
    UI_Background background = {};
    background.has_image = true;
    background.image = UI_ImageTintNormalize(image);
    return background;
}

function UI_Background
UI_BackgroundColorImage(Vec4F32 color, UI_Image image)
{
    UI_Background background = {};
    background.has_color = true;
    background.color = color;
    background.has_image = true;
    background.image = UI_ImageTintNormalize(image);
    return background;
}

function F32
UI_AlignFactor(UI_Align align)
{
    switch(align)
    {
        case UI_Align_Center: return 0.5f;
        case UI_Align_End:    return 1.0f;
        default:              return 0.0f;
    }
}

function F32
UI_JustifyFactor(UI_Justify justify)
{
    switch(justify)
    {
        case UI_Justify_Center: return 0.5f;
        case UI_Justify_End:    return 1.0f;
        default:                return 0.0f;
    }
}

// Legacy UI_SetNextAlign() takes per-axis UI_Align values. When that axis is
// the main axis of a flex layout, map it to the equivalent justify-content.
function UI_Justify
UI_JustifyFromAlign(UI_Align align)
{
    switch(align)
    {
        case UI_Align_Center: return UI_Justify_Center;
        case UI_Align_End:    return UI_Justify_End;
        default:              return UI_Justify_Start;
    }
}

function F32
UI_AnchorFactor(UI_AnchorPoint point, Axis2 axis)
{
    U32 v = (U32)point;
    U32 lane = (v % 3u);
    U32 row = (v / 3u);

    if(axis == Axis2_X)
    {
        return (lane == 0u) ? 0.0f : (lane == 1u) ? 0.5f : 1.0f;
    }
    return (row == 0u) ? 0.0f : (row == 1u) ? 0.5f : 1.0f;
}

//- em units scale with the active UI font size (1em = the font's line height),
//  so paddings and control heights follow whatever text size is in effect.
//  UI_Em is defined after UI_State, where the active style/next box is known.

global_var F32 g_ui_default_font_size = APP_CONF_FONT_SIZE_DEFAULT;

// Logical text size in pixels, clamped to the supported range. Keeps the
// fractional part: glyphs are rasterized at the resulting device pixel size.
function F32
UI_FontSizeClamp(F32 size)
{
    if(size < APP_CONF_FONT_SIZE_MIN) return APP_CONF_FONT_SIZE_MIN;
    if(size > APP_CONF_FONT_SIZE_MAX) return APP_CONF_FONT_SIZE_MAX;
    return size;
}

function F32 UI_Em(F32 factor);

function UI_Size
UI_EmSize(F32 factor, F32 strictness)
{
    return UI_Px(UI_Em(factor), strictness);
}

function Vec4F32
UI_ColorOpacity(Vec4F32 color, F32 opacity)
{
    color.a *= opacity;
    return color;
}

//
// BOX FLAGS
//

// NOTE: the X/Y pairs must stay adjacent (flag << axis is used in layout).
// Presentation/layout flags prefixed with "Internal" are implementation
// details; the public CSS-like API lives in the UI_SetNext*/UI_* macros below.
// Pre-refactor flag names live in ui_legacy.h.
typedef U64 UI_BoxFlags;
enum
{
    UI_BoxFlag_Clickable                 = (1ull << 0),
    UI_BoxFlag_Disabled                  = (1ull << 1),
    UI_BoxFlag_InternalDrawBackground    = (1ull << 2),
    UI_BoxFlag_InternalDrawBorder        = (1ull << 3),
    UI_BoxFlag_InternalDrawText          = (1ull << 4),
    UI_BoxFlag_InternalDrawDropShadow    = (1ull << 5),
    UI_BoxFlag_InternalDrawHotEffects    = (1ull << 6),
    UI_BoxFlag_InternalDrawActiveEffects = (1ull << 7),

    UI_BoxFlag_InternalAllowOverflowX    = (1ull << 8),
    UI_BoxFlag_InternalAllowOverflowY    = (1ull << 9),
    UI_BoxFlag_FloatingX                 = (1ull << 10),
    UI_BoxFlag_FloatingY                 = (1ull << 11),
    UI_BoxFlag_SkipViewOffX              = (1ull << 12),
    UI_BoxFlag_SkipViewOffY              = (1ull << 13),
    UI_BoxFlag_InternalScrollX           = (1ull << 14),
    UI_BoxFlag_InternalScrollY           = (1ull << 15),

    UI_BoxFlag_InternalClip              = (1ull << 16),
    UI_BoxFlag_InternalLayoutRow         = (1ull << 17),
    UI_BoxFlag_InternalTextCenter        = (1ull << 18),
    UI_BoxFlag_InternalTextRight         = (1ull << 19),
    UI_BoxFlag_Slider                    = (1ull << 20),
    UI_BoxFlag_CheckMark                 = (1ull << 21),
    UI_BoxFlag_KeepOnScreen              = (1ull << 22),
    UI_BoxFlag_DisableTrunc              = (1ull << 23),
    UI_BoxFlag_Focusable                 = (1ull << 24),
    UI_BoxFlag_DrawGrip                  = (1ull << 25),
    UI_BoxFlag_TextInput                 = (1ull << 26),
    UI_BoxFlag_TextMultiline             = (1ull << 27),

    UI_BoxFlag_InternalScrollbarX        = (1ull << 28),
    UI_BoxFlag_InternalScrollbarY        = (1ull << 29),
};

// High bits are macros (not enum values) so the header stays C-compatible and
// MSVC does not truncate 64-bit enum constants.
#define UI_BoxFlag_PointerPassthrough      (1ull << 30)
#define UI_BoxFlag_CapturePointer          (1ull << 31)
#define UI_BoxFlag_InternalDrawImage       (1ull << 32)
#define UI_BoxFlag_TableBody               (1ull << 33)
// Reserves padding.r / padding.b for the scrollbars of the scroll axes present
// on the box, so bars never overlap the content. Applied when the box is built
// (before its children), using the previous frame's overflow to decide.
#define UI_BoxFlag_InternalScrollbarGutter (1ull << 34)
// Mouse click transfers focus to this box. Used by widgets whose keyboard
// behavior depends on focus (text inputs, sliders, color picker, canvas, table).
// Focusable alone only participates in TAB/accessibility focus.
#define UI_BoxFlag_FocusOnClick            (1ull << 35)
// Draw the focus ring whenever this box has focus, even if the focus came from
// a mouse click (used by dropdown/select triggers to advertise keyboard nav).
#define UI_BoxFlag_FocusRingOnClick        (1ull << 36)
// Menu bar trigger: stays interactive while a menu-bar dropdown is open so
// hovering/clicking another trigger switches the open menu (Windows style).
#define UI_BoxFlag_MenuBarTrigger          (1ull << 37)
// Draw a 1px underline below the mnemonic glyph while Alt/menu-keyboard/
// accessibility mode is active.
#define UI_BoxFlag_InternalDrawMnemonic    (1ull << 38)

#define UI_BoxFlag_Floating        (UI_BoxFlag_FloatingX|UI_BoxFlag_FloatingY)
#define UI_BoxFlag_InternalScroll  (UI_BoxFlag_InternalScrollX|UI_BoxFlag_InternalScrollY)
#define UI_BoxFlag_InternalOverflow (UI_BoxFlag_InternalAllowOverflowX|UI_BoxFlag_InternalAllowOverflowY)
#define UI_BoxFlag_InternalScrollbar (UI_BoxFlag_InternalScrollbarX|UI_BoxFlag_InternalScrollbarY)
#define UI_BoxFlag_SkipViewOff     (UI_BoxFlag_SkipViewOffX|UI_BoxFlag_SkipViewOffY)

//
// TEXT ALIGNMENT
//

typedef enum UI_TextAlign
{
    UI_TextAlign_Left,
    UI_TextAlign_Center,
    UI_TextAlign_Right,
    UI_TextAlign_COUNT
} UI_TextAlign;

//
// SIGNALS
//

typedef U32 UI_SignalFlags;
enum
{
    UI_SignalFlag_MouseOver    = (1 << 0),
    UI_SignalFlag_Hot          = (1 << 1),
    UI_SignalFlag_Active       = (1 << 2),
    UI_SignalFlag_Pressed      = (1 << 3),
    UI_SignalFlag_Released     = (1 << 4),
    UI_SignalFlag_Clicked      = (1 << 5),
    UI_SignalFlag_RightClicked = (1 << 6),
    UI_SignalFlag_Dragging     = (1 << 7),
    UI_SignalFlag_Focused      = (1 << 8),
    UI_SignalFlag_MiddleClicked = (1 << 9),
};

typedef struct UI_Signal
{
    struct UI_Box *box;
    UI_SignalFlags f;
    Vec2F32 mouse;
    Vec2F32 drag_delta;
} UI_Signal;

#define UI_SigHot(s)         (((s).f & UI_SignalFlag_Hot) != 0)
#define UI_SigActive(s)      (((s).f & UI_SignalFlag_Active) != 0)
#define UI_SigPressed(s)     (((s).f & UI_SignalFlag_Pressed) != 0)
#define UI_SigReleased(s)    (((s).f & UI_SignalFlag_Released) != 0)
#define UI_SigClicked(s)     (((s).f & UI_SignalFlag_Clicked) != 0)
#define UI_SigRightClicked(s) (((s).f & UI_SignalFlag_RightClicked) != 0)
#define UI_SigMiddleClicked(s) (((s).f & UI_SignalFlag_MiddleClicked) != 0)
#define UI_SigMouseOver(s)  (((s).f & UI_SignalFlag_MouseOver) != 0)
#define UI_SigDragging(s)    (((s).f & UI_SignalFlag_Dragging) != 0)
#define UI_SigFocused(s)     (((s).f & UI_SignalFlag_Focused) != 0)

//
// BOX
//

typedef struct UI_Box UI_Box;
typedef void UI_CustomDrawFn(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user);
struct UI_Box
{
    //- persistent across frames
    UI_Key key;
    U64 first_touched_build_index;
    U64 last_touched_build_index;
    F32 hot_t;
    F32 active_t;
    F32 hover_time; // seconds this box has been hovered (tooltips)
    F32 hover_start_time; // ui->time when the current hover began
    B32 hover_tracked;
    B32 scroll_drag; // scrollbar thumb is being dragged
    Vec2F32 view_off;
    Vec2F32 view_off_target;

    //- tree (rebuilt every frame)
    UI_Box *first;
    UI_Box *last;
    UI_Box *next;
    UI_Box *prev;
    UI_Box *parent;
    U64 child_count;

    //- per-frame equipment
    UI_BoxFlags flags;
    String8 string;
    String8 hover_text; // tooltip shown when this box (or a child) is hovered
    UI_Size pref_size[Axis2_COUNT];
    Axis2 child_layout_axis;
    UI_LayoutKind layout;
    UI_Justify justify;
    UI_Align child_align[Axis2_COUNT];
    UI_Align self_align[Axis2_COUNT];
    UI_Insets padding;
    UI_Insets border_width; // per-side border thickness (uniform color)
    F32 child_gap;
    Vec2F32 fixed_position;
    B8 has_attach;
    UI_Attach attach;
    UI_Background background;
    F32 scroll_sync_x; // extra child X offset synced to another box (table header)
    UI_CustomDrawFn *custom_draw; // optional, set again every frame by the builder
    void *custom_draw_user;
    Vec4F32 text_color;
    Vec4F32 border_color;
    F32 corner_radius;
    F32 shadow_blur;
    F32 shadow_offset_y;
    F32 shadow_alpha;
    UI_TextAlign text_align;
    UI_VAlign text_valign;
    F32 text_scale;
    F32 font_size; // requested rasterized size in pixels (APP_CONF_FONT_SIZE_MIN..APP_CONF_FONT_SIZE_MAX)
    U32 font_face; // face index inside the font atlas
    Font *font;    // resolved from (font_face, font_size) at box creation
    F32 opacity;
    F32 value; // slider/checkbox fastpath payload, only used by drawing

    //- computed every frame
    F32 computed_size[Axis2_COUNT];
    F32 computed_rel_position[Axis2_COUNT];
    F32 flex_assigned; // scratch for UI_ResolveFlex
    B8 flex_clamped;   // scratch for UI_ResolveFlex
    Vec2F32 text_size; // cached natural size of the display string
    B8 text_size_valid;
    Vec2F32 view_bounds;
    Rng2F32 rect;
    B32 pointer_chain; // in the pointer's topmost paint chain (occlusion gate)
    B32 hovered;

    //- scroll extent override (tables/list views with virtual rows)
    B32 has_view_size;
    Vec2F32 view_size;

    //- text input rendering (filled by UI_TextInput, consumed by UI_DrawBox)
    U64 text_caret;
    U64 text_sel_begin;
    U64 text_sel_end;
    B32 text_caret_on;
    F32 text_scroll_x;
    F32 text_scroll_y;

    //- mnemonic underline (menu bar triggers; filled by UI_MenuBarItem)
    S32 mnemonic_index;
    char mnemonic;
};

//
// STYLE (inherited by children)
//

typedef struct UI_Style
{
    UI_BoxFlags extra_flags;
    UI_Size pref_size[Axis2_COUNT];
    Axis2 child_layout_axis;
    UI_LayoutKind layout;
    UI_Justify justify;
    UI_Align child_align[Axis2_COUNT];
    UI_Insets padding;
    UI_Insets border_width;
    F32 child_gap;
    Vec4F32 bg;
    Vec4F32 text_color;
    Vec4F32 border_color;
    UI_TextAlign text_align;
    UI_VAlign text_valign;
    F32 text_scale;
    F32 font_size;
    U32 font_face; // face index inside Font_Atlas (0 = primary font)
    F32 opacity;
    F32 corner_radius;
} UI_Style;

function UI_Style
UI_StyleDefault(void)
{
    UI_Style s = {};
    s.extra_flags = 0;
    s.pref_size[Axis2_X] = UI_SizeAuto();
    s.pref_size[Axis2_Y] = UI_SizeAuto();
    s.child_layout_axis = Axis2_Y;
    s.layout = UI_Layout_Column;
    s.justify = UI_Justify_Start;
    s.child_align[Axis2_X] = UI_Align_Start;
    s.child_align[Axis2_Y] = UI_Align_Start;
    s.padding = UI_PaddingAll(UI_Em(0.3f));
    s.border_width = UI_PaddingAll(0.0f);
    s.child_gap = 0.0f;
    s.bg = V4(0.0f, 0.0f, 0.0f, 0.0f);
    s.text_color = Theme_Text;
    s.border_color = Theme_Line;
    s.text_align = UI_TextAlign_Left;
    s.text_valign = UI_VAlign_Center;
    s.text_scale = 1.0f;
    s.font_size = g_ui_default_font_size;
    s.font_face = 0;
    s.opacity = 1.0f;
    s.corner_radius = 0.0f;
    return s;
}

//
// NEXT-BOX OVERRIDES
//

typedef struct UI_BoxOpt
{
    UI_BoxFlags flags;
    UI_Size pref_size[Axis2_COUNT];
    B32 has_pref_size[Axis2_COUNT];
    Axis2 child_layout_axis; // Axis2_COUNT == inherit
    UI_LayoutKind layout;    // UI_Layout_COUNT == inherit
    UI_Justify justify;
    B32 has_justify;
    B32 has_align_items;
    UI_Align align_items;
    B32 has_align_self;
    UI_Align align_self;
    B32 has_align[Axis2_COUNT];
    UI_Align align[Axis2_COUNT];
    B32 has_self_align[Axis2_COUNT];
    UI_Align self_align[Axis2_COUNT];
    B32 has_fixed_position;
    Vec2F32 fixed_position;
    B32 has_attach;
    UI_Attach attach;
    UI_Background background;
    B32 has_background;
    UI_CustomDrawFn *custom_draw;
    void *custom_draw_user;
    UI_Insets padding;
    B32 has_padding;
    UI_Insets border_width;
    B32 has_border_width;
    F32 child_gap;
    B32 has_child_gap;
    Vec4F32 text_color;
    B32 has_text_color;
    Vec4F32 border_color;
    B32 has_border_color;
    UI_VAlign text_valign;
    B32 has_text_valign;
    F32 text_scale;
    B32 has_text_scale;
    F32 font_size;
    B32 has_font_size;
    U32 font_face;
    B32 has_font_face;
    F32 opacity;
    B32 has_opacity;
    F32 corner_radius;
    B32 has_corner_radius;
    F32 shadow_blur;
    B32 has_shadow_blur;
    F32 shadow_offset_y;
    B32 has_shadow_offset_y;
    F32 shadow_alpha;
    B32 has_shadow_alpha;
    B32 has_view_size;
    Vec2F32 view_size;
    String8 hover_text;
} UI_BoxOpt;

//
// INPUT EVENTS (keyboard/text only; pointer stays polled)
//

typedef enum UI_EventKind
{
    UI_EventKind_Null,
    UI_EventKind_Key,
    UI_EventKind_Text,
} UI_EventKind;

typedef U32 UI_Mods;
enum
{
    UI_Mod_Ctrl  = (1 << 0),
    UI_Mod_Shift = (1 << 1),
    UI_Mod_Alt   = (1 << 2),
};

typedef struct UI_Event
{
    UI_EventKind kind;
    U32 key;       // virtual key, for Key events
    UI_Mods mods;
    U32 codepoint; // for Text events
    B8 repeated;
} UI_Event;

#define UI_MAX_EVENTS 256

//
// INPUT
//

typedef struct UI_Input
{
    Vec2F32 mouse;
    Vec2F32 mouse_delta;
    B32 left_down;
    B32 left_pressed;
    B32 left_released;
    B32 right_pressed;
    B32 middle_pressed;
    F32 wheel;            // in notches; fractional touchpad deltas preserved
    B32 tab_pressed;
    B32 nav_prev_pressed; // shift+tab, left, up
    B32 nav_next_pressed; // tab, right, down
    B32 accept_pressed;   // enter, space
    B32 cancel_pressed;   // escape
    B32 shift_down;       // modifier state, used for horizontal wheel scrolling
    B8 alt_down;          // Alt held (modifier state)
    B8 alt_pressed;       // Alt went down this frame (clean tap detection)
    B8 alt_released;      // Alt went up this frame

    UI_Event *events;
    U32 event_count;
    F32 time;
    B32 focus_lost;
} UI_Input;

//
// CACHE
//

typedef struct UI_CacheEntry UI_CacheEntry;
struct UI_CacheEntry
{
    UI_CacheEntry *next;
    UI_Key key;
    UI_Box *box;
};

//
// STATE
//

#define UI_STACK_CAP 64
#define UI_SCROLL_REQUEST_CAP 16
#define UI_MENU_BAR_MAX_ENTRIES 16
#define UI_MENU_MAX_ENTRIES 64

typedef struct UI_MenuBarEntry
{
    UI_Key box_key;
    UI_Key menu_key;
    char mnemonic; // ASCII, compared case-insensitive
    B8 enabled;
} UI_MenuBarEntry;

typedef struct UI_MenuEntry
{
    UI_Key item_key;
    UI_Key panel_key;
    UI_Key parent_item_key; // to return from a submenu
    B8 enabled;
    B8 has_submenu;
} UI_MenuEntry;

typedef struct UI_ScrollRequest
{
    UI_Box *content;
    Axis2 axis;
    F32 target;
    B8 apply_view;
} UI_ScrollRequest;

typedef struct UI_State
{
    Arena *arena;
    Arena *frame_arena;
    Font_Atlas *font_atlas;
    F32 default_font_size;

    U64 build_index;
    UI_Box *root;
    UI_Box *popup_root;
    UI_Box *tooltip_root;

    Rng2F32 viewport;
    UI_Input input;
    F32 dt;        // clamped animation step
    F32 dt_real;   // wall-clock step (time, caret, tooltip delays)
    B32 anim_active; // hot/active/scroll animation still settling
    F32 caret_next_toggle_s; // < 0 when no focused text input needs a wake
    F32 tooltip_pending_s;   // < 0 when no tooltip is waiting for its delay

    //- key -> box cache
    UI_CacheEntry **table;
    U64 table_cap;
    UI_CacheEntry *free_entries;
    UI_Box *free_boxes;

    //- boxes touched this frame (build order)
    UI_Box **build_boxes;
    U64 build_box_count;
    U64 build_box_cap;

    //- interaction
    UI_Key hot_key;
    UI_Key next_hot_key;
    UI_Key active_key;
    UI_Key focus_key;        // committed focus for this frame
    UI_Key next_focus_key;   // request recorded during build, committed in UI_End
    B8 focus_requested;
    B8 accessibility_mode; // keyboard/accessibility focus mode (Tab/arrows)
    Vec2F32 drag_start;
    UI_Box *pointer_owner; // topmost painted box under the pointer (last frame)
    B32 pointer_captured;  // cached UI_PointerCaptured() result for the frame

    //- hover text (tooltips): topmost hovered box built this frame, and a
    //  guard so boxes of the tooltip layer don't become hover targets
    //  (otherwise a tooltip clamped under the mouse could keep itself alive).
    UI_Box *top_hover_box;
    S32 tooltip_build_depth;
    B32 tooltip_built;       // a tooltip was built this frame (manual or auto)
    U32 tooltip_seq;         // manual tooltips built this frame (unique keys)

    //- popups / dropdowns
    UI_Key open_popup_key;   // committed popup for this frame
    UI_Key next_open_popup_key; // request recorded during build, committed in UI_End
    B8 popup_key_requested;
    B32 popup_open;          // snapshot of the previous frame's end
    B32 popup_hovered;       // mouse was over popup content this frame
    B32 popup_built;         // some popup was built this frame
    B32 suppress_input;      // swallow input until the mouse is released
    S32 popup_depth;

    //- scrollbar/page-click requests collected during build, applied in
    //  UI_ScrollUpdate alongside the wheel before layout
    UI_ScrollRequest scroll_requests[UI_SCROLL_REQUEST_CAP];
    U32 scroll_request_count;

    //- context menus (one submenu level)
    UI_Box *menu_panel;
    UI_Key open_submenu_key;
    UI_Key next_submenu_key;
    B8 submenu_open; // a submenu panel is on the parent stack
    Vec2F32 menu_anchor;

    //- menu bar dropdowns: which open popup belongs to a menu bar trigger.
    //  While nonzero, *other* menu-bar triggers remain interactive and switch
    //  the open dropdown on hover/click.
    UI_Key menu_bar_popup_key;
    UI_Key next_menu_bar_popup_key;
    B8 menu_bar_popup_requested;

    //- menu bar keyboard accessibility (Alt mnemonic / Alt tap / F10).
    UI_MenuBarEntry menu_bar_entries[UI_MENU_BAR_MAX_ENTRIES];
    U32 menu_bar_entry_count;
    UI_MenuEntry menu_entries[UI_MENU_MAX_ENTRIES];
    U32 menu_entry_count;       // registry built by the current frame
    UI_MenuEntry menu_entries_prev[UI_MENU_MAX_ENTRIES];
    U32 menu_entry_count_prev;  // registry of the previous frame (for navigation)
    B8 menu_kb_mode;
    B8 menu_bar_menu_building;  // true while UI_MenuBeginAt..UI_MenuEnd builds
    UI_Key menu_build_parent_item_key;
    UI_Key menu_kb_trigger_key;
    UI_Key menu_kb_selected_key;
    UI_Key menu_kb_activate_key;
    UI_Key menu_kb_return_focus_key;
    UI_Key menu_kb_select_panel_key;
    B8 menu_kb_select_first_pending;
    B8 menu_kb_restore_focus;
    B8 menu_kb_escape_submenu;
    B8 alt_tap_candidate;
    B8 alt_tap_toggle_request;
    B8 request_extra_frame;

    //- keyboard/text events for this frame
    UI_Event *events;
    U32 event_count;
    B8 event_eaten[UI_MAX_EVENTS];
    U32 key_events_eaten;    // >0 means a widget handled keys; focus nav backs off
    B32 accept_eaten;        // keyboard activation consumed accept this frame

    //- accumulated time (caret blink, spinners)
    F32 time;

    //- build stacks
    UI_Box *parent_stack[UI_STACK_CAP];
    S32 parent_stack_top;
    UI_Style style_stack[UI_STACK_CAP];
    S32 style_stack_top;
    UI_BoxOpt next;

    //- stats
    U64 last_box_count;
    U64 peak_box_count;
    U64 key_collisions;
    U64 arena_bytes;
} UI_State;

global_var UI_State g_ui;
global_var Arena g_ui_arena;
global_var Arena g_ui_frame_arena;
global_var U64 g_ui_generation = 0;

// Focus changes made while building are requests: widgets in the rest of the
// frame keep seeing the committed focus, and UI_End applies the request once.
function void
UI_FocusSet(UI_Key key)
{
    g_ui.next_focus_key = key;
    g_ui.focus_requested = true;
}

function void
UI_FocusClear(void)
{
    UI_FocusSet(UI_KeyZero());
}

// Effective focus including a request made earlier in the same frame. Widgets
// use this only for same-frame decisions; committed state remains focus_key.
function UI_Key
UI_FocusEffectiveKey(void)
{
    return g_ui.focus_requested ? g_ui.next_focus_key : g_ui.focus_key;
}

function B8
UI_FocusEffectiveMatch(UI_Key key)
{
    return (B8)UI_KeyMatch(UI_FocusEffectiveKey(), key);
}

function Font *
UI_FontAtSizeFace(Font_Atlas *atlas, U32 face_index, F32 size)
{
    return TT_FontAtSizeFace(atlas, face_index, UI_FontSizeClamp(size));
}

function Font *
UI_FontAtSize(Font_Atlas *atlas, F32 size)
{
    return UI_FontAtSizeFace(atlas, 0, size);
}

function F32
UI_EmFromFont(Font *font, F32 factor)
{
    F32 em = font ? font->line_height : 16.0f;
    return factor * em;
}

// active em font while building: next-box override > current style > default.
function Font *
UI_ActiveEmFont(void)
{
    UI_State *ui = &g_ui;
    F32 size = ui->default_font_size ? ui->default_font_size : g_ui_default_font_size;
    U32 face = 0;

    if(ui->style_stack_top >= 0)
    {
        size = ui->style_stack[ui->style_stack_top].font_size;
        face = ui->style_stack[ui->style_stack_top].font_face;
    }

    if(ui->next.has_font_size)
    {
        size = ui->next.font_size;
    }
    if(ui->next.has_font_face)
    {
        face = ui->next.font_face;
    }

    return UI_FontAtSizeFace(ui->font_atlas, face, size);
}

function F32
UI_Em(F32 factor)
{
    return UI_EmFromFont(UI_ActiveEmFont(), factor);
}

// accent color used by the slider/checkbox fastpaths and by builder code.
// g_ui_accent lives in ui_palette.h and follows Theme_Accent.

// scrollbar styling (em-based sizes follow the UI font)
global_var F32 g_ui_scrollbar_thickness_em = 0.45f;
global_var F32 g_ui_scrollbar_min_thumb_em = 1.2f;
global_var F32 g_ui_scrollbar_margin_em    = 0.08f;
// Extra space between the scrollbar gutter and the scroll box content.
global_var F32 g_ui_scrollbar_gutter_gap_em = 0.20f;
global_var Vec4F32 g_ui_scrollbar_track        = {0.02f, 0.025f, 0.035f, 0.55f};
global_var Vec4F32 g_ui_scrollbar_thumb        = {0.52f, 0.57f, 0.67f, 0.90f};
global_var Vec4F32 g_ui_scrollbar_thumb_hot    = {0.72f, 0.78f, 0.88f, 0.97f};
global_var Vec4F32 g_ui_scrollbar_thumb_active = {0.90f, 0.94f, 1.00f, 1.00f};

// seconds a box must stay hovered before its hover text is shown.
global_var F32 g_ui_tooltip_delay = 0.5f;

// Exponential approach rates, in base-2 "halvings per second": half of the
// remaining gap closes every 1/rate seconds. All UI transitions use the same
// stateful formula (target overwritten each frame, current value as state), so
// changing the target mid-animation continues smoothly without a reset path.
// See "The Function Is a Lie" (Ryan Fleury).
// Diagnostic: effectively zero-duration transitions (powf underflows to 0 on
// the first step) to isolate smoothness vs. program delay.
global_var F32 g_ui_hot_rate = 1.0e9f;
global_var F32 g_ui_active_rate = 1.0e9f;
global_var F32 g_ui_scroll_rate = 1.0e9f;

function F32
UI_Approach(F32 value, F32 target, F32 rate, F32 dt)
{
    F32 t = 1.0f - powf(2.0f, -rate * dt);
    t = Clamp(0.0f, t, 1.0f);
    return value + (target - value) * t;
}

//
// STATE / CACHE
//

function void
UI_Init(void)
{
    UI_State *ui = &g_ui;

    // one init per app lifetime: calling it twice would leak both arenas.
    Assertion(ui->arena == null);

    Platform_MemZero(ui, sizeof(*ui));

    g_ui_generation += 1;
    g_ui_arena = Arena_Alloc(0, 0);
    g_ui_frame_arena = Arena_Alloc(0, 0);

    ui->arena = &g_ui_arena;
    ui->frame_arena = &g_ui_frame_arena;

    ui->table_cap = 4096;
    ui->table = PushArrayZero(ui->arena, UI_CacheEntry *, ui->table_cap);

    ui->build_box_cap = 1024;
    ui->build_boxes = PushArray(ui->arena, UI_Box *, ui->build_box_cap);

    ui->parent_stack_top = -1;
    ui->style_stack_top = -1;
}

function UI_Box *
UI_CacheLookup(UI_Key key)
{
    UI_State *ui = &g_ui;

    UI_CacheEntry *entry = ui->table[key.v % ui->table_cap];
    while(entry)
    {
        if(UI_KeyMatch(entry->key, key))
        {
            return entry->box;
        }
        entry = entry->next;
    }

    return null;
}

// the box for a key, with the geometry computed by the previous layout. useful
// for builders that need a box's scroll/size *before* rebuilding it (e.g. to
// compute the visible row range of a virtualized list).
function UI_Box *
UI_BoxFromKey(UI_Key key)
{
    return UI_CacheLookup(key);
}

function void
UI_CacheInsert(UI_Key key, UI_Box *box)
{
    UI_State *ui = &g_ui;

    UI_CacheEntry *entry = ui->free_entries;
    if(entry)
    {
        ui->free_entries = entry->next;
    }
    else
    {
        entry = PushStructZero(ui->arena, UI_CacheEntry);
    }

    U64 slot = key.v % ui->table_cap;
    entry->key = key;
    entry->box = box;
    entry->next = ui->table[slot];
    ui->table[slot] = entry;
}

function UI_Box *
UI_BoxAlloc(void)
{
    UI_State *ui = &g_ui;

    UI_Box *box = ui->free_boxes;
    if(box)
    {
        ui->free_boxes = box->next;
        Platform_MemZero(box, sizeof(*box));
    }
    else
    {
        box = PushStructZero(ui->arena, UI_Box);
    }

    return box;
}

function void
UI_BoxFree(UI_Box *box)
{
    UI_State *ui = &g_ui;

    Platform_MemZero(box, sizeof(*box));
    box->next = ui->free_boxes;
    ui->free_boxes = box;
}

// resets everything a builder sets per frame, preserving the state that must
// survive across frames: animation/scroll state AND the geometry computed by
// the previous layout (interaction hit-tests against it, exactly as described
// in the articles).
function void
UI_BoxReset(UI_Box *box, UI_Key key)
{
    UI_State *ui = &g_ui;

    F32 hot_t = box->hot_t;
    F32 active_t = box->active_t;
    F32 hover_time = box->hover_time;
    F32 hover_start_time = box->hover_start_time;
    B32 hover_tracked = box->hover_tracked;
    B32 scroll_drag = box->scroll_drag;
    Vec2F32 view_off = box->view_off;
    Vec2F32 view_off_target = box->view_off_target;
    U64 first_touched = box->first_touched_build_index;

    Rng2F32 rect = box->rect;
    F32 computed_size[Axis2_COUNT];
    F32 computed_rel_position[Axis2_COUNT];
    Vec2F32 view_bounds = box->view_bounds;
    F32 text_scroll_x = box->text_scroll_x;
    F32 text_scroll_y = box->text_scroll_y;
    B32 pointer_chain = box->pointer_chain;

    for(S32 axis = 0; axis < Axis2_COUNT; axis += 1)
    {
        computed_size[axis] = box->computed_size[axis];
        computed_rel_position[axis] = box->computed_rel_position[axis];
    }

    Platform_MemZero(box, sizeof(*box));

    box->hot_t = hot_t;
    box->active_t = active_t;
    box->hover_time = hover_time;
    box->hover_start_time = hover_start_time;
    box->hover_tracked = hover_tracked;
    box->scroll_drag = scroll_drag;
    box->view_off = view_off;
    box->view_off_target = view_off_target;
    box->first_touched_build_index = first_touched ? first_touched : ui->build_index;
    box->last_touched_build_index = ui->build_index;
    box->key = key;

    box->rect = rect;
    box->view_bounds = view_bounds;
    box->text_scroll_x = text_scroll_x;
    box->text_scroll_y = text_scroll_y;
    box->pointer_chain = pointer_chain;
    for(S32 axis = 0; axis < Axis2_COUNT; axis += 1)
    {
        box->computed_size[axis] = computed_size[axis];
        box->computed_rel_position[axis] = computed_rel_position[axis];
    }
}

function B32
UI_BoxIsDisabled(UI_Box *box)
{
    for(UI_Box *p = box; p; p = p->parent)
    {
        if(p->flags & UI_BoxFlag_Disabled)
        {
            return true;
        }
    }

    return false;
}

function B32
UI_BoxContainsPointer(UI_Box *box)
{
    UI_State *ui = &g_ui;

    Rng2F32 rect = box->rect;
    for(UI_Box *p = box->parent; p; p = p->parent)
    {
        if(p->flags & UI_BoxFlag_InternalClip)
        {
            rect = Rng2F32_Intersect(rect, p->rect);
        }
    }

    return Rng2F32_Contains(rect, ui->input.mouse);
}

// geometric hit test for one box (clip-aware). does not know about boxes
// painted above it; UI_PointerOwnerResolve supplies the occlusion gate used by
// UI_BoxMakeFromKey.
function B32
UI_BoxHovered(UI_Box *box)
{
    if(UI_BoxIsDisabled(box))
    {
        return false;
    }

    return UI_BoxContainsPointer(box);
}

function B32
UI_BoxInLayer(UI_Box *box, UI_Box *layer_root)
{
    if(layer_root == null)
    {
        return false;
    }

    for(UI_Box *p = box; p; p = p->parent)
    {
        if(p == layer_root)
        {
            return true;
        }
    }

    return false;
}

function B32
UI_BackgroundOpaque(UI_Background background)
{
    if(background.has_color && background.color.a > 0.01f)
    {
        return true;
    }
    if(background.has_image && background.image.texture &&
       background.image.texture->srv && background.image.tint.a > 0.01f)
    {
        return true;
    }
    return false;
}

// Resolves the topmost painted box under the pointer from the previous frame's
// geometry and build order, then marks that box and its ancestors as the only
// ones allowed to be hovered this frame. Without this, every overlapping box
// reports hover and a panel underneath would receive presses/clicks through the
// panel covering it.
//
// Previous-frame geometry is used because interaction already works against the
// previous layout (see UI_BoxReset): by the time a lower panel is built, a
// higher panel that will cover it has not been built yet, so the current build
// alone cannot know what occludes what.
function void
UI_PointerOwnerResolve(void)
{
    UI_State *ui = &g_ui;

    // clear the chain resolved last frame; every live box was built last frame
    // (UI_Prune removes the rest), so this covers the whole cache.
    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        ui->build_boxes[i]->pointer_chain = false;
    }

    UI_Box *owner = null;
    for(S64 i = (S64)ui->build_box_count - 1; i >= 0; --i)
    {
        UI_Box *box = ui->build_boxes[i];

        // layer roots are viewport-sized and would swallow every frame
        if(box->parent == null) continue;
        if(UI_BoxInLayer(box, ui->tooltip_root)) continue; // tooltips never own input
        if(box->flags & UI_BoxFlag_PointerPassthrough) continue;

        if(UI_BoxContainsPointer(box))
        {
            B32 interactive = (box->flags & (UI_BoxFlag_Clickable |
                                             UI_BoxFlag_CapturePointer |
                                             UI_BoxFlag_Focusable)) != 0;
            B32 opaque = ((box->flags & UI_BoxFlag_InternalDrawBackground) ||
                          (box->flags & UI_BoxFlag_InternalDrawImage)) &&
                         UI_BackgroundOpaque(box->background) &&
                         (box->opacity > 0.01f);

            // Transparent, non-interactive overlays do not own the pointer:
            // keep searching downwards so widgets underneath stay hoverable.
            // A disabled control/surface still occludes; the chain gate below
            // keeps it and its ancestors non-hovered.
            if(interactive || opaque)
            {
                owner = box;
                break;
            }
        }
    }

    ui->pointer_owner = owner;

    B32 captured = false;
    for(UI_Box *box = owner; box; box = box->parent)
    {
        if(box->flags & UI_BoxFlag_PointerPassthrough)
        {
            continue;
        }

        if(box->flags & (UI_BoxFlag_Clickable | UI_BoxFlag_CapturePointer | UI_BoxFlag_Focusable))
        {
            captured = true;
            break;
        }

        if(((box->flags & UI_BoxFlag_InternalDrawBackground) ||
            (box->flags & UI_BoxFlag_InternalDrawImage)) &&
           UI_BackgroundOpaque(box->background) &&
           box->opacity > 0.01f)
        {
            captured = true;
            break;
        }
    }
    ui->pointer_captured = captured;

    // A disabled owner still swallows the pointer, but nothing in its chain
    // (including a clickable parent) may hover or activate through it.
    if(owner && UI_BoxIsDisabled(owner))
    {
        return;
    }

    for(UI_Box *box = owner; box; box = box->parent)
    {
        box->pointer_chain = true;
    }
}

// Whether the UI wants the pointer this frame: the resolved owner or one of
// its ancestors is interactive, or paints an opaque surface. Game code can use
// this instead of rectangle checks to let clicks fall through transparent HUD
// areas (e.g. a grid whose empty cells do not capture the mouse). The result
// is cached during UI_Begin so it stays valid after UI_End/UI_Prune.
function B32
UI_PointerCaptured(void)
{
    return g_ui.pointer_captured;
}

// Whether keyboard input belongs to the UI at the start of a frame: committed
// focus is on a text field. This deliberately depends only on committed state,
// so calling it from builder code is not order-dependent; widgets that need to
// avoid double-consuming an event check event_eaten directly.
function B8
UI_WantsKeyboard(void)
{
    if(UI_KeyMatch(g_ui.focus_key, UI_KeyZero()))
    {
        return false;
    }

    UI_Box *box = UI_CacheLookup(g_ui.focus_key);
    return box != null && (box->flags & UI_BoxFlag_TextInput) != 0;
}

function void
UI_PushBuildBox(UI_Box *box)
{
    UI_State *ui = &g_ui;

    if(ui->build_box_count + 1 > ui->build_box_cap)
    {
        U64 new_cap = ui->build_box_cap * 2;
        UI_Box **new_boxes = PushArray(ui->arena, UI_Box *, new_cap);
        Platform_MemCopy(new_boxes, ui->build_boxes, ui->build_box_count * sizeof(UI_Box *));
        ui->build_boxes = new_boxes;
        ui->build_box_cap = new_cap;
    }

    ui->build_boxes[ui->build_box_count++] = box;
}

//
// STACKS
//

function UI_Box *
UI_TopParent(void)
{
    UI_State *ui = &g_ui;

    if(ui->parent_stack_top < 0)
    {
        return null;
    }

    return ui->parent_stack[ui->parent_stack_top];
}

function UI_Box *
UI_PushParent(UI_Box *box)
{
    UI_State *ui = &g_ui;

    Assertion(ui->parent_stack_top + 1 < UI_STACK_CAP);
    UI_Box *prev = UI_TopParent();
    ui->parent_stack[++ui->parent_stack_top] = box;
    return prev;
}

function UI_Box *
UI_PopParent(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->parent_stack_top >= 0);
    UI_Box *result = ui->parent_stack[ui->parent_stack_top];
    ui->parent_stack_top -= 1;
    return result;
}

function UI_Style *
UI_TopStyle(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->style_stack_top >= 0);
    return &ui->style_stack[ui->style_stack_top];
}

function void
UI_PushStyle(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->style_stack_top + 1 < UI_STACK_CAP);
    if(ui->style_stack_top < 0)
    {
        ui->style_stack[0] = UI_StyleDefault();
        ui->style_stack_top = 0;
        return;
    }

    ui->style_stack[ui->style_stack_top + 1] = ui->style_stack[ui->style_stack_top];
    ui->style_stack_top += 1;
}

function void
UI_PopStyle(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->style_stack_top >= 0);
    ui->style_stack_top -= 1;
}

//
// NEXT-BOX HELPERS
//

function void
UI_NextClear(void)
{
    UI_State *ui = &g_ui;

    Platform_MemZero(&ui->next, sizeof(ui->next));
    ui->next.child_layout_axis = Axis2_COUNT;
    ui->next.layout = UI_Layout_COUNT;
}

// Width / height replace the old UI_SetNextPrefSize(axis, size) pair.
// ui_legacy.h keeps the old spelling for unmigrated call sites.
function void UI_SetNextWidth(UI_Size size)                 { g_ui.next.pref_size[Axis2_X] = size; g_ui.next.has_pref_size[Axis2_X] = true; }
function void UI_SetNextHeight(UI_Size size)                { g_ui.next.pref_size[Axis2_Y] = size; g_ui.next.has_pref_size[Axis2_Y] = true; }

// CSS-like flex options. Overlay stays as a UI extension for stacked layers.
function void
UI_SetNextFlexDirection(UI_FlexDirection direction)
{
    g_ui.next.layout = (direction == UI_FlexDirection_Row) ? UI_Layout_Row : UI_Layout_Column;
}
function void UI_SetNextOverlay(void)                       { g_ui.next.layout = UI_Layout_Overlay; }
function void UI_SetNextJustify(UI_Justify justify)         { g_ui.next.justify = justify; g_ui.next.has_justify = true; }
function void UI_SetNextAlignItems(UI_Align align)          { g_ui.next.align_items = align; g_ui.next.has_align_items = true; }
function void UI_SetNextAlignSelf(UI_Align align)           { g_ui.next.align_self = align; g_ui.next.has_align_self = true; }

function void UI_SetNextFlags(UI_BoxFlags flags)            { g_ui.next.flags |= flags; }
function void
UI_SetNextPad(F32 pad)
{
    g_ui.next.padding = UI_PaddingAll(pad);
    g_ui.next.has_padding = true;
}
function void UI_SetNextPadding(UI_Insets padding)          { g_ui.next.padding = padding; g_ui.next.has_padding = true; }
function void UI_SetNextGap(F32 gap)                        { g_ui.next.child_gap = gap; g_ui.next.has_child_gap = true; }

// Per-side border widths with a single color (colors per side are pending).
function void UI_SetNextBorder(F32 width)         { g_ui.next.border_width = UI_PaddingAll(width); g_ui.next.has_border_width = true; }
function void UI_SetNextBorders(UI_Insets widths) { g_ui.next.border_width = widths; g_ui.next.has_border_width = true; }
function void
UI_SetNextBackground(UI_Background background)
{
    background.image = UI_ImageTintNormalize(background.image);
    g_ui.next.background = background;
    g_ui.next.has_background = true;

    if(background.has_color)
    {
        g_ui.next.flags |= UI_BoxFlag_InternalDrawBackground;
    }
    if(background.has_image)
    {
        g_ui.next.flags |= UI_BoxFlag_InternalDrawImage;
    }
}

function void
UI_SetNextBg(Vec4F32 color)
{
    g_ui.next.background.has_color = true;
    g_ui.next.background.color = color;
    g_ui.next.has_background = true;
    g_ui.next.flags |= UI_BoxFlag_InternalDrawBackground;
}

function void
UI_SetNextCustomDraw(UI_CustomDrawFn *fn, void *user)
{
    g_ui.next.custom_draw = fn;
    g_ui.next.custom_draw_user = user;
}

function void UI_SetNextTextColor(Vec4F32 color)           { g_ui.next.text_color = color; g_ui.next.has_text_color = true; }
function void UI_SetNextBorderColor(Vec4F32 color)         { g_ui.next.border_color = color; g_ui.next.has_border_color = true; }
function void UI_SetNextCornerRadius(F32 radius)          { g_ui.next.corner_radius = radius; g_ui.next.has_corner_radius = true; }
function void
UI_SetNextShadow(F32 offset_y, F32 blur, F32 alpha)
{
    g_ui.next.shadow_offset_y = offset_y;
    g_ui.next.has_shadow_offset_y = true;
    g_ui.next.shadow_blur = blur;
    g_ui.next.has_shadow_blur = true;
    g_ui.next.shadow_alpha = alpha;
    g_ui.next.has_shadow_alpha = true;
    g_ui.next.flags |= UI_BoxFlag_InternalDrawDropShadow;
}
function void UI_SetNextOpacity(F32 opacity)               { g_ui.next.opacity = opacity; g_ui.next.has_opacity = true; }
function void UI_SetNextTextScale(F32 scale)               { g_ui.next.text_scale = scale; g_ui.next.has_text_scale = true; }
function void UI_SetNextTextSize(F32 size)                { g_ui.next.font_size = UI_FontSizeClamp(size); g_ui.next.has_font_size = true; }
function void UI_SetNextFontFace(U32 face)                { g_ui.next.font_face = face; g_ui.next.has_font_face = true; }
function void UI_SetNextTextVAlign(UI_VAlign align)        { g_ui.next.text_valign = align; g_ui.next.has_text_valign = true; }
function void UI_SetNextHoverText(String8 text)       { g_ui.next.hover_text = text; }

function void
UI_SetNextAttach(UI_Attach attach)
{
    g_ui.next.attach = attach;
    g_ui.next.has_attach = true;
    g_ui.next.has_fixed_position = false;
}

function void
UI_SetNextAttachViewport(UI_AnchorPoint self, UI_AnchorPoint parent, Vec2F32 offset)
{
    UI_Attach attach = {};
    attach.self = self;
    attach.parent = parent;
    attach.offset = offset;
    attach.to_viewport = true;
    UI_SetNextAttach(attach);
}

function void
UI_SetNextImage(UI_Image image)
{
    g_ui.next.background.has_image = true;
    g_ui.next.background.image = UI_ImageTintNormalize(image);
    g_ui.next.has_background = true;
    g_ui.next.flags |= UI_BoxFlag_InternalDrawImage;
}

function void
UI_SetNextHoverTextF(char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    g_ui.next.hover_text = String8_FormatV(g_ui.frame_arena, fmt, args);
    va_end(args);
}

function void
UI_SetNextViewSize(Vec2F32 size)
{
    g_ui.next.has_view_size = true;
    g_ui.next.view_size = size;
}

function void
UI_SetNextFixedPos(Vec2F32 p)
{
    g_ui.next.has_fixed_position = true;
    g_ui.next.fixed_position = p;
    g_ui.next.has_attach = false;
}

//
// BOX CONSTRUCTION
//

// Reserve a gutter in the scroll box's own padding for each scroll axis that
// currently overflows. This runs before the children are built so build-time
// width queries (wrapped hints/alerts) and the deferred layout of this frame
// both see the reduced content box.
function void
UI_BoxReserveScrollbarGutter(UI_Box *box)
{
    if(!(box->flags & UI_BoxFlag_InternalScrollbarGutter))
    {
        return;
    }

    F32 gutter = UI_Em(g_ui_scrollbar_thickness_em) + UI_Em(g_ui_scrollbar_margin_em) +
                 UI_Em(g_ui_scrollbar_gutter_gap_em);
    UI_Insets base_padding = box->padding;

    for(S32 axis = Axis2_X; axis < Axis2_COUNT; axis += 1)
    {
        if(!(box->flags & (UI_BoxFlag_InternalScrollX << axis)))
        {
            continue;
        }

        F32 pad_start = (axis == Axis2_X) ? base_padding.l + box->border_width.l : base_padding.t + box->border_width.t;
        F32 pad_end = (axis == Axis2_X) ? base_padding.r + box->border_width.r : base_padding.b + box->border_width.b;
        F32 view = box->computed_size[axis] - pad_start - pad_end;
        F32 total = box->view_bounds.v[axis];

        if(view <= 0.0f || total - view <= 0.5f)
        {
            continue;
        }

        if(axis == Axis2_Y)
        {
            box->padding.r += gutter;
        }
        else
        {
            box->padding.b += gutter;
        }
    }
}

function UI_Box *
UI_BoxMakeFromKey(UI_BoxFlags flags, UI_Key key)
{
    UI_State *ui = &g_ui;
    UI_Box *parent = UI_TopParent();
    UI_Style *style = UI_TopStyle();

    Assertion(parent != null);

    //- cache lookup
    UI_Box *box = UI_CacheLookup(key);
    if(box)
    {
        // two boxes in the same frame with the same key: builder bug (a label
        // used twice, or two separators with the same id...)
        if(box->last_touched_build_index == ui->build_index)
        {
            ui->key_collisions += 1;
            printf("UI: duplicate box key %llx (collisions=%llu)\n",
                   (unsigned long long)key.v,
                   (unsigned long long)ui->key_collisions);
        }

        Assertion(box->last_touched_build_index != ui->build_index);
    }
    else
    {
        box = UI_BoxAlloc();
        UI_CacheInsert(key, box);
    }

    UI_BoxReset(box, key);

    //- tree
    box->parent = parent;
    DLL_PushBack(parent->first, parent->last, box);
    parent->child_count += 1;

    //- equipment
    box->flags = flags | style->extra_flags | ui->next.flags;
    box->pref_size[Axis2_X] = ui->next.has_pref_size[Axis2_X] ? ui->next.pref_size[Axis2_X] : style->pref_size[Axis2_X];
    box->pref_size[Axis2_Y] = ui->next.has_pref_size[Axis2_Y] ? ui->next.pref_size[Axis2_Y] : style->pref_size[Axis2_Y];
    box->layout = ui->next.layout != UI_Layout_COUNT ? ui->next.layout : style->layout;
    box->child_layout_axis = (box->layout == UI_Layout_Row) ? Axis2_X : Axis2_Y;
    box->padding = ui->next.has_padding ? ui->next.padding : style->padding;

    B32 style_border = UI_InsetsHasPositive(style->border_width);
    box->border_width = ui->next.has_border_width ? ui->next.border_width : style->border_width;
    if(UI_InsetsHasPositive(box->border_width))
    {
        box->flags |= UI_BoxFlag_InternalDrawBorder;
    }
    else if(ui->next.has_border_width)
    {
        box->flags &= ~UI_BoxFlag_InternalDrawBorder;
    }
    else if(!style_border && (box->flags & UI_BoxFlag_InternalDrawBorder))
    {
        // Legacy DrawBorder bit: keep its old 1px meaning when no explicit
        // border width was supplied.
        box->border_width = UI_PaddingAll(1.0f);
    }

    box->child_gap = ui->next.has_child_gap ? ui->next.child_gap : style->child_gap;
    box->opacity = ui->next.has_opacity ? ui->next.opacity : style->opacity;
    box->text_scale = ui->next.has_text_scale ? ui->next.text_scale : style->text_scale;
    box->font_size = ui->next.has_font_size ? ui->next.font_size : style->font_size;
    box->font_face = ui->next.has_font_face ? ui->next.font_face : style->font_face;
    box->font = UI_FontAtSizeFace(ui->font_atlas, box->font_face, box->font_size);
    UI_BoxReserveScrollbarGutter(box);
    box->text_valign = ui->next.has_text_valign ? ui->next.text_valign : style->text_valign;
    box->fixed_position = ui->next.fixed_position;
    box->has_attach = (B8)ui->next.has_attach;
    box->attach = ui->next.attach;
    box->background = ui->next.has_background
                          ? ui->next.background
                          : UI_BackgroundColor(style->bg);
    box->custom_draw = ui->next.custom_draw;
    box->custom_draw_user = ui->next.custom_draw_user;
    box->text_color = ui->next.has_text_color ? ui->next.text_color : style->text_color;
    box->border_color = ui->next.has_border_color ? ui->next.border_color : style->border_color;
    box->corner_radius = ui->next.has_corner_radius ? ui->next.corner_radius : style->corner_radius;
    box->shadow_blur = ui->next.has_shadow_blur ? ui->next.shadow_blur : 14.0f;
    box->shadow_offset_y = ui->next.has_shadow_offset_y ? ui->next.shadow_offset_y : 4.0f;
    box->shadow_alpha = ui->next.has_shadow_alpha ? ui->next.shadow_alpha : 0.30f;
    box->text_align = style->text_align;
    box->hover_text = ui->next.hover_text.len > 0
                          ? String8_CloneZ(ui->frame_arena, ui->next.hover_text)
                          : ui->next.hover_text;
    box->has_view_size = ui->next.has_view_size;
    box->view_size = ui->next.view_size;

    for(S32 axis = 0; axis < Axis2_COUNT; axis += 1)
    {
        box->child_align[axis] = ui->next.has_align[axis] ? ui->next.align[axis] : style->child_align[axis];
        box->self_align[axis] = ui->next.has_self_align[axis] ? ui->next.self_align[axis] : UI_Align_Start;
    }

    //- terse conveniences
    if(box->flags & UI_BoxFlag_InternalLayoutRow)
    {
        box->layout = UI_Layout_Row;
        box->child_layout_axis = Axis2_X;
    }
    if(box->flags & UI_BoxFlag_InternalTextCenter) box->text_align = UI_TextAlign_Center;
    if(box->flags & UI_BoxFlag_InternalTextRight) box->text_align = UI_TextAlign_Right;

    //- CSS-like justify / align properties (overlay stays per-axis/self-align)
    box->justify = ui->next.has_justify ? ui->next.justify : style->justify;
    if(box->layout != UI_Layout_Overlay)
    {
        Axis2 main_axis = box->child_layout_axis;
        Axis2 cross_axis = (main_axis == Axis2_X) ? Axis2_Y : Axis2_X;

        // Unmigrated per-axis UI_SetNextAlign()/scoped UI_AlignX/Y still map
        // onto justify when they target the main axis.
        if(!ui->next.has_justify)
        {
            if(ui->next.has_align[main_axis])
            {
                box->justify = UI_JustifyFromAlign(ui->next.align[main_axis]);
            }
            else if(style->justify == UI_Justify_Start && style->child_align[main_axis] != UI_Align_Start)
            {
                box->justify = UI_JustifyFromAlign(style->child_align[main_axis]);
            }
        }

        if(ui->next.has_align_items)
        {
            box->child_align[cross_axis] = ui->next.align_items;
        }

        if(ui->next.has_align_self)
        {
            if(parent->layout == UI_Layout_Overlay)
            {
                box->self_align[Axis2_X] = ui->next.align_self;
                box->self_align[Axis2_Y] = ui->next.align_self;
            }
            else
            {
                Axis2 parent_cross = (parent->child_layout_axis == Axis2_X) ? Axis2_Y : Axis2_X;
                box->self_align[parent_cross] = ui->next.align_self;
            }
        }
    }
    else if(ui->next.has_align_self)
    {
        box->self_align[Axis2_X] = ui->next.align_self;
        box->self_align[Axis2_Y] = ui->next.align_self;
    }

    UI_NextClear();
    UI_PushBuildBox(box);

    box->hovered = box->pointer_chain && UI_BoxHovered(box);

    // Tooltip timing follows wall-clock time, not accumulated frame dt, so
    // sparse event-driven frames do not stretch the hover delay.
    if(box->hovered)
    {
        if(!box->hover_tracked)
        {
            box->hover_start_time = ui->time;
            box->hover_tracked = true;
        }
        box->hover_time = ui->time - box->hover_start_time;
    }
    else
    {
        box->hover_time = 0.0f;
        box->hover_tracked = false;
    }

    //- remember the topmost hovered box (build order == paint order) so hover
    //  text can be resolved after the whole tree has been built.
    if(box->hovered && ui->tooltip_build_depth == 0)
    {
        ui->top_hover_box = box;
    }

    if(ui->popup_depth > 0 && box->hovered)
    {
        ui->popup_hovered = true;
    }

    return box;
}

function UI_Box *
UI_BoxMake(UI_BoxFlags flags, String8 string)
{
    UI_State *ui = &g_ui;
    UI_Box *parent = UI_TopParent();

    Assertion(parent != null);

    //- key
    UI_Key seed = parent ? parent->key : UI_KeyZero();
    UI_Key key;

    if(string.len != 0)
    {
        key = UI_KeyFromString(seed, string);
    }
    else
    {
        // keyless boxes (spacers, anonymous containers) still need stable keys.
        // NOTE: these are keyed by sibling index, so inserting/removing
        // anonymous siblings conditionally shifts their identity. Anything that
        // needs to keep state across frames should carry a real label (or a
        // '##name' suffix).
        String8 synthetic = String8_Format(ui->frame_arena, "##box_%llu", parent ? parent->child_count : 0);
        key = UI_KeyFromString(seed, synthetic);
    }

    UI_Box *box = UI_BoxMakeFromKey(flags, key);
    box->string = String8_CloneZ(ui->frame_arena, string);

    return box;
}

function UI_Box *
UI_BoxMakeFV(UI_BoxFlags flags, char *fmt, va_list args)
{
    String8 string = String8_FormatV(g_ui.frame_arena, fmt, args);
    return UI_BoxMake(flags, string);
}

function UI_Box *
UI_BoxMakeF(UI_BoxFlags flags, char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    UI_Box *result = UI_BoxMakeFV(flags, fmt, args);
    va_end(args);
    return result;
}

//
// INTERACTION
//

function UI_Signal
UI_SignalFromBox(UI_Box *box)
{
    UI_State *ui = &g_ui;

    UI_Signal sig = {};
    sig.box = box;
    sig.mouse = ui->input.mouse;
    sig.drag_delta = Vec2F32_Sub(ui->input.mouse, ui->drag_start);

    B32 over = box->hovered;

    // while a dropdown is open, only it (and its trigger) may consume input;
    // after clicking outside, the rest of that click is swallowed too.
    // Menu-bar triggers stay live while a menu-bar dropdown is open so
    // hovering/clicking another menu switches the dropdown.
    B32 menu_bar_trigger = (box->flags & UI_BoxFlag_MenuBarTrigger) != 0;
    B32 menu_bar_switch_allowed = menu_bar_trigger &&
                                  !UI_KeyMatch(ui->menu_bar_popup_key, UI_KeyZero());
    B32 blocked = ui->suppress_input ||
                  (ui->popup_open &&
                   ui->popup_depth == 0 &&
                   !UI_KeyMatch(box->key, ui->open_popup_key) &&
                   !menu_bar_switch_allowed);

    if(over)
    {
        sig.f |= UI_SignalFlag_MouseOver;
    }

    //- hot: last-built hovered clickable box wins, which matches paint order
    if(!blocked && over && (box->flags & UI_BoxFlag_Clickable))
    {
        ui->next_hot_key = box->key;
    }

    //- flags reported from persistent interaction state
    if(UI_KeyMatch(box->key, ui->hot_key))    sig.f |= UI_SignalFlag_Hot;
    if(UI_KeyMatch(box->key, ui->active_key)) sig.f |= UI_SignalFlag_Active;

    if(blocked)
    {
        return sig;
    }

    if(box->flags & UI_BoxFlag_Disabled)
    {
        return sig;
    }

    if(UI_KeyMatch(box->key, ui->active_key) && ui->input.left_down)
    {
        sig.f |= UI_SignalFlag_Dragging;
    }

    if(UI_KeyMatch(box->key, ui->focus_key))
    {
        sig.f |= UI_SignalFlag_Focused;

        // keyboard activation behaves like a click only in accessibility mode
        // (text inputs handle their own keys, so they are excluded)
        B8 open_popup = !UI_KeyMatch(ui->open_popup_key, UI_KeyZero());
        B8 is_menu_bar_trigger = (box->flags & UI_BoxFlag_MenuBarTrigger) != 0;
        B8 trigger_accept_suppressed = is_menu_bar_trigger && open_popup;
        B8 keyboard_activate = (box->flags & UI_BoxFlag_Focusable) &&
                               !(box->flags & UI_BoxFlag_TextInput) &&
                               ui->accessibility_mode &&
                               ui->input.accept_pressed &&
                               !trigger_accept_suppressed;
        if(keyboard_activate)
        {
            sig.f |= UI_SignalFlag_Pressed | UI_SignalFlag_Clicked;
            ui->accept_eaten = true;
        }
    }

    if(over && ui->input.left_pressed)
    {
        sig.f |= UI_SignalFlag_Pressed;

        B8 focus_on_click = (box->flags & UI_BoxFlag_FocusOnClick) != 0;
        if(focus_on_click)
        {
            UI_FocusSet(box->key);
        }
    }

    if(UI_KeyMatch(box->key, ui->active_key) && ui->input.left_released)
    {
        sig.f |= UI_SignalFlag_Released;
        if(over)
        {
            sig.f |= UI_SignalFlag_Clicked;
        }
    }
    else if(over && ui->input.left_pressed && ui->input.left_released &&
            (box->flags & UI_BoxFlag_Clickable))
    {
        // press and release arrived in the same frame (fast click / synthetic
        // input): there was never a frame with active_key == box->key.
        sig.f |= UI_SignalFlag_Released | UI_SignalFlag_Clicked;
    }

    if(over && ui->input.right_pressed)
    {
        sig.f |= UI_SignalFlag_RightClicked;
    }

    if(over && ui->input.middle_pressed)
    {
        sig.f |= UI_SignalFlag_MiddleClicked;
    }

    return sig;
}

//
// AUTOLAYOUT
//

function F32
UI_PadStart(UI_Box *box, Axis2 axis)
{
    F32 border = (axis == Axis2_X) ? box->border_width.l : box->border_width.t;
    F32 padding = (axis == Axis2_X) ? box->padding.l : box->padding.t;
    return border + padding;
}

function F32
UI_PadEnd(UI_Box *box, Axis2 axis)
{
    F32 border = (axis == Axis2_X) ? box->border_width.r : box->border_width.b;
    F32 padding = (axis == Axis2_X) ? box->padding.r : box->padding.b;
    return border + padding;
}

// Content inset = border + padding. Background/border/custom draw still use
// the outer border box; children, text and scroll content use this inset.
function UI_Insets
UI_ContentInset(UI_Box *box)
{
    UI_Insets result;
    result.l = box->padding.l + box->border_width.l;
    result.t = box->padding.t + box->border_width.t;
    result.r = box->padding.r + box->border_width.r;
    result.b = box->padding.b + box->border_width.b;
    return result;
}

function F32
UI_ContentSize(UI_Box *box, Axis2 axis)
{
    return Max(0.0f, box->computed_size[axis] - UI_PadStart(box, axis) - UI_PadEnd(box, axis));
}

function B32
UI_BoxFloatingOn(UI_Box *box, Axis2 axis)
{
    return (box->flags & (UI_BoxFlag_FloatingX << axis)) != 0;
}

function U32
UI_VisibleChildCount(UI_Box *box, Axis2 axis)
{
    U32 count = 0;
    for(UI_Box *child = box->first; child; child = child->next)
    {
        if(UI_BoxFloatingOn(child, axis)) continue;
        count += 1;
    }
    return count;
}

function F32
UI_SizeMinFor(UI_Box *box, Axis2 axis)
{
    UI_Size size = box->pref_size[axis];
    if(size.min >= 0.0f)
    {
        return size.min;
    }
    return size.strictness * box->computed_size[axis];
}

function F32
UI_SizeMaxFor(UI_Box *box, Axis2 axis)
{
    UI_Size size = box->pref_size[axis];
    return size.max >= 0.0f ? size.max : 1.0e30f;
}

function void
UI_ClampComputedSize(UI_Box *box, Axis2 axis)
{
    F32 min = UI_SizeMinFor(box, axis);
    F32 max = UI_SizeMaxFor(box, axis);
    box->computed_size[axis] = Clamp(min, box->computed_size[axis], Max(min, max));
}

function Vec2F32
UI_BoxTextSize(UI_Box *box)
{
    if(!box->text_size_valid)
    {
        Font *font = box->font;
        box->text_size = font ? TT_FontMeasureText(font, UI_DisplayPartFromString(box->string)) : V2(0.0f, 0.0f);
        box->text_size_valid = true;
    }
    return box->text_size;
}

function void
UI_CalcSizesStandalone(UI_Box *box, Axis2 axis)
{
    UI_Size size = box->pref_size[axis];

    switch(size.kind)
    {
        default: break;

        case UI_SizeKind_Pixels:
        {
            box->computed_size[axis] = size.value;
        } break;

        case UI_SizeKind_TextContent:
        {
            Vec2F32 dim = UI_BoxTextSize(box);
            F32 pad = UI_PadStart(box, axis) + UI_PadEnd(box, axis);
            box->computed_size[axis] = (axis == Axis2_X ? dim.x : dim.y) * box->text_scale + size.value + pad;
        } break;

        case UI_SizeKind_Fill:
        {
            box->computed_size[axis] = 0.0f;
        } break;

        case UI_SizeKind_Null:
        {
            if(!box->first && box->string.len > 0)
            {
                Vec2F32 dim = UI_BoxTextSize(box);
                F32 pad = UI_PadStart(box, axis) + UI_PadEnd(box, axis);
                box->computed_size[axis] = (axis == Axis2_X ? dim.x : dim.y) * box->text_scale + pad;
            }
            else
            {
                // containers are resolved by the downwards-dependent pass.
                box->computed_size[axis] = 0.0f;
            }
        } break;
    }

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_CalcSizesStandalone(child, axis);
    }
}

function void
UI_CalcSizesUpwards(UI_Box *box, Axis2 axis)
{
    // NOTE: ParentPct resolves against the nearest ancestor with a fixed size
    // (pixels/text/pct) or the viewport. It runs before containers get their
    // size in the downwards pass, so a UI_Pct inside an auto-sized container
    // resolves against that fixed ancestor (often the viewport), not against
    // the immediate parent. Use Pixels/Fill/ChildrenSum inside auto parents.
    if(box->pref_size[axis].kind == UI_SizeKind_ParentPct)
    {
        UI_Box *fixed_parent = null;
        for(UI_Box *p = box->parent; p; p = p->parent)
        {
            UI_SizeKind kind = p->pref_size[axis].kind;
            if(kind == UI_SizeKind_Pixels ||
               kind == UI_SizeKind_TextContent ||
               kind == UI_SizeKind_ParentPct)
            {
                fixed_parent = p;
                break;
            }
        }

        F32 parent_size = fixed_parent
                              ? UI_ContentSize(fixed_parent, axis)
                              : (axis == Axis2_X ? Rng2F32_Width(g_ui.viewport) : Rng2F32_Height(g_ui.viewport));

        box->computed_size[axis] = parent_size * box->pref_size[axis].value;
    }

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_CalcSizesUpwards(child, axis);
    }
}

function void
UI_CalcSizesDownwards(UI_Box *box, Axis2 axis)
{
    // post-order: children first
    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_CalcSizesDownwards(child, axis);
    }

    B32 children_sum = (box->pref_size[axis].kind == UI_SizeKind_ChildrenSum) ||
                       (box->pref_size[axis].kind == UI_SizeKind_Null && box->first);

    if(children_sum)
    {
        F32 sum = 0.0f;
        U32 visible_count = UI_VisibleChildCount(box, axis);

        if(box->layout == UI_Layout_Overlay)
        {
            for(UI_Box *child = box->first; child; child = child->next)
            {
                if(UI_BoxFloatingOn(child, axis)) continue;
                sum = Max(sum, child->computed_size[axis]);
            }
        }
        else if(axis == box->child_layout_axis)
        {
            for(UI_Box *child = box->first; child; child = child->next)
            {
                if(UI_BoxFloatingOn(child, axis)) continue;
                sum += child->computed_size[axis];
            }

            if(visible_count > 1)
            {
                sum += box->child_gap * (F32)(visible_count - 1);
            }
        }
        else
        {
            for(UI_Box *child = box->first; child; child = child->next)
            {
                if(UI_BoxFloatingOn(child, axis)) continue;
                sum = Max(sum, child->computed_size[axis]);
            }
        }

        box->computed_size[axis] = sum + UI_PadStart(box, axis) + UI_PadEnd(box, axis);
    }
}

function void
UI_ResolveFillChildren(UI_Box *box, Axis2 axis)
{
    U32 fill_count = 0;
    U32 visible_count = UI_VisibleChildCount(box, axis);
    F32 total_weight = 0.0f;
    F32 fixed = 0.0f;

    for(UI_Box *child = box->first; child; child = child->next)
    {
        if(UI_BoxFloatingOn(child, axis)) continue;
        if(child->pref_size[axis].kind == UI_SizeKind_Fill)
        {
            fill_count += 1;
            total_weight += child->pref_size[axis].weight;
            child->flex_assigned = 0.0f;
            child->flex_clamped = false;
        }
        else
        {
            fixed += child->computed_size[axis];
        }
    }

    if(fill_count == 0)
    {
        return;
    }

    if(visible_count > 1)
    {
        fixed += box->child_gap * (F32)(visible_count - 1);
    }

    F32 free = UI_ContentSize(box, axis) - fixed;
    if(free <= 0.0f)
    {
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            if(child->pref_size[axis].kind == UI_SizeKind_Fill)
            {
                child->computed_size[axis] = UI_SizeMinFor(child, axis);
            }
        }
        return;
    }

    F32 remaining = free;

    for(S32 iteration = 0; iteration < 8; iteration += 1)
    {
        F32 active_weight = 0.0f;
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            if(child->pref_size[axis].kind != UI_SizeKind_Fill) continue;
            if(child->flex_clamped) continue;
            active_weight += child->pref_size[axis].weight;
        }

        if(active_weight <= 0.0f)
        {
            break;
        }

        F32 share = remaining / active_weight;
        F32 used = 0.0f;
        B32 clamped_any = false;

        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            UI_Size size = child->pref_size[axis];
            if(size.kind != UI_SizeKind_Fill || child->flex_clamped) continue;

            F32 desired = child->computed_size[axis] + share * size.weight;
            F32 min = UI_SizeMinFor(child, axis);
            F32 max = UI_SizeMaxFor(child, axis);
            F32 clamped = Clamp(min, desired, Max(min, max));
            used += clamped - child->computed_size[axis];
            child->computed_size[axis] = clamped;

            if(clamped != desired)
            {
                child->flex_clamped = true;
                clamped_any = true;
            }
        }

        remaining -= used;

        if(!clamped_any || remaining <= 0.001f)
        {
            break;
        }
    }
}

function void
UI_ResolveFlex(UI_Box *box, Axis2 axis)
{
    if(box->layout == UI_Layout_Overlay)
    {
        F32 content = UI_ContentSize(box, axis);

        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;

            B32 stretch = (child->self_align[axis] == UI_Align_Stretch);
            if(child->pref_size[axis].kind == UI_SizeKind_Fill || stretch)
            {
                F32 min = UI_SizeMinFor(child, axis);
                F32 max = UI_SizeMaxFor(child, axis);
                child->computed_size[axis] = Clamp(min, content, Max(min, max));
            }
        }
    }
    else if(axis == box->child_layout_axis)
    {
        UI_ResolveFillChildren(box, axis);
    }
    else
    {
        F32 content = UI_ContentSize(box, axis);
        B32 stretch = (box->child_align[axis] == UI_Align_Stretch);

        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            if(child->pref_size[axis].kind == UI_SizeKind_Fill || stretch)
            {
                F32 min = UI_SizeMinFor(child, axis);
                F32 max = UI_SizeMaxFor(child, axis);
                child->computed_size[axis] = Clamp(min, content, Max(min, max));
            }
        }
    }

    UI_ClampComputedSize(box, axis);

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_ResolveFlex(child, axis);
    }
}

function void
UI_EnforceConstraints(UI_Box *box, Axis2 axis)
{
    B32 allow_overflow = (box->flags & (UI_BoxFlag_InternalAllowOverflowX << axis)) != 0;
    F32 allowed = UI_ContentSize(box, axis);

    if(box->layout == UI_Layout_Overlay)
    {
        if(!allow_overflow)
        {
            for(UI_Box *child = box->first; child; child = child->next)
            {
                if(UI_BoxFloatingOn(child, axis)) continue;
                F32 min = UI_SizeMinFor(child, axis);
                F32 fixup = Max(0.0f, child->computed_size[axis] - allowed);
                child->computed_size[axis] = Max(min, child->computed_size[axis] - fixup);
            }
        }
    }
    //- children must not exceed the parent's content box on the non-layout axis
    else if(axis != box->child_layout_axis && !allow_overflow)
    {
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            F32 violation = child->computed_size[axis] - allowed;
            F32 fixup = Clamp(0.0f, violation, child->computed_size[axis]);
            if(fixup > 0.0f)
            {
                child->computed_size[axis] -= fixup;
            }
        }
    }

    //- children must fit along the layout axis; shrink proportionally to the
    //  flexible part (size - min) so "strict" boxes keep their size.
    if(axis == box->child_layout_axis && box->layout != UI_Layout_Overlay && !allow_overflow)
    {
        F32 total = 0.0f;
        F32 total_weighted = 0.0f;
        U32 visible_count = UI_VisibleChildCount(box, axis);

        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            total += child->computed_size[axis];
            F32 min = UI_SizeMinFor(child, axis);
            total_weighted += Max(0.0f, child->computed_size[axis] - min);
        }

        if(visible_count > 1)
        {
            total += box->child_gap * (F32)(visible_count - 1);
        }

        F32 violation = total - allowed;
        if(violation > 0.0f && total_weighted > 0.0f)
        {
            F32 fixup_pct = Clamp(0.0f, violation / total_weighted, 1.0f);
            for(UI_Box *child = box->first; child; child = child->next)
            {
                if(UI_BoxFloatingOn(child, axis)) continue;
                F32 min = UI_SizeMinFor(child, axis);
                F32 fixable = Max(0.0f, child->computed_size[axis] - min);
                if(fixable > 0.0f)
                {
                    child->computed_size[axis] -= fixable * fixup_pct;
                }
            }
        }
    }

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_EnforceConstraints(child, axis);
    }
}

function void
UI_PositionRec(UI_Box *box, Axis2 axis)
{
    F32 pad_start = UI_PadStart(box, axis);
    F32 content = UI_ContentSize(box, axis);
    F32 layout_position = pad_start;
    F32 bounds = 0.0f;
    F32 view_off = Floor(box->view_off.v[axis]);

    // table header: follow the body's horizontal scroll one frame behind
    if(axis == Axis2_X)
    {
        view_off += Floor(box->scroll_sync_x);
    }

    U32 visible_count = UI_VisibleChildCount(box, axis);
    F32 content_extent = 0.0f;

    if(box->layout == UI_Layout_Overlay)
    {
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            content_extent = Max(content_extent, child->computed_size[axis]);
        }
    }
    else if(axis == box->child_layout_axis)
    {
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            content_extent += child->computed_size[axis];
        }

        if(visible_count > 1)
        {
            content_extent += box->child_gap * (F32)(visible_count - 1);
        }
    }
    else
    {
        for(UI_Box *child = box->first; child; child = child->next)
        {
            if(UI_BoxFloatingOn(child, axis)) continue;
            content_extent = Max(content_extent, child->computed_size[axis]);
        }
    }

    F32 extra = Max(0.0f, content - content_extent);
    F32 group_offset = 0.0f;
    if(box->layout != UI_Layout_Overlay && axis == box->child_layout_axis)
    {
        group_offset = UI_JustifyFactor(box->justify) * extra;
    }

    for(UI_Box *child = box->first; child; child = child->next)
    {
        B32 floating = UI_BoxFloatingOn(child, axis);

        if(!floating)
        {
            if(box->layout == UI_Layout_Overlay)
            {
                F32 child_extra = Max(0.0f, content - child->computed_size[axis]);
                child->computed_rel_position[axis] = pad_start +
                                                     UI_AlignFactor(child->self_align[axis]) * child_extra;
                bounds = Max(bounds, child->computed_size[axis]);
            }
            else if(axis == box->child_layout_axis)
            {
                child->computed_rel_position[axis] = layout_position + group_offset;
                layout_position += child->computed_size[axis] + box->child_gap;
                bounds = content_extent;
            }
            else
            {
                F32 child_extra = Max(0.0f, content - child->computed_size[axis]);
                child->computed_rel_position[axis] = pad_start +
                                                     UI_AlignFactor(box->child_align[axis]) * child_extra;
                bounds = content_extent;
            }
        }
        else
        {
            child->computed_rel_position[axis] = child->fixed_position.v[axis];
        }

        F32 child_p0;

        if(floating && child->has_attach)
        {
            Rng2F32 attach_parent = child->attach.to_viewport ? g_ui.viewport : box->rect;
            F32 parent_size = (axis == Axis2_X) ? Rng2F32_Width(attach_parent)
                                                : Rng2F32_Height(attach_parent);
            F32 parent_anchor = attach_parent.p0.v[axis] +
                                UI_AnchorFactor(child->attach.parent, axis) * parent_size;
            F32 self_anchor = UI_AnchorFactor(child->attach.self, axis) * child->computed_size[axis];

            child_p0 = parent_anchor - self_anchor + child->attach.offset.v[axis];
            child->computed_rel_position[axis] = child_p0 - box->rect.p0.v[axis];
        }
        else
        {
            F32 skip_view_off = (child->flags & (UI_BoxFlag_SkipViewOffX << axis)) ? 0.0f : view_off;
            child_p0 = box->rect.p0.v[axis] + child->computed_rel_position[axis] - skip_view_off;
        }

        // floating boxes can be pinned to the viewport (tooltips, popups)
        if(child->flags & UI_BoxFlag_KeepOnScreen)
        {
            F32 view_size = (axis == Axis2_X ? Rng2F32_Width(g_ui.viewport) : Rng2F32_Height(g_ui.viewport));
            F32 clamped = Clamp(0.0f, child_p0, Max(0.0f, view_size - child->computed_size[axis]));
            child->computed_rel_position[axis] += clamped - child_p0;
            child_p0 = clamped;
        }

        child->rect.p0.v[axis] = Floor(child_p0);
        // round the far edge up: a box must never end up narrower than its
        // computed size, or text-sized boxes get truncated by a subpixel.
        child->rect.p1.v[axis] = Floor(child->rect.p0.v[axis] + child->computed_size[axis] + 0.999f);
    }

    box->view_bounds.v[axis] = box->has_view_size ? box->view_size.v[axis] : bounds;

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_PositionRec(child, axis);
    }
}

function void
UI_LayoutRoot(UI_Box *root)
{
    root->computed_size[Axis2_X] = Rng2F32_Width(g_ui.viewport);
    root->computed_size[Axis2_Y] = Rng2F32_Height(g_ui.viewport);

    for(S32 axis = Axis2_X; axis < Axis2_COUNT; axis += 1)
    {
        UI_CalcSizesStandalone(root, (Axis2)axis);
        UI_CalcSizesUpwards(root, (Axis2)axis);
        UI_CalcSizesDownwards(root, (Axis2)axis);
        UI_ResolveFlex(root, (Axis2)axis);
        UI_EnforceConstraints(root, (Axis2)axis);
        UI_PositionRec(root, (Axis2)axis);
    }
}

//
// SCROLL / ANIMATION / PRUNE
//

function void
UI_ScrollRequestPush(UI_Box *content, Axis2 axis, F32 target, B8 apply_view)
{
    UI_State *ui = &g_ui;
    if(!content) return;
    if(ui->scroll_request_count >= UI_SCROLL_REQUEST_CAP)
    {
        Assertion(false);
        return;
    }
    UI_ScrollRequest *request = &ui->scroll_requests[ui->scroll_request_count++];
    request->content = content;
    request->axis = axis;
    request->target = target;
    request->apply_view = apply_view;
}

function void
UI_ScrollUpdate(void)
{
    UI_State *ui = &g_ui;

    //- apply scrollbar/page-click requests collected during build first, so
    //  they share this single mutation point with the wheel
    for(U32 i = 0; i < ui->scroll_request_count; i += 1)
    {
        UI_ScrollRequest *request = &ui->scroll_requests[i];
        if(!request->content) continue;
        request->content->view_off_target.v[request->axis] = request->target;
        if(request->apply_view)
        {
            request->content->view_off.v[request->axis] = request->target;
        }
    }
    ui->scroll_request_count = 0;

    //- wheel goes to the topmost scrollable box under the pointer. Hover alone
    //  is not enough: a scrollable box with non-interactive content (e.g. a
    //  list of text rows) never owns the pointer, so the opaque panel behind it
    //  becomes pointer_owner and the list is not in pointer_chain. Use geometry
    //  plus paint order instead: skip a scroll box only when a higher-painted
    //  pointer owner covers it (and the owner is not inside that scroll box).
    if(ui->input.wheel != 0.0f)
    {
        UI_Box *owner = ui->pointer_owner;
        S32 owner_index = -1;
        for(U64 i = 0; i < ui->build_box_count; ++i)
        {
            if(ui->build_boxes[i] == owner)
            {
                owner_index = (S32)i;
                break;
            }
        }

        for(S64 i = (S64)ui->build_box_count - 1; i >= 0; --i)
        {
            UI_Box *box = ui->build_boxes[i];
            if(!(box->flags & UI_BoxFlag_InternalScroll)) continue;
            if(!UI_BoxContainsPointer(box)) continue;

            if(owner_index > (S32)i)
            {
                B32 owner_inside = false;
                for(UI_Box *p = owner; p; p = p->parent)
                {
                    if(p == box)
                    {
                        owner_inside = true;
                        break;
                    }
                }

                if(!owner_inside)
                {
                    continue;
                }
            }

            B32 scroll_x = (box->flags & UI_BoxFlag_InternalScrollX) != 0;
            B32 scroll_y = (box->flags & UI_BoxFlag_InternalScrollY) != 0;
            B32 can_x = scroll_x &&
                        (box->view_bounds.x - UI_ContentSize(box, Axis2_X) > 0.5f);
            B32 can_y = scroll_y &&
                        (box->view_bounds.y - UI_ContentSize(box, Axis2_Y) > 0.5f);

            // a nested box that cannot scroll on either axis must not swallow
            // the wheel: let an outer scrollable ancestor handle it.
            if(!can_x && !can_y)
            {
                continue;
            }

            // Shift selects the horizontal axis when the box can scroll both
            // ways; a horizontal-only box always uses the wheel.
            // Wheel input is applied immediately (target and visible offset
            // together): smoothing it makes quick back-and-forth scrolling
            // lag behind and keep moving the wrong way while the backlog
            // drains. Track-click paging below still eases toward its target.
            if(can_x && (ui->input.shift_down || !can_y))
            {
                F32 max_off = Max(0.0f, box->view_bounds.x - UI_ContentSize(box, Axis2_X));
                box->view_off_target.x = Clamp(0.0f, box->view_off_target.x -
                                                        ui->input.wheel * 48.0f,
                                               max_off);
                box->view_off.x = box->view_off_target.x;
            }
            else if(can_y)
            {
                F32 max_off = Max(0.0f, box->view_bounds.y - UI_ContentSize(box, Axis2_Y));
                box->view_off_target.y = Clamp(0.0f, box->view_off_target.y -
                                                        ui->input.wheel * 48.0f,
                                               max_off);
                box->view_off.y = box->view_off_target.y;
            }
            break;
        }
    }

    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];
        if(!(box->flags & UI_BoxFlag_InternalScroll)) continue;

        if(box->flags & UI_BoxFlag_InternalScrollX)
        {
            F32 max_off = Max(0.0f, box->view_bounds.x - UI_ContentSize(box, Axis2_X));
            box->view_off_target.x = Clamp(0.0f, box->view_off_target.x, max_off);
            box->view_off.x = UI_Approach(box->view_off.x, box->view_off_target.x,
                                          g_ui_scroll_rate, ui->dt);
        }

        if(box->flags & UI_BoxFlag_InternalScrollY)
        {
            F32 max_off = Max(0.0f, box->view_bounds.y - UI_ContentSize(box, Axis2_Y));
            box->view_off_target.y = Clamp(0.0f, box->view_off_target.y, max_off);
            box->view_off.y = UI_Approach(box->view_off.y, box->view_off_target.y,
                                          g_ui_scroll_rate, ui->dt);
        }
    }
}

//
// SCROLLBARS
//

typedef struct UI_ScrollbarGeom
{
    B32 valid;
    Axis2 axis;
    F32 track_len;
    F32 thumb_len;
    F32 thumb_pos;
    F32 max_off;
    Rng2F32 track;
    Rng2F32 thumb;
} UI_ScrollbarGeom;

// Geometry is derived from the bar's rect and its parent's current scroll
// state. Interaction reads the previous layout, drawing reads the current one,
// exactly like the rest of the UI.
function UI_ScrollbarGeom
UI_ScrollbarGeomFromBox(UI_Box *bar)
{
    UI_ScrollbarGeom g = {};

    if(bar == null || bar->parent == null)
    {
        return g;
    }

    Axis2 axis;
    if(bar->flags & UI_BoxFlag_InternalScrollbarY)
    {
        axis = Axis2_Y;
    }
    else if(bar->flags & UI_BoxFlag_InternalScrollbarX)
    {
        axis = Axis2_X;
    }
    else
    {
        return g;
    }

    UI_Box *content = bar->parent;
    F32 view = UI_ContentSize(content, axis);
    F32 total = content->view_bounds.v[axis];

    g.axis = axis;
    if(view <= 0.0f || total <= view)
    {
        return g;
    }

    Rng2F32 rect = bar->rect;
    F32 minor = (axis == Axis2_Y) ? Rng2F32_Width(rect) : Rng2F32_Height(rect);
    F32 major = (axis == Axis2_Y) ? Rng2F32_Height(rect) : Rng2F32_Width(rect);
    F32 margin = Min(UI_EmFromFont(bar->font, g_ui_scrollbar_margin_em), Max(0.0f, minor * 0.25f));
    F32 track_len = Max(0.0f, major - margin * 2.0f);

    F32 min_thumb = Min(track_len, UI_EmFromFont(bar->font, g_ui_scrollbar_min_thumb_em));
    F32 thumb_len = Clamp(min_thumb, track_len * (view / total), track_len);
    F32 max_off = Max(0.0f, total - view);
    F32 t = (max_off > 0.0f) ? Clamp(0.0f, content->view_off.v[axis] / max_off, 1.0f) : 0.0f;
    F32 thumb_pos = t * Max(0.0f, track_len - thumb_len);

    g.valid = true;
    g.track_len = track_len;
    g.thumb_len = thumb_len;
    g.thumb_pos = thumb_pos;
    g.max_off = max_off;

    if(axis == Axis2_Y)
    {
        g.track = Rng2F32_FromXYWH(rect.p0.x + margin, rect.p0.y + margin,
                                  Max(0.0f, minor - margin * 2.0f), track_len);
        g.thumb = Rng2F32_FromXYWH(g.track.p0.x, g.track.p0.y + thumb_pos,
                                  Rng2F32_Width(g.track), thumb_len);
    }
    else
    {
        g.track = Rng2F32_FromXYWH(rect.p0.x + margin, rect.p0.y + margin,
                                  track_len, Max(0.0f, minor - margin * 2.0f));
        g.thumb = Rng2F32_FromXYWH(g.track.p0.x + thumb_pos, g.track.p0.y,
                                  thumb_len, Rng2F32_Height(g.track));
    }

    return g;
}

function void
UI_ScrollbarThumbDraw(R_DrawList *dl, UI_Box *bar)
{
    UI_ScrollbarGeom g = UI_ScrollbarGeomFromBox(bar);
    if(!g.valid)
    {
        return;
    }

    Vec4F32 color = Vec4F32_Lerp(g_ui_scrollbar_thumb, g_ui_scrollbar_thumb_hot, bar->hot_t);
    color = Vec4F32_Lerp(color, g_ui_scrollbar_thumb_active, bar->active_t);
    R_PushRect(dl, g.thumb, UI_ColorOpacity(color, bar->opacity));
}

function void
UI_ScrollbarHandleInput(UI_Box *bar, UI_Signal sig)
{
    UI_State *ui = &g_ui;
    UI_Box *content = bar->parent;

    if(content == null)
    {
        return;
    }

    UI_ScrollbarGeom g = UI_ScrollbarGeomFromBox(bar);
    if(!g.valid || g.max_off <= 0.0f)
    {
        bar->scroll_drag = false;
        return;
    }

    Axis2 axis = g.axis;

    if(UI_SigPressed(sig))
    {
        B32 on_thumb = Rng2F32_Contains(g.thumb, sig.mouse);
        bar->scroll_drag = on_thumb;

        if(!on_thumb)
        {
            F32 view = content->computed_size[axis];
            F32 dir = (sig.mouse.v[axis] < g.thumb.p0.v[axis]) ? -1.0f : 1.0f;
            F32 target = content->view_off_target.v[axis] + dir * view * 0.9f;
            target = Clamp(0.0f, target, g.max_off);
            UI_ScrollRequestPush(content, axis, target, false);
        }
    }

    if(UI_SigActive(sig) && ui->input.left_down && bar->scroll_drag)
    {
        F32 scrollable = g.track_len - g.thumb_len;
        if(scrollable > 0.5f)
        {
            F32 delta = ui->input.mouse_delta.v[axis] * (g.max_off / scrollable);
            F32 target = Clamp(0.0f, content->view_off_target.v[axis] + delta, g.max_off);
            UI_ScrollRequestPush(content, axis, target, true);
        }
    }

    if(!ui->input.left_down)
    {
        bar->scroll_drag = false;
    }
}

// Builds a scrollbar for one axis of a scrollable box. Call it after the
// scrollable content (as the last child) so painting, hit-testing and the
// anonymous-key ordering all stay correct. If the box has
// UI_BoxFlag_InternalScrollbarGutter, its padding already reserves the bar's strip;
// the floating bar is anchored at the outer edge, inside that gutter.
function void
UI_Scrollbar(UI_Box *scroll_box, Axis2 axis)
{
    Assertion(scroll_box != null);
    Assertion(axis == Axis2_X || axis == Axis2_Y);
    Assertion((scroll_box->flags & (UI_BoxFlag_InternalScrollX << axis)) != 0);

    F32 view = UI_ContentSize(scroll_box, axis);
    F32 total = scroll_box->view_bounds.v[axis];

    if(view <= 0.0f || total - view <= 0.5f)
    {
        return;
    }

    F32 thickness = UI_Em(g_ui_scrollbar_thickness_em);
    F32 margin = UI_Em(g_ui_scrollbar_margin_em);

    Axis2 other = (axis == Axis2_Y) ? Axis2_X : Axis2_Y;
    B32 other_overflow = (scroll_box->flags & (UI_BoxFlag_InternalScrollX << other)) != 0 &&
                         (scroll_box->view_bounds.v[other] - UI_ContentSize(scroll_box, other) > 0.5f);

    F32 x;
    F32 y;
    F32 w;
    F32 h;

    if(axis == Axis2_Y)
    {
        w = thickness;
        h = Max(1.0f, scroll_box->computed_size[Axis2_Y] - margin * 2.0f - (other_overflow ? thickness : 0.0f));
        x = scroll_box->computed_size[Axis2_X] - thickness - margin;
        y = margin;
    }
    else
    {
        w = Max(1.0f, scroll_box->computed_size[Axis2_X] - margin * 2.0f - (other_overflow ? thickness : 0.0f));
        h = thickness;
        x = margin;
        y = scroll_box->computed_size[Axis2_Y] - thickness - margin;
    }

    UI_PushParent(scroll_box);
    {
        UI_SetNextFlags(UI_BoxFlag_Floating |
                        UI_BoxFlag_SkipViewOff |
                        UI_BoxFlag_Clickable |
                        UI_BoxFlag_InternalDrawBackground |
                        (axis == Axis2_Y ? UI_BoxFlag_InternalScrollbarY : UI_BoxFlag_InternalScrollbarX));
        UI_SetNextWidth(UI_Px(w, 1.0f));
        UI_SetNextHeight(UI_Px(h, 1.0f));
        UI_SetNextFixedPos(V2(x, y));
        UI_SetNextPad(0.0f);
        UI_SetNextBg(g_ui_scrollbar_track);

        UI_Box *bar = UI_BoxMake(0, axis == Axis2_Y ? S("###scrollbar_y") : S("###scrollbar_x"));
        UI_Signal sig = UI_SignalFromBox(bar);
        UI_ScrollbarHandleInput(bar, sig);
    }
    UI_PopParent();
}

function void
UI_Animate(void)
{
    UI_State *ui = &g_ui;

    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];

        F32 hot_target = UI_KeyMatch(box->key, ui->hot_key) ? 1.0f : 0.0f;
        F32 active_target = UI_KeyMatch(box->key, ui->active_key) ? 1.0f : 0.0f;

        box->hot_t = UI_Approach(box->hot_t, hot_target, g_ui_hot_rate, ui->dt);
        box->active_t = UI_Approach(box->active_t, active_target, g_ui_active_rate, ui->dt);
    }
}

// Tab / arrows move keyboard focus through focusable boxes, in build order.
function void
UI_FocusUpdate(void)
{
    UI_State *ui = &g_ui;

    // a widget (text input, table, menu) already handled keys this frame: don't
    // also move focus with the same arrow/tab presses.
    if(ui->key_events_eaten > 0)
    {
        return;
    }

    // Focus is trapped while a popup/menu is open: background controls must not
    // steal keyboard focus or show a focus ring underneath the menu.
    UI_Key effective_popup = ui->popup_key_requested ? ui->next_open_popup_key
                                                     : ui->open_popup_key;
    B8 popup_blocks_focus = !UI_KeyMatch(effective_popup, UI_KeyZero());
    if(popup_blocks_focus || ui->menu_kb_mode)
    {
        return;
    }

    if(!ui->input.tab_pressed && !ui->input.nav_prev_pressed && !ui->input.nav_next_pressed)
    {
        return;
    }

    S32 focusable_count = 0;
    S32 current_index = -1;

    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];
        if(!(box->flags & UI_BoxFlag_Focusable)) continue;
        if(box->flags & UI_BoxFlag_Disabled) continue;
        if(UI_KeyMatch(box->key, ui->focus_key)) current_index = focusable_count;
        focusable_count += 1;
    }

    if(focusable_count == 0)
    {
        ui->focus_key = UI_KeyZero();
        ui->next_focus_key = UI_KeyZero();
        ui->focus_requested = false;
        ui->accessibility_mode = false;
        return;
    }

    S32 step = ui->input.nav_prev_pressed ? -1 : 1;
    S32 next_index = 0;

    if(current_index >= 0)
    {
        next_index = current_index + step;
        if(next_index < 0) next_index = focusable_count - 1;
        if(next_index >= focusable_count) next_index = 0;
    }

    S32 seen = 0;
    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];
        if(!(box->flags & UI_BoxFlag_Focusable)) continue;
        if(box->flags & UI_BoxFlag_Disabled) continue;
        if(seen == next_index)
        {
            ui->accessibility_mode = true;
            ui->focus_key = box->key;
            ui->next_focus_key = box->key;
            ui->focus_requested = false;
            break;
        }
        seen += 1;
    }
}

function void
UI_Prune(void)
{
    UI_State *ui = &g_ui;

    // The pointer owner resolved at UI_Begin can stop being built this frame
    // (and is then freed below). Drop it so nothing can read a freed box after
    // UI_End; UI_PointerCaptured() uses the cached pointer_captured bool.
    ui->pointer_owner = null;

    for(U64 slot = 0; slot < ui->table_cap; ++slot)
    {
        UI_CacheEntry *prev = null;
        UI_CacheEntry *entry = ui->table[slot];

        while(entry)
        {
            UI_CacheEntry *next = entry->next;

            if(entry->box->last_touched_build_index != ui->build_index)
            {
                if(prev)
                {
                    prev->next = next;
                }
                else
                {
                    ui->table[slot] = next;
                }

                UI_BoxFree(entry->box);

                entry->next = ui->free_entries;
                ui->free_entries = entry;
            }
            else
            {
                prev = entry;
            }

            entry = next;
        }
    }
}

//
// FRAME
//

function void UI_DebugDump(void);

// a root box is a viewport-sized box with no parent; it is the anchor for a
// whole layer (main UI, popups, tooltips). Layers are painted in order.
function UI_Box *
UI_MakeRoot(UI_Key key, Rng2F32 viewport)
{
    UI_State *ui = &g_ui;

    UI_Box *box = UI_CacheLookup(key);

    if(box)
    {
        Assertion(box->last_touched_build_index != ui->build_index);
    }
    else
    {
        box = UI_BoxAlloc();
        UI_CacheInsert(key, box);
    }

    UI_BoxReset(box, key);

    box->pref_size[Axis2_X] = UI_Px(Rng2F32_Width(viewport), 1.0f);
    box->pref_size[Axis2_Y] = UI_Px(Rng2F32_Height(viewport), 1.0f);
    box->computed_size[Axis2_X] = Rng2F32_Width(viewport);
    box->computed_size[Axis2_Y] = Rng2F32_Height(viewport);
    box->rect = viewport;
    box->child_layout_axis = Axis2_Y;
    box->layout = UI_Layout_Column;
    box->justify = UI_Justify_Start;
    box->padding = UI_PaddingAll(0.0f);
    box->border_width = UI_PaddingAll(0.0f);
    box->child_gap = 0.0f;
    box->opacity = 1.0f;
    box->text_scale = 1.0f;
    box->font_size = ui->default_font_size ? ui->default_font_size : g_ui_default_font_size;
    box->font_face = 0;
    box->font = UI_FontAtSizeFace(ui->font_atlas, 0, box->font_size);
    box->text_valign = UI_VAlign_Center;
    for(S32 axis = 0; axis < Axis2_COUNT; axis += 1)
    {
        box->child_align[axis] = UI_Align_Start;
        box->self_align[axis] = UI_Align_Start;
    }
    box->background = UI_BackgroundColor(V4(0.0f, 0.0f, 0.0f, 0.0f));
    box->text_color = Theme_Text;
    box->border_color = Theme_Line;

    UI_PushBuildBox(box);

    return box;
}

function void
UI_Begin(Font_Atlas *font_atlas, F32 default_font_size, Rng2F32 viewport, UI_Input input,
         F32 dt_real, F32 dt_anim)
{
    UI_State *ui = &g_ui;

    if(!ui->arena)
    {
        UI_Init();
    }

    ui->build_index += 1;

    // per-frame string storage used by the builder; box display strings point
    // into it until the next UI_Begin.
    Arena_SetPos(ui->frame_arena, 0);

    g_ui_default_font_size = UI_FontSizeClamp(default_font_size);
    ui->default_font_size = g_ui_default_font_size;
    ui->font_atlas = font_atlas;
    ui->viewport = viewport;
    ui->input = input;
    // dt_real drives wall-clock timers (caret, tooltip, double click); dt_anim
    // drives exponential transitions and excludes idle gaps between frames.
    ui->dt_real = (dt_real > 0.0f) ? dt_real : 0.0f;
    ui->dt = Clamp(0.0f, dt_anim, 0.1f);
    ui->time += ui->dt_real;
    ui->anim_active = false;
    ui->caret_next_toggle_s = -1.0f;
    ui->tooltip_pending_s = -1.0f;

    //- resolve occlusion against the previous frame's geometry before this
    //  frame's build replaces the build list.
    UI_PointerOwnerResolve();

    //- keyboard/text events for this frame
    ui->events = input.events;
    ui->event_count = input.event_count > UI_MAX_EVENTS ? UI_MAX_EVENTS : input.event_count;
    for(U32 i = 0; i < ui->event_count; i += 1)
    {
        ui->event_eaten[i] = false;
    }
    ui->key_events_eaten = 0;
    ui->accept_eaten = false;

    ui->next_focus_key = ui->focus_key;
    ui->focus_requested = false;
    ui->next_open_popup_key = ui->open_popup_key;
    ui->popup_key_requested = false;
    ui->next_menu_bar_popup_key = ui->menu_bar_popup_key;
    ui->menu_bar_popup_requested = false;
    ui->scroll_request_count = 0;

    // Menu registries: keep the previous frame's dropdown items for keyboard
    // navigation, then start the current frame's registry from scratch.
    U32 prev_count = ui->menu_entry_count;
    if(prev_count > UI_MENU_MAX_ENTRIES) prev_count = UI_MENU_MAX_ENTRIES;
    ui->menu_entry_count_prev = prev_count;
    for(U32 i = 0; i < prev_count; i += 1)
    {
        ui->menu_entries_prev[i] = ui->menu_entries[i];
    }
    ui->menu_entry_count = 0;
    ui->menu_bar_entry_count = 0;
    ui->menu_bar_menu_building = false;
    ui->menu_build_parent_item_key = UI_KeyZero();
    ui->menu_kb_activate_key = UI_KeyZero();
    ui->menu_kb_select_first_pending = false;
    ui->menu_kb_select_panel_key = UI_KeyZero();
    ui->menu_kb_escape_submenu = false;
    ui->menu_kb_restore_focus = false;
    ui->alt_tap_toggle_request = false;
    ui->request_extra_frame = false;

    if(input.focus_lost)
    {
        ui->focus_key = UI_KeyZero();
        ui->next_focus_key = UI_KeyZero();
        ui->focus_requested = false;
        ui->accessibility_mode = false;
        ui->active_key = UI_KeyZero();
        ui->menu_kb_mode = false;
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_activate_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = false;
        ui->menu_kb_restore_focus = false;
        ui->menu_kb_return_focus_key = UI_KeyZero();
        ui->menu_kb_trigger_key = UI_KeyZero();
        ui->alt_tap_candidate = false;
    }

    // a mouse press switches to pointer mode: blur the previous control. The
    // clicked box re-focuses during build only if it has FocusOnClick.
    if(input.left_pressed)
    {
        ui->focus_key = UI_KeyZero();
        ui->next_focus_key = UI_KeyZero();
        ui->focus_requested = false;
        ui->accessibility_mode = false;
        ui->menu_kb_mode = false;
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_activate_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = false;
        ui->menu_kb_restore_focus = false;
        ui->menu_kb_return_focus_key = UI_KeyZero();
        ui->menu_kb_trigger_key = UI_KeyZero();
        ui->alt_tap_candidate = false;
    }

    // Moving the mouse hands a keyboard-opened menu back to pointer hover/click
    // without marking a keyboard selection.
    B8 mouse_moved = Abs(input.mouse_delta.x) > 0.0f || Abs(input.mouse_delta.y) > 0.0f;
    B8 release_menu_kb_by_mouse = ui->menu_kb_mode && mouse_moved;
    if(release_menu_kb_by_mouse)
    {
        ui->menu_kb_mode = false;
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_activate_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = false;
        ui->menu_kb_restore_focus = false;
        ui->menu_kb_return_focus_key = UI_KeyZero();
        ui->menu_kb_trigger_key = UI_KeyZero();
    }

    // Right/middle clicks also leave keyboard menu mode (without touching the
    // existing right-click focus behavior or the tree context menu).
    if(input.right_pressed || input.middle_pressed)
    {
        ui->menu_kb_mode = false;
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_activate_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = false;
        ui->menu_kb_restore_focus = false;
        ui->menu_kb_return_focus_key = UI_KeyZero();
        ui->menu_kb_trigger_key = UI_KeyZero();
        ui->alt_tap_candidate = false;
    }

    // Alt-tap candidate: a clean Alt press+release without any other key or
    // mouse click in between toggles the keyboard menu mode (handled by
    // UI_MenuBarEnd once the menu bar entries exist).
    if(input.alt_pressed)
    {
        B8 any_mouse_pressed = input.left_pressed || input.right_pressed ||
                               input.middle_pressed;
        ui->alt_tap_candidate = !any_mouse_pressed;
    }
    if(ui->alt_tap_candidate)
    {
        if(input.left_pressed || input.right_pressed || input.middle_pressed)
        {
            ui->alt_tap_candidate = false;
        }
        for(U32 i = 0; i < ui->event_count && ui->alt_tap_candidate; i += 1)
        {
            UI_Event *ev = &ui->events[i];
            B8 other_key = ev->kind == UI_EventKind_Key && ev->key != VK_MENU;
            if(other_key)
            {
                ui->alt_tap_candidate = false;
            }
        }
    }
    B8 clean_alt_release = input.alt_released && ui->alt_tap_candidate;
    if(clean_alt_release)
    {
        ui->alt_tap_toggle_request = true;
        ui->alt_tap_candidate = false;
    }


    ui->next_hot_key = UI_KeyZero();
    ui->build_box_count = 0;
    ui->parent_stack_top = -1;
    ui->style_stack_top = -1;
    ui->top_hover_box = null;
    ui->tooltip_build_depth = 0;
    ui->tooltip_built = false;
    ui->tooltip_seq = 0;

    ui->popup_depth = 0;
    ui->popup_hovered = false;
    ui->popup_built = false;
    ui->popup_open = !UI_KeyMatch(ui->open_popup_key, UI_KeyZero());

    UI_NextClear();
    UI_PushStyle();

    //- layers: main tree, popups, tooltips (painted in that order)
    ui->root = UI_MakeRoot(UI_KeyFromString(UI_KeyZero(), S("###root")), viewport);
    ui->root->flags = UI_BoxFlag_InternalDrawBackground;

    ui->popup_root = UI_MakeRoot(UI_KeyFromString(UI_KeyZero(), S("###popup_root")), viewport);
    ui->tooltip_root = UI_MakeRoot(UI_KeyFromString(UI_KeyZero(), S("###tooltip_root")), viewport);

    UI_PushParent(ui->root);
}

function void
UI_HoverTextFlush(void)
{
    UI_State *ui = &g_ui;

    if(ui->top_hover_box == null) return;
    if(ui->input.left_down || ui->suppress_input) return;
    if(ui->tooltip_built) return; // a manual tooltip already claimed the layer

    //- the hovered box may be a child (e.g. the label inside a button); the
    //  nearest self-or-ancestor that defines hover text owns the tooltip.
    UI_Box *owner = null;
    for(UI_Box *box = ui->top_hover_box; box; box = box->parent)
    {
        if(box == ui->tooltip_root) break;
        if(box->hover_text.len > 0)
        {
            owner = box;
            break;
        }
    }

    if(owner == null)
    {
        return;
    }
    if(owner->hover_time < g_ui_tooltip_delay)
    {
        ui->tooltip_pending_s = g_ui_tooltip_delay - owner->hover_time;
        return;
    }

    ui->tooltip_build_depth += 1;

    UI_PushParent(ui->tooltip_root);
    {
        UI_SetNextFlags(UI_BoxFlag_Floating |
                        UI_BoxFlag_KeepOnScreen |
                        UI_BoxFlag_InternalDrawBackground |
                        UI_BoxFlag_InternalDrawBorder |
                        UI_BoxFlag_InternalDrawDropShadow |
                        UI_BoxFlag_InternalClip);
        UI_SetNextFixedPos(V2(ui->input.mouse.x + UI_Em(0.8f),
                              ui->input.mouse.y + UI_Em(1.0f)));
        UI_SetNextPad(UI_Em(0.3f));
        UI_SetNextBg(Theme_Alpha(Theme_Surface, 0.98f));
        UI_SetNextBorderColor(Theme_Line);
        UI_SetNextCornerRadius(4.0f);
        UI_SetNextShadow(3.0f, 10.0f, 0.20f);

        UI_Box *panel = UI_BoxMakeFromKey(0, UI_KeyFromString(ui->tooltip_root->key, S("###hover_text")));
        UI_PushParent(panel);
        {
            UI_SetNextPad(UI_Em(0.2f));
            UI_Box *label = UI_BoxMakeFromKey(UI_BoxFlag_InternalDrawText,
                                              UI_KeyFromString(panel->key, S("###hover_text_label")));
            label->string = owner->hover_text;
        }
        UI_PopParent();
    }
    UI_PopParent();

    ui->tooltip_build_depth -= 1;
    ui->tooltip_built = true;
}

function void UI_TextBoxScrollUpdate(UI_Box *box);

function void
UI_End(void)
{
    Tele_PushFunc();

    UI_State *ui = &g_ui;

    // builder code must leave the stacks as it found them
    Assertion(ui->parent_stack_top == 0);
    Assertion(ui->style_stack_top == 0);

    UI_ScrollUpdate();
    UI_HoverTextFlush();
    UI_LayoutRoot(ui->root);
    UI_LayoutRoot(ui->popup_root);
    UI_LayoutRoot(ui->tooltip_root);

    // Text-input scroll offsets are baked before draw so UI_Draw stays read-only.
    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];
        B8 is_text_input = (box->flags & UI_BoxFlag_TextInput) != 0;
        if(is_text_input && box->font)
        {
            UI_TextBoxScrollUpdate(box);
        }
    }

    ui->hot_key = ui->next_hot_key;

    if(ui->input.left_pressed && !UI_KeyMatch(ui->hot_key, UI_KeyZero()))
    {
        ui->active_key = ui->hot_key;
        ui->drag_start = ui->input.mouse;
    }

    if(ui->input.left_released)
    {
        ui->active_key = UI_KeyZero();
    }

    //- commit interaction requests recorded during build
    UI_Key popup_before = ui->open_popup_key;
    if(ui->focus_requested)
    {
        ui->focus_key = ui->next_focus_key;
        ui->focus_requested = false;
    }
    if(ui->popup_key_requested)
    {
        ui->open_popup_key = ui->next_open_popup_key;
        if(ui->menu_bar_popup_requested)
        {
            ui->menu_bar_popup_key = ui->next_menu_bar_popup_key;
        }
        else
        {
            ui->menu_bar_popup_key = UI_KeyZero();
        }
        ui->open_submenu_key = UI_KeyZero();
        ui->next_submenu_key = UI_KeyZero();
        ui->popup_key_requested = false;
    }

    //- popup lifetime: escape closes the submenu first, then the popup; a
    //  press outside closes and swallows the rest of that click; a popup that
    //  was not built this frame is gone.
    if(ui->input.cancel_pressed && !ui->menu_kb_escape_submenu)
    {
        B8 has_submenu = !UI_KeyMatch(ui->open_submenu_key, UI_KeyZero());
        if(has_submenu)
        {
            ui->open_submenu_key = UI_KeyZero();
            ui->next_submenu_key = UI_KeyZero();
            ui->request_extra_frame = true;
        }
        else
        {
            ui->open_popup_key = UI_KeyZero();
        }
    }

    if(ui->popup_open && !ui->popup_built)
    {
        ui->open_popup_key = UI_KeyZero();
    }

    if(ui->input.left_pressed &&
       ui->popup_open &&
       !ui->popup_hovered &&
       !UI_KeyMatch(ui->hot_key, ui->open_popup_key))
    {
        ui->open_popup_key = UI_KeyZero();
        ui->suppress_input = true;
    }

    // A context menu also dismisses on a right click outside it. The click
    // itself stays swallowed by the popup layer this frame (same as Esc).
    if(ui->input.right_pressed && ui->popup_open && !ui->popup_hovered)
    {
        ui->open_popup_key = UI_KeyZero();
        ui->open_submenu_key = UI_KeyZero();
    }

    if(!UI_KeyMatch(ui->open_popup_key, ui->menu_bar_popup_key))
    {
        ui->menu_bar_popup_key = UI_KeyZero();
    }

    // A popup that closed after being built this frame still has its boxes in
    // the draw tree; ask for one extra frame so the event-driven loop repaints
    // without it.
    B8 popup_closed_now = !UI_KeyMatch(popup_before, UI_KeyZero()) &&
                          UI_KeyMatch(ui->open_popup_key, UI_KeyZero());
    if(popup_closed_now)
    {
        ui->request_extra_frame = true;
    }

    if(ui->menu_kb_restore_focus)
    {
        UI_Key restore_key = ui->menu_kb_return_focus_key;
        B8 has_restore_key = !UI_KeyMatch(restore_key, UI_KeyZero());
        if(has_restore_key)
        {
            ui->focus_key = restore_key;
            ui->next_focus_key = restore_key;
            ui->focus_requested = false;
            ui->accessibility_mode = true;
        }
        ui->menu_kb_mode = false;
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_activate_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = false;
        ui->menu_kb_select_panel_key = UI_KeyZero();
        ui->menu_kb_restore_focus = false;
        ui->menu_kb_return_focus_key = UI_KeyZero();
        ui->menu_kb_trigger_key = UI_KeyZero();
        ui->request_extra_frame = true;
    }

    ui->menu_kb_activate_key = UI_KeyZero();
    ui->menu_kb_select_first_pending = false;
    ui->menu_kb_select_panel_key = UI_KeyZero();
    ui->menu_bar_menu_building = false;
    ui->menu_build_parent_item_key = UI_KeyZero();

    if(ui->input.left_released || !ui->input.left_down || ui->input.focus_lost)
    {
        // clear on release, but also when the button is no longer held: a
        // focus change can eat the WM_LBUTTONUP and leave this stuck forever.
        ui->suppress_input = false;
    }

    UI_FocusUpdate();
    UI_Animate();

    // Continuous animation detection for the event-driven frame scheduler.
    B32 anim_active = false;
    for(U64 i = 0; i < ui->build_box_count; ++i)
    {
        UI_Box *box = ui->build_boxes[i];
        F32 hot_target = UI_KeyMatch(box->key, ui->hot_key) ? 1.0f : 0.0f;
        F32 active_target = UI_KeyMatch(box->key, ui->active_key) ? 1.0f : 0.0f;
        if(Abs(box->hot_t - hot_target) > 0.002f ||
           Abs(box->active_t - active_target) > 0.002f)
        {
            anim_active = true;
            break;
        }
        if(box->flags & UI_BoxFlag_InternalScroll)
        {
            if(Abs(box->view_off.x - box->view_off_target.x) > 0.05f ||
               Abs(box->view_off.y - box->view_off_target.y) > 0.05f)
            {
                anim_active = true;
                break;
            }
        }
    }
    ui->anim_active = anim_active || ui->request_extra_frame;
    ui->request_extra_frame = false;

    UI_Prune();

    ui->last_box_count = ui->build_box_count;

    if(ui->build_box_count > ui->peak_box_count)
    {
        ui->peak_box_count = ui->build_box_count;
    }

    ui->arena_bytes = ui->arena->pos;

    ui->parent_stack_top = -1;
    ui->style_stack_top = -1;

    Tele_PopFunc();
}

#define UI_WAKE_NEVER_MS 0xFFFFFFFFu

// True while hot/active/scroll animations are still settling (continuous
// frames expected at roughly 60 Hz).
function B32
UI_IsAnimating(void)
{
    return g_ui.anim_active;
}

// Milliseconds until the next UI-driven redraw (animation step, caret blink
// toggle or tooltip delay), or UI_WAKE_NEVER_MS. Call after UI_End().
function U32
UI_NextWakeMs(void)
{
    U32 best = UI_WAKE_NEVER_MS;

    if(g_ui.anim_active)
    {
        best = 16;
    }
    if(g_ui.caret_next_toggle_s >= 0.0f)
    {
        U64 ms = (U64)ceilf(g_ui.caret_next_toggle_s * 1000.0f);
        if(ms < 1) ms = 1;
        if(ms < best) best = (U32)ms;
    }
    if(g_ui.tooltip_pending_s >= 0.0f)
    {
        U64 ms = (U64)ceilf(g_ui.tooltip_pending_s * 1000.0f);
        if(ms < 1) ms = 1;
        if(ms < best) best = (U32)ms;
    }
    return best;
}

function UI_Box *
UI_Root(void)
{
    return g_ui.root;
}

//
// DRAW
//

function void UI_TextBoxDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, Font *font);
function void UI_TextLabelDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Font *font);
function void UI_TextBoxScrollUpdate(UI_Box *box);

// draws an image inside rect using the fit/uv/slice from image. the caller
// supplies the final tint (including opacity/hot effects). shared by box
// backgrounds and, later, canvas world backgrounds.
function void
UI_DrawImageRect(R_DrawList *dl, UI_Image *image, Rng2F32 rect, Rng2F32 clip, Vec4F32 tint,
                 F32 corner_radius)
{
    if(!image)
    {
        return;
    }

    R_Texture *texture = image->texture;
    if(!texture || !texture->srv || tint.a <= 0.0f)
    {
        return;
    }

    Rng2F32 uv = image->uv;
    if(uv.p1.x <= uv.p0.x || uv.p1.y <= uv.p0.y)
    {
        uv = Rng2F32_FromXYWH(0.0f, 0.0f, 1.0f, 1.0f);
    }

    Rng2F32 image_clip = Rng2F32_Intersect(clip, rect);
    if(Rng2F32_IsEmpty(image_clip))
    {
        return;
    }

    R_SetClip(dl, image_clip);

    switch(image->fit)
    {
        case UI_ImageFit_NineSlice:
        {
            R_PushNineSlice(dl, texture, rect, uv, image->slice, tint);
        } break;

        case UI_ImageFit_Contain:
        case UI_ImageFit_Cover:
        {
            F32 src_w = (uv.p1.x - uv.p0.x) * (F32)texture->width;
            F32 src_h = (uv.p1.y - uv.p0.y) * (F32)texture->height;

            if(src_w > 0.0f && src_h > 0.0f)
            {
                F32 scale_x = Rng2F32_Width(rect) / src_w;
                F32 scale_y = Rng2F32_Height(rect) / src_h;
                F32 scale = (image->fit == UI_ImageFit_Contain) ? Min(scale_x, scale_y)
                                                                : Max(scale_x, scale_y);
                F32 w = src_w * scale;
                F32 h = src_h * scale;
                F32 x = rect.p0.x + (Rng2F32_Width(rect) - w) * 0.5f;
                F32 y = rect.p0.y + (Rng2F32_Height(rect) - h) * 0.5f;

                R_PushImageRounded(dl, texture, Rng2F32_FromXYWH(x, y, w, h), uv, tint,
                                   corner_radius);
            }
        } break;

        case UI_ImageFit_Tile:
        {
            F32 src_w = (uv.p1.x - uv.p0.x) * (F32)texture->width;
            F32 src_h = (uv.p1.y - uv.p0.y) * (F32)texture->height;

            if(src_w > 0.0f && src_h > 0.0f)
            {
                F32 step_x = Max(1.0f, src_w);
                F32 step_y = Max(1.0f, src_h);

                for(F32 y = rect.p0.y; y < rect.p1.y; y += step_y)
                {
                    for(F32 x = rect.p0.x; x < rect.p1.x; x += step_x)
                    {
                        Rng2F32 tile = Rng2F32_Make(V2(x, y), V2(Min(x + step_x, rect.p1.x),
                                                                Min(y + step_y, rect.p1.y)));
                        R_PushImage(dl, texture, tile, uv, tint);
                    }
                }
            }
        } break;

        default:
        {
            R_PushImageRounded(dl, texture, rect, uv, tint, corner_radius);
        } break;
    }

    R_SetClip(dl, clip);
}

function void
UI_DrawImageBox(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip)
{
    if(!box->background.has_image)
    {
        return;
    }

    UI_Image *image = &box->background.image;
    Vec4F32 tint = image->tint;
    if(box->flags & UI_BoxFlag_InternalDrawHotEffects)
    {
        tint = Vec4F32_Lerp(tint, V4(1.0f, 1.0f, 1.0f, tint.a), box->hot_t * 0.10f);
    }
    if(box->flags & UI_BoxFlag_InternalDrawActiveEffects)
    {
        tint = Vec4F32_Lerp(tint, V4(0.0f, 0.0f, 0.0f, tint.a), box->active_t * 0.25f);
    }
    tint = UI_ColorOpacity(tint, box->opacity);

    UI_DrawImageRect(dl, image, rect, clip, tint, box->corner_radius);
}

function void
UI_DrawBox(R_DrawList *dl, UI_Box *box, Rng2F32 clip)
{
    Rng2F32 rect = box->rect;
    Rng2F32 child_clip = clip;

    if(box->flags & UI_BoxFlag_InternalClip)
    {
        child_clip = Rng2F32_Intersect(clip, rect);
    }

    if(Rng2F32_IsEmpty(child_clip))
    {
        return;
    }

    R_SetClip(dl, clip);

    //- colors, modulated by interaction animations
    Vec4F32 bg = box->background.has_color
                     ? box->background.color
                     : V4(0.0f, 0.0f, 0.0f, 0.0f);
    if(box->flags & UI_BoxFlag_InternalDrawHotEffects)
    {
        bg = Vec4F32_Lerp(bg, V4(1.0f, 1.0f, 1.0f, bg.a), box->hot_t * 0.10f);
    }
    if(box->flags & UI_BoxFlag_InternalDrawActiveEffects)
    {
        bg = Vec4F32_Lerp(bg, V4(0.0f, 0.0f, 0.0f, bg.a), box->active_t * 0.25f);
    }
    bg = UI_ColorOpacity(bg, box->opacity);

    //- drop shadow (outside the box's own clip, but inside the parent's)
    if(box->flags & UI_BoxFlag_InternalDrawDropShadow)
    {
        R_SetClip(dl, clip);
        Vec4F32 shadow_color = UI_ColorOpacity(V4(0.0f, 0.0f, 0.0f, box->shadow_alpha), box->opacity);
        R_PushSoftShadow(dl, rect, box->corner_radius, box->shadow_offset_y, box->shadow_blur,
                         shadow_color);
    }

    R_SetClip(dl, child_clip);

    //- background
    if((box->flags & UI_BoxFlag_InternalDrawBackground) && box->background.has_color)
    {
        if(box->corner_radius > 0.0f)
        {
            R_PushRoundRect(dl, rect, box->corner_radius, bg);
        }
        else
        {
            R_PushRect(dl, rect, bg);
        }
    }

    //- image (icons, nine-slice panels, sprites, box background images)
    if((box->flags & UI_BoxFlag_InternalDrawImage) && box->background.has_image)
    {
        UI_DrawImageBox(dl, box, rect, child_clip);
    }

    //- custom drawing (gradients, handles, canvas content, ...)
    if(box->custom_draw)
    {
        R_SetClip(dl, child_clip);
        box->custom_draw(dl, box, rect, child_clip, box->custom_draw_user);
        R_SetClip(dl, child_clip);
    }

    //- scrollbar thumb (drawn from the parent's current scroll state)
    if(box->flags & UI_BoxFlag_InternalScrollbar)
    {
        UI_ScrollbarThumbDraw(dl, box);
    }

    //- slider fill + thumb
    if(box->flags & UI_BoxFlag_Slider)
    {
        F32 t = Clamp(0.0f, box->value, 1.0f);
        F32 inset = UI_EmFromFont(box->font, 0.2f);
        Rng2F32 inner = Rng2F32_FromXYWH(rect.p0.x + inset, rect.p0.y + inset,
                                        Rng2F32_Width(rect) - inset * 2.0f,
                                        Rng2F32_Height(rect) - inset * 2.0f);
        R_PushRect(dl, Rng2F32_FromXYWH(inner.p0.x, inner.p0.y,
                                       Rng2F32_Width(inner) * t, Rng2F32_Height(inner)),
                   UI_ColorOpacity(g_ui_accent, box->opacity));

        F32 thumb_half = UI_EmFromFont(box->font, 0.15f);
        F32 thumb_x = inner.p0.x + Rng2F32_Width(inner) * t;
        R_PushRect(dl, Rng2F32_FromXYWH(thumb_x - thumb_half, rect.p0.y + UI_EmFromFont(box->font, 0.1f),
                                       thumb_half * 2.0f,
                                       Rng2F32_Height(rect) - UI_EmFromFont(box->font, 0.2f)),
                   UI_ColorOpacity(Theme_SliderThumb, box->opacity));
    }

    //- checkbox mark
    if(box->flags & UI_BoxFlag_CheckMark && box->value != 0.0f)
    {
        F32 inset = UI_EmFromFont(box->font, 0.2f);
        Rng2F32 inner = Rng2F32_FromXYWH(rect.p0.x + inset, rect.p0.y + inset,
                                        Rng2F32_Width(rect) - inset * 2.0f,
                                        Rng2F32_Height(rect) - inset * 2.0f);
        R_PushRect(dl, inner, UI_ColorOpacity(g_ui_accent, box->opacity));
    }

    //- border (per-side widths, uniform color; mixed widths + radius are
    //  drawn square until the renderer gets a rounded per-side primitive)
    if(box->flags & UI_BoxFlag_InternalDrawBorder)
    {
        Vec4F32 border = UI_ColorOpacity(box->border_color, box->opacity);
        UI_Insets bw = box->border_width;
        if(!UI_InsetsHasPositive(bw))
        {
            bw = UI_PaddingAll(1.0f);
        }

        B32 uniform = bw.l == bw.t && bw.t == bw.r && bw.r == bw.b;
        if(uniform && box->corner_radius > 0.0f)
        {
            R_PushRoundRectOutline(dl, rect, box->corner_radius, bw.l, border);
        }
        else
        {
            F32 w = Rng2F32_Width(rect);
            F32 h = Rng2F32_Height(rect);

            if(bw.t > 0.0f)
            {
                R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, rect.p0.y, w, Min(bw.t, h)), border);
            }
            if(bw.b > 0.0f)
            {
                R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, Max(rect.p0.y, rect.p1.y - bw.b), w,
                                               Min(bw.b, h)), border);
            }

            F32 mid_y = rect.p0.y + Min(bw.t, h);
            F32 mid_h = Max(0.0f, h - bw.t - bw.b);
            if(bw.l > 0.0f && mid_h > 0.0f)
            {
                R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, mid_y, Min(bw.l, w), mid_h), border);
            }
            if(bw.r > 0.0f && mid_h > 0.0f)
            {
                R_PushRect(dl, Rng2F32_FromXYWH(Max(rect.p0.x, rect.p1.x - bw.r), mid_y,
                                               Min(bw.r, w), mid_h), border);
            }
        }
    }

    //- resize grip: three little bars in the bottom-right corner
    if(box->flags & UI_BoxFlag_DrawGrip)
    {
        for(S32 i = 0; i < 3; i += 1)
        {
            F32 bar_width = UI_EmFromFont(box->font, 0.55f) - (F32)i * UI_EmFromFont(box->font, 0.15f);
            R_PushRect(dl,
                       Rng2F32_FromXYWH(rect.p1.x - bar_width - UI_EmFromFont(box->font, 0.05f),
                                       rect.p1.y - UI_EmFromFont(box->font, 0.1f) - (F32)i * UI_EmFromFont(box->font, 0.15f),
                                       bar_width, 1.0f),
                       Theme_Alpha(Theme_Muted, 0.35f * box->opacity));
        }
    }

    //- text
    if(box->flags & UI_BoxFlag_InternalDrawText)
    {
        if((box->flags & UI_BoxFlag_TextInput) && box->font)
        {
            UI_TextBoxDraw(dl, box, rect, child_clip, box->font);
        }
        else
        {
            UI_TextLabelDraw(dl, box, rect, box->font);
        }
    }

    //- children
    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_DrawBox(dl, child, child_clip);
    }

    //- focus ring (keyboard/accessibility focus only; drawn last on the box's
    //  own bounds so it matches the box size and is not hidden by children)
    B8 focus_ring_visible = (g_ui.accessibility_mode ||
                             (box->flags & UI_BoxFlag_FocusRingOnClick) != 0);
    B8 draw_focus_ring = (box->flags & UI_BoxFlag_Focusable) &&
                         UI_KeyMatch(box->key, g_ui.focus_key) &&
                         focus_ring_visible;
    // A popup/menu hides background focus; only its own layer and the menu-bar
    // triggers keep their ring while it is open.
    B8 popup_open_draw = !UI_KeyMatch(g_ui.open_popup_key, UI_KeyZero());
    B8 box_in_popup_layer = (B8)UI_BoxInLayer(box, g_ui.popup_root);
    B8 box_is_menu_trigger = (box->flags & UI_BoxFlag_MenuBarTrigger) != 0;
    B8 background_ring_suppressed = popup_open_draw && !box_in_popup_layer && !box_is_menu_trigger;
    if(background_ring_suppressed)
    {
        draw_focus_ring = false;
    }
    if(draw_focus_ring)
    {
        R_SetClip(dl, child_clip);
        Vec4F32 focus_color = UI_ColorOpacity(g_ui_accent, box->opacity);

        if(box->corner_radius > 0.0f)
        {
            R_PushRoundRectOutline(dl, rect, box->corner_radius, 1.0f, focus_color);
        }
        else
        {
            F32 w = Rng2F32_Width(rect);
            F32 h = Rng2F32_Height(rect);
            R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, rect.p0.y, w, 1.0f), focus_color);
            R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, rect.p1.y - 1.0f, w, 1.0f), focus_color);
            R_PushRect(dl, Rng2F32_FromXYWH(rect.p0.x, rect.p0.y, 1.0f, h), focus_color);
            R_PushRect(dl, Rng2F32_FromXYWH(rect.p1.x - 1.0f, rect.p0.y, 1.0f, h), focus_color);
        }
    }
}

function void
UI_Draw(R_DrawList *dl)
{
    Tele_PushFunc();

    UI_DrawBox(dl, g_ui.root, g_ui.viewport);
    UI_DrawBox(dl, g_ui.popup_root, g_ui.viewport);
    UI_DrawBox(dl, g_ui.tooltip_root, g_ui.viewport);

    Tele_PopFunc();
}

function void
UI_Shutdown(void)
{
    // idempotent: safe on early-exit paths where the UI was never initialized.
    if(g_ui_arena.base)
    {
        Arena_Release(&g_ui_arena);
    }

    if(g_ui_frame_arena.base)
    {
        Arena_Release(&g_ui_frame_arena);
    }

    // do not leave g_ui pointing at freed arenas: a later UI_Begin must
    // re-initialize instead of using released memory. zero the whole state so
    // free lists and build arrays from the old arena never survive.
    Platform_MemZero(&g_ui, sizeof(g_ui));
}

//
// DEBUG
//

function void
UI_DebugDumpRec(UI_Box *box, S32 depth)
{
    printf("%*s[%llu] rect=(%.1f,%.1f)-(%.1f,%.1f) size=(%.1f,%.1f) flags=%llx children=%llu\n",
           depth * 2, "",
           (unsigned long long)box->key.v,
           box->rect.p0.x, box->rect.p0.y, box->rect.p1.x, box->rect.p1.y,
           box->computed_size[Axis2_X], box->computed_size[Axis2_Y],
           (unsigned long long)box->flags,
           (unsigned long long)box->child_count);

    for(UI_Box *child = box->first; child; child = child->next)
    {
        UI_DebugDumpRec(child, depth + 1);
    }
}

function void
UI_DebugDump(void)
{
    printf("--- ui dump (build %llu, boxes %llu) ---\n",
           (unsigned long long)g_ui.build_index,
           (unsigned long long)g_ui.build_box_count);

    printf("main:\n");
    UI_DebugDumpRec(g_ui.root, 1);

    if(g_ui.popup_root->first)
    {
        printf("popups:\n");
        UI_DebugDumpRec(g_ui.popup_root, 1);
    }

    if(g_ui.tooltip_root->first)
    {
        printf("tooltips:\n");
        UI_DebugDumpRec(g_ui.tooltip_root, 1);
    }

    fflush(stdout);
}

//
// COMMON CASE HELPERS
//
// "button" is not a widget kind here: it is a very common feature combination.
//

function UI_Signal
UI_Button(String8 label)
{
    UI_SetNextWidth(UI_TextContent(0.0f, 0.0f));
    UI_SetNextHeight(UI_EmSize(1.5f, 0.0f));
    UI_SetNextPad(UI_Em(0.45f));

    UI_Box *box = UI_BoxMake(UI_BoxFlag_Clickable |
                             UI_BoxFlag_Focusable |
                             UI_BoxFlag_InternalDrawBackground |
                             UI_BoxFlag_InternalDrawBorder |
                             UI_BoxFlag_InternalDrawText |
                             UI_BoxFlag_InternalDrawHotEffects |
                             UI_BoxFlag_InternalDrawActiveEffects |
                             UI_BoxFlag_InternalTextCenter,
                             label);

    return UI_SignalFromBox(box);
}

function UI_Signal
UI_Text(String8 text)
{
    UI_Box *box = UI_BoxMake(UI_BoxFlag_InternalDrawText, text);
    return UI_SignalFromBox(box);
}

function UI_Signal
UI_Spacer(F32 width, F32 height)
{
    UI_SetNextWidth(UI_Px(width, 0.0f));
    UI_SetNextHeight(UI_Px(height, 0.0f));
    UI_SetNextPad(0.0f);
    UI_Box *box = UI_BoxMake(0, S(""));
    return UI_SignalFromBox(box);
}

// Generic textured image. Use UI_SetNextWidth/UI_SetNextHeight/UI_SetNextImage before calling
// it if the box needs a specific size or a nine-slice/tint.
function UI_Signal
UI_ImageBox(R_Texture *texture, Rng2F32 uv, UI_ImageFit fit)
{
    UI_SetNextImage(UI_ImageMake(texture, uv, V4(1.0f, 1.0f, 1.0f, 1.0f), fit));
    UI_SetNextPad(0.0f);
    UI_Box *box = UI_BoxMake(UI_BoxFlag_InternalDrawImage, S(""));
    return UI_SignalFromBox(box);
}

function UI_Signal
UI_Checkbox(B32 *value, String8 label)
{
    Assertion(value != null);

    UI_SetNextHeight(UI_EmSize(1.3f, 1.0f));
    UI_SetNextPad(0.0f);

    UI_Box *row = UI_BoxMake(UI_BoxFlag_Clickable |
                             UI_BoxFlag_Focusable |
                             UI_BoxFlag_InternalLayoutRow |
                             UI_BoxFlag_InternalDrawHotEffects,
                             S(""));
    UI_Signal sig = UI_SignalFromBox(row);

    if(value && UI_SigClicked(sig))
    {
        *value = !*value;
    }

    UI_PushParent(row);
    {
        UI_SetNextWidth(UI_EmSize(0.8f, 1.0f));
        UI_SetNextHeight(UI_EmSize(0.8f, 1.0f));
        UI_SetNextFlags(UI_BoxFlag_FloatingY);
        UI_SetNextFixedPos(V2(0.0f, UI_Em(0.25f)));
        UI_SetNextPad(0.0f);

        UI_Box *mark = UI_BoxMake(UI_BoxFlag_InternalDrawBackground |
                                  UI_BoxFlag_InternalDrawBorder |
                                  UI_BoxFlag_CheckMark,
                                  S("##check"));
        mark->value = (value && *value) ? 1.0f : 0.0f;
        mark->padding = UI_PaddingAll(0.0f);

        UI_SetNextHeight(UI_EmSize(1.3f, 1.0f));
        UI_SetNextPad(UI_Em(0.3f));
        UI_BoxMake(UI_BoxFlag_InternalDrawText | UI_BoxFlag_InternalTextCenter, label);
    }
    UI_PopParent();

    return sig;
}

function UI_Signal
UI_Slider(F32 *value, F32 vmin, F32 vmax, String8 label)
{
    Assertion(value != null);

    UI_SetNextWidth(UI_EmSize(8.0f, 0.0f));
    UI_SetNextHeight(UI_EmSize(1.1f, 0.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextBg(Theme_SliderTrack);

    UI_Box *box = UI_BoxMake(UI_BoxFlag_Clickable |
                             UI_BoxFlag_Focusable |
                             UI_BoxFlag_FocusOnClick |
                             UI_BoxFlag_InternalDrawBackground |
                             UI_BoxFlag_InternalDrawBorder |
                             UI_BoxFlag_Slider |
                             UI_BoxFlag_InternalDrawHotEffects |
                             UI_BoxFlag_InternalDrawActiveEffects,
                             label);

    UI_Signal sig = UI_SignalFromBox(box);

    // Uses the previous frame's rect on purpose (see the articles: interaction
    // geometry is one frame behind, rendering is not). Keyboard accept is not a
    // mouse press and must not jump the value to the cursor position.
    B32 mouse_press = UI_SigPressed(sig) && g_ui.input.left_pressed && box->hovered;
    if(value && (UI_SigActive(sig) || mouse_press))
    {
        F32 track_x = box->rect.p0.x + 4.0f;
        F32 track_w = Max(1.0f, Rng2F32_Width(box->rect) - 8.0f);
        F32 t = Clamp(0.0f, (sig.mouse.x - track_x) / track_w, 1.0f);
        *value = vmin + (vmax - vmin) * t;
    }

    // keyboard: arrows step, home/end jump (shift = fine step)
    if(value && UI_KeyMatch(box->key, g_ui.focus_key))
    {
        F32 range = vmax - vmin;
        F32 step = range * (g_ui.input.shift_down ? 0.01f : 0.05f);

        for(U32 i = 0; i < g_ui.event_count; i += 1)
        {
            if(g_ui.event_eaten[i]) continue;

            UI_Event *ev = &g_ui.events[i];
            if(ev->kind != UI_EventKind_Key) continue;

            B8 handled = true;
            switch(ev->key)
            {
                case VK_LEFT:  *value -= step; break;
                case VK_RIGHT: *value += step; break;
                case VK_HOME:  *value = vmin;  break;
                case VK_END:   *value = vmax;  break;
                default: handled = false; break;
            }

            if(handled)
            {
                *value = Clamp(vmin, *value, vmax);
                g_ui.event_eaten[i] = true;
                g_ui.key_events_eaten += 1;
            }
        }
    }

    F32 range = vmax - vmin;
    box->value = (value && range != 0.0f) ? Clamp(0.0f, (*value - vmin) / range, 1.0f) : 0.0f;

    return sig;
}

//
// TEXT EDITING
//

typedef struct UI_TextEdit
{
    String8Buffer text;
    String8Buffer original;   // snapshot at focus time, restored with Esc
    U64 cursor;             // byte offset
    U64 mark;               // selection anchor; mark == cursor => no selection
    U64 preferred_column;
    F32 blink_t;
    F32 last_click_time;    // for double-click word selection
    Vec2F32 drag_last;      // last mouse position seen while drag-selecting
    B8 inited;
    B8 was_focused;
    B8 dragging;            // mouse drag-selection in progress
    Arena *arena;           // arena that owns text/original
    U64 generation;         // g_ui_generation when initialized
} UI_TextEdit;

function void
UI_TextUpdatePreferredColumn(UI_TextEdit *edit)
{
    String8 text = String8Buffer_View(&edit->text);
    U64 cursor = edit->cursor > text.len ? text.len : edit->cursor;
    USize line_start = String8_LineStart(text, (USize)cursor);
    edit->preferred_column = String8_ColumnFromOffset(text, line_start, (USize)cursor);
}

function void
UI_TextEditInit(Arena *arena, UI_TextEdit *edit, U32 capacity, String8 initial)
{
    Platform_MemZero(edit, sizeof(*edit));
    edit->text = String8Buffer_Alloc(arena, capacity);
    edit->original = String8Buffer_Alloc(arena, capacity);
    String8Buffer_Set(&edit->text, initial);
    String8Buffer_Copy(&edit->original, &edit->text);
    edit->cursor = edit->mark = edit->text.len;
    edit->arena = arena;
    edit->generation = g_ui_generation;
    edit->inited = true;
    UI_TextUpdatePreferredColumn(edit);
}

function B8
UI_TextHasSelection(UI_TextEdit *edit)
{
    return edit->cursor != edit->mark;
}

function U64
UI_TextSelMin(UI_TextEdit *edit)
{
    return edit->cursor < edit->mark ? edit->cursor : edit->mark;
}

function U64
UI_TextSelMax(UI_TextEdit *edit)
{
    return edit->cursor < edit->mark ? edit->mark : edit->cursor;
}

function void
UI_TextClampCursor(UI_TextEdit *edit)
{
    if(edit->cursor > edit->text.len) edit->cursor = edit->text.len;
    if(edit->mark > edit->text.len) edit->mark = edit->text.len;
}

// replaces the selection (or inserts at the cursor) and collapses the selection.
// returns false when nothing changed (e.g. the insert did not fit in the buffer).
function B8
UI_TextReplaceSelection(UI_TextEdit *edit, String8 insert)
{
    U64 a = UI_TextSelMin(edit);
    U64 b = UI_TextSelMax(edit);
    U64 len = edit->text.len;
    if(a > len) a = len;
    if(b > len) b = len;

    U64 removed = b - a;

    // do not remove the selection if the replacement will not fit: that would
    // lose the selected text without inserting anything.
    if(len - removed + insert.len > edit->text.cap)
    {
        return false;
    }

    if(removed > 0)
    {
        String8Buffer_Remove(&edit->text, (U32)a, (U32)removed);
    }

    B8 inserted = String8Buffer_Insert(&edit->text, (U32)a, insert);

    // on a failed insert keep the caret at the insertion point instead of
    // pretending the text went in.
    edit->cursor = edit->mark = a + (inserted ? insert.len : 0);
    UI_TextClampCursor(edit);
    UI_TextUpdatePreferredColumn(edit);
    edit->blink_t = 0.0f;

    return (removed > 0) || inserted;
}

function void
UI_TextSetCursor(UI_TextEdit *edit, U64 pos, B8 select)
{
    String8 text = String8Buffer_View(&edit->text);

    if(pos > text.len) pos = text.len;

    edit->cursor = pos;
    if(!select) edit->mark = pos;

    UI_TextUpdatePreferredColumn(edit);
    edit->blink_t = 0.0f;
}

function void
UI_TextMoveLine(UI_TextEdit *edit, S32 delta, B8 select)
{
    String8 text = String8Buffer_View(&edit->text);

    // keep preferred_column across consecutive vertical moves; horizontal
    // moves and edits refresh it through UI_TextUpdatePreferredColumn
    USize target_start;
    if(delta < 0)
    {
        target_start = String8_PrevLine(text, (USize)edit->cursor);
    }
    else
    {
        USize next = String8_NextLine(text, (USize)edit->cursor);
        target_start = next;
    }

    U64 pos = String8_OffsetFromColumn(text, target_start, (U32)edit->preferred_column);
    edit->cursor = pos;
    if(!select) edit->mark = pos;
    edit->blink_t = 0.0f;
}

function S32
UI_TextLineIndex(String8 text, USize at)
{
    S32 line = 0;
    for(USize i = 0; i < at && i < text.len; i += 1)
    {
        if(text.data[i] == '\n') line += 1;
    }
    return line;
}

// screen y of the first text line's top inside a text-input box. single-line
// inputs are vertically centered (like labels); multiline areas are top
// aligned and scroll.
function F32
UI_TextBoxTop(UI_Box *box, Rng2F32 rect, Font *font, B32 multiline, U32 line_count)
{
    UI_Insets inset = UI_ContentInset(box);
    if(multiline)
    {
        return rect.p0.y + inset.t - Floor(box->text_scroll_y);
    }

    F32 visual_height = (font->ascent - font->descent) + (F32)(line_count - 1) * font->line_height;
    F32 content_top = rect.p0.y + inset.t;
    F32 content_height = Rng2F32_Height(rect) - inset.t - inset.b;
    return Floor(content_top + (content_height - visual_height) * 0.5f);
}

function U32
UI_TextLineCount(String8 text)
{
    U32 count = 1;
    for(USize i = 0; i < text.len; i += 1)
    {
        if(text.data[i] == '\n') count += 1;
    }
    return count;
}

// byte offset of the character closest to a position inside the box.
function U64
UI_TextIndexFromPos(UI_Box *box, UI_TextEdit *edit, Font *font, Vec2F32 mouse, B32 multiline)
{
    String8 text = String8Buffer_View(&edit->text);

    if(!font || text.len == 0)
    {
        return 0;
    }

    F32 text_top = UI_TextBoxTop(box, box->rect, font, multiline, UI_TextLineCount(text));

    UI_Insets inset = UI_ContentInset(box);
    F32 local_x = mouse.x - (box->rect.p0.x + inset.l) + box->text_scroll_x;
    F32 local_y = mouse.y - text_top;

    S32 line = (S32)Floor(local_y / font->line_height);
    if(line < 0) line = 0;

    USize line_start = 0;
    for(S32 i = 0; i < line; i += 1)
    {
        USize next = String8_NextLine(text, line_start);
        if(next >= text.len)
        {
            line_start = text.len;
            break;
        }
        line_start = next;
    }

    USize line_end = String8_LineEnd(text, line_start);

    String8 line_text = {};
    line_text.data = text.data + line_start;
    line_text.len = line_end - line_start;

    Font_TextIter it;
    Font_TextIterInit(&it, font, line_text, 1.0f);

    Font_TextItem item;
    F32 pen = 0.0f;
    while(Font_TextIterNext(&it, &item))
    {
        if(item.flags & FONT_ITEM_NEWLINE)
        {
            break;
        }
        if(local_x < pen + item.advance * 0.5f)
        {
            return line_start + item.byte_start;
        }
        pen += item.advance;
    }

    return line_end;
}

// normalizes clipboard text: CRLF -> LF (or spaces for single-line fields).
function String8
UI_TextSanitizePaste(Arena *arena, String8 clip, B8 multiline)
{
    String8 result = {};

    if(clip.len == 0)
    {
        return result;
    }

    U8 *memory = (U8 *)Arena_Push(arena, clip.len + 1, 0);
    USize length = 0;

    for(USize i = 0; i < clip.len; i += 1)
    {
        U8 c = clip.data[i];

        if(c == '\r')
        {
            continue;
        }

        if(c == '\n' && !multiline)
        {
            memory[length++] = ' ';
            continue;
        }

        memory[length++] = c;
    }

    result.data = memory;
    result.len = length;
    return result;
}

// selects the word (or punctuation run) around a byte offset.
function void
UI_TextSelectWordAt(UI_TextEdit *edit, U64 index)
{
    String8 text = String8Buffer_View(&edit->text);

    if(index > text.len) index = text.len;

    U64 start = String8_PrevWord(text, (USize)index);
    U64 end = String8_NextWord(text, (USize)index);

    if(start == end)
    {
        // landed on whitespace: take the following word instead of nothing
        start = (USize)index;
        end = String8_NextWord(text, (USize)index);
    }

    edit->mark = start;
    edit->cursor = end;
    edit->blink_t = 0.0f;
    UI_TextUpdatePreferredColumn(edit);
}

// consumes keyboard/text events belonging to this field. returns true if the
// text changed.
function B8
UI_TextEditProcess(UI_TextEdit *edit, B8 multiline)
{
    UI_State *ui = &g_ui;
    B8 changed = false;

    for(U32 i = 0; i < ui->event_count; i += 1)
    {
        if(ui->event_eaten[i]) continue;

        UI_Event *ev = &ui->events[i];

        if(ev->kind == UI_EventKind_Text)
        {
            U8 utf8[4] = {};
            USize size = String8_EncodeCodepoint(ev->codepoint, utf8);

            if(size > 0)
            {
                String8 insert;
                insert.data = utf8;
                insert.len = size;
                if(UI_TextReplaceSelection(edit, insert)) changed = true;
            }

            ui->event_eaten[i] = true;
            continue;
        }

        if(ev->kind != UI_EventKind_Key) continue;

        String8 text = String8Buffer_View(&edit->text);
        B8 ctrl = (ev->mods & UI_Mod_Ctrl) != 0;
        B8 shift = (ev->mods & UI_Mod_Shift) != 0;
        B8 handled = true;

        switch(ev->key)
        {
            case VK_LEFT:
            case VK_RIGHT:
            {
                U64 pos = edit->cursor;

                if(ctrl)
                {
                    pos = (ev->key == VK_LEFT) ? String8_PrevWord(text, (USize)edit->cursor)
                                               : String8_NextWord(text, (USize)edit->cursor);
                }
                else
                {
                    pos = (ev->key == VK_LEFT) ? String8_PrevOffset(text, (USize)edit->cursor)
                                               : String8_NextOffset(text, (USize)edit->cursor);
                }

                UI_TextSetCursor(edit, pos, shift);
            } break;

            case VK_UP:
            case VK_DOWN:
            {
                if(multiline)
                {
                    UI_TextMoveLine(edit, ev->key == VK_UP ? -1 : 1, shift);
                }
            } break;

            case VK_HOME:
            case VK_END:
            {
                U64 pos;

                if(ctrl)
                {
                    pos = (ev->key == VK_HOME) ? 0 : text.len;
                }
                else
                {
                    USize line_start = String8_LineStart(text, (USize)edit->cursor);
                    USize line_end = String8_LineEnd(text, line_start);
                    pos = (ev->key == VK_HOME) ? line_start : line_end;
                }

                UI_TextSetCursor(edit, pos, shift);
            } break;

            case VK_BACK:
            {
                if(UI_TextHasSelection(edit))
                {
                    if(UI_TextReplaceSelection(edit, String8{})) changed = true;
                }
                else if(edit->cursor > 0)
                {
                    U64 from = ctrl ? String8_PrevWord(text, (USize)edit->cursor)
                                    : String8_PrevOffset(text, (USize)edit->cursor);
                    String8Buffer_Remove(&edit->text, (U32)from, (U32)(edit->cursor - from));
                    edit->cursor = edit->mark = from;
                    UI_TextUpdatePreferredColumn(edit);
                    changed = true;
                }
            } break;

            case VK_DELETE:
            {
                if(UI_TextHasSelection(edit))
                {
                    if(UI_TextReplaceSelection(edit, String8{})) changed = true;
                }
                else if(edit->cursor < edit->text.len)
                {
                    U64 to = ctrl ? String8_NextWord(text, (USize)edit->cursor)
                                  : String8_NextOffset(text, (USize)edit->cursor);
                    String8Buffer_Remove(&edit->text, (U32)edit->cursor, (U32)(to - edit->cursor));
                    changed = true;
                }
            } break;

            case 'A':
            case 'C':
            case 'X':
            case 'V':
            {
                if(!ctrl)
                {
                    handled = false;
                    break;
                }

                if(ev->key == 'A')
                {
                    edit->mark = 0;
                    edit->cursor = edit->text.len;
                    UI_TextUpdatePreferredColumn(edit);
                }
                else if(ev->key == 'C' || ev->key == 'X')
                {
                    U64 a = UI_TextSelMin(edit);
                    U64 b = UI_TextSelMax(edit);

                    // no selection: copy/cut the whole field
                    if(a == b)
                    {
                        a = 0;
                        b = edit->text.len;
                    }

                    String8 selection;
                    selection.data = text.data + a;
                    selection.len = (USize)(b - a);
                    ErrorStatus clip_err = {};
                    if(!Platform_ClipboardSetText(g_ui.frame_arena, selection, &clip_err))
                    {
                        ErrorStatus_AddContext(&clip_err, "UI_TextEdit copy/cut");
                        ErrorStatus_Report(&clip_err);
                    }

                    if(ev->key == 'X')
                    {
                        String8Buffer_Remove(&edit->text, (U32)a, (U32)(b - a));
                        edit->cursor = edit->mark = a;
                        UI_TextUpdatePreferredColumn(edit);
                        changed = true;
                    }
                }
                else // 'V'
                {
                    ErrorStatus clip_err = {};
                    String8 clip = Platform_ClipboardGetText(g_ui.frame_arena, &clip_err);
                    if(!ErrorStatus_IsNone(&clip_err))
                    {
                        ErrorStatus_AddContext(&clip_err, "UI_TextEdit paste");
                        ErrorStatus_Report(&clip_err);
                    }

                    if(clip.len > 0)
                    {
                        clip = UI_TextSanitizePaste(g_ui.frame_arena, clip, multiline);
                        if(UI_TextReplaceSelection(edit, clip)) changed = true;
                    }
                }
            } break;

            case VK_RETURN:
            {
                if(multiline)
                {
                    if(UI_TextReplaceSelection(edit, S("\n"))) changed = true;
                }
                // single line: consume (commit)
            } break;

            case VK_ESCAPE:
            {
                B8 restored = !String8_Equal(String8Buffer_View(&edit->text),
                                                 String8Buffer_View(&edit->original));
                String8Buffer_Copy(&edit->text, &edit->original);
                edit->cursor = edit->mark = edit->text.len;
                UI_TextUpdatePreferredColumn(edit);
                UI_FocusClear();
                if(restored) changed = true;
            } break;

            default:
            {
                handled = false;
            } break;
        }

        if(handled)
        {
            ui->event_eaten[i] = true;
            ui->key_events_eaten += 1;
            edit->blink_t = 0.0f;
        }
    }

    return changed;
}

// single-line field or multiline area. the edit state must live as long as the
// widget (allocate it in builder/persistent state, then call Init once).
function UI_Signal
UI_TextInput(UI_Key key, UI_TextEdit *edit, UI_BoxFlags extra_flags, UI_Size width, UI_Size height)
{
    UI_State *ui = &g_ui;

    Assertion(edit != null);

    if(!edit->inited ||
       (edit->arena == ui->arena && edit->generation != g_ui_generation))
    {
        UI_TextEditInit(ui->arena, edit, 1024, String8{});
    }

    UI_SetNextWidth(width);
    UI_SetNextHeight(height);
    UI_SetNextPad(UI_Em(0.3f));
    UI_SetNextBg(Theme_InputBg);

    UI_Box *box = UI_BoxMakeFromKey(UI_BoxFlag_Clickable |
                                    UI_BoxFlag_Focusable |
                                    UI_BoxFlag_FocusOnClick |
                                    UI_BoxFlag_TextInput |
                                    UI_BoxFlag_InternalDrawBackground |
                                    UI_BoxFlag_InternalDrawBorder |
                                    UI_BoxFlag_InternalClip |
                                    UI_BoxFlag_InternalDrawText |
                                    extra_flags,
                                    key);
    box->string = String8_CloneZ(ui->frame_arena, String8Buffer_View(&edit->text));

    Font *font = box->font;
    UI_Signal sig = UI_SignalFromBox(box);
    B8 focused = (B8)UI_KeyMatch(ui->focus_key, box->key);
    B8 multiline = (box->flags & UI_BoxFlag_TextMultiline) != 0;

    // snapshot for Esc-revert when focus arrives (click or Tab)
    if(focused && !edit->was_focused)
    {
        String8Buffer_Copy(&edit->original, &edit->text);
    }
    edit->was_focused = focused;

    //- mouse: click positions the caret, drag selects, double click a word
    if(UI_SigPressed(sig))
    {
        UI_FocusSet(box->key);
        focused = true;
        String8Buffer_Copy(&edit->original, &edit->text);

        U64 index = UI_TextIndexFromPos(box, edit, font, ui->input.mouse, multiline);
        B8 double_click = (ui->time - edit->last_click_time) < 0.50f;

        if(double_click)
        {
            UI_TextSelectWordAt(edit, index);
        }
        else
        {
            UI_TextSetCursor(edit, index, false);
        }

        edit->last_click_time = ui->time;
        edit->dragging = true;
        edit->drag_last = ui->input.mouse;
    }
    else if(edit->dragging && focused && ui->input.left_down)
    {
        // drag: the anchor stays where the press happened, the caret follows.
        // only react to actual movement so a double-click word selection is
        // not clobbered while the button is still held.
        if(ui->input.mouse.x != edit->drag_last.x || ui->input.mouse.y != edit->drag_last.y)
        {
            U64 index = UI_TextIndexFromPos(box, edit, font, ui->input.mouse, multiline);
            UI_TextSetCursor(edit, index, true);
            edit->drag_last = ui->input.mouse;
        }
    }

    if(!ui->input.left_down)
    {
        edit->dragging = false;
    }

    if(focused)
    {
        if(UI_TextEditProcess(edit, multiline))
        {
            box->string = String8_CloneZ(ui->frame_arena, String8Buffer_View(&edit->text));
        }

        // Caret blink uses wall-clock time: 0.53 s on / 0.53 s off.
        edit->blink_t = fmodf(edit->blink_t + ui->dt_real, 1.06f);
        if(edit->blink_t < 0.0f) edit->blink_t += 1.06f;

        box->text_caret = edit->cursor;
        box->text_sel_begin = UI_TextSelMin(edit);
        box->text_sel_end = UI_TextSelMax(edit);
        box->text_caret_on = edit->blink_t < 0.53f;

        F32 toggle_in = box->text_caret_on ? (0.53f - edit->blink_t)
                                           : (1.06f - edit->blink_t);
        if(ui->caret_next_toggle_s < 0.0f || toggle_in < ui->caret_next_toggle_s)
        {
            ui->caret_next_toggle_s = toggle_in;
        }
    }
    else
    {
        box->text_caret = 0;
        box->text_sel_begin = 0;
        box->text_sel_end = 0;
        box->text_caret_on = false;
    }

    return sig;
}

//
// COLOR PICKER
//

typedef struct UI_ColorPickerState
{
    F32 h, s, v; // h in [0, 360), s/v in [0, 1]
    Vec4F32 last_color;
    B8 inited;

    UI_TextEdit hex_edit;
    B8 hex_was_focused;
} UI_ColorPickerState;

function Vec4F32
UI_ColorFromHSV(F32 h, F32 s, F32 v, F32 a)
{
    h = h - Floor(h / 360.0f) * 360.0f;
    if(h < 0.0f) h += 360.0f;
    s = Clamp(0.0f, s, 1.0f);
    v = Clamp(0.0f, v, 1.0f);

    F32 c = v * s;
    F32 hp = h / 60.0f;
    F32 x = c * (1.0f - Abs(hp - 2.0f * Floor(hp * 0.5f) - 1.0f));

    F32 r = 0.0f, g = 0.0f, b = 0.0f;
    switch((S32)Floor(hp))
    {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }

    F32 m = v - c;
    return V4(r + m, g + m, b + m, a);
}

function void
UI_ColorToHSV(Vec4F32 color, F32 *out_h, F32 *out_s, F32 *out_v)
{
    F32 r = Clamp(0.0f, color.r, 1.0f);
    F32 g = Clamp(0.0f, color.g, 1.0f);
    F32 b = Clamp(0.0f, color.b, 1.0f);

    F32 max = Max(r, Max(g, b));
    F32 min = Min(r, Min(g, b));
    F32 delta = max - min;

    F32 h = 0.0f;
    F32 s = 0.0f;

    if(delta > 0.00001f)
    {
        if(max == r)
        {
            h = (g - b) / delta;
        }
        else if(max == g)
        {
            h = 2.0f + (b - r) / delta;
        }
        else
        {
            h = 4.0f + (r - g) / delta;
        }

        h *= 60.0f;
        if(h < 0.0f) h += 360.0f;
        if(h >= 360.0f) h -= 360.0f;
        s = max > 0.0f ? delta / max : 0.0f;
    }

    if(out_h) *out_h = h;
    if(out_s) *out_s = s;
    if(out_v) *out_v = max;
}

function B8
UI_ColorVecEqual(Vec4F32 a, Vec4F32 b)
{
    return Abs(a.r - b.r) < 0.00001f &&
           Abs(a.g - b.g) < 0.00001f &&
           Abs(a.b - b.b) < 0.00001f &&
           Abs(a.a - b.a) < 0.00001f;
}

function U8
UI_ColorByte(F32 value)
{
    return (U8)(Clamp(0.0f, value, 1.0f) * 255.0f + 0.5f);
}

function USize
UI_ColorToHex(Vec4F32 color, B8 with_alpha, char *out)
{
    static const char digits[] = "0123456789ABCDEF";
    U8 bytes[4] = {UI_ColorByte(color.r), UI_ColorByte(color.g),
                   UI_ColorByte(color.b), UI_ColorByte(color.a)};
    S32 count = with_alpha ? 4 : 3;

    USize at = 0;
    out[at++] = '#';
    for(S32 i = 0; i < count; i += 1)
    {
        out[at++] = digits[(bytes[i] >> 4) & 0xF];
        out[at++] = digits[bytes[i] & 0xF];
    }
    out[at] = 0;
    return at;
}

function S32
UI_HexNibble(U8 c)
{
    if(c >= '0' && c <= '9') return (S32)(c - '0');
    if(c >= 'a' && c <= 'f') return (S32)(c - 'a' + 10);
    if(c >= 'A' && c <= 'F') return (S32)(c - 'A' + 10);
    return -1;
}

// accepts #RRGGBB or #RRGGBBAA (the # is optional). out_has_alpha reports
// whether the input carried alpha; the caller decides what to do with it.
function B8
UI_ColorFromHex(String8 text, Vec4F32 *out, B8 *out_has_alpha)
{
    USize at = 0;
    if(text.len > 0 && text.data[0] == '#')
    {
        at = 1;
    }

    USize digits = text.len - at;
    if(digits != 6 && digits != 8)
    {
        return false;
    }

    U8 bytes[4] = {0, 0, 0, 255};
    for(USize i = 0; i < digits / 2; i += 1)
    {
        S32 hi = UI_HexNibble(text.data[at + i * 2]);
        S32 lo = UI_HexNibble(text.data[at + i * 2 + 1]);
        if(hi < 0 || lo < 0)
        {
            return false;
        }
        bytes[i] = (U8)((hi << 4) | lo);
    }

    if(out)
    {
        *out = V4((F32)bytes[0] / 255.0f, (F32)bytes[1] / 255.0f,
                  (F32)bytes[2] / 255.0f, (F32)bytes[3] / 255.0f);
    }
    if(out_has_alpha)
    {
        *out_has_alpha = (digits == 8);
    }
    return true;
}

function void
UI_ColorDrawChecker(R_DrawList *dl, Rng2F32 rect, F32 cell)
{
    Vec4F32 dark = V4(0.16f, 0.18f, 0.21f, 1.0f);
    Vec4F32 light = V4(0.30f, 0.33f, 0.38f, 1.0f);

    S32 row = 0;
    for(F32 y = rect.p0.y; y < rect.p1.y; y += cell, row += 1)
    {
        S32 col = 0;
        for(F32 x = rect.p0.x; x < rect.p1.x; x += cell, col += 1)
        {
            Rng2F32 square = Rng2F32_Intersect(Rng2F32_FromXYWH(x, y, cell, cell), rect);
            R_PushRect(dl, square, ((row + col) & 1) ? dark : light);
        }
    }
}

function void
UI_ColorDrawBarHandle(R_DrawList *dl, Rng2F32 rect, F32 x)
{
    F32 cx = Clamp(rect.p0.x + 3.0f, x, rect.p1.x - 3.0f);
    R_PushRect(dl, Rng2F32_FromXYWH(cx - 3.0f, rect.p0.y, 6.0f, Rng2F32_Height(rect)),
               V4(0.0f, 0.0f, 0.0f, 0.90f));
    R_PushRect(dl, Rng2F32_FromXYWH(cx - 2.0f, rect.p0.y + 1.0f, 4.0f,
                                   Max(0.0f, Rng2F32_Height(rect) - 2.0f)),
               V4(1.0f, 1.0f, 1.0f, 1.0f));
}

function void
UI_ColorDrawSVHandle(R_DrawList *dl, Rng2F32 rect, F32 s, F32 v, Vec4F32 color)
{
    F32 x = rect.p0.x + Clamp(0.0f, s, 1.0f) * Rng2F32_Width(rect);
    F32 y = rect.p0.y + (1.0f - Clamp(0.0f, v, 1.0f)) * Rng2F32_Height(rect);
    x = Clamp(rect.p0.x + 5.0f, x, rect.p1.x - 5.0f);
    y = Clamp(rect.p0.y + 5.0f, y, rect.p1.y - 5.0f);

    R_PushRect(dl, Rng2F32_FromXYWH(x - 5.0f, y - 5.0f, 10.0f, 10.0f), V4(0.0f, 0.0f, 0.0f, 0.95f));
    R_PushRect(dl, Rng2F32_FromXYWH(x - 4.0f, y - 4.0f, 8.0f, 8.0f), V4(1.0f, 1.0f, 1.0f, 1.0f));
    R_PushRect(dl, Rng2F32_FromXYWH(x - 2.0f, y - 2.0f, 4.0f, 4.0f), color);
}

function void
UI_ColorPickerDrawSV(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;

    UI_ColorPickerState *state = (UI_ColorPickerState *)user;
    const S32 grid = 16;

    for(S32 gy = 0; gy < grid; gy += 1)
    {
        F32 v0 = 1.0f - (F32)gy / (F32)grid;
        F32 v1 = 1.0f - (F32)(gy + 1) / (F32)grid;
        F32 y0 = rect.p0.y + Rng2F32_Height(rect) * (F32)gy / (F32)grid;
        F32 y1 = rect.p0.y + Rng2F32_Height(rect) * (F32)(gy + 1) / (F32)grid;

        for(S32 gx = 0; gx < grid; gx += 1)
        {
            F32 s0 = (F32)gx / (F32)grid;
            F32 s1 = (F32)(gx + 1) / (F32)grid;
            F32 x0 = rect.p0.x + Rng2F32_Width(rect) * (F32)gx / (F32)grid;
            F32 x1 = rect.p0.x + Rng2F32_Width(rect) * (F32)(gx + 1) / (F32)grid;

            Rng2F32 cell = Rng2F32_Make(V2(x0, y0), V2(x1, y1));
            R_PushRectGradient(dl, cell,
                               UI_ColorFromHSV(state->h, s0, v0, 1.0f),
                               UI_ColorFromHSV(state->h, s1, v0, 1.0f),
                               UI_ColorFromHSV(state->h, s0, v1, 1.0f),
                               UI_ColorFromHSV(state->h, s1, v1, 1.0f));
        }
    }

    Vec4F32 current = UI_ColorFromHSV(state->h, state->s, state->v, 1.0f);
    UI_ColorDrawSVHandle(dl, rect, state->s, state->v, current);
}

function void
UI_ColorPickerDrawHue(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;

    UI_ColorPickerState *state = (UI_ColorPickerState *)user;
    for(S32 i = 0; i < 6; i += 1)
    {
        F32 t0 = (F32)i / 6.0f;
        F32 t1 = (F32)(i + 1) / 6.0f;
        F32 x0 = rect.p0.x + Rng2F32_Width(rect) * t0;
        F32 x1 = rect.p0.x + Rng2F32_Width(rect) * t1;

        Vec4F32 c0 = UI_ColorFromHSV((F32)i * 60.0f, 1.0f, 1.0f, 1.0f);
        Vec4F32 c1 = UI_ColorFromHSV((F32)(i + 1) * 60.0f, 1.0f, 1.0f, 1.0f);
        R_PushRectGradient(dl, Rng2F32_Make(V2(x0, rect.p0.y), V2(x1, rect.p1.y)),
                           c0, c1, c0, c1);
    }

    F32 handle_x = rect.p0.x + Rng2F32_Width(rect) * (state->h / 360.0f);
    UI_ColorDrawBarHandle(dl, rect, handle_x);
}

function void
UI_ColorPickerDrawAlpha(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;

    Vec4F32 *color = (Vec4F32 *)user;
    UI_ColorDrawChecker(dl, rect, 6.0f);

    Vec4F32 left = V4(color->r, color->g, color->b, 0.0f);
    Vec4F32 right = V4(color->r, color->g, color->b, 1.0f);
    R_PushRectGradient(dl, rect, left, right, left, right);

    F32 handle_x = rect.p0.x + Rng2F32_Width(rect) * Clamp(0.0f, color->a, 1.0f);
    UI_ColorDrawBarHandle(dl, rect, handle_x);
}

function void
UI_ColorPickerDrawSwatch(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;

    Vec4F32 *color = (Vec4F32 *)user;
    UI_ColorDrawChecker(dl, rect, 6.0f);
    R_PushRect(dl, rect, *color);
}

function void
UI_ColorPickerConsumeArrows(UI_Box *box, F32 *value, F32 step, F32 vmin, F32 vmax, B8 wrap, B8 *changed)
{
    if(!UI_KeyMatch(box->key, g_ui.focus_key))
    {
        return;
    }

    for(U32 i = 0; i < g_ui.event_count; i += 1)
    {
        if(g_ui.event_eaten[i]) continue;

        UI_Event *ev = &g_ui.events[i];
        if(ev->kind != UI_EventKind_Key) continue;

        B8 handled = true;
        switch(ev->key)
        {
            case VK_LEFT:
            case VK_DOWN:
            {
                *value -= step;
                if(wrap && *value < vmin) *value = vmax - step;
            } break;

            case VK_RIGHT:
            case VK_UP:
            {
                *value += step;
                if(wrap && *value > vmax) *value = vmin;
            } break;

            case VK_HOME: *value = vmin; break;
            case VK_END:  *value = vmax; break;
            default: handled = false; break;
        }

        if(handled)
        {
            if(!wrap)
            {
                *value = Clamp(vmin, *value, vmax);
            }
            g_ui.event_eaten[i] = true;
            g_ui.key_events_eaten += 1;
            *changed = true;
        }
    }
}

// compact inline color picker: saturation/value square, hue bar, optional
// alpha bar, checker-backed preview swatch and an editable hex field.
// state persists HSV and the hex edit buffer across frames; color is the
// canonical RGBA value. returns true when the picker changed color.
function B8
UI_ColorPicker(UI_Key key, UI_ColorPickerState *state, Vec4F32 *color, B8 with_alpha)
{
    Assertion(state != null && color != null);

    B8 changed = false;

    if(!state->inited)
    {
        UI_ColorToHSV(*color, &state->h, &state->s, &state->v);
        state->last_color = *color;
        state->inited = true;
    }
    else if(!UI_ColorVecEqual(*color, state->last_color))
    {
        UI_ColorToHSV(*color, &state->h, &state->s, &state->v);
        state->last_color = *color;
    }

    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_ChildrenSum(1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextGap(UI_Em(0.45f));
    UI_Box *root = UI_BoxMakeFromKey(0, key);
    UI_PushParent(root);
    {
        //- saturation / value square
        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_EmSize(7.5f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *sv = UI_BoxMake(UI_BoxFlag_Clickable |
                                UI_BoxFlag_Focusable |
                                UI_BoxFlag_FocusOnClick |
                                UI_BoxFlag_InternalClip,
                                S("###sv"));
        sv->custom_draw = UI_ColorPickerDrawSV;
        sv->custom_draw_user = state;

        UI_Signal sv_sig = UI_SignalFromBox(sv);
        B8 sv_changed = false;
        B32 sv_press = UI_SigPressed(sv_sig) && g_ui.input.left_pressed && sv->hovered;
        if(UI_SigActive(sv_sig) || sv_press)
        {
            F32 t_x = (sv_sig.mouse.x - sv->rect.p0.x) / Max(1.0f, Rng2F32_Width(sv->rect));
            F32 t_y = (sv_sig.mouse.y - sv->rect.p0.y) / Max(1.0f, Rng2F32_Height(sv->rect));
            state->s = Clamp(0.0f, t_x, 1.0f);
            state->v = 1.0f - Clamp(0.0f, t_y, 1.0f);
            sv_changed = true;
        }

        if(UI_KeyMatch(sv->key, g_ui.focus_key))
        {
            F32 step = g_ui.input.shift_down ? 0.01f : 0.05f;
            for(U32 i = 0; i < g_ui.event_count; i += 1)
            {
                if(g_ui.event_eaten[i]) continue;
                UI_Event *ev = &g_ui.events[i];
                if(ev->kind != UI_EventKind_Key) continue;

                B8 handled = true;
                switch(ev->key)
                {
                    case VK_LEFT:  state->s -= step; break;
                    case VK_RIGHT: state->s += step; break;
                    case VK_DOWN:  state->v -= step; break;
                    case VK_UP:    state->v += step; break;
                    default: handled = false; break;
                }
                if(handled)
                {
                    state->s = Clamp(0.0f, state->s, 1.0f);
                    state->v = Clamp(0.0f, state->v, 1.0f);
                    g_ui.event_eaten[i] = true;
                    g_ui.key_events_eaten += 1;
                    sv_changed = true;
                }
            }
        }

        if(sv_changed)
        {
            Vec4F32 next = UI_ColorFromHSV(state->h, state->s, state->v, color->a);
            *color = next;
            state->last_color = next;
            changed = true;
        }

        //- hue bar
        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_EmSize(1.15f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *hue = UI_BoxMake(UI_BoxFlag_Clickable |
                                 UI_BoxFlag_Focusable |
                                 UI_BoxFlag_FocusOnClick |
                                 UI_BoxFlag_InternalClip,
                                 S("###hue"));
        hue->custom_draw = UI_ColorPickerDrawHue;
        hue->custom_draw_user = state;

        UI_Signal hue_sig = UI_SignalFromBox(hue);
        B8 hue_changed = false;
        B32 hue_press = UI_SigPressed(hue_sig) && g_ui.input.left_pressed && hue->hovered;
        if(UI_SigActive(hue_sig) || hue_press)
        {
            F32 t = (hue_sig.mouse.x - hue->rect.p0.x) / Max(1.0f, Rng2F32_Width(hue->rect));
            // keep 360 out of the state so clicking the right edge doesn't
            // make the handle jump back to the left edge (both are red).
            state->h = Clamp(0.0f, t, 1.0f) * 359.999f;
            hue_changed = true;
        }

        UI_ColorPickerConsumeArrows(hue, &state->h,
                                    g_ui.input.shift_down ? 1.0f : 5.0f,
                                    0.0f, 360.0f, true, &hue_changed);
        if(hue_changed)
        {
            if(state->h >= 360.0f) state->h = 0.0f;
            if(state->h < 0.0f) state->h += 360.0f;
            Vec4F32 next = UI_ColorFromHSV(state->h, state->s, state->v, color->a);
            *color = next;
            state->last_color = next;
            changed = true;
        }

        //- alpha bar
        if(with_alpha)
        {
            UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
            UI_SetNextHeight(UI_EmSize(1.15f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_Box *alpha = UI_BoxMake(UI_BoxFlag_Clickable |
                                       UI_BoxFlag_Focusable |
                                       UI_BoxFlag_FocusOnClick |
                                       UI_BoxFlag_InternalClip,
                                       S("###alpha"));
            alpha->custom_draw = UI_ColorPickerDrawAlpha;
            alpha->custom_draw_user = color;

            UI_Signal alpha_sig = UI_SignalFromBox(alpha);
            B8 alpha_changed = false;
            B32 alpha_press = UI_SigPressed(alpha_sig) && g_ui.input.left_pressed && alpha->hovered;
            if(UI_SigActive(alpha_sig) || alpha_press)
            {
                F32 t = (alpha_sig.mouse.x - alpha->rect.p0.x) / Max(1.0f, Rng2F32_Width(alpha->rect));
                color->a = Clamp(0.0f, t, 1.0f);
                alpha_changed = true;
            }

            UI_ColorPickerConsumeArrows(alpha, &color->a,
                                        g_ui.input.shift_down ? 0.01f : 0.05f,
                                        0.0f, 1.0f, false, &alpha_changed);
            if(alpha_changed)
            {
                state->last_color = *color;
                changed = true;
            }
        }

        //- preview swatch + hex field
        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_EmSize(1.8f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextGap(UI_Em(0.4f));
        UI_Box *hex_row = UI_BoxMake(UI_BoxFlag_InternalLayoutRow, S("###hex_row"));
        UI_PushParent(hex_row);
        {
            UI_SetNextWidth(UI_EmSize(2.4f, 1.0f));
            UI_SetNextHeight(UI_EmSize(1.8f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_Box *swatch = UI_BoxMake(UI_BoxFlag_InternalClip, S("###swatch"));
            swatch->custom_draw = UI_ColorPickerDrawSwatch;
            swatch->custom_draw_user = color;

            UI_Key hex_key = UI_KeyFromString(hex_row->key, S("###hex_input"));
            B8 was_focused = state->hex_was_focused;
            B8 enter_pressed = false;
            if(was_focused)
            {
                for(U32 i = 0; i < g_ui.event_count; i += 1)
                {
                    if(g_ui.event_eaten[i]) continue;
                    UI_Event *ev = &g_ui.events[i];
                    if(ev->kind == UI_EventKind_Key && ev->key == VK_RETURN)
                    {
                        enter_pressed = true;
                        break;
                    }
                }
            }

            UI_Signal hex_sig = UI_TextInput(hex_key, &state->hex_edit, 0,
                                             UI_Fill(1.0f, 1.0f),
                                             UI_EmSize(1.8f, 1.0f));
            B8 now_focused = (B8)UI_KeyMatch(g_ui.focus_key, hex_sig.box->key);

            if(was_focused && (enter_pressed || !now_focused))
            {
                // if focus left because another picker control was clicked this
                // frame, that control already changed the color: don't let the
                // stale hex text overwrite it.
                if(enter_pressed || !changed)
                {
                    String8 text = String8Buffer_View(&state->hex_edit.text);
                    Vec4F32 parsed = {};
                    B8 has_alpha = false;
                    if(UI_ColorFromHex(text, &parsed, &has_alpha))
                    {
                        if(!has_alpha || !with_alpha)
                        {
                            parsed.a = color->a;
                        }
                        *color = parsed;
                        UI_ColorToHSV(parsed, &state->h, &state->s, &state->v);
                        state->last_color = parsed;
                        changed = true;
                    }
                }

                if(enter_pressed)
                {
                    UI_FocusClear();
                }
                now_focused = false;
            }

            if(!now_focused)
            {
                char hex_text[16];
                USize hex_len = UI_ColorToHex(*color, with_alpha, hex_text);
                String8 hex_view = {(U8 *)hex_text, hex_len};
                String8Buffer_Set(&state->hex_edit.text, hex_view);
                state->hex_edit.cursor = state->hex_edit.text.len;
                state->hex_edit.mark = state->hex_edit.text.len;
                hex_sig.box->string = String8Buffer_View(&state->hex_edit.text);
            }

            state->hex_was_focused = now_focused;
        }
        UI_PopParent();
    }
    UI_PopParent();

    return changed;
}

//
// CANVAS
//

typedef struct UI_CanvasView
{
    Rng2F32 viewport;      // screen rect
    Rng2F32 world_bounds;  // content extents in world units
    Vec2F32 view_origin;   // world point at the viewport's top-left corner
    F32 zoom;              // screen pixels per world unit
} UI_CanvasView;

function UI_CanvasView
UI_CanvasViewMake(Rng2F32 viewport, Rng2F32 world_bounds, Vec2F32 view_origin, F32 zoom)
{
    UI_CanvasView view = {};
    view.viewport = viewport;
    view.world_bounds = world_bounds;
    view.view_origin = view_origin;
    view.zoom = zoom > 0.0001f ? zoom : 1.0f;
    return view;
}

function Vec2F32
UI_CanvasWorldToScreen(UI_CanvasView view, Vec2F32 world)
{
    return V2(view.viewport.p0.x + (world.x - view.view_origin.x) * view.zoom,
              view.viewport.p0.y + (world.y - view.view_origin.y) * view.zoom);
}

function Vec2F32
UI_CanvasScreenToWorld(UI_CanvasView view, Vec2F32 screen)
{
    F32 zoom = view.zoom > 0.0001f ? view.zoom : 1.0f;
    return V2(view.view_origin.x + (screen.x - view.viewport.p0.x) / zoom,
              view.view_origin.y + (screen.y - view.viewport.p0.y) / zoom);
}

function Rng2F32
UI_CanvasWorldRectToScreen(UI_CanvasView view, Rng2F32 world)
{
    return Rng2F32_Make(UI_CanvasWorldToScreen(view, world.p0),
                       UI_CanvasWorldToScreen(view, world.p1));
}

typedef void UI_CanvasDrawFn(R_DrawList *dl, UI_CanvasView view, Rng2F32 clip, void *user);

typedef struct UI_CanvasState
{
    Vec2F32 view_origin;
    F32 zoom;
    B8 inited;

    // per-frame canvas config, kept here so the draw callback can read it
    // after layout without allocating.
    Rng2F32 world_bounds;
    UI_Background background;
    UI_CanvasDrawFn *draw;
    void *draw_user;
    Vec2F32 viewport_size;

    // pointer gesture state (click vs pan)
    B8 press_pending;
    B8 panning;
    Vec2F32 press_mouse;
    Vec2F32 press_view_origin;
    F32 press_zoom;

    // scrollbar drag
    B8 scroll_dragging;
    Axis2 scroll_drag_axis;
    F32 scroll_grab;
} UI_CanvasState;

#define UI_CANVAS_ZOOM_MIN       0.25f
#define UI_CANVAS_ZOOM_MAX       8.0f
#define UI_CANVAS_ZOOM_STEP      1.25f
#define UI_CANVAS_WHEEL_STEP     1.1f
#define UI_CANVAS_PAN_THRESHOLD  4.0f
#define UI_CANVAS_SCROLLBAR_SIZE 10.0f
#define UI_CANVAS_SCROLLBAR_MIN_THUMB 24.0f

typedef struct UI_CanvasOpt
{
    Rng2F32 world_bounds;
    UI_Background background;
    B8 fit_on_init;
    B8 zoom_enabled; // enables wheel/keyboard zoom and the -/+ overlay
} UI_CanvasOpt;

typedef struct UI_CanvasInput
{
    B8 hovered;
    B8 focused;
    B8 clicked;   // press + release without crossing the pan threshold
    B8 panning;   // this frame is consuming a drag as a pan
    Vec2F32 mouse_screen;
    Vec2F32 mouse_world;
} UI_CanvasInput;

function void
UI_CanvasZoomLimits(Rng2F32 viewport, Rng2F32 world_bounds, F32 *out_min, F32 *out_max)
{
    F32 view_w = Rng2F32_Width(viewport);
    F32 view_h = Rng2F32_Height(viewport);
    F32 world_w = Rng2F32_Width(world_bounds);
    F32 world_h = Rng2F32_Height(world_bounds);

    F32 fit = 1.0f;
    if(view_w > 0.0f && view_h > 0.0f && world_w > 0.0f && world_h > 0.0f)
    {
        fit = Min(view_w / world_w, view_h / world_h);
        if(fit <= 0.0001f) fit = 1.0f;
    }

    // always allow the initial fit even for worlds larger or smaller than the
    // nominal range.
    if(out_min) *out_min = Min(UI_CANVAS_ZOOM_MIN, fit);
    if(out_max) *out_max = Max(UI_CANVAS_ZOOM_MAX, fit);
}

// clamps zoom and pan: when the scaled content fits on an axis it is centered,
// otherwise the viewport cannot leave the world bounds.
function void
UI_CanvasClampView(UI_CanvasState *state, Rng2F32 viewport)
{
    F32 view_w = Rng2F32_Width(viewport);
    F32 view_h = Rng2F32_Height(viewport);
    F32 world_w = Rng2F32_Width(state->world_bounds);
    F32 world_h = Rng2F32_Height(state->world_bounds);

    if(view_w <= 0.0f || view_h <= 0.0f || world_w <= 0.0f || world_h <= 0.0f)
    {
        return;
    }

    F32 min_zoom = 1.0f, max_zoom = 1.0f;
    UI_CanvasZoomLimits(viewport, state->world_bounds, &min_zoom, &max_zoom);
    state->zoom = Clamp(min_zoom, state->zoom, max_zoom);

    F32 visible_w = view_w / state->zoom;
    F32 visible_h = view_h / state->zoom;

    if(world_w <= visible_w)
    {
        state->view_origin.x = state->world_bounds.p0.x + (world_w - visible_w) * 0.5f;
    }
    else
    {
        F32 max_x = state->world_bounds.p1.x - visible_w;
        state->view_origin.x = Clamp(state->world_bounds.p0.x, state->view_origin.x, max_x);
    }

    if(world_h <= visible_h)
    {
        state->view_origin.y = state->world_bounds.p0.y + (world_h - visible_h) * 0.5f;
    }
    else
    {
        F32 max_y = state->world_bounds.p1.y - visible_h;
        state->view_origin.y = Clamp(state->world_bounds.p0.y, state->view_origin.y, max_y);
    }
}

// zooms keeping the world point under anchor_screen fixed on screen, then
// clamps. buttons use the viewport center, the wheel uses the mouse position.
function void
UI_CanvasZoomAt(UI_CanvasState *state, Rng2F32 viewport, Vec2F32 anchor_screen, F32 factor)
{
    if(factor <= 0.0f)
    {
        return;
    }

    F32 min_zoom = 1.0f, max_zoom = 1.0f;
    UI_CanvasZoomLimits(viewport, state->world_bounds, &min_zoom, &max_zoom);
    F32 new_zoom = Clamp(min_zoom, state->zoom * factor, max_zoom);
    if(Abs(new_zoom - state->zoom) < 0.00001f)
    {
        return;
    }

    UI_CanvasView before = UI_CanvasViewMake(viewport, state->world_bounds,
                                             state->view_origin, state->zoom);
    Vec2F32 anchor_world = UI_CanvasScreenToWorld(before, anchor_screen);

    state->zoom = new_zoom;
    state->view_origin = V2(anchor_world.x - (anchor_screen.x - viewport.p0.x) / new_zoom,
                            anchor_world.y - (anchor_screen.y - viewport.p0.y) / new_zoom);

    UI_CanvasClampView(state, viewport);
}

typedef struct UI_CanvasScrollInfo
{
    B8 needed;
    Rng2F32 inner;
    F32 thumb_len;
    F32 travel;
    F32 min_origin;
    F32 max_origin;
} UI_CanvasScrollInfo;

function UI_CanvasScrollInfo
UI_CanvasScrollInfoMake(UI_CanvasState *state, Rng2F32 track, Axis2 axis)
{
    UI_CanvasScrollInfo info = {};

    F32 view_w = state->viewport_size.x;
    F32 view_h = state->viewport_size.y;
    F32 world_w = Rng2F32_Width(state->world_bounds);
    F32 world_h = Rng2F32_Height(state->world_bounds);
    F32 zoom = state->zoom > 0.0001f ? state->zoom : 1.0f;

    F32 content = (axis == Axis2_X ? world_w : world_h) * zoom;
    F32 view = axis == Axis2_X ? view_w : view_h;

    info.inner = Rng2F32_Make(V2(track.p0.x + 1.0f, track.p0.y + 1.0f),
                             V2(track.p1.x - 1.0f, track.p1.y - 1.0f));
    if(Rng2F32_IsEmpty(info.inner) || content <= view + 0.001f)
    {
        return info;
    }

    info.needed = true;

    F32 track_len = axis == Axis2_X ? Rng2F32_Width(info.inner) : Rng2F32_Height(info.inner);
    info.thumb_len = Clamp(UI_CANVAS_SCROLLBAR_MIN_THUMB, track_len * (view / content), track_len);
    info.travel = Max(0.0f, track_len - info.thumb_len);

    info.min_origin = axis == Axis2_X ? state->world_bounds.p0.x : state->world_bounds.p0.y;
    info.max_origin = (axis == Axis2_X ? state->world_bounds.p1.x : state->world_bounds.p1.y) - view / zoom;
    return info;
}

function Rng2F32
UI_CanvasScrollThumbRect(UI_CanvasState *state, Rng2F32 track, Axis2 axis, B8 *out_needed)
{
    UI_CanvasScrollInfo info = UI_CanvasScrollInfoMake(state, track, axis);
    if(out_needed) *out_needed = info.needed;
    if(!info.needed)
    {
        return Rng2F32_Make(V2(0.0f, 0.0f), V2(0.0f, 0.0f));
    }

    F32 origin = axis == Axis2_X ? state->view_origin.x : state->view_origin.y;
    F32 range = info.max_origin - info.min_origin;
    F32 t = range > 0.0001f ? (origin - info.min_origin) / range : 0.0f;
    t = Clamp(0.0f, t, 1.0f);

    if(axis == Axis2_X)
    {
        F32 start = info.inner.p0.x + t * info.travel;
        return Rng2F32_FromXYWH(start, info.inner.p0.y, info.thumb_len, Rng2F32_Height(info.inner));
    }

    F32 start = info.inner.p0.y + t * info.travel;
    return Rng2F32_FromXYWH(info.inner.p0.x, start, Rng2F32_Width(info.inner), info.thumb_len);
}

function void
UI_CanvasScrollSetFromMouse(UI_CanvasState *state, Rng2F32 viewport, Rng2F32 track,
                            Axis2 axis, F32 mouse_axis, F32 grab)
{
    UI_CanvasScrollInfo info = UI_CanvasScrollInfoMake(state, track, axis);
    if(!info.needed)
    {
        return;
    }

    F32 start_min = axis == Axis2_X ? info.inner.p0.x : info.inner.p0.y;
    F32 start = Clamp(start_min, mouse_axis - grab, start_min + info.travel);
    F32 t = info.travel > 0.0001f ? (start - start_min) / info.travel : 0.0f;
    F32 origin = info.min_origin + t * (info.max_origin - info.min_origin);

    if(axis == Axis2_X)
    {
        state->view_origin.x = origin;
    }
    else
    {
        state->view_origin.y = origin;
    }

    UI_CanvasClampView(state, viewport);
}

function void
UI_CanvasDrawScroll(R_DrawList *dl, Rng2F32 rect, UI_CanvasState *state, Axis2 axis)
{
    R_PushRect(dl, rect, Theme_Alpha(Theme_Line, 0.35f));

    B8 needed = false;
    Rng2F32 thumb = UI_CanvasScrollThumbRect(state, rect, axis, &needed);
    if(needed)
    {
        R_PushRect(dl, thumb, Theme_Alpha(Theme_Muted, 0.75f));
    }
}

function void
UI_CanvasDrawScrollX(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;
    UI_CanvasDrawScroll(dl, rect, (UI_CanvasState *)user, Axis2_X);
}

function void
UI_CanvasDrawScrollY(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;
    (void)clip;
    UI_CanvasDrawScroll(dl, rect, (UI_CanvasState *)user, Axis2_Y);
}

function void
UI_CanvasScrollbar(UI_Key key, UI_CanvasState *state, Axis2 axis,
                   Rng2F32 viewport, F32 view_w, F32 view_h)
{
    F32 thickness = UI_CANVAS_SCROLLBAR_SIZE;

    UI_Attach attach = {};
    attach.self = axis == Axis2_X ? UI_Anchor_BottomLeft : UI_Anchor_TopRight;
    attach.parent = axis == Axis2_X ? UI_Anchor_BottomLeft : UI_Anchor_TopRight;
    attach.offset = V2(0.0f, 0.0f);
    attach.to_viewport = false;

    UI_SetNextFlags(UI_BoxFlag_Floating | UI_BoxFlag_InternalClip);
    UI_SetNextAttach(attach);
    UI_SetNextPad(0.0f);

    if(axis == Axis2_X)
    {
        UI_SetNextWidth(UI_Px(Max(1.0f, view_w - thickness), 1.0f));
        UI_SetNextHeight(UI_Px(thickness, 1.0f));
    }
    else
    {
        UI_SetNextWidth(UI_Px(thickness, 1.0f));
        UI_SetNextHeight(UI_Px(Max(1.0f, view_h - thickness), 1.0f));
    }

    UI_Box *bar = UI_BoxMakeFromKey(UI_BoxFlag_Clickable | UI_BoxFlag_InternalClip, key);
    bar->custom_draw = axis == Axis2_X ? UI_CanvasDrawScrollX : UI_CanvasDrawScrollY;
    bar->custom_draw_user = state;

    UI_Signal sig = UI_SignalFromBox(bar);
    B32 press_now = UI_SigPressed(sig) && g_ui.input.left_pressed && bar->hovered;

    UI_CanvasScrollInfo info = UI_CanvasScrollInfoMake(state, bar->rect, axis);
    if(!info.needed)
    {
        if(state->scroll_dragging && state->scroll_drag_axis == axis)
        {
            state->scroll_dragging = false;
        }
        return;
    }

    F32 mouse_axis = axis == Axis2_X ? g_ui.input.mouse.x : g_ui.input.mouse.y;

    if(press_now)
    {
        Rng2F32 thumb = UI_CanvasScrollThumbRect(state, bar->rect, axis, null);
        F32 thumb_start = axis == Axis2_X ? thumb.p0.x : thumb.p0.y;
        F32 thumb_end = axis == Axis2_X ? thumb.p1.x : thumb.p1.y;

        if(mouse_axis >= thumb_start && mouse_axis < thumb_end)
        {
            state->scroll_grab = mouse_axis - thumb_start;
        }
        else
        {
            state->scroll_grab = info.thumb_len * 0.5f;
        }

        state->scroll_dragging = true;
        state->scroll_drag_axis = axis;
    }

    if(state->scroll_dragging && state->scroll_drag_axis == axis &&
       (UI_SigActive(sig) || press_now) && g_ui.input.left_down)
    {
        UI_CanvasScrollSetFromMouse(state, viewport, bar->rect, axis,
                                    mouse_axis, state->scroll_grab);
    }

    if((g_ui.input.left_released || !g_ui.input.left_down) &&
       state->scroll_dragging && state->scroll_drag_axis == axis)
    {
        state->scroll_dragging = false;
    }
}

// internal custom draw: paints the canvas background in world space, then
// delegates content to user code.
function void
UI_CanvasDrawInternal(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, void *user)
{
    (void)box;

    UI_CanvasState *state = (UI_CanvasState *)user;
    UI_CanvasView view = UI_CanvasViewMake(rect, state->world_bounds,
                                           state->view_origin, state->zoom);

    if(state->background.has_color)
    {
        R_PushRect(dl, rect, state->background.color);
    }

    if(state->background.has_image)
    {
        Rng2F32 world_screen = UI_CanvasWorldRectToScreen(view, state->world_bounds);
        Rng2F32 image_clip = Rng2F32_Intersect(clip, world_screen);
        if(!Rng2F32_IsEmpty(image_clip))
        {
            R_SetClip(dl, image_clip);
            UI_DrawImageRect(dl, &state->background.image, world_screen,
                             image_clip, state->background.image.tint, 0.0f);
        }
        R_SetClip(dl, clip);
    }

    if(state->draw)
    {
        R_SetClip(dl, clip);
        state->draw(dl, view, clip, state->draw_user);
    }
}

// interactive canvas surface. UI owns the camera, the background and pointer
// gestures (click vs drag-to-pan); user code owns the content via the draw
// callback. Coordinates given to user code are in world units.
function UI_CanvasInput
UI_Canvas(UI_Key key, UI_CanvasState *state, UI_CanvasOpt opt,
          UI_CanvasDrawFn *draw, void *user)
{
    Assertion(state != null);

    UI_CanvasInput result = {};

    if(!state->inited)
    {
        state->zoom = 1.0f;
        state->view_origin = opt.world_bounds.p0;
    }

    state->world_bounds = opt.world_bounds;
    state->background = opt.background;
    state->background.image = UI_ImageTintNormalize(state->background.image);
    state->draw = draw;
    state->draw_user = user;

    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Pct(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_Box *root = UI_BoxMakeFromKey(UI_BoxFlag_InternalClip, key);
    UI_PushParent(root);
    {
        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *viewport = UI_BoxMake(UI_BoxFlag_Clickable |
                                      UI_BoxFlag_Focusable |
                                      UI_BoxFlag_FocusOnClick |
                                      UI_BoxFlag_InternalClip,
                                      S("###viewport"));
        viewport->custom_draw = UI_CanvasDrawInternal;
        viewport->custom_draw_user = state;

        F32 view_w = Rng2F32_Width(viewport->rect);
        F32 view_h = Rng2F32_Height(viewport->rect);
        F32 world_w = Rng2F32_Width(opt.world_bounds);
        F32 world_h = Rng2F32_Height(opt.world_bounds);

        // fit once the previous layout gives us a real viewport rect.
        if(!state->inited && view_w > 0.0f && view_h > 0.0f &&
           world_w > 0.0f && world_h > 0.0f)
        {
            if(opt.fit_on_init)
            {
                F32 fit = Min(view_w / world_w, view_h / world_h);
                state->zoom = fit > 0.0001f ? fit : 1.0f;

                Vec2F32 world_center = Rng2F32_Center(opt.world_bounds);
                state->view_origin = V2(world_center.x - (view_w * 0.5f) / state->zoom,
                                        world_center.y - (view_h * 0.5f) / state->zoom);
            }
            else
            {
                state->zoom = 1.0f;
                state->view_origin = opt.world_bounds.p0;
            }
            state->inited = true;
        }

        state->viewport_size = V2(view_w, view_h);
        if(state->inited)
        {
            UI_CanvasClampView(state, viewport->rect);
        }

        UI_Signal sig = UI_SignalFromBox(viewport);
        B32 press_now = UI_SigPressed(sig) && g_ui.input.left_pressed && viewport->hovered;
        B32 clicked = false;

        if(g_ui.input.focus_lost)
        {
            state->press_pending = false;
            state->panning = false;
            state->scroll_dragging = false;
        }

        if(press_now)
        {
            state->press_pending = true;
            state->panning = false;
            state->press_mouse = g_ui.input.mouse;
            state->press_view_origin = state->view_origin;
            state->press_zoom = state->zoom;
        }

        if(state->press_pending && g_ui.input.left_down && !press_now)
        {
            Vec2F32 delta = Vec2F32_Sub(g_ui.input.mouse, state->press_mouse);
            if(Abs(delta.x) > UI_CANVAS_PAN_THRESHOLD ||
               Abs(delta.y) > UI_CANVAS_PAN_THRESHOLD)
            {
                state->press_pending = false;
                state->panning = true;
            }
        }

        if(state->panning && g_ui.input.left_down)
        {
            F32 zoom = state->press_zoom > 0.0001f ? state->press_zoom : 1.0f;
            Vec2F32 delta = Vec2F32_Sub(g_ui.input.mouse, state->press_mouse);
            state->view_origin = V2(state->press_view_origin.x - delta.x / zoom,
                                    state->press_view_origin.y - delta.y / zoom);
            if(state->inited)
            {
                UI_CanvasClampView(state, viewport->rect);
            }
        }

        if(g_ui.input.left_released)
        {
            if(state->press_pending && !state->panning && viewport->hovered)
            {
                clicked = true;
            }
            state->press_pending = false;
            state->panning = false;
        }

        if(!g_ui.input.left_down && !g_ui.input.left_released)
        {
            state->press_pending = false;
            state->panning = false;
        }

        //- wheel zoom around the cursor
        if(opt.zoom_enabled && state->inited && viewport->hovered && !state->panning &&
           g_ui.input.wheel != 0.0f)
        {
            F32 wheel = g_ui.input.wheel;
            if(wheel > 12.0f) wheel = 12.0f;
            if(wheel < -12.0f) wheel = -12.0f;

            F32 factor = powf(UI_CANVAS_WHEEL_STEP, wheel);
            UI_CanvasZoomAt(state, viewport->rect, g_ui.input.mouse, factor);
        }

        //- keyboard zoom when the canvas has focus (- / +)
        if(opt.zoom_enabled && state->inited &&
           UI_KeyMatch(viewport->key, g_ui.focus_key))
        {
            Vec2F32 view_center = Rng2F32_Center(viewport->rect);
            for(U32 i = 0; i < g_ui.event_count; i += 1)
            {
                if(g_ui.event_eaten[i]) continue;

                UI_Event *ev = &g_ui.events[i];
                if(ev->kind != UI_EventKind_Key) continue;

                F32 factor = 0.0f;
                switch(ev->key)
                {
                    case VK_OEM_MINUS:
                    case VK_SUBTRACT:
                    {
                        factor = 1.0f / UI_CANVAS_ZOOM_STEP;
                    } break;

                    case VK_OEM_PLUS:
                    case VK_ADD:
                    {
                        factor = UI_CANVAS_ZOOM_STEP;
                    } break;

                    default: break;
                }

                if(factor != 0.0f)
                {
                    UI_CanvasZoomAt(state, viewport->rect, view_center, factor);
                    g_ui.event_eaten[i] = true;
                    g_ui.key_events_eaten += 1;
                }
            }
        }

        //- zoom overlay: - / + around the viewport center
        if(opt.zoom_enabled && state->inited && view_w > 0.0f && view_h > 0.0f)
        {
            UI_Attach attach = {};
            attach.self = UI_Anchor_TopRight;
            attach.parent = UI_Anchor_TopRight;
            attach.offset = V2(-UI_Em(0.6f), UI_Em(0.6f));
            attach.to_viewport = false;

            UI_SetNextFlags(UI_BoxFlag_Floating |
                            UI_BoxFlag_InternalDrawBackground |
                            UI_BoxFlag_InternalDrawBorder);
            UI_SetNextAttach(attach);
            UI_SetNextPad(UI_Em(0.25f));
            UI_SetNextGap(UI_Em(0.25f));
            UI_SetNextBg(Theme_Alpha(Theme_Panel, 0.90f));
            UI_SetNextBorderColor(Theme_Alpha(Theme_Line, 0.90f));

            UI_Box *controls = UI_BoxMake(UI_BoxFlag_InternalLayoutRow, S("###zoom_controls"));
            UI_PushParent(controls);
            {
                UI_Signal minus_sig = UI_Button(S("-"));
                UI_Signal plus_sig = UI_Button(S("+"));

                B8 zoomed = false;
                Vec2F32 view_center = Rng2F32_Center(viewport->rect);
                if(UI_SigClicked(minus_sig))
                {
                    UI_CanvasZoomAt(state, viewport->rect, view_center,
                                    1.0f / UI_CANVAS_ZOOM_STEP);
                    zoomed = true;
                }
                if(UI_SigClicked(plus_sig))
                {
                    UI_CanvasZoomAt(state, viewport->rect, view_center,
                                    UI_CANVAS_ZOOM_STEP);
                    zoomed = true;
                }

                // zoom controls never keep keyboard focus: it returns to the
                // canvas (without enabling accessibility ring if clicked).
                if(zoomed)
                {
                    UI_FocusSet(viewport->key);
                }

                UI_SetNextWidth(UI_EmSize(4.0f, 0.0f));
                UI_SetNextHeight(UI_EmSize(1.5f, 0.0f));
                UI_SetNextPad(0.0f);
                UI_BoxMake(UI_BoxFlag_InternalDrawText | UI_BoxFlag_InternalTextCenter,
                           String8_Format(g_ui.frame_arena, "%d%%",
                                           (S32)(state->zoom * 100.0f + 0.5f)));
            }
            UI_PopParent();
        }

        //- overlay scrollbars (only for axes whose scaled content overflows)
        if(state->inited && view_w > 0.0f && view_h > 0.0f)
        {
            F32 content_w = world_w * state->zoom;
            F32 content_h = world_h * state->zoom;
            B8 need_x = content_w > view_w + 0.001f;
            B8 need_y = content_h > view_h + 0.001f;

            if(need_x)
            {
                UI_CanvasScrollbar(UI_KeyFromString(root->key, S("###scroll_x")),
                                   state, Axis2_X, viewport->rect, view_w, view_h);
            }
            else if(state->scroll_dragging && state->scroll_drag_axis == Axis2_X)
            {
                state->scroll_dragging = false;
            }

            if(need_y)
            {
                UI_CanvasScrollbar(UI_KeyFromString(root->key, S("###scroll_y")),
                                   state, Axis2_Y, viewport->rect, view_w, view_h);
            }
            else if(state->scroll_dragging && state->scroll_drag_axis == Axis2_Y)
            {
                state->scroll_dragging = false;
            }
        }

        if(state->inited)
        {
            UI_CanvasClampView(state, viewport->rect);
        }

        UI_CanvasView view = UI_CanvasViewMake(viewport->rect, opt.world_bounds,
                                               state->view_origin, state->zoom);

        result.hovered = (B8)viewport->hovered;
        result.focused = (B8)UI_KeyMatch(viewport->key, g_ui.focus_key);
        result.clicked = (B8)clicked;
        result.panning = state->panning;
        result.mouse_screen = g_ui.input.mouse;
        result.mouse_world = UI_CanvasScreenToWorld(view, g_ui.input.mouse);
    }
    UI_PopParent();

    return result;
}

// Computes the caret-following scroll offsets for a text input box. Runs in
// UI_End after layout so UI_Draw never mutates box state.
function void
UI_TextBoxScrollUpdate(UI_Box *box)
{
    if(!box || !box->font) return;
    String8 text = box->string;
    Font *font = box->font;
    F32 line_height = font->line_height;
    UI_Insets inset = UI_ContentInset(box);
    F32 text_width = Max(0.0f, Rng2F32_Width(box->rect) - inset.l - inset.r);
    F32 text_height = Max(0.0f, Rng2F32_Height(box->rect) - inset.t - inset.b);

    if(text_height < line_height) text_height = line_height;

    B32 multiline = (box->flags & UI_BoxFlag_TextMultiline) != 0;

    USize caret = (USize)box->text_caret;
    if(caret > text.len) caret = text.len;

    USize caret_line_start = String8_LineStart(text, caret);
    String8 caret_line;
    caret_line.data = text.data + caret_line_start;
    caret_line.len = text.len - caret_line_start;

    F32 caret_x = R_TextXFromIndex(font, 0.0f, caret_line, caret - caret_line_start);
    F32 caret_y = (F32)UI_TextLineIndex(text, caret_line_start) * line_height;

    if(caret_x + 2.0f > text_width) box->text_scroll_x = caret_x + 2.0f - text_width;
    if(caret_x < box->text_scroll_x) box->text_scroll_x = caret_x;
    if(caret_y + line_height > text_height + box->text_scroll_y) box->text_scroll_y = caret_y + line_height - text_height;
    if(caret_y < box->text_scroll_y) box->text_scroll_y = caret_y;
    if(box->text_scroll_x < 0.0f) box->text_scroll_x = 0.0f;
    if(box->text_scroll_y < 0.0f) box->text_scroll_y = 0.0f;

    if(multiline)
    {
        box->text_scroll_x = 0.0f;
    }
    else
    {
        F32 full_width = R_TextXFromIndex(font, 0.0f, text, text.len);
        F32 max_scroll = Max(0.0f, full_width - text_width);
        box->text_scroll_x = Clamp(0.0f, box->text_scroll_x, max_scroll);
    }
}

// draws selection, text and caret for a UI_BoxFlag_TextInput box.
function void
UI_TextBoxDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Rng2F32 clip, Font *font)
{
    String8 text = box->string;
    F32 line_height = font->line_height;
    UI_Insets inset = UI_ContentInset(box);

    B32 multiline = (box->flags & UI_BoxFlag_TextMultiline) != 0;

    // the box's own content must be clipped to the box (inputs must not spill
    // text over their own borders).
    Rng2F32 inner = Rng2F32_Make(V2(rect.p0.x + box->border_width.l, rect.p0.y + box->border_width.t),
                                V2(rect.p1.x - box->border_width.r, rect.p1.y - box->border_width.b));
    R_SetClip(dl, Rng2F32_Intersect(clip, inner));

    //- caret position, in unscrolled text space
    USize caret = (USize)box->text_caret;
    if(caret > text.len) caret = text.len;

    USize caret_line_start = String8_LineStart(text, caret);
    String8 caret_line;
    caret_line.data = text.data + caret_line_start;
    caret_line.len = text.len - caret_line_start;

    F32 caret_x = R_TextXFromIndex(font, 0.0f, caret_line, caret - caret_line_start);
    F32 caret_y = (F32)UI_TextLineIndex(text, caret_line_start) * line_height;

    F32 origin_x = rect.p0.x + inset.l - Floor(box->text_scroll_x);
    F32 text_top = UI_TextBoxTop(box, rect, font, multiline, UI_TextLineCount(text));

    //- selection background, line by line
    U64 sel_begin = box->text_sel_begin;
    U64 sel_end = box->text_sel_end;
    if(sel_begin > sel_end)
    {
        U64 swap = sel_begin;
        sel_begin = sel_end;
        sel_end = swap;
    }

    if(sel_end > sel_begin)
    {
        USize line_start = 0;
        S32 line_index = 0;

        while(line_start <= text.len)
        {
            USize line_end = String8_LineEnd(text, line_start);

            U64 a = sel_begin > (U64)line_start ? sel_begin : (U64)line_start;
            U64 b = sel_end < (U64)line_end ? sel_end : (U64)line_end;

            if(b > a)
            {
                String8 line;
                line.data = text.data + line_start;
                line.len = line_end - line_start;

                F32 x0 = R_TextXFromIndex(font, 0.0f, line, (USize)(a - line_start));
                F32 x1 = R_TextXFromIndex(font, 0.0f, line, (USize)(b - line_start));

                R_PushRect(dl,
                           Rng2F32_FromXYWH(origin_x + x0,
                                           text_top + (F32)line_index * line_height,
                                           x1 - x0,
                                           line_height),
                           Theme_Alpha(Theme_Selection, Theme_Selection.a * box->opacity));
            }

            if(line_end >= text.len) break;

            line_start = line_end + 1;
            line_index += 1;
        }
    }

    Vec4F32 text_color = UI_ColorOpacity(box->text_color, box->opacity);

    //- text
    if(text.len > 0)
    {
        R_PushTextRange(dl, font, origin_x, text_top + font->ascent, text, text.len, text_color);
    }

    //- caret
    if(box->text_caret_on)
    {
        R_PushRect(dl,
                   Rng2F32_FromXYWH(origin_x + Floor(caret_x),
                                   text_top + caret_y,
                                   1.0f,
                                   line_height),
                   text_color);
    }
}

// non-editable text with alignment + ellipsis truncation.
function void
UI_TextLabelDraw(R_DrawList *dl, UI_Box *box, Rng2F32 rect, Font *font)
{
    String8 display = UI_DisplayPartFromString(box->string);

    if(!font || display.len == 0)
    {
        return;
    }

    Vec2F32 dim = UI_BoxTextSize(box);
    F32 scale = box->text_scale;
    dim.x *= scale;
    dim.y *= scale;

    S32 line_count = 1;
    for(USize i = 0; i < display.len; ++i)
    {
        if(display.data[i] == '\n') line_count += 1;
    }

    F32 visual_height = ((font->ascent - font->descent) + (F32)(line_count - 1) * font->line_height) * scale;

    // content box = rect minus border and per-side padding.
    UI_Insets inset = UI_ContentInset(box);
    Rng2F32 content = Rng2F32_Make(V2(rect.p0.x + inset.l, rect.p0.y + inset.t),
                                  V2(Max(rect.p0.x + inset.l, rect.p1.x - inset.r),
                                     Max(rect.p0.y + inset.t, rect.p1.y - inset.b)));

    // available width inside the padding (plus 1px of slack so that rounding
    // never truncates text that exactly fits); text wider than that is cut
    // with an ellipsis unless the box opts out.
    F32 available = Max(0.0f, Rng2F32_Width(content) + 1.0f);
    F32 text_width = Min(dim.x, available);
    F32 x = content.p0.x;

    switch(box->text_align)
    {
        case UI_TextAlign_Left:   x = content.p0.x; break;
        case UI_TextAlign_Center: x = content.p0.x + (Rng2F32_Width(content) - text_width) * 0.5f; break;
        case UI_TextAlign_Right:  x = content.p1.x - text_width; break;
        default: break;
    }

    F32 valign = 0.0f;
    switch(box->text_valign)
    {
        case UI_VAlign_Top:    valign = 0.0f; break;
        case UI_VAlign_Bottom: valign = 1.0f; break;
        default:               valign = 0.5f; break;
    }

    F32 baseline = content.p0.y + (Rng2F32_Height(content) - visual_height) * valign + font->ascent * scale;
    Vec4F32 base_text = box->text_color;
    if(box->flags & UI_BoxFlag_InternalDrawHotEffects)
    {
        base_text = Vec4F32_Lerp(base_text, V4(1.0f, 1.0f, 1.0f, base_text.a), box->hot_t * 0.22f);
    }
    Vec4F32 text_color = UI_ColorOpacity(base_text, box->opacity);

    if(box->flags & UI_BoxFlag_DisableTrunc)
    {
        if(scale != 1.0f)
        {
            R_PushTextScaled(dl, font, Floor(x), Floor(baseline), display, scale, text_color);
        }
        else
        {
            R_PushText(dl, font, Floor(x), Floor(baseline), display, text_color);
        }
    }
    else if(scale != 1.0f)
    {
        R_PushTextClippedScaled(dl, font, Floor(x), Floor(baseline), display, available, scale, text_color);
    }
    else
    {
        R_PushTextClipped(dl, font, Floor(x), Floor(baseline), display, available, text_color);
    }

    //- mnemonic underline (menu bar triggers): only while Alt is held, while
    //  the keyboard menu mode is active, or in accessibility mode.
    B8 has_mnemonic = (box->flags & UI_BoxFlag_InternalDrawMnemonic) != 0 &&
                      box->mnemonic_index >= 0 &&
                      (USize)box->mnemonic_index < display.len;
    B8 mnemonic_mode = g_ui.input.alt_down || g_ui.menu_kb_mode || g_ui.accessibility_mode;
    B8 draw_mnemonic = has_mnemonic && mnemonic_mode;
    if(draw_mnemonic)
    {
        USize index = (USize)box->mnemonic_index;
        F32 prefix_w = R_TextXFromIndex(font, 0.0f, display, index);
        F32 glyph_end_w = R_TextXFromIndex(font, 0.0f, display, index + 1);
        F32 underline_x = Floor(x) + prefix_w * scale;
        F32 underline_w = Max(1.0f, (glyph_end_w - prefix_w) * scale);
        F32 underline_y = Floor(baseline) + Max(1.0f, 2.0f * scale);
        R_PushRect(dl, Rng2F32_FromXYWH(underline_x, underline_y, underline_w, 1.0f), text_color);
    }
}

//
// POPUPS & TOOLTIPS
//
// Hover text tip: set UI_SetNextHoverText (or box->hover_text) on any box and
// the core builds the tooltip automatically in UI_End once the box has been
// hovered for g_ui_tooltip_delay seconds. UI_TooltipBegin/End remain available
// for tooltips with custom content.
//
#define UI_TOOLTIP_DELAY_SECONDS g_ui_tooltip_delay // legacy alias

function F32
UI_HoverTime(UI_Signal sig)
{
    return sig.box ? sig.box->hover_time : 0.0f;
}

// Popup open/close requests made while building are committed in UI_End so
// every widget in a frame sees the same committed popup state.
function void
UI_PopupRequestOpen(UI_Key key)
{
    UI_State *ui = &g_ui;
    ui->next_open_popup_key = key;
    ui->popup_key_requested = true;
}

function void
UI_PopupRequestClose(void)
{
    UI_PopupRequestOpen(UI_KeyZero());
}

// Builds a popup panel in the popup layer (painted above the main tree), at
// anchor_position. Leaves the panel as the active parent.
function UI_Box *
UI_PopupBegin(UI_Key key, Vec2F32 anchor_position)
{
    UI_State *ui = &g_ui;

    UI_PushParent(ui->popup_root);
    ui->popup_depth += 1;
    ui->popup_built = true;

    UI_SetNextFlags(UI_BoxFlag_Floating |
                    UI_BoxFlag_KeepOnScreen |
                    UI_BoxFlag_InternalDrawBackground |
                    UI_BoxFlag_InternalDrawBorder |
                    UI_BoxFlag_InternalDrawDropShadow |
                    UI_BoxFlag_InternalClip);
    UI_SetNextFixedPos(anchor_position);
    UI_SetNextPad(0.0f);
    UI_SetNextBg(Theme_Surface);
    UI_SetNextBorderColor(Theme_Line);
    UI_SetNextCornerRadius(6.0f);
    UI_SetNextShadow(5.0f, 16.0f, 0.20f);

    UI_Box *panel = UI_BoxMakeFromKey(0, key);
    UI_PushParent(panel);

    return panel;
}

function void
UI_PopupEnd(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->popup_depth > 0);

    UI_PopParent(); // panel
    ui->popup_depth -= 1;
    UI_PopParent(); // popup root
}

// Combobox trigger behaviour: click toggles; returns whether this dropdown is
// currently open (so builder code knows whether to build its popup).
function B32
UI_DropdownToggle(UI_Signal trigger)
{
    UI_State *ui = &g_ui;

    if(UI_SigClicked(trigger))
    {
        B8 is_open = (B8)UI_KeyMatch(ui->open_popup_key, trigger.box->key);
        if(is_open)
        {
            UI_PopupRequestClose();
        }
        else
        {
            UI_PopupRequestOpen(trigger.box->key);
        }
    }

    UI_Key effective_key = ui->popup_key_requested ? ui->next_open_popup_key
                                                   : ui->open_popup_key;
    return UI_KeyMatch(effective_key, trigger.box->key);
}

// Builds a floating box at the mouse, clamped to the viewport, in the tooltip
// layer (painted above everything, including popups).
function void
UI_TooltipBegin(void)
{
    UI_State *ui = &g_ui;

    ui->tooltip_build_depth += 1;
    ui->tooltip_built = true;

    UI_PushParent(ui->tooltip_root);

    UI_SetNextFlags(UI_BoxFlag_Floating |
                    UI_BoxFlag_KeepOnScreen |
                    UI_BoxFlag_InternalDrawBackground |
                    UI_BoxFlag_InternalDrawBorder |
                    UI_BoxFlag_InternalDrawDropShadow |
                    UI_BoxFlag_InternalClip);
    UI_SetNextFixedPos(V2(ui->input.mouse.x + UI_Em(0.8f), ui->input.mouse.y + UI_Em(1.0f)));
    UI_SetNextPad(UI_Em(0.3f));
    UI_SetNextBg(Theme_Alpha(Theme_Surface, 0.98f));
    UI_SetNextBorderColor(Theme_Line);
    UI_SetNextCornerRadius(4.0f);
    UI_SetNextShadow(3.0f, 10.0f, 0.20f);

    // unique key per tooltip built in this frame: two manual tooltips in one
    // frame must not collide in the box cache
    String8 box_key = String8_Format(ui->frame_arena, "###tooltip_%u", ui->tooltip_seq);
    ui->tooltip_seq += 1;
    UI_Box *box = UI_BoxMake(0, box_key);
    UI_PushParent(box);
}

function void
UI_TooltipEnd(void)
{
    UI_State *ui = &g_ui;

    UI_PopParent(); // box
    UI_PopParent(); // tooltip root
    ui->tooltip_build_depth -= 1;
}

//
// CONTEXT MENUS
//

#define UI_MENU_FONT_SIZE 13.0f
#define UI_MENU_ITEM_HEIGHT (UI_Em(1.3f))
#define UI_MENU_WIDTH (UI_Em(9.5f))

function void
UI_MenuOpen(UI_Key key, Vec2F32 at)
{
    UI_State *ui = &g_ui;

    ui->open_popup_key = key;
    ui->open_submenu_key = UI_KeyZero();
    ui->next_submenu_key = UI_KeyZero();
    ui->menu_anchor = at;
    ui->menu_bar_popup_key = UI_KeyZero();
    ui->next_menu_bar_popup_key = UI_KeyZero();
    ui->menu_bar_popup_requested = false;
}

function void
UI_MenuClose(void)
{
    UI_State *ui = &g_ui;

    ui->open_popup_key = UI_KeyZero();
    ui->open_submenu_key = UI_KeyZero();
    ui->next_submenu_key = UI_KeyZero();
    ui->menu_bar_popup_key = UI_KeyZero();
    ui->next_menu_bar_popup_key = UI_KeyZero();
    ui->menu_bar_popup_requested = false;
}

// Opens a menu-bar dropdown in the same frame (popup request is committed in
// UI_End) and records that the popup belongs to the menu bar.
function void
UI_MenuBarRequestOpen(UI_Key key)
{
    UI_State *ui = &g_ui;

    ui->next_open_popup_key = key;
    ui->popup_key_requested = true;
    ui->next_menu_bar_popup_key = key;
    ui->menu_bar_popup_requested = true;
}

function char
UI_AsciiUpper(char c)
{
    B8 lower = c >= 'a' && c <= 'z';
    if(lower)
    {
        return (char)(c - 'a' + 'A');
    }
    return c;
}

function S32
UI_MenuFindMnemonicIndex(String8 label, char mnemonic)
{
    String8 display = UI_DisplayPartFromString(label);
    char upper_mnemonic = UI_AsciiUpper(mnemonic);
    for(USize i = 0; i < display.len; i += 1)
    {
        if(UI_AsciiUpper(display.data[i]) == upper_mnemonic)
        {
            return (S32)i;
        }
    }
    return -1;
}

function UI_Key
UI_MenuMainPanelKey(UI_Key menu_key)
{
    return UI_KeyFromString(menu_key, S("###menu_bar_panel"));
}

function UI_Key
UI_MenuSubPanelKey(UI_Key item_key)
{
    return UI_KeyFromString(item_key, S("###subpanel"));
}

function void
UI_MenuBarRegisterEntry(UI_Key box_key, UI_Key menu_key, char mnemonic, B8 enabled)
{
    UI_State *ui = &g_ui;
    if(ui->menu_bar_entry_count >= UI_MENU_BAR_MAX_ENTRIES)
    {
        return;
    }
    UI_MenuBarEntry *entry = &ui->menu_bar_entries[ui->menu_bar_entry_count++];
    entry->box_key = box_key;
    entry->menu_key = menu_key;
    entry->mnemonic = mnemonic;
    entry->enabled = enabled;
}

function UI_MenuBarEntry *
UI_MenuBarEntryFindBox(UI_Key box_key)
{
    UI_State *ui = &g_ui;
    for(U32 i = 0; i < ui->menu_bar_entry_count; i += 1)
    {
        if(UI_KeyMatch(ui->menu_bar_entries[i].box_key, box_key))
        {
            return &ui->menu_bar_entries[i];
        }
    }
    return null;
}

function UI_MenuBarEntry *
UI_MenuBarEntryFindMenu(UI_Key menu_key)
{
    UI_State *ui = &g_ui;
    for(U32 i = 0; i < ui->menu_bar_entry_count; i += 1)
    {
        if(UI_KeyMatch(ui->menu_bar_entries[i].menu_key, menu_key))
        {
            return &ui->menu_bar_entries[i];
        }
    }
    return null;
}

function UI_MenuBarEntry *
UI_MenuBarEntryFirstEnabled(void)
{
    UI_State *ui = &g_ui;
    for(U32 i = 0; i < ui->menu_bar_entry_count; i += 1)
    {
        if(ui->menu_bar_entries[i].enabled)
        {
            return &ui->menu_bar_entries[i];
        }
    }
    return null;
}

function UI_MenuBarEntry *
UI_MenuBarEntryStep(UI_Key from_menu_key, S32 step)
{
    UI_State *ui = &g_ui;
    U32 count = ui->menu_bar_entry_count;
    if(count == 0)
    {
        return null;
    }

    S32 current_index = -1;
    for(U32 i = 0; i < count; i += 1)
    {
        if(UI_KeyMatch(ui->menu_bar_entries[i].menu_key, from_menu_key))
        {
            current_index = (S32)i;
            break;
        }
    }
    if(current_index < 0)
    {
        return UI_MenuBarEntryFirstEnabled();
    }

    for(U32 k = 1; k <= count; k += 1)
    {
        S32 index = (current_index + step * (S32)k) % (S32)count;
        if(index < 0) index += (S32)count;
        UI_MenuBarEntry *entry = &ui->menu_bar_entries[index];
        B8 selectable = entry->enabled;
        if(selectable)
        {
            return entry;
        }
    }
    return null;
}

function void
UI_MenuRegisterEntry(UI_Key item_key, UI_Key panel_key, B8 enabled, B8 has_submenu)
{
    UI_State *ui = &g_ui;
    B8 menu_bar_building = ui->menu_bar_menu_building;
    if(!menu_bar_building)
    {
        return;
    }
    if(ui->menu_entry_count >= UI_MENU_MAX_ENTRIES)
    {
        return;
    }

    UI_MenuEntry *entry = &ui->menu_entries[ui->menu_entry_count++];
    entry->item_key = item_key;
    entry->panel_key = panel_key;
    entry->parent_item_key = ui->menu_build_parent_item_key;
    entry->enabled = enabled;
    entry->has_submenu = has_submenu;
}

function void
UI_MenuKbApplyPendingSelection(UI_Key item_key, UI_Key panel_key, B8 enabled)
{
    UI_State *ui = &g_ui;
    B8 kb_mode = ui->menu_kb_mode;
    B8 pending = ui->menu_kb_select_first_pending;
    B8 panel_match = (B8)UI_KeyMatch(panel_key, ui->menu_kb_select_panel_key);
    B8 select_now = kb_mode && pending && enabled && panel_match;
    if(select_now)
    {
        ui->menu_kb_selected_key = item_key;
        ui->menu_kb_select_first_pending = false;
    }
}

function UI_MenuEntry *
UI_MenuEntryFindPrev(UI_Key item_key)
{
    UI_State *ui = &g_ui;
    for(U32 i = 0; i < ui->menu_entry_count_prev; i += 1)
    {
        if(UI_KeyMatch(ui->menu_entries_prev[i].item_key, item_key))
        {
            return &ui->menu_entries_prev[i];
        }
    }
    return null;
}

function B8
UI_MenuEntrySelectable(const UI_MenuEntry *entry, UI_Key panel_key)
{
    B8 same_panel = (B8)UI_KeyMatch(entry->panel_key, panel_key);
    return (B8)(entry->enabled && same_panel);
}

function UI_Key
UI_MenuKbFirstEnabled(UI_Key panel_key)
{
    UI_State *ui = &g_ui;
    for(U32 i = 0; i < ui->menu_entry_count_prev; i += 1)
    {
        UI_MenuEntry *entry = &ui->menu_entries_prev[i];
        if(UI_MenuEntrySelectable(entry, panel_key))
        {
            return entry->item_key;
        }
    }
    return UI_KeyZero();
}

function UI_Key
UI_MenuKbLastEnabled(UI_Key panel_key)
{
    UI_State *ui = &g_ui;
    for(S32 i = (S32)ui->menu_entry_count_prev - 1; i >= 0; i -= 1)
    {
        UI_MenuEntry *entry = &ui->menu_entries_prev[i];
        if(UI_MenuEntrySelectable(entry, panel_key))
        {
            return entry->item_key;
        }
    }
    return UI_KeyZero();
}

function UI_Key
UI_MenuKbStepEnabled(UI_Key panel_key, UI_Key from_key, S32 step)
{
    UI_State *ui = &g_ui;
    U32 count = ui->menu_entry_count_prev;
    if(count == 0)
    {
        return UI_KeyZero();
    }

    S32 from_index = -1;
    for(U32 i = 0; i < count; i += 1)
    {
        UI_MenuEntry *entry = &ui->menu_entries_prev[i];
        if(UI_KeyMatch(entry->item_key, from_key) &&
           UI_MenuEntrySelectable(entry, panel_key))
        {
            from_index = (S32)i;
            break;
        }
    }
    if(from_index < 0)
    {
        return step < 0 ? UI_MenuKbLastEnabled(panel_key)
                        : UI_MenuKbFirstEnabled(panel_key);
    }

    for(U32 k = 1; k <= count; k += 1)
    {
        S32 index = (from_index + step * (S32)k) % (S32)count;
        if(index < 0) index += (S32)count;
        UI_MenuEntry *entry = &ui->menu_entries_prev[index];
        if(UI_MenuEntrySelectable(entry, panel_key))
        {
            return entry->item_key;
        }
    }
    return UI_KeyZero();
}

function UI_Key
UI_MenuKbActivePanelKey(void)
{
    UI_State *ui = &g_ui;
    B8 submenu_open = !UI_KeyMatch(ui->open_submenu_key, UI_KeyZero());
    if(submenu_open)
    {
        return UI_MenuSubPanelKey(ui->open_submenu_key);
    }
    return UI_MenuMainPanelKey(ui->menu_bar_popup_key);
}

function void
UI_MenuKbOpenEntry(UI_MenuBarEntry *entry, B8 request_open)
{
    UI_State *ui = &g_ui;
    B8 valid_entry = entry != null;
    if(!valid_entry)
    {
        return;
    }

    ui->menu_kb_mode = true;
    ui->accessibility_mode = true;
    ui->menu_kb_trigger_key = entry->box_key;
    ui->menu_kb_return_focus_key = entry->box_key;
    ui->menu_kb_selected_key = UI_KeyZero();
    ui->menu_kb_activate_key = UI_KeyZero();
    ui->menu_kb_select_first_pending = true;
    ui->menu_kb_select_panel_key = UI_MenuMainPanelKey(entry->menu_key);
    ui->menu_kb_restore_focus = false;
    ui->menu_kb_escape_submenu = false;
    ui->open_submenu_key = UI_KeyZero();
    ui->next_submenu_key = UI_KeyZero();
    UI_FocusSet(entry->box_key);
    ui->request_extra_frame = true;

    if(request_open)
    {
        UI_MenuBarRequestOpen(entry->menu_key);
    }
}

function void
UI_MenuKbSwitchToEntry(UI_MenuBarEntry *entry)
{
    UI_MenuKbOpenEntry(entry, true);
}

function void
UI_MenuKbOpenSubmenu(UI_MenuEntry *selected)
{
    UI_State *ui = &g_ui;

    UI_Key sub_item = selected->item_key;
    UI_Key sub_panel = UI_MenuSubPanelKey(sub_item);
    ui->open_submenu_key = sub_item;
    ui->next_submenu_key = sub_item;
    ui->menu_kb_activate_key = UI_KeyZero();

    UI_Key first_child = UI_MenuKbFirstEnabled(sub_panel);
    B8 has_first_child = !UI_KeyMatch(first_child, UI_KeyZero());
    if(has_first_child)
    {
        ui->menu_kb_selected_key = first_child;
        ui->menu_kb_select_first_pending = false;
    }
    else
    {
        ui->menu_kb_selected_key = UI_KeyZero();
        ui->menu_kb_select_first_pending = true;
        ui->menu_kb_select_panel_key = sub_panel;
    }
    ui->request_extra_frame = true;
}

// Flat menu-bar trigger with Windows-like behavior: click opens/closes its
// dropdown; while another menu-bar dropdown is open, hovering or clicking this
// trigger switches to it. Writes the dropdown anchor (below the trigger) to
// out_anchor. The caller then calls UI_MenuBeginAt(key, anchor) after building
// all triggers so only the effective open menu is built, even when a hover in
// this frame switched away from the previously open one.
function void
UI_MenuBarItem(UI_Key key, String8 label, B8 enabled, char mnemonic, Vec2F32 *out_anchor)
{
    UI_State *ui = &g_ui;

    UI_Key effective_before = ui->popup_key_requested ? ui->next_open_popup_key
                                                      : ui->open_popup_key;
    B8 is_open_before = (B8)UI_KeyMatch(effective_before, key);

    UI_SetNextWidth(UI_TextContent(0.0f, 0.0f));
    UI_SetNextHeight(UI_Px(24.0f, 0.0f));
    UI_SetNextPadding(UI_InsetsMake(10.0f, 0.0f, 10.0f, 0.0f));
    UI_SetNextCornerRadius(4.0f);
    UI_SetNextTextSize(13.0f);
    UI_SetNextTextColor(enabled ? Theme_Text : Theme_MenuDisabledText);

    UI_BoxFlags flags = UI_BoxFlag_MenuBarTrigger |
                        UI_BoxFlag_InternalDrawBackground |
                        UI_BoxFlag_InternalDrawText |
                        UI_BoxFlag_InternalTextCenter;
    if(enabled)
    {
        flags |= UI_BoxFlag_Clickable | UI_BoxFlag_Focusable;
    }

    UI_Box *box = UI_BoxMakeFromKey(flags, key);
    box->string = String8_CloneZ(ui->frame_arena, label);

    String8 display = UI_DisplayPartFromString(label);
    S32 mnemonic_index = UI_MenuFindMnemonicIndex(label, mnemonic);
    B8 has_mnemonic = mnemonic_index >= 0 && (USize)mnemonic_index < display.len;
    box->mnemonic_index = has_mnemonic ? mnemonic_index : -1;
    box->mnemonic = mnemonic;
    if(has_mnemonic)
    {
        box->flags |= UI_BoxFlag_InternalDrawMnemonic;
    }
    UI_MenuBarRegisterEntry(box->key, key, mnemonic, enabled);

    B8 hovered = (B8)box->hovered;
    UI_Signal sig = UI_SignalFromBox(box);
    B8 open_popup_now = !UI_KeyMatch(ui->open_popup_key, UI_KeyZero());
    B8 trigger_accept_suppressed = open_popup_now;
    B8 keyboard_activate = enabled &&
                           (box->flags & UI_BoxFlag_Focusable) != 0 &&
                           UI_KeyMatch(box->key, ui->focus_key) &&
                           ui->accessibility_mode &&
                           ui->input.accept_pressed &&
                           !trigger_accept_suppressed;

    B8 menu_bar_active = !UI_KeyMatch(ui->menu_bar_popup_key, UI_KeyZero());
    B8 clicked = enabled && UI_SigClicked(sig);

    if(clicked)
    {
        if(is_open_before)
        {
            UI_PopupRequestClose();
            B8 close_by_keyboard = keyboard_activate;
            if(close_by_keyboard)
            {
                ui->menu_kb_mode = false;
                ui->menu_kb_selected_key = UI_KeyZero();
                ui->menu_kb_activate_key = UI_KeyZero();
                ui->menu_kb_select_first_pending = false;
                ui->menu_kb_return_focus_key = box->key;
                ui->menu_kb_restore_focus = true;
                ui->accessibility_mode = true;
                ui->request_extra_frame = true;
            }
        }
        else
        {
            UI_MenuBarRequestOpen(key);
            if(keyboard_activate)
            {
                UI_MenuBarEntry *entry = UI_MenuBarEntryFindBox(box->key);
                UI_MenuKbOpenEntry(entry, false);
                ui->request_extra_frame = true;
            }
        }
    }
    else
    {
        B8 switch_on_hover = enabled && menu_bar_active && hovered &&
                             !is_open_before && !ui->suppress_input &&
                             !ui->menu_kb_mode;
        if(switch_on_hover)
        {
            UI_MenuBarRequestOpen(key);
        }
    }

    UI_Key effective_after = ui->popup_key_requested ? ui->next_open_popup_key
                                                     : ui->open_popup_key;
    B8 is_open = (B8)UI_KeyMatch(effective_after, key);
    B8 trigger_focused = (B8)UI_KeyMatch(box->key, UI_FocusEffectiveKey());
    B8 kb_focus_highlight = ui->menu_kb_mode && trigger_focused && enabled;

    Vec4F32 bg = Theme_Alpha(Theme_Accent, 0.0f);
    if(is_open || kb_focus_highlight)
    {
        bg = Theme_Alpha(Theme_Accent, 0.14f);
        box->text_color = Theme_Text;
    }
    else if(hovered && enabled && !ui->suppress_input && !ui->menu_kb_mode)
    {
        bg = Theme_Alpha(Theme_Accent, 0.08f);
    }
    box->background = UI_BackgroundColor(bg);

    if(out_anchor)
    {
        out_anchor->x = box->rect.p0.x;
        out_anchor->y = box->rect.p1.y + 2.0f;
    }
}

function void
UI_EventConsume(U32 index)
{
    UI_State *ui = &g_ui;
    if(index >= ui->event_count) return;
    if(ui->event_eaten[index]) return;
    ui->event_eaten[index] = true;
    ui->key_events_eaten += 1;
}

function void
UI_MenuKbExitToTrigger(void)
{
    UI_State *ui = &g_ui;
    UI_Key restore_key = ui->menu_kb_return_focus_key;
    if(UI_KeyMatch(restore_key, UI_KeyZero()))
    {
        restore_key = ui->menu_kb_trigger_key;
    }
    ui->menu_kb_return_focus_key = restore_key;
    ui->menu_kb_restore_focus = true;
    ui->menu_kb_mode = false;
    ui->menu_kb_selected_key = UI_KeyZero();
    ui->menu_kb_activate_key = UI_KeyZero();
    ui->menu_kb_select_first_pending = false;
    ui->request_extra_frame = true;
}

// Runs after the app builds its menu bar triggers (and before the dropdowns):
// resolves Alt+mnemonic, Alt tap / F10, trigger navigation and, while a menu
// bar dropdown is open, full keyboard navigation inside its items/submenus.
function void
UI_MenuBarEnd(void)
{
    UI_State *ui = &g_ui;

    B8 popup_was_open = ui->popup_open && !UI_KeyMatch(ui->open_popup_key, UI_KeyZero());
    B8 menu_bar_owned = !UI_KeyMatch(ui->menu_bar_popup_key, UI_KeyZero());
    B8 dropdown_was_open = popup_was_open && menu_bar_owned;

    B8 alt_tap_toggle = (B8)ui->alt_tap_toggle_request;
    ui->alt_tap_toggle_request = false;

    //- 1. Alt+mnemonic: open, switch or close the matching top-level menu.
    for(U32 i = 0; i < ui->event_count; i += 1)
    {
        if(ui->event_eaten[i]) continue;
        UI_Event *ev = &ui->events[i];
        B8 is_key = ev->kind == UI_EventKind_Key;
        B8 alt_mod = (ev->mods & UI_Mod_Alt) != 0;
        B8 ctrl_mod = (ev->mods & UI_Mod_Ctrl) != 0;
        B8 alt_shortcut = is_key && alt_mod && !ctrl_mod && !ev->repeated;
        if(!alt_shortcut) continue;

        B8 ascii_key = ev->key > 0 && ev->key <= 127;
        if(!ascii_key) continue;
        char key_char = UI_AsciiUpper((char)ev->key);

        UI_MenuBarEntry *match = null;
        for(U32 e = 0; e < ui->menu_bar_entry_count; e += 1)
        {
            UI_MenuBarEntry *entry = &ui->menu_bar_entries[e];
            B8 char_match = UI_AsciiUpper(entry->mnemonic) == key_char;
            B8 selectable = entry->enabled && char_match;
            if(selectable)
            {
                match = entry;
                break;
            }
        }
        if(!match) continue;

        UI_EventConsume(i);
        UI_Key effective_popup = ui->popup_key_requested ? ui->next_open_popup_key
                                                         : ui->open_popup_key;
        B8 same_menu_open = (B8)UI_KeyMatch(effective_popup, match->menu_key);
        if(same_menu_open)
        {
            UI_PopupRequestClose();
            ui->menu_kb_return_focus_key = match->box_key;
            UI_MenuKbExitToTrigger();
        }
        else
        {
            UI_MenuKbOpenEntry(match, true);
        }
        break;
    }

    //- 2. F10 (without Ctrl; Ctrl+F10 is the telemetry capture shortcut).
    for(U32 i = 0; i < ui->event_count; i += 1)
    {
        if(ui->event_eaten[i]) continue;
        UI_Event *ev = &ui->events[i];
        B8 is_key = ev->kind == UI_EventKind_Key;
        B8 is_f10 = is_key && ev->key == VK_F10;
        B8 ctrl_mod = (ev->mods & UI_Mod_Ctrl) != 0;
        B8 valid_f10 = is_f10 && !ev->repeated && !ctrl_mod;
        if(!valid_f10) continue;
        UI_EventConsume(i);
        alt_tap_toggle = true;
        break;
    }

    //- 3. Toggle keyboard menu mode (clean Alt tap or F10).
    if(alt_tap_toggle)
    {
        if(ui->menu_kb_mode)
        {
            UI_Key effective_popup = ui->popup_key_requested ? ui->next_open_popup_key
                                                             : ui->open_popup_key;
            B8 popup_open_now = !UI_KeyMatch(effective_popup, UI_KeyZero());
            B8 owns_popup = menu_bar_owned || ui->menu_bar_popup_requested;
            B8 close_open_menu = popup_open_now && owns_popup;
            if(close_open_menu)
            {
                UI_PopupRequestClose();
            }
            UI_MenuKbExitToTrigger();
        }
        else
        {
            UI_MenuBarEntry *target = UI_MenuBarEntryFindBox(UI_FocusEffectiveKey());
            if(!target)
            {
                UI_Key effective_popup = ui->popup_key_requested ? ui->next_open_popup_key
                                                                 : ui->open_popup_key;
                target = UI_MenuBarEntryFindMenu(effective_popup);
            }
            if(!target)
            {
                target = UI_MenuBarEntryFirstEnabled();
            }
            if(target)
            {
                ui->menu_kb_mode = true;
                ui->accessibility_mode = true;
                ui->menu_kb_trigger_key = target->box_key;
                ui->menu_kb_return_focus_key = target->box_key;
                ui->menu_kb_selected_key = UI_KeyZero();
                ui->menu_kb_activate_key = UI_KeyZero();
                ui->menu_kb_select_first_pending = false;
                ui->menu_kb_restore_focus = false;
                UI_FocusSet(target->box_key);
                ui->request_extra_frame = true;
            }
        }
    }

    //- 4. Keyboard navigation inside a menu-bar dropdown.
    UI_Key effective_popup = ui->popup_key_requested ? ui->next_open_popup_key
                                                     : ui->open_popup_key;
    B8 same_popup = (B8)UI_KeyMatch(effective_popup, ui->open_popup_key);
    B8 nav_dropdown = ui->menu_kb_mode && dropdown_was_open && same_popup &&
                      ui->menu_entry_count_prev > 0;
    if(nav_dropdown)
    {
        for(U32 i = 0; i < ui->event_count; i += 1)
        {
            if(ui->event_eaten[i]) continue;
            UI_Event *ev = &ui->events[i];
            if(ev->kind != UI_EventKind_Key) continue;

            B8 has_ctrl_or_alt = (ev->mods & (UI_Mod_Ctrl | UI_Mod_Alt)) != 0;
            if(has_ctrl_or_alt) continue;

            UI_Key active_panel = UI_MenuKbActivePanelKey();
            UI_MenuEntry *selected = UI_MenuEntryFindPrev(ui->menu_kb_selected_key);
            B8 selected_valid = selected && UI_MenuEntrySelectable(selected, active_panel);
            if(!selected_valid)
            {
                selected = null;
            }

            B8 consumed = false;
            switch(ev->key)
            {
                case VK_UP:
                case VK_DOWN:
                {
                    S32 step = ev->key == VK_UP ? -1 : 1;
                    UI_Key next = UI_MenuKbStepEnabled(active_panel, ui->menu_kb_selected_key, step);
                    B8 has_next = !UI_KeyMatch(next, UI_KeyZero());
                    if(has_next)
                    {
                        ui->menu_kb_selected_key = next;
                    }
                    consumed = true;
                } break;

                case VK_HOME:
                {
                    UI_Key first = UI_MenuKbFirstEnabled(active_panel);
                    B8 has_first = !UI_KeyMatch(first, UI_KeyZero());
                    if(has_first)
                    {
                        ui->menu_kb_selected_key = first;
                    }
                    consumed = true;
                } break;

                case VK_END:
                {
                    UI_Key last = UI_MenuKbLastEnabled(active_panel);
                    B8 has_last = !UI_KeyMatch(last, UI_KeyZero());
                    if(has_last)
                    {
                        ui->menu_kb_selected_key = last;
                    }
                    consumed = true;
                } break;

                case VK_RETURN:
                case VK_SPACE:
                {
                    B8 can_activate = selected && selected->enabled && !ev->repeated;
                    if(can_activate)
                    {
                        B8 selected_has_submenu = selected->has_submenu;
                        if(selected_has_submenu)
                        {
                            UI_MenuKbOpenSubmenu(selected);
                        }
                        else
                        {
                            ui->menu_kb_activate_key = ui->menu_kb_selected_key;
                        }
                    }
                    consumed = true;
                } break;

                case VK_RIGHT:
                {
                    B8 selected_has_submenu = selected && selected->enabled && selected->has_submenu;
                    if(selected_has_submenu)
                    {
                        UI_MenuKbOpenSubmenu(selected);
                    }
                    else
                    {
                        UI_MenuBarEntry *current = UI_MenuBarEntryFindMenu(ui->menu_bar_popup_key);
                        if(!current)
                        {
                            current = UI_MenuBarEntryFindBox(ui->menu_kb_trigger_key);
                        }
                        UI_Key current_menu = current ? current->menu_key : ui->menu_bar_popup_key;
                        UI_MenuBarEntry *target = UI_MenuBarEntryStep(current_menu, 1);
                        if(target)
                        {
                            UI_MenuKbSwitchToEntry(target);
                        }
                    }
                    consumed = true;
                } break;

                case VK_LEFT:
                {
                    B8 submenu_open_now = !UI_KeyMatch(ui->open_submenu_key, UI_KeyZero());
                    if(submenu_open_now)
                    {
                        UI_Key parent_item_key = selected ? selected->parent_item_key : UI_KeyZero();
                        if(UI_KeyMatch(parent_item_key, UI_KeyZero()))
                        {
                            parent_item_key = ui->open_submenu_key;
                        }
                        ui->open_submenu_key = UI_KeyZero();
                        ui->next_submenu_key = UI_KeyZero();
                        ui->menu_kb_selected_key = parent_item_key;
                        ui->menu_kb_activate_key = UI_KeyZero();
                        ui->request_extra_frame = true;
                    }
                    else
                    {
                        UI_MenuBarEntry *current = UI_MenuBarEntryFindMenu(ui->menu_bar_popup_key);
                        if(!current)
                        {
                            current = UI_MenuBarEntryFindBox(ui->menu_kb_trigger_key);
                        }
                        UI_Key current_menu = current ? current->menu_key : ui->menu_bar_popup_key;
                        UI_MenuBarEntry *target = UI_MenuBarEntryStep(current_menu, -1);
                        if(target)
                        {
                            UI_MenuKbSwitchToEntry(target);
                        }
                    }
                    consumed = true;
                } break;

                case VK_ESCAPE:
                {
                    B8 submenu_open_now = !UI_KeyMatch(ui->open_submenu_key, UI_KeyZero());
                    if(submenu_open_now)
                    {
                        UI_Key parent_item_key = selected ? selected->parent_item_key : UI_KeyZero();
                        if(UI_KeyMatch(parent_item_key, UI_KeyZero()))
                        {
                            parent_item_key = ui->open_submenu_key;
                        }
                        ui->open_submenu_key = UI_KeyZero();
                        ui->next_submenu_key = UI_KeyZero();
                        ui->menu_kb_selected_key = parent_item_key;
                        ui->menu_kb_activate_key = UI_KeyZero();
                        ui->menu_kb_escape_submenu = true;
                        ui->request_extra_frame = true;
                    }
                    else
                    {
                        UI_PopupRequestClose();
                        UI_MenuKbExitToTrigger();
                    }
                    consumed = true;
                } break;

                case VK_TAB:
                {
                    UI_PopupRequestClose();
                    UI_MenuKbExitToTrigger();
                    consumed = true;
                } break;

                default: break;
            }

            if(consumed)
            {
                UI_EventConsume(i);
            }
        }
    }

    //- 4b. Tab closes a mouse-opened menu-bar dropdown and returns focus to its
    //  trigger. Context menus keep their existing mouse/Esc behavior untouched.
    B8 close_mouse_dropdown_on_tab = dropdown_was_open && menu_bar_owned &&
                                     !ui->menu_kb_mode;
    if(close_mouse_dropdown_on_tab)
    {
        for(U32 i = 0; i < ui->event_count; i += 1)
        {
            if(ui->event_eaten[i]) continue;
            UI_Event *ev = &ui->events[i];
            B8 is_key = ev->kind == UI_EventKind_Key;
            B8 is_tab = ev->key == VK_TAB;
            B8 has_ctrl_or_alt = (ev->mods & (UI_Mod_Ctrl | UI_Mod_Alt)) != 0;
            B8 close_tab = is_key && is_tab && !has_ctrl_or_alt && !ev->repeated;
            if(!close_tab) continue;

            UI_MenuBarEntry *current = UI_MenuBarEntryFindMenu(ui->menu_bar_popup_key);
            UI_Key trigger_key = current ? current->box_key : UI_KeyZero();
            UI_PopupRequestClose();
            ui->menu_kb_return_focus_key = trigger_key;
            ui->menu_kb_restore_focus = true;
            ui->accessibility_mode = true;
            ui->request_extra_frame = true;
            UI_EventConsume(i);
            break;
        }
    }

    //- 5. Trigger navigation when no dropdown is open (keyboard menu mode and
    //  Down/Enter on a Tab-focused trigger). Any other popup (e.g. tree context
    //  menu) keeps its existing mouse/Esc behavior untouched.
    B8 any_popup_open_now = ui->popup_open ||
                            !UI_KeyMatch(ui->open_popup_key, UI_KeyZero()) ||
                            ui->popup_key_requested;
    B8 allow_trigger_nav = !dropdown_was_open && !any_popup_open_now;
    if(allow_trigger_nav)
    {
        for(U32 i = 0; i < ui->event_count; i += 1)
        {
            if(ui->event_eaten[i]) continue;
            UI_Event *ev = &ui->events[i];
            if(ev->kind != UI_EventKind_Key) continue;

            B8 has_ctrl_or_alt = (ev->mods & (UI_Mod_Ctrl | UI_Mod_Alt)) != 0;
            if(has_ctrl_or_alt) continue;

            UI_MenuBarEntry *focused = UI_MenuBarEntryFindBox(UI_FocusEffectiveKey());
            if(!focused)
            {
                focused = UI_MenuBarEntryFindBox(ui->menu_kb_trigger_key);
            }

            B8 consumed = false;
            if(ui->menu_kb_mode)
            {
                switch(ev->key)
                {
                    case VK_LEFT:
                    case VK_RIGHT:
                    {
                        if(focused)
                        {
                            S32 step = ev->key == VK_LEFT ? -1 : 1;
                            UI_MenuBarEntry *target = UI_MenuBarEntryStep(focused->menu_key, step);
                            if(target)
                            {
                                ui->menu_kb_trigger_key = target->box_key;
                                ui->menu_kb_return_focus_key = target->box_key;
                                ui->menu_kb_selected_key = UI_KeyZero();
                                ui->menu_kb_activate_key = UI_KeyZero();
                                ui->menu_kb_select_first_pending = false;
                                ui->accessibility_mode = true;
                                UI_FocusSet(target->box_key);
                                ui->request_extra_frame = true;
                                focused = target;
                            }
                        }
                        consumed = true;
                    } break;

                    case VK_UP:
                    {
                        consumed = true;
                    } break;

                    case VK_DOWN:
                    {
                        if(focused && focused->enabled)
                        {
                            UI_MenuKbOpenEntry(focused, true);
                        }
                        consumed = true;
                    } break;

                    case VK_ESCAPE:
                    case VK_TAB:
                    {
                        UI_MenuKbExitToTrigger();
                        consumed = true;
                    } break;

                    default: break;
                }
            }
            else if(focused && focused->enabled)
            {
                if(ev->key == VK_DOWN)
                {
                    UI_MenuKbOpenEntry(focused, true);
                    consumed = true;
                }
            }

            if(consumed)
            {
                UI_EventConsume(i);
            }
        }
    }
}

// popup-layer panel without touching popup_depth (used by submenus, which are
// built while the parent menu is still open).
function UI_Box *
UI_MenuPanelMake(UI_Key key, Vec2F32 at, F32 width)
{
    UI_State *ui = &g_ui;

    UI_PushParent(ui->popup_root);

    UI_SetNextFlags(UI_BoxFlag_Floating |
                    UI_BoxFlag_KeepOnScreen |
                    UI_BoxFlag_InternalDrawBackground |
                    UI_BoxFlag_InternalDrawBorder |
                    UI_BoxFlag_InternalDrawDropShadow |
                    UI_BoxFlag_InternalClip);
    UI_SetNextFixedPos(at);
    UI_SetNextPad(UI_Em(0.25f));
    UI_SetNextBg(Theme_Surface);
    UI_SetNextBorderColor(Theme_Line);
    UI_SetNextCornerRadius(6.0f);
    UI_SetNextShadow(5.0f, 16.0f, 0.20f);

    UI_Box *panel = UI_BoxMakeFromKey(0, key);
    panel->pref_size[Axis2_X] = UI_Px(width, 1.0f);

    UI_PushParent(panel);
    return panel;
}

// one-line label pinned to the right edge of the current parent (shortcuts,
// submenu arrows).
function void
UI_MenuRightLabel(String8 text)
{
    UI_State *ui = &g_ui;

    String8 key = String8_Format(ui->frame_arena, "%.*s##right",
                                       (int)text.len, (char *)text.data);

    UI_SetNextTextSize(UI_MENU_FONT_SIZE);
    UI_SetNextFlags(UI_BoxFlag_Floating);
    UI_SetNextFixedPos(V2(0.0f, 0.0f));
    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Px(UI_MENU_ITEM_HEIGHT, 1.0f));
    UI_SetNextPad(UI_Em(0.4f));
    UI_SetNextTextColor(Theme_Muted);

    UI_BoxMake(UI_BoxFlag_InternalDrawText | UI_BoxFlag_InternalTextRight, key);
}

function B32
UI_MenuBegin(UI_Key key)
{
    UI_State *ui = &g_ui;

    if(!UI_KeyMatch(ui->open_popup_key, key))
    {
        return false;
    }

    ui->menu_bar_menu_building = false;
    ui->menu_build_parent_item_key = UI_KeyZero();
    ui->next_submenu_key = UI_KeyZero();

    UI_Box *panel = UI_PopupBegin(key, ui->menu_anchor);
    panel->pref_size[Axis2_X] = UI_Px(UI_MENU_WIDTH, 1.0f);
    panel->padding = UI_PaddingAll(UI_Em(0.25f));
    ui->menu_panel = panel;

    return true;
}

// Menu variant for a trigger built in this same frame (menu bar dropdowns):
// honors the popup requested during this build and positions the dropdown at
// the trigger anchor. Uses a separate panel key so the popup box does not
// collide with the trigger box that shares the menu's open_popup_key.
function B32
UI_MenuBeginAt(UI_Key key, Vec2F32 anchor)
{
    UI_State *ui = &g_ui;

    UI_Key effective_key = ui->popup_key_requested ? ui->next_open_popup_key
                                                   : ui->open_popup_key;
    if(!UI_KeyMatch(effective_key, key))
    {
        return false;
    }

    ui->menu_anchor = anchor;
    ui->next_submenu_key = UI_KeyZero();
    ui->menu_bar_menu_building = true;
    ui->menu_build_parent_item_key = UI_KeyZero();

    UI_Key panel_key = UI_KeyFromString(key, S("###menu_bar_panel"));
    UI_Box *panel = UI_PopupBegin(panel_key, anchor);
    // Same panel style as context menus, a bit wider for menu-bar items with
    // shortcuts (e.g. "Cerrar pestaña" + "Ctrl+W").
    panel->pref_size[Axis2_X] = UI_Px(UI_MENU_WIDTH + UI_Em(2.5f), 1.0f);
    panel->padding = UI_PaddingAll(UI_Em(0.25f));
    ui->menu_panel = panel;

    return true;
}

function void
UI_MenuEnd(void)
{
    UI_State *ui = &g_ui;

    Assertion(ui->menu_panel != null);

    // if an item closed the menu during this build, don't reopen a submenu
    if(UI_KeyMatch(ui->open_popup_key, UI_KeyZero()))
    {
        ui->open_submenu_key = UI_KeyZero();
    }
    else
    {
        ui->open_submenu_key = ui->next_submenu_key;
    }

    ui->menu_panel = null;
    ui->menu_bar_menu_building = false;
    ui->menu_build_parent_item_key = UI_KeyZero();

    UI_PopupEnd();
}

function B32
UI_MenuItem(String8 label, B8 enabled, String8 shortcut)
{
    UI_State *ui = &g_ui;

    Assertion(ui->menu_panel != null);

    UI_Key panel_key = UI_TopParent() ? UI_TopParent()->key : UI_KeyZero();

    UI_SetNextTextSize(UI_MENU_FONT_SIZE);
    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Px(UI_MENU_ITEM_HEIGHT, 1.0f));
    UI_SetNextPad(UI_Em(0.4f));
    UI_SetNextCornerRadius(4.0f);

    UI_BoxFlags flags = UI_BoxFlag_InternalDrawBackground | UI_BoxFlag_InternalDrawText | UI_BoxFlag_InternalDrawHotEffects;
    if(enabled)
    {
        flags |= UI_BoxFlag_Clickable;
    }

    UI_Box *item = UI_BoxMake(flags, label);

    if(!enabled)
    {
        item->text_color = Theme_MenuDisabledText;
    }

    UI_PushParent(item);
    if(shortcut.len > 0)
    {
        UI_MenuRightLabel(shortcut);
    }
    UI_PopParent();

    UI_Signal sig = UI_SignalFromBox(item);

    UI_MenuRegisterEntry(item->key, panel_key, enabled, false);
    UI_MenuKbApplyPendingSelection(item->key, panel_key, enabled);
    B8 kb_selected = ui->menu_kb_mode && ui->menu_bar_menu_building &&
                     UI_KeyMatch(item->key, ui->menu_kb_selected_key) && enabled;
    if(kb_selected)
    {
        item->background = UI_BackgroundColor(Theme_Alpha(Theme_Accent, 0.24f));
    }
    else
    {
        B8 item_hovered = enabled && item->hovered && !ui->menu_kb_mode;
        if(item_hovered)
        {
            item->background = UI_BackgroundColor(Theme_Alpha(Theme_Accent, 0.14f));
        }
    }

    // hovering a plain item closes any open submenu; items inside the submenu
    // itself (submenu_open) must not clear the key that keeps it open. In
    // keyboard menu mode the mouse doesn't override the keyboard selection.
    if(item->hovered && !ui->submenu_open && !ui->menu_kb_mode)
    {
        ui->next_submenu_key = UI_KeyZero();
    }

    B8 kb_activate = ui->menu_kb_mode && ui->menu_bar_menu_building && enabled &&
                     UI_KeyMatch(item->key, ui->menu_kb_activate_key);
    if(kb_activate)
    {
        ui->menu_kb_restore_focus = true;
        ui->menu_kb_activate_key = UI_KeyZero();
        return true;
    }

    return enabled && UI_SigClicked(sig);
}

function void
UI_MenuSeparator(void)
{
    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Px(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextBg(Theme_Separator);

    UI_BoxMake(UI_BoxFlag_InternalDrawBackground, S(""));
}

// returns true while the submenu is open; caller must call UI_MenuSubmenuEnd.
function B32
UI_MenuSubmenuBegin(String8 label)
{
    UI_State *ui = &g_ui;

    Assertion(ui->menu_panel != null);

    UI_Key panel_key = UI_TopParent() ? UI_TopParent()->key : UI_KeyZero();

    String8 item_key = String8_Format(ui->frame_arena, "%.*s##submenu",
                                            (int)label.len, (char *)label.data);

    UI_SetNextTextSize(UI_MENU_FONT_SIZE);
    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Px(UI_MENU_ITEM_HEIGHT, 1.0f));
    UI_SetNextPad(UI_Em(0.4f));
    UI_SetNextCornerRadius(4.0f);

    UI_Box *item = UI_BoxMake(UI_BoxFlag_Clickable |
                              UI_BoxFlag_InternalDrawBackground |
                              UI_BoxFlag_InternalDrawText |
                              UI_BoxFlag_InternalDrawHotEffects,
                              item_key);

    UI_PushParent(item);
    UI_MenuRightLabel(S(">"));
    UI_PopParent();

    UI_SignalFromBox(item);

    UI_MenuRegisterEntry(item->key, panel_key, true, true);
    UI_MenuKbApplyPendingSelection(item->key, panel_key, true);
    B8 kb_selected = ui->menu_kb_mode && ui->menu_bar_menu_building &&
                     UI_KeyMatch(item->key, ui->menu_kb_selected_key);
    if(kb_selected)
    {
        item->background = UI_BackgroundColor(Theme_Alpha(Theme_Accent, 0.24f));
    }
    else
    {
        B8 item_hovered = item->hovered && !ui->menu_kb_mode;
        if(item_hovered)
        {
            item->background = UI_BackgroundColor(Theme_Alpha(Theme_Accent, 0.14f));
        }
    }

    B8 kb_submenu_requested = ui->menu_kb_mode && UI_KeyMatch(ui->open_submenu_key, item->key);
    if(kb_submenu_requested)
    {
        ui->next_submenu_key = item->key;
    }

    B8 hovered_submenu = item->hovered && !ui->menu_kb_mode;
    if(hovered_submenu)
    {
        ui->next_submenu_key = item->key;
    }

    if(!UI_KeyMatch(ui->open_submenu_key, item->key))
    {
        return false;
    }

    // keep the submenu open while the pointer is inside its panel; otherwise
    // next_submenu_key becomes zero as soon as the mouse leaves the parent
    // item and the panel disappears before a submenu item can be clicked.
    {
        UI_Key prev_sub_key = UI_KeyFromString(item->key, S("###subpanel"));
        UI_Box *prev_panel = UI_BoxFromKey(prev_sub_key);
        if(prev_panel && ui->pointer_owner && UI_BoxInLayer(ui->pointer_owner, prev_panel))
        {
            ui->next_submenu_key = item->key;
        }
    }

    UI_PopParent(); // leave the parent menu panel

    UI_Key sub_key = UI_KeyFromString(item->key, S("###subpanel"));
    ui->menu_build_parent_item_key = item->key;
    UI_MenuPanelMake(sub_key, V2(item->rect.p1.x - UI_Em(0.3f), item->rect.p0.y - UI_Em(0.2f)), UI_Em(9.5f));
    ui->submenu_open = true;

    return true;
}

function void
UI_MenuSubmenuEnd(void)
{
    UI_State *ui = &g_ui;

    // safe to call unconditionally: no-op when the submenu was not opened.
    if(!ui->submenu_open)
    {
        return;
    }

    UI_PopParent(); // submenu panel
    UI_PopParent(); // popup root
    UI_PushParent(ui->menu_panel);
    ui->submenu_open = false;
    ui->menu_build_parent_item_key = UI_KeyZero();
}

//
// TABLE / DATA GRID
//

#define UI_TABLE_MAX_COLUMNS 8

typedef struct UI_TableColumn
{
    String8 label;
    F32 width;
    B8 sortable;
} UI_TableColumn;

typedef struct UI_Table
{
    UI_TableColumn *columns;
    U32 column_count;
    U32 row_count;
    F32 row_height;
    F32 header_height;
    S32 sort_column;
    B8 sort_descending;
    UI_Box *body;
    UI_Signal body_signal;
} UI_Table;

// builds container + header + scroll body, and returns the row range to build
// (the visible range plus overscan). returns the column index that was clicked
// for sorting (-1 if none).
function S32
UI_TableBegin(UI_Key key, UI_Table *table, F32 height, U32 *out_first_row, U32 *out_last_row)
{
    UI_State *ui = &g_ui;

    Assertion(table != null);
    Assertion(table->columns != null);
    Assertion(table->column_count > 0 && table->column_count <= UI_TABLE_MAX_COLUMNS);
    Assertion(out_first_row != null && out_last_row != null);

    S32 sort_request = -1;

    if(table->row_height <= 0.0f) table->row_height = UI_Em(1.3f);
    if(table->header_height <= 0.0f) table->header_height = UI_Em(1.5f);

    F32 total_width = 0.0f;
    for(U32 i = 0; i < table->column_count; i += 1)
    {
        total_width += table->columns[i].width;
    }

    //- container
    UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
    UI_SetNextHeight(UI_Px(height, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextBg(Theme_TableBg);

    UI_Box *container = UI_BoxMakeFromKey(UI_BoxFlag_InternalClip |
                                          UI_BoxFlag_InternalDrawBackground |
                                          UI_BoxFlag_InternalDrawBorder,
                                          UI_KeyFromString(key, S("###table")));
    UI_PushParent(container);
    {
        //- header
        UI_Key body_key = UI_KeyFromString(key, S("###body"));
        UI_Box *prev_body = UI_BoxFromKey(body_key);
        F32 header_scroll_x = prev_body ? prev_body->view_off.x : 0.0f;

        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_Px(table->header_height, 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextBg(Theme_TableHeaderBg);

        UI_Box *header = UI_BoxMake(UI_BoxFlag_InternalDrawBackground |
                                    UI_BoxFlag_InternalLayoutRow |
                                    UI_BoxFlag_InternalClip,
                                    S("###header"));
        header->scroll_sync_x = header_scroll_x;
        UI_PushParent(header);
        {
            F32 x = 0.0f;

            for(U32 i = 0; i < table->column_count; i += 1)
            {
                UI_TableColumn *column = &table->columns[i];

                String8 column_key = String8_Format(ui->frame_arena, "%.*s##col",
                                                          (int)column->label.len,
                                                          (char *)column->label.data);
                UI_SetNextFlags(UI_BoxFlag_FloatingX);
                UI_SetNextFixedPos(V2(x, 0.0f));
                UI_SetNextWidth(UI_Px(column->width, 1.0f));
                UI_SetNextHeight(UI_Px(table->header_height, 1.0f));
                UI_SetNextPad(UI_Em(0.3f));
                UI_SetNextTextColor(Theme_TableHeaderText);

                UI_BoxFlags cell_flags = UI_BoxFlag_InternalDrawText;
                if(column->sortable)
                {
                    cell_flags |= UI_BoxFlag_Clickable | UI_BoxFlag_InternalDrawHotEffects;
                }

                UI_Box *cell = UI_BoxMake(cell_flags, column_key);

                if(column->sortable && UI_SigClicked(UI_SignalFromBox(cell)))
                {
                    sort_request = (S32)i;
                }

                //- resize grip on the column's right edge
                UI_SetNextFlags(UI_BoxFlag_FloatingX);
                UI_SetNextFixedPos(V2(x + column->width - UI_Em(0.25f), 0.0f));
                UI_SetNextWidth(UI_EmSize(0.25f, 1.0f));
                UI_SetNextHeight(UI_Px(table->header_height, 1.0f));
                UI_SetNextPad(0.0f);

                UI_Box *grip = UI_BoxMake(UI_BoxFlag_Clickable,
                                          String8_Format(ui->frame_arena, "##colresize_%u", i));
                UI_Signal grip_sig = UI_SignalFromBox(grip);

                if(UI_SigActive(grip_sig))
                {
                    column->width = Clamp(40.0f, column->width + ui->input.mouse_delta.x, 600.0f);
                }

                x += column->width;
            }
        }
        UI_PopParent();

        //- body
        UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
        UI_SetNextHeight(UI_Px(Max(0.0f, height - table->header_height), 1.0f));
        UI_SetNextPad(0.0f);
        UI_SetNextViewSize(V2(total_width, (F32)table->row_count * table->row_height));

        UI_Box *body = UI_BoxMakeFromKey(UI_BoxFlag_InternalClip |
                                         UI_BoxFlag_InternalScrollY |
                                         UI_BoxFlag_InternalAllowOverflowY |
                                         UI_BoxFlag_InternalScrollX |
                                         UI_BoxFlag_InternalAllowOverflowX |
                                         UI_BoxFlag_Focusable |
                                         UI_BoxFlag_FocusOnClick |
                                         UI_BoxFlag_TableBody,
                                         body_key);
        table->body = body;
        table->body_signal = UI_SignalFromBox(body);

        //- rows to build, from the geometry laid out last frame. The range is
        //  the union of the current offset and the target, plus an adaptive
        //  overscan so fast wheel/drag input still has rows to draw in the
        //  frame where the offset jumps. See docs/ui_table_fast_scroll.md.
        UI_Box *previous = UI_BoxFromKey(body_key);
        F32 view_off = previous ? previous->view_off.y : 0.0f;
        F32 view_height = previous ? previous->computed_size[Axis2_Y] : (height - table->header_height);
        view_height = Max(0.0f, view_height);

        F32 max_off = previous
                          ? Max(0.0f, previous->view_bounds.y - previous->computed_size[Axis2_Y])
                          : 0.0f;
        F32 off_a = Clamp(0.0f, view_off, max_off);
        F32 off_b = previous
                        ? Clamp(0.0f, previous->view_off_target.y, max_off)
                        : off_a;

        F32 jump = Abs(ui->input.wheel * 48.0f) + view_height;

        // if the vertical scrollbar is being dragged, estimate how far this
        // frame's mouse delta can move the content.
        UI_Box *bar = UI_BoxFromKey(UI_KeyFromString(body_key, S("###scrollbar_y")));
        if(bar && UI_KeyMatch(ui->active_key, bar->key))
        {
            UI_ScrollbarGeom g = UI_ScrollbarGeomFromBox(bar);
            F32 scrollable = g.track_len - g.thumb_len;
            if(g.valid && scrollable > 0.5f)
            {
                jump += Abs(ui->input.mouse_delta.y) * (g.max_off / scrollable);
            }
        }

        F32 overscan = Max(2.0f * table->row_height, jump);
        overscan = Min(overscan, view_height * 4.0f);

        F32 range_lo = Max(0.0f, Min(off_a, off_b) - overscan);
        F32 range_hi = Max(range_lo, Max(off_a, off_b) + view_height + overscan);

        U32 first_row = (U32)Max(0.0f, Floor(range_lo / table->row_height));
        U32 last_row = (U32)Max(0.0f, Floor(range_hi / table->row_height)) + 1;

        if(first_row > table->row_count) first_row = table->row_count;
        if(last_row > table->row_count) last_row = table->row_count;
        if(last_row < first_row) last_row = first_row;

        *out_first_row = first_row;
        *out_last_row = last_row;

        UI_PushParent(body);

        //- spacer that puts the first virtual row at its real offset
        UI_SetNextWidth(UI_Px(1.0f, 1.0f));
        UI_SetNextHeight(UI_Px((F32)first_row * table->row_height, 1.0f));
        UI_SetNextPad(0.0f);
        UI_BoxMake(0, S("###topspacer"));
    }

    return sort_request;
}

function void
UI_TableEnd(void)
{
    UI_Box *body = UI_TopParent();
    Assertion(body != null);

    UI_Scrollbar(body, Axis2_Y);
    UI_Scrollbar(body, Axis2_X);

    UI_PopParent(); // body
    UI_PopParent(); // container
}

function UI_Box *
UI_TableRowBegin(UI_Table *table, U32 index)
{
    UI_State *ui = &g_ui;

    Assertion(table != null && table->body != null);

    F32 total_width = 0.0f;
    for(U32 i = 0; i < table->column_count; i += 1)
    {
        total_width += table->columns[i].width;
    }

    UI_SetNextWidth(UI_Px(total_width, 1.0f));
    UI_SetNextHeight(UI_Px(table->row_height, 1.0f));
    UI_SetNextPad(0.0f);

    UI_Key row_key = UI_KeyFromString(table->body->key,
                                      String8_Format(ui->frame_arena, "##row_%u", index));

    UI_Box *row = UI_BoxMakeFromKey(UI_BoxFlag_Clickable |
                                    UI_BoxFlag_InternalDrawBackground |
                                    UI_BoxFlag_InternalDrawHotEffects |
                                    UI_BoxFlag_InternalLayoutRow,
                                    row_key);

    // zebra background keeps long rows readable
    row->background.color = (index & 1) ? Theme_TableRowOdd
                                        : Theme_TableRowEven;
    row->background.has_color = true;

    UI_PushParent(row);
    return row;
}

function void
UI_TableRowEnd(void)
{
    UI_PopParent();
}

function void
UI_TableCell(UI_Table *table, U32 column, String8 text)
{
    UI_State *ui = &g_ui;

    if(column >= table->column_count) return;

    F32 x = 0.0f;
    for(U32 i = 0; i < column; i += 1)
    {
        x += table->columns[i].width;
    }

    UI_SetNextFlags(UI_BoxFlag_FloatingX);
    UI_SetNextFixedPos(V2(x, 0.0f));
    UI_SetNextWidth(UI_Px(table->columns[column].width, 1.0f));
    UI_SetNextHeight(UI_Px(table->row_height, 1.0f));
    UI_SetNextPad(UI_Em(0.3f));
    UI_SetNextTextColor(Theme_TableCellText);

    UI_BoxMake(UI_BoxFlag_InternalDrawText,
               String8_Format(ui->frame_arena, "%.*s##c%u",
                               (int)text.len, (char *)text.data, column));
}

// keyboard navigation for the selected row. only acts while the table body is
// the focused widget, and consumes the events it uses.
function B8
UI_TableNav(U32 *selected, U32 row_count, U32 page_size)
{
    UI_State *ui = &g_ui;

    UI_Box *focus = UI_CacheLookup(ui->focus_key);
    if(!focus || !(focus->flags & UI_BoxFlag_TableBody) || UI_BoxIsDisabled(focus))
    {
        return false;
    }

    if(row_count == 0)
    {
        *selected = 0;
        return false;
    }

    if(*selected >= row_count)
    {
        *selected = row_count - 1;
    }

    B8 changed = false;

    for(U32 i = 0; i < ui->event_count; i += 1)
    {
        if(ui->event_eaten[i]) continue;

        UI_Event *ev = &ui->events[i];
        if(ev->kind != UI_EventKind_Key) continue;

        U32 sel = *selected;

        switch(ev->key)
        {
            case VK_UP:    { if(sel > 0) sel -= 1; } break;
            case VK_DOWN:  { if(sel + 1 < row_count) sel += 1; } break;
            case VK_PRIOR: { sel = sel > page_size ? sel - page_size : 0; } break;
            case VK_NEXT:  { sel += page_size; if(sel >= row_count) sel = row_count - 1; } break;
            case VK_HOME:  { sel = 0; } break;
            case VK_END:   { sel = row_count - 1; } break;
            default: continue;
        }

        if(sel != *selected)
        {
            *selected = sel;
            changed = true;
        }

        ui->event_eaten[i] = true;
        ui->key_events_eaten += 1;
    }

    return changed;
}

//
// SCOPED STYLE MACROS
//

#define UI_Parent(v)          DeferLoop(UI_PushParent(v), UI_PopParent())
#define UI_Bg(v)              DeferLoop((UI_PushStyle(), UI_TopStyle()->bg = (v)), UI_PopStyle())
#define UI_TextColor(v)       DeferLoop((UI_PushStyle(), UI_TopStyle()->text_color = (v)), UI_PopStyle())
#define UI_BorderColor(v)     DeferLoop((UI_PushStyle(), UI_TopStyle()->border_color = (v)), UI_PopStyle())
#define UI_CornerRadius(v)    DeferLoop((UI_PushStyle(), UI_TopStyle()->corner_radius = (v)), UI_PopStyle())
#define UI_Pad(v)             DeferLoop((UI_PushStyle(), UI_TopStyle()->padding = UI_PaddingAll(v)), UI_PopStyle())
#define UI_Padding(v)         DeferLoop((UI_PushStyle(), UI_TopStyle()->padding = (v)), UI_PopStyle())
#define UI_Gap(v)             DeferLoop((UI_PushStyle(), UI_TopStyle()->child_gap = (v)), UI_PopStyle())
#define UI_AlignX(v)          DeferLoop((UI_PushStyle(), UI_TopStyle()->child_align[Axis2_X] = (v)), UI_PopStyle())
#define UI_AlignY(v)          DeferLoop((UI_PushStyle(), UI_TopStyle()->child_align[Axis2_Y] = (v)), UI_PopStyle())
#define UI_Opacity(v)         DeferLoop((UI_PushStyle(), UI_TopStyle()->opacity = (v)), UI_PopStyle())
#define UI_TextScale(v)       DeferLoop((UI_PushStyle(), UI_TopStyle()->text_scale = (v)), UI_PopStyle())
#define UI_TextSize(v)        DeferLoop((UI_PushStyle(), UI_TopStyle()->font_size = UI_FontSizeClamp((F32)(v))), UI_PopStyle())
#define UI_FontFace(v)        DeferLoop((UI_PushStyle(), UI_TopStyle()->font_face = (U32)(v)), UI_PopStyle())
#define UI_TextVAlignStyle(v) DeferLoop((UI_PushStyle(), UI_TopStyle()->text_valign = (v)), UI_PopStyle())
#define UI_Flags(v)           DeferLoop((UI_PushStyle(), UI_TopStyle()->extra_flags |= (v)), UI_PopStyle())
#define UI_TextAlignStyle(v)  DeferLoop((UI_PushStyle(), UI_TopStyle()->text_align = (v)), UI_PopStyle())
// CSS-like scoped properties. The old UI_PrefWidth/UI_PrefHeight,
// UI_ChildLayoutAxis and UI_WidthFill/UI_HeightFill macros live in ui_legacy.h.
#define UI_Width(v)           DeferLoop((UI_PushStyle(), UI_TopStyle()->pref_size[Axis2_X] = (v)), UI_PopStyle())
#define UI_Height(v)          DeferLoop((UI_PushStyle(), UI_TopStyle()->pref_size[Axis2_Y] = (v)), UI_PopStyle())
#define UI_FlexDirectionStyle(v) DeferLoop((UI_PushStyle(), UI_TopStyle()->layout = ((v) == UI_FlexDirection_Row ? UI_Layout_Row : UI_Layout_Column), UI_TopStyle()->child_layout_axis = ((v) == UI_FlexDirection_Row ? Axis2_X : Axis2_Y)), UI_PopStyle())
#define UI_JustifyStyle(v)    DeferLoop((UI_PushStyle(), UI_TopStyle()->justify = (v)), UI_PopStyle())
#define UI_Border(v)          DeferLoop((UI_PushStyle(), UI_TopStyle()->border_width = UI_PaddingAll(v)), UI_PopStyle())
#define UI_Borders(v)         DeferLoop((UI_PushStyle(), UI_TopStyle()->border_width = (v)), UI_PopStyle())
