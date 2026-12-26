// Demo application entry hooks. The framework host owns the Win32/D3D11
// bootstrap, input pump, frame loop and framework modules (see
// big-dog-fw/fw_host.h).

#include "big-dog-fw/fw_host.h"
#include "big-dog-fw/demos/demo_ui.h"

static char g_config_font_path[MAX_PATH];
static AppFontOption g_config_fonts[1];
static F32 g_config_font_sizes[] = { 12.0f, 13.0f, 14.0f, 17.0f, 20.0f, 22.0f };

function AppConfig
App_Config(void)
{
    Platform_Path(g_config_font_path, sizeof(g_config_font_path),
                  "..\\assets\\fonts\\JetBrainsMono-2.304\\fonts\\ttf\\JetBrainsMono-Regular.ttf");
    g_config_fonts[0].path = String8_FromCString(g_config_font_path);

    AppConfig config = {};
    config.window_title = S("big-dog framework");
    config.mode = HostMode_App;
    config.theme = ThemeMode_Light;
    config.msaa_samples = 4;
    config.default_font_size = APP_CONF_FONT_SIZE_DEFAULT;
    config.fonts = g_config_fonts;
    config.font_count = ArrayCount(g_config_fonts);
    config.font_sizes = g_config_font_sizes;
    config.font_size_count = ArrayCount(g_config_font_sizes);
    return config;
}

function B8
App_Init(ErrorStatus *err)
{
    (void)err;

    // Fonts offered by the text panel dropdown: primary bundled font (loaded
    // by the host) plus system UI faces that exist on this machine, skipped
    // when missing.
    g_demo_font_count = 0;
    g_demo_font_face = 0;
    g_demo_fonts[g_demo_font_count].name = "JetBrains Mono";
    g_demo_fonts[g_demo_font_count].face_index = 0;
    g_demo_font_count += 1;

    char win_dir[MAX_PATH];
    B8 has_win_dir = GetWindowsDirectoryA(win_dir, (UINT)sizeof(win_dir)) != 0;
    if(has_win_dir)
    {
        static const char *system_files[] =
        {
            "segoeui.ttf", "arial.ttf", "calibri.ttf", "consola.ttf",
            "georgia.ttf", "times.ttf", "verdana.ttf", "CascadiaMono.ttf",
        };
        static const char *system_names[] =
        {
            "Segoe UI", "Arial", "Calibri", "Consolas",
            "Georgia", "Times New Roman", "Verdana", "Cascadia Mono",
        };
        for(U32 i = 0; i < ArrayCount(system_files); i += 1)
        {
            if(g_font.data.face_count >= FONT_MAX_FACES)
            {
                break;
            }
            String8Buffer path_buf = {};
            String8Buffer_PushV(&g_host.assets, &path_buf, "%s\\Fonts\\%s",
                                win_dir, system_files[i]);
            ErrorStatus face_err = {};
            ErrorStatus_Clear(&face_err);
            if(TT_FontAtlasAddFace(&g_font.data, String8Buffer_View(&path_buf), &face_err))
            {
                g_demo_fonts[g_demo_font_count].name = system_names[i];
                g_demo_fonts[g_demo_font_count].face_index = g_font.data.face_count - 1;
                g_demo_font_count += 1;
            }
        }
    }
    Log_WriteF(LogLevel_Info, "[font] %u faces loaded, ui_scale=%.2f",
               (unsigned)g_demo_font_count, (double)Render_UiScale());

    DemoUI_Init(&g_host.assets);
    return true;
}

function void
App_ProcessInput(const HostInput *input)
{
    (void)input;
    // No-op until the platform-independent input refactor.
}

function void
App_Update(const HostFrame *frame)
{
    DemoAudioViz_Update(frame->dt);
    DemoUI_Build();
}

function void
App_DrawFrame(R_DrawList *draw_list, const HostFrame *frame)
{
    (void)draw_list;
    (void)frame;
    // No-op until custom app rendering is needed.
}

function B8
App_OnCloseRequest(void)
{
    return true;
}

function U32
App_NextWakeMs(U64 now_ms)
{
    (void)now_ms;
    U32 wake_ms = UI_NextWakeMs();
    if(DemoAudioViz_IsPlaying())
    {
        const U32 viz_frame_ms = 16;
        if(wake_ms == HOST_WAKE_NEVER_MS || wake_ms > viz_frame_ms)
        {
            wake_ms = viz_frame_ms;
        }
    }
    return wake_ms;
}

function void
App_Shutdown(void)
{
    DemoUI_Shutdown();
}
