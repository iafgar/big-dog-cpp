#pragma once

// Demo UI del framework. Se incluye desde main.cpp dentro del único TU, después
// de los helpers de texturas e iconos que usa.

//
// PANEL TEMPORAL DE WIDGETS (movido desde main.cpp)
//

global_var UI_TextEdit g_demo_edit;
global_var B32 g_demo_check = true;
global_var F32 g_demo_slider = 0.35f;
global_var U32 g_demo_clicks = 0;

function void
DemoUI_BuildLegacyPanel(void)
{
    UI_SetNextFixedPos(V2(348.0f, 48.0f));
    UI_SetNextPrefSize(Axis2_X, UI_EmSize(18.5f, 1.0f));
    UI_SetNextPad(UI_Em(0.8f));
    UI_SetNextGap(UI_Em(0.4f));
    UI_SetNextBg(V4(0.070f, 0.080f, 0.100f, 0.96f));
    UI_SetNextBorderColor(V4(0.30f, 0.34f, 0.40f, 1.0f));

    UI_Box *panel = UI_BoxMake(UI_BoxFlag_Floating |
                               UI_BoxFlag_DrawBackground |
                               UI_BoxFlag_DrawBorder |
                               UI_BoxFlag_Clip,
                               S("###demo_panel"));

    UI_Parent(panel)
    {
        UI_Text(S("cpp-tools framework"));

        // iconos embebidos
        UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.6f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *icons = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###icons"));
        UI_Parent(icons)
        {
            for(U32 i = 0; i < Icon_Count; i += 1)
            {
                UI_SetNextPrefSize(Axis2_X, UI_EmSize(1.5f, 1.0f));
                UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.5f, 1.0f));
                UI_ImageBox(&g_icon_texture, Icon_UV((Icon_Kind)i), UI_ImageFit_Stretch);
            }
        }

        if(ui_clicked(UI_Button(S("Button"))))
        {
            g_demo_clicks += 1;
        }

        UI_Text(Str8_View_PushF(g_ui.frame_arena, "clicks: %u", g_demo_clicks));

        UI_Checkbox(&g_demo_check, S("Checkbox"));
        UI_Slider(&g_demo_slider, 0.0f, 1.0f, S("slider"));

        UI_TextInput(UI_KeyFromString(UI_Root()->key, S("###demo_text")),
                     &g_demo_edit, 0,
                     UI_Pct(1.0f, 1.0f), UI_EmSize(1.6f, 1.0f));

        // lista con scroll
        UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px(120.0f, 1.0f));
        UI_Box *list = UI_BoxMake(UI_BoxFlag_ScrollY |
                                  UI_BoxFlag_AllowOverflowY |
                                  UI_BoxFlag_Clip,
                                  S("###demo_list"));
        UI_Parent(list)
        {
            for(U32 i = 0; i < 40; i += 1)
            {
                UI_Text(Str8_View_PushF(g_ui.frame_arena, "row %u", i));
            }
        }
        UI_Scrollbar(list, Axis2_Y);
    }

    // snippets de texto a varios tamaños
    {
        const U32 snippet_sizes[] = {11, 16, 22};

        UI_SetNextFixedPos(V2(772.0f, 48.0f));
        UI_SetNextPrefSize(Axis2_X, UI_Px(500.0f, 1.0f));
        UI_SetNextPad(UI_Em(0.5f));
        UI_SetNextGap(UI_Em(0.35f));
        UI_SetNextBg(V4(0.070f, 0.080f, 0.100f, 0.96f));
        UI_SetNextBorderColor(V4(0.30f, 0.34f, 0.40f, 1.0f));
        UI_Box *type_panel = UI_BoxMake(UI_BoxFlag_Floating |
                                        UI_BoxFlag_DrawBackground |
                                        UI_BoxFlag_DrawBorder,
                                        S("###type_scale_panel"));
        UI_Parent(type_panel)
        {
            for(U32 i = 0; i < ArrayCount(snippet_sizes); i += 1)
            {
                UI_TextSize((F32)snippet_sizes[i])
                {
                    UI_Text(Str8_View_PushF(g_ui.frame_arena,
                                            "%u · The quick brown fox jumps over\n"
                                            "     the lazy dog. 0123456789\n"
                                            "!@#$%^&*()_+-=[]{};:'\",.<>/?\\|~`\n"
                                            "ÁÉÍÓÚ áéíóú ñÑ ¿¡«»©®£¥§¬°±µ¶·",
                                            snippet_sizes[i]));
                }
            }
        }
    }
}

//
// DEMO ACTUAL
//

global_var B32 g_demo_show_legacy = false;
global_var Vec4F32 g_demo_color = {0.95f, 0.45f, 0.15f, 1.0f};
global_var UI_ColorPickerState g_demo_color_state;
global_var R_Texture g_demo_image;
global_var UI_CanvasState g_demo_canvas;
global_var B8 g_demo_canvas_has_click = false;
global_var Vec2F32 g_demo_canvas_click_world;

function void
DemoUI_DrawCanvas(R_DrawList *dl, UI_CanvasView view, Rng2F32 clip, void *user)
{
    (void)clip;
    (void)user;

    if(g_demo_canvas_has_click)
    {
        Vec2F32 p = UI_CanvasWorldToScreen(view, g_demo_canvas_click_world);
        R_PushRect(dl, Rng2F32FromXYWH(p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f),
                   V4(0.0f, 0.0f, 0.0f, 0.85f));
        R_PushRect(dl, Rng2F32FromXYWH(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f),
                   g_demo_color);
    }
}

function void
DemoUI_Init(void)
{
    char image_path[MAX_PATH];
    App_Path(image_path, sizeof(image_path), "..\\assets\\images\\mc.jpg");
    if(!D3D11_TextureLoadImage(image_path, false, &g_demo_image))
    {
        printf("[demo] no se pudo cargar mc.jpg; el fondo usará solo color\n");
    }
}

function void
DemoUI_Shutdown(void)
{
    D3D11_TextureRelease(&g_demo_image);
}

function void
DemoUI_Build(void)
{
    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextGap(0.0f);

    UI_Box *shell = UI_BoxMake(UI_BoxFlag_LayoutRow, S("###demo_shell"));
    UI_Parent(shell)
    {
        //- barra lateral: selector de color
        UI_SetNextPrefSize(Axis2_X, UI_Px(340.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(UI_Em(0.9f));
        UI_SetNextGap(UI_Em(0.6f));
        UI_SetNextBg(V4(0.070f, 0.080f, 0.100f, 1.0f));
        UI_SetNextBorderColor(V4(0.30f, 0.34f, 0.40f, 1.0f));

        UI_Box *sidebar = UI_BoxMake(UI_BoxFlag_DrawBackground |
                                     UI_BoxFlag_DrawBorder |
                                     UI_BoxFlag_Clip,
                                     S("###demo_sidebar"));
        UI_Parent(sidebar)
        {
            UI_TextSize(22.0f)
            {
                UI_Text(S("Polígonos 2D"));
            }
            UI_Text(S("Selector de color"));

            UI_ColorPicker(UI_KeyFromString(sidebar->key, S("###color_picker")),
                           &g_demo_color_state, &g_demo_color, true);

            UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
            UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.1f, 1.0f));
            UI_SetNextPad(0.0f);
            UI_SetNextBackground(UI_BackgroundColor(g_demo_color));
            UI_BoxMake(UI_BoxFlag_DrawBorder, S("###current_color"));

            UI_Checkbox(&g_demo_show_legacy, S("Panel de widgets"));
            UI_Text(S("Arrastra: mover el canvas."));
            UI_Text(S("Rueda o botones: zoom."));
            UI_Text(S("Clic: marcar un punto."));

            if(g_demo_canvas_has_click)
            {
                UI_Text(Str8_View_PushF(g_ui.frame_arena, "mundo: %.1f, %.1f",
                                        g_demo_canvas_click_world.x,
                                        g_demo_canvas_click_world.y));
            }
        }

        //- área principal: canvas con la imagen como fondo en espacio del mundo
        UI_SetNextPrefSize(Axis2_X, UI_Fill(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Pct(1.0f, 1.0f));
        UI_SetNextPad(0.0f);
        UI_Box *canvas_host = UI_BoxMake(0, S("###demo_canvas_host"));
        UI_Parent(canvas_host)
        {
            UI_CanvasOpt opt = {};
            opt.world_bounds = Rng2F32FromXYWH(0.0f, 0.0f, 640.0f, 427.0f);
            opt.background = UI_BackgroundColorImage(
                V4(0.045f, 0.050f, 0.065f, 1.0f),
                UI_ImageMake(&g_demo_image,
                             Rng2F32FromXYWH(0.0f, 0.0f, 1.0f, 1.0f),
                             V4(1.0f, 1.0f, 1.0f, 1.0f),
                             UI_ImageFit_Contain));
            opt.fit_on_init = true;

            UI_CanvasInput canvas_in = UI_Canvas(
                UI_KeyFromString(canvas_host->key, S("###canvas")),
                &g_demo_canvas, opt, DemoUI_DrawCanvas, null);

            if(canvas_in.clicked)
            {
                g_demo_canvas_click_world = canvas_in.mouse_world;
                g_demo_canvas_has_click = true;
            }
        }
    }

    if(g_demo_show_legacy)
    {
        DemoUI_BuildLegacyPanel();
    }
}
