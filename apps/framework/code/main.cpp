#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#define COBJMACROS
#define D3D11_NO_HELPERS
#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_3.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// development scaffolding
#define APP_CONSOLE 1
#define APP_AUTO_SCREENSHOT 0
#define APP_AUTO_SCREENSHOT_SECONDS 3.0

#include "base.h"
#include "telemetry.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "deps\\stb\\stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#include "deps\\stb\\stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "deps\\stb\\stb_image_write.h"

#include "font.h"
#include "render2d.h"
#include "ui.h"
#include "icons.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

// Compile-time display mode. The mode cannot change at runtime.
//   Native  (1): the internal target follows the window client area (1:1 blit).
//   Stretch (0): a fixed virtual resolution derived from the runtime aspect
//                ratio is stretched to the window.
#define APP_DISPLAY_NATIVE 1

static const F32 APP_DEFAULT_ASPECT_RATIO = 16.0f / 9.0f;
static const U32 APP_DEFAULT_REFERENCE_HEIGHT = 720;

static const bool USE_VSYNC = true;
static const UINT FALLBACK_FRAME_CAP = 60; // Used only when USE_VSYNC == false.
static const wchar_t WINDOW_CLASS_NAME[] = L"D3D11_C_API_Window";

// directory of the running executable, always ending in a separator.
global_var char g_exe_dir[MAX_PATH];

function void
App_ResolveExeDir(void)
{
    DWORD len = GetModuleFileNameA(NULL, g_exe_dir, (DWORD)sizeof(g_exe_dir));
    if(len == 0 || len >= sizeof(g_exe_dir))
    {
        g_exe_dir[0] = '\0';
        return;
    }

    while(len > 0 && g_exe_dir[len - 1] != '\\' && g_exe_dir[len - 1] != '/')
    {
        len -= 1;
    }
    g_exe_dir[len] = '\0';
}

// joins the executable directory with a relative path. Keeps resources
// (assets, log, screenshots) working no matter the process' working directory.
function char *
App_Path(char *buffer, USize cap, const char *relative)
{
    snprintf(buffer, cap, "%s%s", g_exe_dir, relative);
    return buffer;
}

#define INPUT_KEYBOARD_KEYS_COUNT 256
#define INPUT_MOUSE_KEYS_COUNT 5

struct InputState
{
    bool down[INPUT_KEYBOARD_KEYS_COUNT];
    bool pressed[INPUT_KEYBOARD_KEYS_COUNT];
    bool released[INPUT_KEYBOARD_KEYS_COUNT];
    int mouse_x, mouse_y;
    int wheel;
    bool mouse_down[INPUT_MOUSE_KEYS_COUNT];
    bool mouse_pressed[INPUT_MOUSE_KEYS_COUNT];
    bool mouse_released[INPUT_MOUSE_KEYS_COUNT];
    bool focus_lost;
};

struct App
{
    Arena persist;
    Arena frame;
    Arena scratch;
    Arena assets;

    HWND hwnd;
    bool running;
    InputState input;

    UI_Event input_events[UI_MAX_EVENTS];
    U32 input_event_count;
    U16 pending_high_surrogate;

    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain *swap_chain;
    ID3D11RenderTargetView *display_rtv;
    HANDLE frame_latency_waitable; // owned by the swap chain; do not close it

    ID3D11Texture2D *internal_texture;
    ID3D11RenderTargetView *internal_rtv;
    ID3D11ShaderResourceView *internal_srv;
    ID3D11Texture2D *depth_texture;
    ID3D11DepthStencilView *depth_dsv;

    ID3D11VertexShader *blit_vs;
    ID3D11PixelShader *blit_ps;
    ID3D11SamplerState *blit_sampler;

    ID3D11VertexShader *texture_vs;
    ID3D11PixelShader *texture_ps;
    ID3D11InputLayout *texture_layout;
    ID3D11Buffer *texture_vb;
    ID3D11BlendState *alpha_blend;
    ID3D11RasterizerState *scissor_rs;
    ID3D11DepthStencilState *ui_ds_state;

    USize texture_vb_cap;

    R_Metrics render_metrics;
    R_Metrics last_metrics;

    Vec2F32 prev_mouse;

    UINT display_width;
    UINT display_height;

    // Internal render target. In Native mode it mirrors the client area; in
    // Stretch mode it is derived from aspect_ratio + reference_height (runtime
    // configuration) and the blit scales it to the window.
    U32 render_width;
    U32 render_height;
    F32 aspect_ratio;
    U32 reference_height;

    // pending resize: WM_SIZE records the size and applies it right away when
    // the app is already running; the frame loop also drains it before drawing.
    UINT pending_width;
    UINT pending_height;
    B8 has_pending_resize;
    B8 in_frame;

    S64 start_time;
    F64 tick_freq;
    S64 previous_frame;

    B8 device_lost;
};

static App g_app = {};

//
// DISPLAY MODE
//

// Recomputes the internal target size: the window size in Native mode, the
// configured virtual resolution in Stretch mode.
function void
App_UpdateRenderSize(void)
{
#if APP_DISPLAY_NATIVE
    g_app.render_width = (U32)g_app.display_width;
    g_app.render_height = (U32)g_app.display_height;
#else
    F32 ar = (g_app.aspect_ratio > 0.0f) ? g_app.aspect_ratio : APP_DEFAULT_ASPECT_RATIO;
    U32 height = g_app.reference_height ? g_app.reference_height : APP_DEFAULT_REFERENCE_HEIGHT;

    g_app.render_height = height;
    g_app.render_width = (U32)((F32)height * ar + 0.5f);
#endif

    if(g_app.render_width == 0) g_app.render_width = 1;
    if(g_app.render_height == 0) g_app.render_height = 1;
}

// Mouse position from window pixels to internal render space.
function Vec2F32
App_DisplayToRender(Vec2F32 p)
{
#if APP_DISPLAY_NATIVE
    return p;
#else
    F32 sx = (F32)g_app.render_width / Max(1.0f, (F32)g_app.display_width);
    F32 sy = (F32)g_app.render_height / Max(1.0f, (F32)g_app.display_height);
    return V2(p.x * sx, p.y * sy);
#endif
}


//
// TIMERS
//

function void
Time_Init()
{
    LARGE_INTEGER li;
    QueryPerformanceFrequency(&li);
    g_app.tick_freq = (F64)li.QuadPart;
    Assertion(g_app.tick_freq > 0.0);
}

function S64
Time_GetTicks()
{
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

function S64
Time_GetTicksSince(S64 mark)
{
    S64 result = Time_GetTicks() - mark;
    return result;
}

function F64
Time_TicksToSeconds(S64 count)
{
    return (F64)count / g_app.tick_freq;
}

function F64
Time_TicksToMilliseconds(S64 count)
{
    return Time_TicksToSeconds(count) * 1000.0;
}

function F64
Time_TicksToMicroseconds(S64 count)
{
    return Time_TicksToSeconds(count) * 1000.0 * 1000.0;
}

function F64
Time_GetSecondsSince(S64 count)
{
    return Time_TicksToSeconds(Time_GetTicks() - count);
}

function F64
Time_GetMillisecondsSince(S64 count)
{
    return Time_GetSecondsSince(count) * 1000.0;
}

function F64
Time_GetMicrosecondsSince(S64 count)
{
    return Time_GetSecondsSince(count) * 1000.0 * 1000.0;
}

//
// IMAGE LOADING
//

//
// D3D11
//

struct D3D11_Font
{
    Font_Atlas data;
    ID3D11ShaderResourceView *srv;
};

global_var D3D11_Font g_font;
global_var R_Texture g_font_texture;

global_var const char *TEXTURE_SHADER = R"HLSL(
Texture2D image_texture : register(t0);
SamplerState image_sampler : register(s0);
struct VSIn { float3 position : POSITION; float2 uv : TEXCOORD0; float4 color : COLOR; float texWeight : TEXCOORD1; };
struct VSOut { float4 position : SV_POSITION; float2 uv : TEXCOORD0; float4 color : COLOR; nointerpolation float texWeight : TEXCOORD1; };
VSOut VSMain(VSIn input) {
    VSOut output;
    output.position = float4(input.position, 1.0f);
    output.uv = input.uv;
    output.color = input.color;
    output.texWeight = input.texWeight;
    return output;
}
float4 PSMain(VSOut input) : SV_TARGET {
    float4 sampled = image_texture.Sample(image_sampler, input.uv);
    return lerp(input.color, sampled * input.color, input.texWeight);
}
)HLSL";

global_var const char *BLIT_SHADER = R"HLSL(
Texture2D image_texture : register(t0);
SamplerState image_sampler : register(s0);
struct VSOut { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
VSOut VSMain(uint vertex_id : SV_VertexID) {
    VSOut output;
    float2 p = float2((vertex_id == 2) ? 3.0f : -1.0f,
                      (vertex_id == 1) ? 3.0f : -1.0f);
    output.position = float4(p, 0.0f, 1.0f);
    output.uv = float2((p.x + 1.0f) * 0.5f, (1.0f - p.y) * 0.5f);
    return output;
}
float4 PSMain(VSOut input) : SV_TARGET {
    return image_texture.Sample(image_sampler, input.uv);
}
)HLSL";

function void
D3D11_SetError(const wchar_t *title, const wchar_t *message)
{
    MessageBoxW(g_app.hwnd, message, title, MB_OK | MB_ICONERROR);
}

function B8
D3D11_CompileShader(const char *source, const char *entry, const char *target, ID3DBlob **bytecode)
{
    Tele_PushFunc();

    ID3DBlob *errors = NULL;
    HRESULT hr = D3DCompile(source, strlen(source),
                            NULL, NULL, NULL,
                            entry, target,
                            D3DCOMPILE_ENABLE_STRICTNESS, 0, bytecode, &errors);
    B8 compiled_src = SUCCEEDED(hr);

    if (errors)
    {
        printf("%s", (const char *)ID3D10Blob_GetBufferPointer(errors));
        OutputDebugStringA((const char *)ID3D10Blob_GetBufferPointer(errors));
        ID3D10Blob_Release(errors);
    }

    Tele_PopFunc();
    return compiled_src;
}

function void
D3D11_ReleaseDisplayTarget()
{
    Tele_PushFunc();

    if (g_app.display_rtv)
    {
        ID3D11RenderTargetView_Release(g_app.display_rtv);
        g_app.display_rtv = NULL;
    }

    Tele_PopFunc();
}

function B8
D3D11_CreateDisplayTarget()
{
    Tele_PushFunc();

    D3D11_ReleaseDisplayTarget();

    ID3D11Texture2D *back_buffer = NULL;

    // IDXGISwapChain::GetBuffer is slot 9 in the COM vtable:
    // IUnknown (3) + IDXGIObject (4) + IDXGIDeviceSubObject (1) + Present (1).
    // Invoke the C ABI explicitly because this SDK configuration exposes the
    // IDXGISwapChain_GetBuffer helper with a C++ REFIID reference signature.
    typedef HRESULT(STDMETHODCALLTYPE * SwapChainGetBufferFn)(IDXGISwapChain *, UINT, const IID *, void **);
    void **swap_chain_vtable = *(void ***)g_app.swap_chain;
    SwapChainGetBufferFn get_buffer = (SwapChainGetBufferFn)swap_chain_vtable[9];

    HRESULT hr = get_buffer(g_app.swap_chain, 0, &IID_ID3D11Texture2D, (void **)&back_buffer);
    B8 got_buffer = SUCCEEDED(hr);

    if (got_buffer)
    {
        hr = ID3D11Device_CreateRenderTargetView(g_app.device, (ID3D11Resource *)back_buffer, NULL, &g_app.display_rtv);
        ID3D11Texture2D_Release(back_buffer);
    }

    Tele_PopFunc();
    return SUCCEEDED(hr);
}

// Applies a size recorded by WM_SIZE. Runs before a frame, either at the top of
// the main loop or directly from WM_SIZE during interactive resizing. It unbinds
// the render target first: ResizeBuffers refuses to run while anything still
// references the back buffer (the context keeps the last RTV bound after
// Present).
function B8 D3D11_CreateInternalTarget(void);

function void
D3D11_ApplyPendingResize(void)
{
    if(!g_app.has_pending_resize || !g_app.swap_chain)
    {
        return;
    }

    g_app.has_pending_resize = false;

    UINT width = g_app.pending_width;
    UINT height = g_app.pending_height;

    if(width == g_app.display_width && height == g_app.display_height && g_app.display_rtv)
    {
        return;
    }

    Tele_PushFunc();

    ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 0, NULL, NULL);
    ID3D11DeviceContext_Flush(g_app.context);
    D3D11_ReleaseDisplayTarget();

    // The flags must match the ones used at creation (waitable object), or
    // ResizeBuffers fails with E_INVALIDARG.
    HRESULT hr = IDXGISwapChain_ResizeBuffers(
        g_app.swap_chain, 0, width, height, DXGI_FORMAT_UNKNOWN,
        DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);

    persist_var B8 failure_logged = false;

    if(SUCCEEDED(hr))
    {
        failure_logged = false;
        g_app.display_width = width;
        g_app.display_height = height;

        if(!D3D11_CreateDisplayTarget())
        {
            printf("[window] could not recreate the display target after resize\n");
        }

#if APP_DISPLAY_NATIVE
        // Native mode: the internal target follows the window.
        App_UpdateRenderSize();
        if(!D3D11_CreateInternalTarget())
        {
            printf("[window] could not recreate the internal target after resize\n");
        }
#endif
    }
    else
    {
        // keep the requested size so the next frame retries; log once.
        g_app.has_pending_resize = true;
        if(!failure_logged)
        {
            failure_logged = true;
            printf("[window] ResizeBuffers failed (hr=0x%08X); retrying\n", (unsigned)hr);
        }
    }

    Tele_PopFunc();
}

function void
D3D11_ReleaseInternalTarget(void)
{
    // unbind first: the context may still reference these objects.
    if(g_app.context)
    {
        ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 0, NULL, NULL);
        ID3D11ShaderResourceView *null_srv = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_app.context, 0, 1, &null_srv);
    }

    if(g_app.internal_srv)
    {
        ID3D11ShaderResourceView_Release(g_app.internal_srv);
        g_app.internal_srv = NULL;
    }

    if(g_app.internal_rtv)
    {
        ID3D11RenderTargetView_Release(g_app.internal_rtv);
        g_app.internal_rtv = NULL;
    }

    if(g_app.internal_texture)
    {
        ID3D11Texture2D_Release(g_app.internal_texture);
        g_app.internal_texture = NULL;
    }

    if(g_app.depth_dsv)
    {
        ID3D11DepthStencilView_Release(g_app.depth_dsv);
        g_app.depth_dsv = NULL;
    }

    if(g_app.depth_texture)
    {
        ID3D11Texture2D_Release(g_app.depth_texture);
        g_app.depth_texture = NULL;
    }
}

function B8
D3D11_CreateInternalTarget(void)
{
    Tele_PushFunc();

    Assertion(g_app.render_width > 0 && g_app.render_height > 0);

    // also used to resize: drop the previous resources first.
    D3D11_ReleaseInternalTarget();

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = g_app.render_width;
    desc.Height = g_app.render_height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    HRESULT hr = ID3D11Device_CreateTexture2D(g_app.device, &desc, NULL, &g_app.internal_texture);
    B8 ok = SUCCEEDED(hr);

    if(ok)
    {
        hr = ID3D11Device_CreateRenderTargetView(g_app.device, (ID3D11Resource *)g_app.internal_texture, NULL, &g_app.internal_rtv);
        ok = SUCCEEDED(hr);
    }

    if(ok)
    {
        hr = ID3D11Device_CreateShaderResourceView(g_app.device, (ID3D11Resource *)g_app.internal_texture, NULL, &g_app.internal_srv);
        ok = SUCCEEDED(hr);
    }

    if(ok)
    {
        D3D11_TEXTURE2D_DESC depth_desc = {};
        depth_desc.Width = g_app.render_width;
        depth_desc.Height = g_app.render_height;
        depth_desc.MipLevels = 1;
        depth_desc.ArraySize = 1;
        depth_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depth_desc.SampleDesc.Count = 1;
        depth_desc.Usage = D3D11_USAGE_DEFAULT;
        depth_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

        hr = ID3D11Device_CreateTexture2D(g_app.device, &depth_desc, NULL, &g_app.depth_texture);
        ok = SUCCEEDED(hr);
    }

    if(ok)
    {
        hr = ID3D11Device_CreateDepthStencilView(g_app.device, (ID3D11Resource *)g_app.depth_texture, NULL, &g_app.depth_dsv);
        ok = SUCCEEDED(hr);
    }

    if(!ok)
    {
        D3D11_ReleaseInternalTarget();
    }

    Tele_PopFunc();
    return ok;
}

// Runtime configuration of the Stretch virtual resolution. In Native mode the
// window size always wins and this only stores the values.
function void
App_SetVirtualResolution(F32 aspect_ratio, U32 reference_height)
{
    if(aspect_ratio > 0.0f) g_app.aspect_ratio = aspect_ratio;
    if(reference_height > 0) g_app.reference_height = reference_height;

#if !APP_DISPLAY_NATIVE
    App_UpdateRenderSize();

    if(g_app.internal_texture)
    {
        if(!D3D11_CreateInternalTarget())
        {
            printf("[display] could not recreate the internal target for %ux%u\n",
                   (unsigned)g_app.render_width, (unsigned)g_app.render_height);
        }
    }
#endif
}

function B8
D3D11_CreateBuffer(UINT byte_width, UINT bind_flags, D3D11_USAGE usage, UINT cpu_access, const void *initial_data, ID3D11Buffer **out_buffer)
{
    Tele_PushFunc();

    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = byte_width;
    desc.Usage = usage;
    desc.BindFlags = bind_flags;
    desc.CPUAccessFlags = cpu_access;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = initial_data;

    D3D11_SUBRESOURCE_DATA *data_ptr = initial_data ? &data : NULL;

    HRESULT hr = ID3D11Device_CreateBuffer(g_app.device, &desc, data_ptr, out_buffer);
    B8 created_buffer = SUCCEEDED(hr);

    Tele_PopFunc();
    return created_buffer;
}

function B8
D3D11_CreateShadersAndGeometry()
{
    Tele_PushFunc();

#define Blob_Release(blob) \
    do { \
        if (blob) { \
            ID3D10Blob_Release(blob); \
            blob = NULL; \
        } \
    } while(false)

    HRESULT hr;
    B8 CONTINUE = true;

    ID3DBlob *vs_blob = NULL, *ps_blob = NULL;

    // texture blit shader
    if (CONTINUE)
    {
        Tele_PushScope("Compile.BlitVS");
        CONTINUE = D3D11_CompileShader(BLIT_SHADER, "VSMain", "vs_4_0", &vs_blob);
        Tele_PopScope();
    }

    if (CONTINUE)
    {
        hr = ID3D11Device_CreateVertexShader(g_app.device, ID3D10Blob_GetBufferPointer(vs_blob), ID3D10Blob_GetBufferSize(vs_blob), NULL, &g_app.blit_vs);
        CONTINUE = SUCCEEDED(hr);
    }

    Blob_Release(vs_blob);

    if (CONTINUE)
    {
        Tele_PushScope("Compile.BlitPS");
        CONTINUE = D3D11_CompileShader(BLIT_SHADER, "PSMain", "ps_4_0", &ps_blob);
        Tele_PopScope();
    }

    if(CONTINUE)
    {
        hr = ID3D11Device_CreatePixelShader(g_app.device, ID3D10Blob_GetBufferPointer(ps_blob), ID3D10Blob_GetBufferSize(ps_blob), NULL, &g_app.blit_ps);
        CONTINUE = SUCCEEDED(hr);
    }

    Blob_Release(ps_blob);

    // Textured 2D pipeline: one dynamic vertex buffer for the whole UI batch.
    if (CONTINUE)
    {
        Tele_PushScope("Compile.TextureVS");
        CONTINUE = D3D11_CompileShader(TEXTURE_SHADER, "VSMain", "vs_4_0", &vs_blob);
        Tele_PopScope();
    }
    if (CONTINUE)
    {
        D3D11_INPUT_ELEMENT_DESC elements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT,        0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
        };

        hr = ID3D11Device_CreateInputLayout(g_app.device, elements, 4, ID3D10Blob_GetBufferPointer(vs_blob), ID3D10Blob_GetBufferSize(vs_blob), &g_app.texture_layout);
        CONTINUE = SUCCEEDED(hr);
    }

    if(CONTINUE)
    {
        hr = ID3D11Device_CreateVertexShader(g_app.device, ID3D10Blob_GetBufferPointer(vs_blob), ID3D10Blob_GetBufferSize(vs_blob), NULL, &g_app.texture_vs);
        CONTINUE = SUCCEEDED(hr);
    }

    Blob_Release(vs_blob);

    if (CONTINUE)
    {
        Tele_PushScope("Compile.TexturePS");
        CONTINUE = D3D11_CompileShader(TEXTURE_SHADER, "PSMain", "ps_4_0", &ps_blob);
        Tele_PopScope();
    }

    if(CONTINUE)
    {
        hr = ID3D11Device_CreatePixelShader(g_app.device, ID3D10Blob_GetBufferPointer(ps_blob), ID3D10Blob_GetBufferSize(ps_blob), NULL, &g_app.texture_ps);
        CONTINUE = SUCCEEDED(hr);
    }

    Blob_Release(ps_blob);

    if (CONTINUE)
    {
        D3D11_BLEND_DESC blend_desc = {};
        blend_desc.RenderTarget[0].BlendEnable = TRUE;
        blend_desc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blend_desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blend_desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blend_desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blend_desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        blend_desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blend_desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

        hr = ID3D11Device_CreateBlendState(g_app.device, &blend_desc, &g_app.alpha_blend);
        CONTINUE = SUCCEEDED(hr);
    }

    if (CONTINUE)
    {
        // scissor-enabled rasterizer state for UI clipping (the default state has
        // scissoring disabled, which makes RSSetScissorRects a no-op).
        D3D11_RASTERIZER_DESC rasterizer_desc = {};
        rasterizer_desc.FillMode = D3D11_FILL_SOLID;
        rasterizer_desc.CullMode = D3D11_CULL_NONE;
        rasterizer_desc.FrontCounterClockwise = FALSE;
        rasterizer_desc.DepthClipEnable = TRUE;
        rasterizer_desc.ScissorEnable = TRUE;

        hr = ID3D11Device_CreateRasterizerState(g_app.device, &rasterizer_desc, &g_app.scissor_rs);
        CONTINUE = SUCCEEDED(hr);
    }

    if (CONTINUE)
    {
        // the UI is flat 2D geometry: no depth test, no depth writes.
        D3D11_DEPTH_STENCIL_DESC ui_depth_desc = {};
        ui_depth_desc.DepthEnable = FALSE;
        ui_depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        ui_depth_desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
        ui_depth_desc.StencilEnable = FALSE;

        hr = ID3D11Device_CreateDepthStencilState(g_app.device, &ui_depth_desc, &g_app.ui_ds_state);
        CONTINUE = SUCCEEDED(hr);
    }

    if (CONTINUE)
    {
        g_app.texture_vb_cap = 6;
        CONTINUE = D3D11_CreateBuffer((UINT)(sizeof(R_Vertex) * g_app.texture_vb_cap), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, NULL, &g_app.texture_vb);
    }

    if (CONTINUE)
    {
        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;

        hr = ID3D11Device_CreateSamplerState(g_app.device, &sampler, &g_app.blit_sampler);
        CONTINUE = SUCCEEDED(hr);
    }

#undef Blob_Release

    Tele_PopFunc();
    return CONTINUE;
}

// Flip-model swap chain. D3D11CreateDeviceAndSwapChain only reliably gives the
// legacy DISCARD chain, so the flip chain is created through IDXGIFactory2.
// FLIP_DISCARD lets the DWM present and compose without the extra legacy copy,
// and the waitable object stops the CPU from rendering frames ahead.
function B8
D3D11_CreateSwapChain(HWND hwnd, ID3D11Device *device, IDXGISwapChain **out_swap_chain)
{
    Tele_PushFunc();

    // This SDK exposes the IID-taking helpers with C++ reference signatures in
    // this configuration, so call them through the COM vtable (same workaround
    // as the GetBuffer call in D3D11_CreateDisplayTarget).
    typedef HRESULT (STDMETHODCALLTYPE *QueryInterfaceFn)(void *, const IID *, void **);
    typedef HRESULT (STDMETHODCALLTYPE *GetParentFn)(void *, const IID *, void **);

    void **device_vtable = *(void ***)device;
    QueryInterfaceFn query_interface = (QueryInterfaceFn)device_vtable[0];

    IDXGIDevice *dxgi_device = NULL;
    HRESULT hr = query_interface(device, &IID_IDXGIDevice, (void **)&dxgi_device);
    if (FAILED(hr))
    {
        Tele_PopFunc();
        return false;
    }

    IDXGIAdapter *adapter = NULL;
    hr = IDXGIDevice_GetAdapter(dxgi_device, &adapter);
    IDXGIDevice_Release(dxgi_device);
    if (FAILED(hr))
    {
        Tele_PopFunc();
        return false;
    }

    void **adapter_vtable = *(void ***)adapter;
    GetParentFn adapter_get_parent = (GetParentFn)adapter_vtable[6];

    IDXGIFactory2 *factory = NULL;
    hr = adapter_get_parent(adapter, &IID_IDXGIFactory2, (void **)&factory);
    IDXGIAdapter_Release(adapter);
    if (FAILED(hr))
    {
        Tele_PopFunc();
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = g_app.display_width;
    desc.Height = g_app.display_height;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    IDXGISwapChain1 *swap_chain1 = NULL;
    hr = IDXGIFactory2_CreateSwapChainForHwnd(factory, (IUnknown *)device, hwnd,
                                             &desc, NULL, NULL, &swap_chain1);
    IDXGIFactory2_Release(factory);
    if (FAILED(hr))
    {
        Tele_PopFunc();
        return false;
    }

    // DXGI_SCALING_NONE fills any area outside a mismatched back buffer with
    // this color while the resize is in flight; match the frame clear color.
    DXGI_RGBA background = {};
    background.r = 34.0f / 255.0f;
    background.g = 35.0f / 255.0f;
    background.b = 35.0f / 255.0f;
    background.a = 1.0f;
    IDXGISwapChain1_SetBackgroundColor(swap_chain1, &background);

    // one frame in flight: the lowest input latency. Raise to 2 if a given
    // machine shows more stutter than latency.
    IDXGIDevice1 *dxgi_device1 = NULL;
    if (SUCCEEDED(query_interface(device, &IID_IDXGIDevice1, (void **)&dxgi_device1)))
    {
        IDXGIDevice1_SetMaximumFrameLatency(dxgi_device1, 1);
        IDXGIDevice1_Release(dxgi_device1);
    }

    IDXGISwapChain2 *swap_chain2 = NULL;
    // Each COM object has its own QueryInterface entry point: read the QI slot
    // from the swap chain's vtable instead of reusing the device's.
    void **swap_chain_vtable = *(void ***)swap_chain1;
    QueryInterfaceFn swap_chain_query_interface = (QueryInterfaceFn)swap_chain_vtable[0];
    if (SUCCEEDED(swap_chain_query_interface(swap_chain1, &IID_IDXGISwapChain2, (void **)&swap_chain2)))
    {
        IDXGISwapChain2_SetMaximumFrameLatency(swap_chain2, 1);
        g_app.frame_latency_waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(swap_chain2);
        IDXGISwapChain2_Release(swap_chain2);
    }

    if(!g_app.frame_latency_waitable)
    {
        printf("warning: frame latency waitable object unavailable; using plain Present\n");
    }

    *out_swap_chain = (IDXGISwapChain *)swap_chain1;

    Tele_PopFunc();
    return true;
}

function bool
D3D11_Init(HWND hwnd)
{
    Tele_PushFunc();

    RECT client = {};
    GetClientRect(hwnd, &client);

    g_app.display_width = (UINT)(client.right - client.left);
    g_app.display_height = (UINT)(client.bottom - client.top);
    App_UpdateRenderSize();

    Tele_PushScope("D3D11.CreateDevice");
    B8 used_warp = false;
    D3D_FEATURE_LEVEL feature_level;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
                                   0, NULL, 0, D3D11_SDK_VERSION,
                                   &g_app.device, &feature_level, &g_app.context);
    if (FAILED(hr))
    {
        // Retry WARP for machines without a usable hardware D3D11 device.
        used_warp = true;
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL,
                               0, NULL, 0, D3D11_SDK_VERSION,
                               &g_app.device, &feature_level, &g_app.context);
    }
    Tele_PopScope();

    if (FAILED(hr))
    {
        Tele_PopFunc();
        return false;
    }

    printf("[startup] d3d driver=%s feature_level=0x%X\n",
           used_warp ? "WARP" : "HARDWARE", (unsigned)feature_level);

    if (!D3D11_CreateSwapChain(hwnd, g_app.device, &g_app.swap_chain))
    {
        Tele_PopFunc();
        return false;
    }

    if (!D3D11_CreateDisplayTarget() || !D3D11_CreateInternalTarget() || !D3D11_CreateShadersAndGeometry())
    {
        Tele_PopFunc();
        return false;
    }

    Tele_PopFunc();
    return true;
}

function B8
D3D11_TextureVBEnsureCap(USize required_vertices)
{

    if(required_vertices <= g_app.texture_vb_cap)
    {
        return true;
    }

    USize limit = 0xFFFFFFFFu;
    USize new_cap = g_app.texture_vb_cap;

    while(new_cap < required_vertices)
    {
        if(new_cap > limit /2)
        {
            return false;
        }

        new_cap *= 2;
    }

    if(new_cap > limit / sizeof(R_Vertex))
    {
        return false;
    }

    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = (UINT)(new_cap * sizeof(R_Vertex));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    ID3D11Buffer *new_buff = null;

    HRESULT hr = ID3D11Device_CreateBuffer(
        g_app.device,
        &desc,
        null,
        &new_buff
    );

    if(FAILED(hr))
    {
        return false;
    }

    if(g_app.texture_vb)
    {
        ID3D11Buffer_Release(g_app.texture_vb);
    }

    g_app.texture_vb = new_buff;
    g_app.texture_vb_cap = new_cap;

    return true;
}

function B8
D3D11_FontUpload(Arena *arena, D3D11_Font *font)
{
    Assertion(arena && font && font->data.bitmap);

    Tele_PushFunc();

    Arena_Temp temp = Arena_TempBegin(arena);

    USize pixel_count = font->data.width * font->data.height;
    U8 *rgba = PushArrayZero(arena, U8, pixel_count * 4);

    for (USize i = 0; i < pixel_count; ++i)
    {
        rgba[i * 4 + 0] = 255;
        rgba[i * 4 + 1] = 255;
        rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = font->data.bitmap[i];
    }

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)font->data.width;
    desc.Height = (UINT)font->data.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = rgba;
    data.SysMemPitch = (UINT)(font->data.width * 4);

    ID3D11Texture2D *texture = NULL;
    HRESULT hr = ID3D11Device_CreateTexture2D(g_app.device, &desc, &data, &texture);
    B8 created_texture = SUCCEEDED(hr);
    B8 created_srv = false;
    if (created_texture)
    {
        hr = ID3D11Device_CreateShaderResourceView(g_app.device, (ID3D11Resource *)texture, NULL, &font->srv);
        created_srv = SUCCEEDED(hr);
        ID3D11Texture2D_Release(texture);
    }

    Arena_TempEnd(&temp);

    Tele_PopFunc();
    return created_srv;
}

function void
D3D11_FontRelease(D3D11_Font *font)
{
    if (font->srv)
    {
        ID3D11ShaderResourceView_Release(font->srv);
        font->srv = null;
    }
}

function void
D3D11_TextureRelease(R_Texture *texture)
{
    if(texture->srv)
    {
        ID3D11ShaderResourceView_Release((ID3D11ShaderResourceView *)texture->srv);
    }
    if(texture->sampler)
    {
        ID3D11SamplerState_Release((ID3D11SamplerState *)texture->sampler);
    }
    Platform_MemZero(texture, sizeof(*texture));
}

// Crea textura + SRV + sampler a partir de píxeles RGBA8. El sampler se crea
// por textura para que distintas imágenes convivan en una misma draw list.
function B8
D3D11_TextureFromPixels(const void *pixels, U32 width, U32 height, B8 nearest, R_Texture *out)
{
    Assertion(out != null && pixels != null && width > 0 && height > 0);
    Platform_MemZero(out, sizeof(*out));

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = pixels;
    data.SysMemPitch = width * 4;

    ID3D11Texture2D *texture = NULL;
    HRESULT hr = ID3D11Device_CreateTexture2D(g_app.device, &desc, &data, &texture);
    B8 ok = SUCCEEDED(hr);

    ID3D11ShaderResourceView *srv = NULL;
    if(ok)
    {
        hr = ID3D11Device_CreateShaderResourceView(g_app.device, (ID3D11Resource *)texture, NULL, &srv);
        ok = SUCCEEDED(hr);
        ID3D11Texture2D_Release(texture);
    }

    D3D11_SAMPLER_DESC sampler_desc = {};
    sampler_desc.Filter = nearest ? D3D11_FILTER_MIN_MAG_MIP_POINT
                                  : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler_desc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler_desc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler_desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler_desc.MaxLOD = D3D11_FLOAT32_MAX;

    ID3D11SamplerState *sampler = NULL;
    if(ok)
    {
        hr = ID3D11Device_CreateSamplerState(g_app.device, &sampler_desc, &sampler);
        ok = SUCCEEDED(hr);
    }

    if(!ok)
    {
        if(srv) ID3D11ShaderResourceView_Release(srv);
        if(sampler) ID3D11SamplerState_Release(sampler);
        return false;
    }

    out->srv = srv;
    out->sampler = sampler;
    out->width = width;
    out->height = height;
    return true;
}

function B8
D3D11_TextureLoadPNG(char *path, B8 nearest, R_Texture *out)
{
    Assertion(out != null);

    S32 width = 0;
    S32 height = 0;
    S32 channels = 0;
    U8 *pixels = stbi_load(path, &width, &height, &channels, 4);
    if(!pixels || width <= 0 || height <= 0)
    {
        printf("D3D11: could not load texture '%s'\n", path);
        if(pixels) stbi_image_free(pixels);
        return false;
    }

    B8 ok = D3D11_TextureFromPixels(pixels, (U32)width, (U32)height, nearest, out);
    stbi_image_free(pixels);
    return ok;
}

//
// ICONS
//

global_var R_Texture g_icon_texture;

function Rng2F32
Icon_UV(Icon_Kind kind)
{
    F32 atlas_w = (F32)((U32)Icon_Count * ICON_W);
    return Rng2F32FromXYWH((F32)((U32)kind * ICON_W) / atlas_w, 0.0f,
                           (F32)ICON_W / atlas_w, 1.0f);
}

// Expande los bitmaps de texto a un atlas RGBA horizontal y lo sube a la GPU.
function B8
Icons_Init(Arena *arena)
{
    U32 atlas_w = (U32)Icon_Count * ICON_W;
    U32 atlas_h = ICON_H;

    Arena_Temp temp = Arena_TempBegin(arena);
    U8 *rgba = PushArrayZero(arena, U8, (USize)atlas_w * atlas_h * 4);

    for(U32 icon = 0; icon < Icon_Count; icon += 1)
    {
        for(U32 row = 0; row < ICON_H; row += 1)
        {
            const char *line = icon_rows[icon][row];
            Assertion(CString_Length((char *)line) == ICON_W);

            for(U32 col = 0; col < ICON_W; col += 1)
            {
                if(line[col] != '#') continue;

                U8 *p = rgba + (((USize)row * atlas_w) + (USize)icon * ICON_W + col) * 4;
                p[0] = 255;
                p[1] = 255;
                p[2] = 255;
                p[3] = 255;
            }
        }
    }

    B8 ok = D3D11_TextureFromPixels(rgba, atlas_w, atlas_h, true, &g_icon_texture);

    Arena_TempEnd(&temp);
    return ok;
}

//
// UI DRAWING
//

// (the UI vertex layout lives in render2d.h)

// uploads the batched geometry once and issues one draw per scissor/texture
// change. Solid geometry carries tex_weight 0, so it does not care which
// texture is bound.
function void
D3D11_DrawDrawList(R_DrawList *dl)
{
    Tele_PushFunc();

    B8 early_return = dl->vertex_count == 0 || dl->cmd_count == 0;
    B8 _continue = !early_return;

    if(_continue)
    {
        _continue = D3D11_TextureVBEnsureCap((USize)dl->vertex_count);
    }


    if(_continue)
    {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        HRESULT hr = ID3D11DeviceContext_Map(g_app.context, (ID3D11Resource *)g_app.texture_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        _continue = SUCCEEDED(hr);

        if(_continue)
        {
            Platform_MemCopy(mapped.pData, dl->v, dl->vertex_count * sizeof(R_Vertex));
            ID3D11DeviceContext_Unmap(g_app.context, (ID3D11Resource *)g_app.texture_vb, 0);
        }
    }

    if(_continue)
    {
        UINT stride = sizeof(R_Vertex), offset = 0;
        ID3D11DeviceContext_IASetInputLayout(g_app.context, g_app.texture_layout);
        ID3D11DeviceContext_IASetVertexBuffers(g_app.context, 0, 1, &g_app.texture_vb, &stride, &offset);
        ID3D11DeviceContext_IASetIndexBuffer(g_app.context, NULL, DXGI_FORMAT_UNKNOWN, 0);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_app.context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(g_app.context, g_app.texture_vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g_app.context, g_app.texture_ps, NULL, 0);

        const float blend_factor[4] = {0, 0, 0, 0};
        ID3D11DeviceContext_OMSetBlendState(g_app.context, g_app.alpha_blend, blend_factor, 0xffffffff);
        ID3D11DeviceContext_OMSetDepthStencilState(g_app.context, g_app.ui_ds_state, 0);
        ID3D11DeviceContext_RSSetState(g_app.context, g_app.scissor_rs);

        R_Texture *last_texture = NULL;

        for(U64 cmd_index = 0; cmd_index < dl->cmd_count; ++cmd_index)
        {
            R_Cmd *cmd = &dl->cmds[cmd_index];
            if(cmd->vertex_count == 0)
            {
                continue;
            }

            R_Texture *texture = cmd->texture;
            if(!texture || !texture->srv)
            {
                texture = &g_font_texture;
            }

            if(texture != last_texture)
            {
                ID3D11ShaderResourceView *srv = texture ? (ID3D11ShaderResourceView *)texture->srv : NULL;
                ID3D11SamplerState *sampler = texture ? (ID3D11SamplerState *)texture->sampler : g_app.blit_sampler;

                ID3D11DeviceContext_PSSetShaderResources(g_app.context, 0, 1, &srv);
                ID3D11DeviceContext_PSSetSamplers(g_app.context, 0, 1, &sampler);
                last_texture = texture;
            }

            D3D11_RECT scissor;
            scissor.left = cmd->x0;
            scissor.top = cmd->y0;
            scissor.right = cmd->x1;
            scissor.bottom = cmd->y1;

            ID3D11DeviceContext_RSSetScissorRects(g_app.context, 1, &scissor);
            ID3D11DeviceContext_Draw(g_app.context, (UINT)cmd->vertex_count, (UINT)cmd->first_vertex);
        }

        D3D11_RECT full;
        full.left = 0;
        full.top = 0;
        full.right = (LONG)dl->width;
        full.bottom = (LONG)dl->height;
        ID3D11DeviceContext_RSSetScissorRects(g_app.context, 1, &full);
        ID3D11DeviceContext_RSSetState(g_app.context, NULL);
        ID3D11DeviceContext_OMSetDepthStencilState(g_app.context, NULL, 0);

        ID3D11ShaderResourceView *null_srv = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_app.context, 0, 1, &null_srv);
        ID3D11DeviceContext_OMSetBlendState(g_app.context, NULL, blend_factor, 0xffffffff);

        for(U64 cmd_index = 0; cmd_index < dl->cmd_count; ++cmd_index)
        {
            if(dl->cmds[cmd_index].vertex_count > 0) g_app.render_metrics.draw_calls += 1;
        }

        g_app.render_metrics.commands += dl->cmd_count;
        g_app.render_metrics.vertices += dl->vertex_count;
    }

    Tele_PopFunc();
}

// dumps the internal render target to a png file (F12). Useful as a visual
// regression check while iterating on the UI.
function void
D3D11_SaveScreenshot(char *path)
{
    Tele_PushFunc();

    if(g_app.internal_texture)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        ID3D11Texture2D_GetDesc(g_app.internal_texture, &desc);

        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;

        ID3D11Texture2D *staging = NULL;
        if(SUCCEEDED(ID3D11Device_CreateTexture2D(g_app.device, &desc, NULL, &staging)))
        {
            ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 0, NULL, NULL);
            ID3D11DeviceContext_CopyResource(g_app.context,
                                             (ID3D11Resource *)staging,
                                             (ID3D11Resource *)g_app.internal_texture);

            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if(SUCCEEDED(ID3D11DeviceContext_Map(g_app.context, (ID3D11Resource *)staging,
                                                 0, D3D11_MAP_READ, 0, &mapped)))
            {
                stbi_write_png(path, (int)desc.Width, (int)desc.Height, 4,
                               mapped.pData, (int)mapped.RowPitch);
                ID3D11DeviceContext_Unmap(g_app.context, (ID3D11Resource *)staging, 0);
            }

            ID3D11Texture2D_Release(staging);
        }
    }

    Tele_PopFunc();
}

function void
DrawFrame(F64 elapsed_seconds, B8 live_resize)
{
    Tele_PushFunc();
    (void)elapsed_seconds;

    // #222323: neutral background so the map edge reads as one surface.
    const float clear_color[4] = {34.0f / 255.0f, 35.0f / 255.0f, 35.0f / 255.0f, 1.0f};
    D3D11_VIEWPORT internal_viewport = {};
    internal_viewport.Width = (float)g_app.render_width;
    internal_viewport.Height = (float)g_app.render_height;
    internal_viewport.MinDepth = 0.0f;
    internal_viewport.MaxDepth = 1.0f;

    ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 1, &g_app.internal_rtv, g_app.depth_dsv);
    ID3D11DeviceContext_RSSetViewports(g_app.context, 1, &internal_viewport);
    ID3D11DeviceContext_ClearRenderTargetView(g_app.context, g_app.internal_rtv, clear_color);
    ID3D11DeviceContext_ClearDepthStencilView(g_app.context, g_app.depth_dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_app.context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    //- el mundo y el HUD comparten una única lista 2D (ver más abajo).

    //- el mundo 2D se dibuja en la misma lista que el HUD: quads de color y
    //  letras sobre la fila blanca del atlas de la fuente.
    R_DrawList ui_list;
    R_Begin(&ui_list, &g_app.frame,
            (F32)g_app.render_width, (F32)g_app.render_height,
            &g_font_texture);
    UI_Draw(&ui_list);

    D3D11_DrawDrawList(&ui_list);

    // A failed resize leaves no display target; skip the display pass instead
    // of binding null and presenting garbage.
    if(!g_app.display_rtv)
    {
        Tele_PopFunc();
        return;
    }

    // Unbind the SRV target before using it as a texture for the display pass.
    ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(g_app.context, 0, 1, &g_app.internal_srv);
    ID3D11DeviceContext_OMSetRenderTargets(g_app.context, 1, &g_app.display_rtv, NULL);

    D3D11_VIEWPORT display_viewport = {};
    display_viewport.Width = (float)g_app.display_width;
    display_viewport.Height = (float)g_app.display_height;
    display_viewport.MinDepth = 0.0f;
    display_viewport.MaxDepth = 1.0f;

    ID3D11DeviceContext_RSSetViewports(g_app.context, 1, &display_viewport);
    ID3D11DeviceContext_ClearRenderTargetView(g_app.context, g_app.display_rtv, clear_color);
    ID3D11DeviceContext_IASetInputLayout(g_app.context, NULL);
    ID3D11DeviceContext_IASetVertexBuffers(g_app.context, 0, 0, NULL, NULL, NULL);
    ID3D11DeviceContext_IASetIndexBuffer(g_app.context, NULL, DXGI_FORMAT_UNKNOWN, 0);
    ID3D11DeviceContext_VSSetShader(g_app.context, g_app.blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_app.context, g_app.blit_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(g_app.context, 0, 1, &g_app.blit_sampler);
    ID3D11DeviceContext_Draw(g_app.context, 3, 0);

    ID3D11ShaderResourceView *null_srv = NULL;
    ID3D11DeviceContext_PSSetShaderResources(g_app.context, 0, 1, &null_srv);

    Tele_PushScope("D3D.Present");
    // Live resize frames present without vsync so the modal sizing loop is not
    // blocked waiting for a vblank; normal frames keep the vsync pacing.
    UINT sync_interval = (USE_VSYNC && !live_resize) ? 1 : 0;
    HRESULT present_hr = IDXGISwapChain_Present(g_app.swap_chain, sync_interval, 0);
    Tele_PopScope();

    if(present_hr == DXGI_ERROR_DEVICE_REMOVED || present_hr == DXGI_ERROR_DEVICE_RESET)
    {
        g_app.device_lost = true;
    }

    if(g_app.input.pressed[VK_F12])
    {
        char shot_path[MAX_PATH];
        App_Path(shot_path, sizeof(shot_path), "screenshot.png");
        D3D11_SaveScreenshot(shot_path);
    }

#if APP_AUTO_SCREENSHOT
    {
        global_var B8 auto_screenshot_done = false;
        if(!auto_screenshot_done && elapsed_seconds >= APP_AUTO_SCREENSHOT_SECONDS)
        {
            auto_screenshot_done = true;
            char shot_path[MAX_PATH];
            App_Path(shot_path, sizeof(shot_path), "screenshot.png");
            D3D11_SaveScreenshot(shot_path);
        }
    }
#endif

    Tele_PopFunc();
}

function void
ResetInputTransitions()
{
    Platform_MemSet(g_app.input.pressed, 0, sizeof(g_app.input.pressed));
    Platform_MemSet(g_app.input.released, 0, sizeof(g_app.input.released));
    Platform_MemSet(g_app.input.mouse_pressed, 0, sizeof(g_app.input.mouse_pressed));
    Platform_MemSet(g_app.input.mouse_released, 0, sizeof(g_app.input.mouse_released));
    g_app.input.wheel = 0;
    g_app.input.focus_lost = false;
    g_app.input_event_count = 0;
    g_app.pending_high_surrogate = 0;
}

function void
PushInputEvent(UI_Event event)
{
    if(g_app.input_event_count < UI_MAX_EVENTS)
    {
        g_app.input_events[g_app.input_event_count++] = event;
    }
}

function UI_Mods
CurrentInputMods(void)
{
    UI_Mods mods = 0;

    // GetKeyState() covers keys held before the window got focus; the tracked
    // state makes the modifiers consistent with the rest of the input model.
    if((GetKeyState(VK_CONTROL) & 0x8000) || g_app.input.down[VK_CONTROL]) mods |= UI_Mod_Ctrl;
    if((GetKeyState(VK_SHIFT) & 0x8000) || g_app.input.down[VK_SHIFT])     mods |= UI_Mod_Shift;
    if((GetKeyState(VK_MENU) & 0x8000) || g_app.input.down[VK_MENU])       mods |= UI_Mod_Alt;

    return mods;
}

//
// CLIPBOARD
//

function String8_View
Platform_ClipboardGetText(Arena *arena)
{
    String8_View result = {};

    if(!OpenClipboard(g_app.hwnd))
    {
        return result;
    }

    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if(handle)
    {
        const wchar_t *wide = (const wchar_t *)GlobalLock(handle);
        if(wide)
        {
            int length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
            if(length > 0)
            {
                U8 *memory = (U8 *)Arena_PushZero(arena, (USize)length, 0);
                WideCharToMultiByte(CP_UTF8, 0, wide, -1, (char *)memory, length, NULL, NULL);

                result.data = memory;
                result.length = (USize)(length - 1); // drop the terminator
            }

            GlobalUnlock(handle);
        }
    }

    CloseClipboard();
    return result;
}

function B8
Platform_ClipboardSetText(String8_View text)
{
    if(!OpenClipboard(g_app.hwnd))
    {
        return false;
    }

    EmptyClipboard();

    int wide_length = MultiByteToWideChar(CP_UTF8, 0, (const char *)text.data, (int)text.length, NULL, 0);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(wchar_t) * (wide_length + 1));

    B8 ok = false;

    if(memory)
    {
        wchar_t *wide = (wchar_t *)GlobalLock(memory);
        if(wide)
        {
            if(wide_length > 0)
            {
                MultiByteToWideChar(CP_UTF8, 0, (const char *)text.data, (int)text.length, wide, wide_length);
            }
            wide[wide_length] = 0;

            GlobalUnlock(memory);

            // on success the clipboard owns the memory
            if(SetClipboardData(CF_UNICODETEXT, memory))
            {
                ok = true;
            }
            else
            {
                GlobalFree(memory);
            }
        }
        else
        {
            GlobalFree(memory);
        }
    }

    CloseClipboard();
    return ok;
}

function void
SetKeyState(UINT key, bool is_down)
{
    if (key >= 256)
    {
        return;
    }

    bool was_down = g_app.input.down[key];
    if (is_down && !was_down)
    {
        g_app.input.pressed[key] = true;
    }

    if (!is_down && was_down)
    {
        g_app.input.released[key] = true;
    }

    g_app.input.down[key] = is_down;
}

function void
SetMouseState(int button, bool is_down)
{
    if (button < 0 || button >= 5)
    {
        return;
    }

    bool was_down = g_app.input.mouse_down[button];
    if (is_down && !was_down)
    {
        g_app.input.mouse_pressed[button] = true;
    }

    if (!is_down && was_down)
    {
        g_app.input.mouse_released[button] = true;
    }

    g_app.input.mouse_down[button] = is_down;
}

function void App_RenderFrame(B8 live_resize);

function LRESULT CALLBACK
WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg)
    {
    case WM_CLOSE:
    {
        DestroyWindow(hwnd);
    } break;
    case WM_DESTROY:
    {
        g_app.running = false;
        PostQuitMessage(0);
    } break;
    case WM_ERASEBKGND:
    {
        return 1;
    } break;
    case WM_KEYDOWN:
    //case WM_SYSKEYDOWN:
    {
        UINT key = (UINT)wparam;

        // keep repeats flowing to the event queue (text editing needs them) but
        // `pressed[]` still only fires on the first press (see SetKeyState).
        SetKeyState(key, true);

        UI_Event event = {};
        event.kind = UI_EventKind_Key;
        event.key = key;
        event.mods = CurrentInputMods();
        event.repeated = (lparam & (1LL << 30)) != 0;
        PushInputEvent(event);
    } break;
    case WM_KEYUP:
    //case WM_SYSKEYUP:
    {
        SetKeyState((UINT)wparam, false);
    } break;
    case WM_CHAR:
    {
        U32 codepoint = (U32)wparam;

        // control characters are handled as keys, not text
        if(codepoint >= 0x20 && codepoint != 0x7F)
        {
            if(codepoint >= 0xD800 && codepoint <= 0xDBFF)
            {
                // high surrogate: wait for the low half
                g_app.pending_high_surrogate = (U16)codepoint;
            }
            else if(codepoint >= 0xDC00 && codepoint <= 0xDFFF && g_app.pending_high_surrogate)
            {
                U32 combined = 0x10000 +
                               (((U32)g_app.pending_high_surrogate - 0xD800) << 10) +
                               (codepoint - 0xDC00);

                g_app.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = combined;
                PushInputEvent(event);
            }
            else
            {
                g_app.pending_high_surrogate = 0;

                UI_Event event = {};
                event.kind = UI_EventKind_Text;
                event.codepoint = codepoint;
                PushInputEvent(event);
            }
        }
    } break;
    case WM_KILLFOCUS:
    {
        g_app.input.focus_lost = true;

        // drop held keys so we don't leave anything "stuck down"
        Platform_MemSet(g_app.input.down, 0, sizeof(g_app.input.down));
        Platform_MemSet(g_app.input.mouse_down, 0, sizeof(g_app.input.mouse_down));
    } break;
    case WM_MOUSEMOVE:
    {
        g_app.input.mouse_x = GET_X_LPARAM(lparam);
        g_app.input.mouse_y = GET_Y_LPARAM(lparam);
    } break;
    case WM_LBUTTONDOWN:
    {
        SetMouseState(0, true);
        SetCapture(hwnd);
    } break;
    case WM_LBUTTONUP:
    {
        SetMouseState(0, false);
        ReleaseCapture();
    } break;
    case WM_RBUTTONDOWN:
    {
        SetMouseState(1, true);
        SetCapture(hwnd);
    } break;
    case WM_RBUTTONUP:
    {
        SetMouseState(1, false);
        ReleaseCapture();
    } break;
    case WM_MBUTTONDOWN:
    {
        SetMouseState(2, true);
        SetCapture(hwnd);
    } break;
    case WM_MBUTTONUP:
    {
        SetMouseState(2, false);
        ReleaseCapture();
    } break;
    case WM_MOUSEWHEEL:
    {
        g_app.input.wheel += GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA;
    } break;
    case WM_SIZE:
    {
        if (g_app.swap_chain && wparam != SIZE_MINIMIZED)
        {
            UINT width = LOWORD(lparam);
            UINT height = HIWORD(lparam);

            if (width && height)
            {
                // Record the size. If the app is already running, apply it and
                // render right away: interactive resizing runs inside Windows'
                // modal sizing loop, where the main frame loop is blocked. Without
                // this the stale back buffer would be stretched by DXGI until the
                // user releases the window border.
                g_app.pending_width = width;
                g_app.pending_height = height;
                g_app.has_pending_resize = true;

                if(g_app.running && !g_app.in_frame)
                {
                    D3D11_ApplyPendingResize();
                    App_RenderFrame(true);
                    ResetInputTransitions();
                }
            }
        }
    } break;
    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    return 0;
}

function void
D3D11_Shutdown()
{
#define SAFE_RELEASE(p, Type)  \
    do                         \
    {                          \
        if (p)                 \
        {                      \
            Type##_Release(p); \
            (p) = NULL;        \
        }                      \
    } while (0)

    if (g_app.context)
    {
        ID3D11DeviceContext_ClearState(g_app.context);
    }

    SAFE_RELEASE(g_app.ui_ds_state, ID3D11DepthStencilState);
    SAFE_RELEASE(g_app.scissor_rs, ID3D11RasterizerState);
    SAFE_RELEASE(g_app.alpha_blend, ID3D11BlendState);
    SAFE_RELEASE(g_app.texture_vb, ID3D11Buffer);
    SAFE_RELEASE(g_app.texture_layout, ID3D11InputLayout);
    SAFE_RELEASE(g_app.texture_ps, ID3D11PixelShader);
    SAFE_RELEASE(g_app.texture_vs, ID3D11VertexShader);
    SAFE_RELEASE(g_app.blit_sampler, ID3D11SamplerState);
    SAFE_RELEASE(g_app.blit_ps, ID3D11PixelShader);
    SAFE_RELEASE(g_app.blit_vs, ID3D11VertexShader);
    SAFE_RELEASE(g_app.depth_dsv, ID3D11DepthStencilView);
    SAFE_RELEASE(g_app.depth_texture, ID3D11Texture2D);
    SAFE_RELEASE(g_app.internal_srv, ID3D11ShaderResourceView);
    SAFE_RELEASE(g_app.internal_rtv, ID3D11RenderTargetView);
    SAFE_RELEASE(g_app.internal_texture, ID3D11Texture2D);
    SAFE_RELEASE(g_app.display_rtv, ID3D11RenderTargetView);
    SAFE_RELEASE(g_app.swap_chain, IDXGISwapChain);
    SAFE_RELEASE(g_app.context, ID3D11DeviceContext);
    SAFE_RELEASE(g_app.device, ID3D11Device);

#undef SAFE_RELEASE
}

function B8
App_LoadAssets(void)
{
    Tele_PushFunc();

    B8 ok = true;

    if(ok)
    {
        Tele_PushScope("Font.Load");
        char font_path[MAX_PATH];
        App_Path(font_path, sizeof(font_path), "..\\assets\\fonts\\JetBrainsMono-2.304\\fonts\\ttf\\JetBrainsMono-Regular.ttf");
        ok = TT_FontAtlasLoad(&g_app.assets, font_path, &g_font.data);
        Tele_PopScope();
    }

    if(ok)
    {
        Tele_PushScope("Font.Upload");
        ok = D3D11_FontUpload(&g_app.assets, &g_font);
        Tele_PopScope();
    }

    if(ok)
    {
        Tele_PushScope("Icons.Init");
        ok = Icons_Init(&g_app.assets);
        Tele_PopScope();
    }

    if(ok)
    {
        g_font_texture.srv = g_font.srv;
        g_font_texture.sampler = g_app.blit_sampler;
        g_font_texture.width = (U32)g_font.data.width;
        g_font_texture.height = (U32)g_font.data.height;
    }

    Tele_PopFunc();
    return ok;
}

function void
App_Shutdown(void)
{
    D3D11_FontRelease(&g_font);
    D3D11_TextureRelease(&g_icon_texture);
    Platform_MemZero(&g_font_texture, sizeof(g_font_texture));
    D3D11_Shutdown();
    UI_Shutdown();

    if(g_app.assets.base)
    {
        Arena_Release(&g_app.assets);
    }

    if(g_app.persist.base)
    {
        Arena_Release(&g_app.persist);
    }

    if(g_app.frame.base)
    {
        Arena_Release(&g_app.frame);
    }

    if(g_app.scratch.base)
    {
        Arena_Release(&g_app.scratch);
    }
}

//
// DEMO UI (temporal: ejercita los widgets del framework)
//

global_var UI_TextEdit g_demo_edit;
global_var B32 g_demo_check = true;
global_var F32 g_demo_slider = 0.35f;
global_var U32 g_demo_clicks = 0;

function void
App_BuildUI(void)
{
    UI_SetNextFixedPos(V2(48.0f, 48.0f));
    UI_SetNextPrefSize(Axis2_X, UI_EmSize(30.0f, 1.0f));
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

        UI_SetNextFixedPos(V2(720.0f, 48.0f));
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

function void
App_RenderFrame(B8 live_resize)
{
    if(g_app.in_frame)
    {
        return;
    }

    g_app.in_frame = true;

    // Smooth frame
    S64 now = Time_GetTicks();
    F64 delta = Time_TicksToSeconds(now - g_app.previous_frame);
#pragma warning(suppress : 4127) // USE_VSYNC/FALLBACK_FRAME_CAP are compile-time switches
    if (!USE_VSYNC && FALLBACK_FRAME_CAP > 0)
    {
        F64 target = 1.0 / (F64)FALLBACK_FRAME_CAP;
        if (delta < target)
        {
            DWORD sleep_ms = (DWORD)((target - delta) * 1000.0);
            if (sleep_ms > 0)
            {
                Sleep(sleep_ms);
            }

            do
            {
                now = Time_GetTicks();
                delta = Time_TicksToSeconds(now - g_app.previous_frame);
            } while (delta < target);
        }
    }

    g_app.previous_frame = now;
    F64 elapsed = Time_TicksToSeconds(now - g_app.start_time);

    // per-frame arena: strings, the box list and UI geometry all come from
    // here and are dropped once per frame.
    Arena_SetPos(&g_app.frame, 0);

    Tele_PushScope("Input");
    // the UI lives in render space; Native mode maps 1:1 to the client area.
    UI_Input ui_input = {};
    ui_input.mouse = App_DisplayToRender(V2((F32)g_app.input.mouse_x,
                                           (F32)g_app.input.mouse_y));

    Vec2F32 mouse_delta = Vec2F32Sub(ui_input.mouse, g_app.prev_mouse);
    ui_input.mouse_delta = V2(Clamp(-200.0f, mouse_delta.x, 200.0f),
                              Clamp(-200.0f, mouse_delta.y, 200.0f));
    g_app.prev_mouse = ui_input.mouse;

    ui_input.left_down = g_app.input.mouse_down[0];
    ui_input.left_pressed = g_app.input.mouse_pressed[0];
    ui_input.left_released = g_app.input.mouse_released[0];
    ui_input.right_pressed = g_app.input.mouse_pressed[1];
    ui_input.wheel = g_app.input.wheel;

    ui_input.tab_pressed = g_app.input.pressed[VK_TAB];
    ui_input.nav_prev_pressed = g_app.input.pressed[VK_LEFT] ||
                                g_app.input.pressed[VK_UP] ||
                                (g_app.input.pressed[VK_TAB] && g_app.input.down[VK_SHIFT]);
    ui_input.nav_next_pressed = g_app.input.pressed[VK_RIGHT] || g_app.input.pressed[VK_DOWN];
    ui_input.accept_pressed = g_app.input.pressed[VK_RETURN] || g_app.input.pressed[VK_SPACE];
    ui_input.cancel_pressed = g_app.input.pressed[VK_ESCAPE];
    ui_input.shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0 || g_app.input.down[VK_SHIFT];

    ui_input.events = g_app.input_events;
    ui_input.event_count = g_app.input_event_count;
    ui_input.focus_lost = g_app.input.focus_lost;
    Tele_PopScope();

    //- per-frame budget. The UI displays the previous frame's numbers
    //  because the draw stats are only complete after DrawFrame(); start a
    //  fresh accumulator for this frame.
    g_app.render_metrics = {};

    F32 delta_seconds = (F32)delta;

    Tele_PushScope("UI.Begin");
    UI_Begin(&g_font.data, UI_FONT_SIZE_DEFAULT,
             Rng2F32FromXYWH(0.0f, 0.0f, (F32)g_app.render_width, (F32)g_app.render_height),
             ui_input,
             Clamp(0.0f, delta_seconds, 0.1f));
    Tele_PopScope();

    Tele_PushScope("App.UI");
    App_BuildUI();
    Tele_PopScope();

    Tele_PushScope("UI.End");
    UI_End();
    Tele_PopScope();

    DrawFrame(elapsed, live_resize);

    if(g_app.device_lost)
    {
        printf("[d3d] device lost; exiting\n");
        g_app.running = false;
    }

    g_app.in_frame = false;
}

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_cmd)
{
    App_ResolveExeDir();

    g_app.aspect_ratio = APP_DEFAULT_ASPECT_RATIO;
    g_app.reference_height = APP_DEFAULT_REFERENCE_HEIGHT;

    Time_Init();

#if APP_CONSOLE
    // No console window: assertions and diagnostics go to a log file next to
    // the executable (the process' working directory). With APP_CONSOLE 0,
    // assertion failures are shown in a Windows dialog instead.
    char log_path[MAX_PATH];
    App_Path(log_path, sizeof(log_path), "app_log.txt");
    freopen(log_path, "w", stdout);
    freopen(log_path, "a", stderr);
    setvbuf(stdout, NULL, _IONBF, 0);
#endif

    Tele_Init();
    Tele_StartupBegin();

    g_app.persist = Arena_Alloc(0, 0);
    g_app.frame = Arena_Alloc(0, 0);
    g_app.scratch = Arena_Alloc(0, 0);
    g_app.assets = Arena_Alloc(0, 0);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = WINDOW_CLASS_NAME;

    Tele_PushScope("Window.RegisterClass");
    B8 register_ok = (RegisterClassW(&wc) != 0);
    Tele_PopScope();

    if (!register_ok)
    {
        Tele_StartupEnd();
        App_Shutdown();
        return 1;
    }

    RECT rect = {0, 0, 1280, 720};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    Tele_PushScope("Window.Create");
    HWND hwnd = CreateWindowExW(0,
        WINDOW_CLASS_NAME, L"cpp-tools framework",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        NULL, NULL, instance, NULL);
    Tele_PopScope();

    if (!hwnd)
    {
        Tele_StartupEnd();
        App_Shutdown();
        return 1;
    }

    g_app.hwnd = hwnd;

    if (!D3D11_Init(hwnd))
    {
        Tele_StartupEnd();
        D3D11_SetError(L"Direct3D 11 initialization failed", L"Could not initialize Direct3D 11 resources or compile the shaders.");
        App_Shutdown();
        DestroyWindow(hwnd);
        return 1;
    }

    if (!App_LoadAssets())
    {
        Tele_StartupEnd();
        D3D11_SetError(L"Asset initialization failed", L"Could not load or upload the font.");
        App_Shutdown();
        DestroyWindow(hwnd);
        return 1;
    }

    Tele_StartupEnd();

    ShowWindow(hwnd, show_cmd);

    MSG msg = {};

    g_app.running = true;
    g_app.start_time = Time_GetTicks();
    g_app.previous_frame = g_app.start_time;

    while (g_app.running)
    {
        Tele_FrameBegin();

        Tele_PushScope("OS.Pump");
        ResetInputTransitions();
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                g_app.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Tele_PopScope();

        if (!g_app.running)
        {
            Tele_FrameAbort();
            break;
        }

        if (IsIconic(hwnd))
        {
            Tele_FrameAbort();
            WaitMessage();
            continue;
        }

        // Apply a resize requested by WM_SIZE before touching any render target.
        D3D11_ApplyPendingResize();

        if(g_app.input.pressed[VK_F10])
        {
            Tele_CaptureRequest(TELE_CAPTURE_MAX_FRAMES);
        }

        // Pace to the presentation queue: the waitable object blocks until the
        // swap chain can accept another frame, so the CPU neither runs ahead
        // nor busy-spins. The timeout keeps a lost/occluded device from
        // hanging the loop.
        if(g_app.frame_latency_waitable)
        {
            Tele_PushScope("Present.Wait");
            WaitForSingleObject(g_app.frame_latency_waitable, 100);
            Tele_PopScope();
        }

        App_RenderFrame(false);

        Tele_FrameSetCounters(g_app.render_metrics.draw_calls,
                              g_app.render_metrics.commands,
                              g_app.render_metrics.vertices);
        Tele_FrameEnd();

        g_app.render_metrics.fps = (F32)Tele_GetAvgFps();
        g_app.render_metrics.build_ms = (F32)Tele_GetLastInclusiveMs("App.UI");
        g_app.render_metrics.layout_ms = (F32)Tele_GetLastInclusiveMs("UI.End");
        g_app.render_metrics.draw_ms = (F32)Tele_GetLastInclusiveMs("D3D11_DrawDrawList");

        g_app.last_metrics = g_app.render_metrics;
    }

    App_Shutdown();

    return (int)msg.wParam;
}
