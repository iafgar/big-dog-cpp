#pragma once

// D3D11 backend: device/swapchain/targets, pipelines, textures/font/icon GPU
// resources, frame draw/present/screenshot and display-size policy. Backend
// code only: the app/UI talks to render2d.h (R_*) and the small Render_*
// display API declared here.

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_3.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "base.h"
#include "ui_palette.h"
#include "font.h"
#include "render2d.h"
#include "render3d.h"
#include "icons.h"
#include "telemetry.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

typedef enum RenderDriver
{
    RenderDriver_Auto = 0,
    RenderDriver_Hardware = 1,
    RenderDriver_Warp = 2,
} RenderDriver;

typedef struct RenderD3D11State
{
    HostMode mode;         // HostMode_App (or zero) / HostMode_Game
    B8 vsync;              // vsync pacing on continuous frames
    B8 headless;           // skip display blit/present; internal target is final
    RenderDriver driver;   // requested D3D11 device driver before init
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain *swap_chain;
    ID3D11RenderTargetView *display_rtv;
    HANDLE frame_latency_waitable; // owned by the swap chain; do not close it
    ID3D11Texture2D *msaa_texture; // multisampled target when msaa_samples > 1
    ID3D11Texture2D *internal_texture; // resolved non-MSAA target (blit/screenshot)
    ID3D11RenderTargetView *internal_rtv; // msaa_texture RTV when MSAA is active
    ID3D11ShaderResourceView *internal_srv;
    ID3D11Texture2D *depth_texture; // optional depth/stencil target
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

    ID3D11VertexShader *mesh3d_vs;
    ID3D11PixelShader *mesh3d_ps;
    ID3D11InputLayout *mesh3d_layout;
    ID3D11Buffer *mesh3d_cb;
    ID3D11DepthStencilState *mesh3d_ds_state;
    ID3D11DepthStencilState *mesh3d_ds_state_no_write;
    ID3D11RasterizerState *mesh3d_rs_state;
    ID3D11RasterizerState *mesh3d_rs_state_double;

    UINT display_width;
    UINT display_height;
    U32 render_width;
    U32 render_height;
    F32 ui_scale; // device px per logical UI px (APP mode); GAME mode uses 1
    F32 aspect_ratio;
    U32 reference_height;
    UINT pending_width;
    UINT pending_height;
    U32 requested_msaa_samples;
    B8 requested_depth_stencil;
    U32 msaa_samples; // active sample count on the current internal target
    B8 has_pending_resize;
    B8 device_lost;

    R_Metrics render_metrics;
    R_Metrics last_metrics;
} RenderD3D11State;

global_var RenderD3D11State g_render;
//
// DISPLAY MODE
//

function void Render_UpdateSize(void);

// Runtime display/render configuration. Called by the host before D3D init.
// Zero-initialized RenderD3D11State behaves as APP mode without vsync and
// without MSAA until configured.
function void
Render_Configure(HostMode mode, B8 vsync, U32 msaa_samples, B8 depth_stencil,
                 F32 aspect_ratio, U32 reference_height)
{
    g_render.mode = (mode == HostMode_Game) ? HostMode_Game : HostMode_App;
    g_render.vsync = vsync;
    g_render.requested_msaa_samples = msaa_samples;
    g_render.requested_depth_stencil = depth_stencil;
    g_render.aspect_ratio = aspect_ratio > 0.0f ? aspect_ratio : APP_CONF_VIRTUAL_ASPECT_DEFAULT;
    g_render.reference_height = reference_height ? reference_height : APP_CONF_VIRTUAL_HEIGHT_DEFAULT;
    Render_UpdateSize();
}

// Headless mode renders into the internal target and skips display blit and
// Present. Driver selection applies to the next D3D11_Init call.
function void
Render_SetHeadless(B8 headless)
{
    g_render.headless = headless;
}

function void
Render_SetDriver(RenderDriver driver)
{
    g_render.driver = driver;
}

function B8
Render_IsApp(void)
{
    return g_render.mode != HostMode_Game;
}

// Recomputes the internal target size: the window size in APP mode, the
// configured virtual resolution in GAME mode.
function void
Render_UpdateSize(void)
{
    B8 app_mode = Render_IsApp();
    if(app_mode)
    {
        g_render.render_width = (U32)g_render.display_width;
        g_render.render_height = (U32)g_render.display_height;
    }
    else
    {
        F32 ar = (g_render.aspect_ratio > 0.0f) ? g_render.aspect_ratio : APP_CONF_VIRTUAL_ASPECT_DEFAULT;
        U32 height = g_render.reference_height ? g_render.reference_height : APP_CONF_VIRTUAL_HEIGHT_DEFAULT;

        g_render.render_height = height;
        g_render.render_width = (U32)((F32)height * ar + 0.5f);
    }

    if(g_render.render_width == 0) g_render.render_width = 1;
    if(g_render.render_height == 0) g_render.render_height = 1;
}

// Device pixels per logical UI pixel. APP mode renders at physical client
// resolution and keeps layout in logical units; GAME mode uses the configured
// virtual resolution 1:1 as before.
function F32
Render_UiScale(void)
{
    B8 app_mode = Render_IsApp();
    if(app_mode)
    {
        return g_render.ui_scale > 0.0f ? g_render.ui_scale : 1.0f;
    }
    return 1.0f;
}

function F32
Render_TargetAspect(void)
{
    F32 w = Max(1.0f, (F32)g_render.render_width);
    F32 h = Max(1.0f, (F32)g_render.render_height);
    return w / h;
}

// Mouse position from window pixels to UI logical space.
function Vec2F32
Render_DisplayToRender(Vec2F32 p)
{
    B8 app_mode = Render_IsApp();
    if(app_mode)
    {
        F32 s = Render_UiScale();
        return V2(p.x / s, p.y / s);
    }
    F32 sx = (F32)g_render.render_width / Max(1.0f, (F32)g_render.display_width);
    F32 sy = (F32)g_render.render_height / Max(1.0f, (F32)g_render.display_height);
    return V2(p.x * sx, p.y * sy);
}



//
// D3D11
//

struct D3D11_Font
{
    Font_Atlas data;
    ID3D11Texture2D *texture;
    ID3D11ShaderResourceView *srv;
};

global_var D3D11_Font g_font;
global_var R_Texture g_font_texture;

global_var const char *TEXTURE_SHADER = R"HLSL(
Texture2D image_texture : register(t0);
SamplerState image_sampler : register(s0);
float3 SrgbToLinear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow(saturate((c + 0.055) / 1.055), 2.4);
    return lerp(hi, lo, step(c, 0.04045));
}
struct VSIn {
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    float texWeight : TEXCOORD1;
    float2 localPos : TEXCOORD2;
    float4 shape : TEXCOORD3;
    float shapeKind : TEXCOORD4;
};
struct VSOut {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation float texWeight : TEXCOORD1;
    float2 localPos : TEXCOORD2;
    nointerpolation float4 shape : TEXCOORD3;
    nointerpolation float shapeKind : TEXCOORD4;
};
VSOut VSMain(VSIn input) {
    VSOut output;
    output.position = float4(input.position, 1.0f);
    output.uv = input.uv;
    // UI colors arrive sRGB-encoded; the internal target is sRGB, so blending
    // happens in linear space.
    output.color = float4(SrgbToLinear(input.color.rgb), input.color.a);
    output.texWeight = input.texWeight;
    output.localPos = input.localPos;
    output.shape = input.shape;
    output.shapeKind = input.shapeKind;
    return output;
}
float4 PSMain(VSOut input) : SV_TARGET {
    float4 color;
    if(input.texWeight > 1.5f) {
        // Single-channel font coverage (R8 atlas).
        float coverage = image_texture.Sample(image_sampler, input.uv).r;
        color = float4(input.color.rgb, input.color.a * coverage);
    } else {
        // Color-space conversion happens in the SRV (_SRGB vs UNORM): the
        // sampled RGB is already linear for sRGB textures and raw for Linear.
        float4 sampled = image_texture.Sample(image_sampler, input.uv);
        color = lerp(input.color, sampled * input.color, input.texWeight);
    }
    if(input.shapeKind > 0.5f) {
        float2 halfSize = input.shape.xy;
        float radius = min(input.shape.z, min(halfSize.x, halfSize.y));
        float2 q = abs(input.localPos) - (halfSize - float2(radius, radius));
        float d = length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - radius;
        if(input.shapeKind < 1.5f) {
            float aa = max(fwidth(d), 0.0001f);
            float outer = saturate(0.5f - d / aa);
            float border = input.shape.w;
            if(border > 0.0f) {
                float inner = saturate(0.5f - (d + border) / aa);
                color.a *= max(0.0f, outer - inner);
            } else {
                color.a *= outer;
            }
        } else {
            float blur = max(input.shape.w, 0.0001f);
            color.a *= 1.0f - smoothstep(0.0f, 1.0f, saturate(d / blur));
        }
    }
    return color;
}
)HLSL";

global_var const char *MESH3D_SHADER = R"HLSL(
#define R3D_MAX_POINT_LIGHTS 4
Texture2D image_texture : register(t0);
SamplerState image_sampler : register(s0);
cbuffer Mesh3DConstants : register(b0) {
    float4x4 view_proj;
    float4x4 model;
    float4 normal_row0;
    float4 normal_row1;
    float4 normal_row2;
    float4 base_color;
    float4 ambient_color;
    float4 light_dir;
    float4 light_color;
    float4 params; // x: unlit, y: textured, z: point light count, w: linear color
    float4 point_pos[R3D_MAX_POINT_LIGHTS];   // xyz, w = range
    float4 point_color[R3D_MAX_POINT_LIGHTS]; // rgb sRGB, a = intensity
    float4 extra_params; // x: noise scale, y: noise strength, z: alpha cutoff
    float4 camera_pos;      // xyz world-space eye
    float4 view_row0;       // view-space normal transform rows (world normal)
    float4 view_row1;
    float4 view_row2;
    float4 specular_color;  // rgb material specular (sRGB unless LinearColor), a = shininess
    float4 emissive_color;  // rgb material emissive (sRGB unless LinearColor), a = intensity
    float4 params2;         // x: specular, y: emissive, z: normal debug, w: unused (tone_map 0)
    float4 fog_color;       // rgb sRGB
    float4 fog_params;      // x: mode (0 off, 1 linear, 2 exp2), y: start, z: end, w: density
};
Texture2D noise_texture : register(t1);
SamplerState noise_sampler : register(s1);
float3 SrgbToLinear(float3 c) {
    float3 lo = c / 12.92;
    float3 hi = pow(saturate((c + 0.055) / 1.055), 2.4);
    return lerp(hi, lo, step(c, 0.04045));
}
struct VSIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
};
struct VSOut {
    float4 position : SV_POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float3 world_pos : TEXCOORD2;
    float4 color : COLOR;
};
VSOut VSMain(VSIn input) {
    VSOut output;
    float4 world_pos = mul(model, float4(input.position, 1.0f));
    output.position = mul(view_proj, world_pos);
    output.world_pos = world_pos.xyz;
    float3 n = float3(dot(normal_row0.xyz, input.normal),
                      dot(normal_row1.xyz, input.normal),
                      dot(normal_row2.xyz, input.normal));
    output.normal = normalize(n);
    output.uv = input.uv;
    if(params.w > 0.5f) {
        output.color = input.color;
    } else {
        output.color = float4(SrgbToLinear(input.color.rgb), input.color.a);
    }
    return output;
}
float4 PSMain(VSOut input, bool is_front : SV_IsFrontFace) : SV_TARGET {
    float3 base_rgb = (params.w > 0.5f) ? base_color.rgb : SrgbToLinear(base_color.rgb);
    float4 color = float4(base_rgb, base_color.a) * input.color;
    if(params.y > 0.5f) {
        // The SRV format (_SRGB vs UNORM) decides whether RGB is decoded.
        float4 sampled = image_texture.Sample(image_sampler, input.uv);
        color *= sampled;
    }
    if(extra_params.z > 0.0f && color.a < extra_params.z) {
        discard;
    }
    if(params2.z > 0.5f) {
        // View-space normal debug: encode 0.5 + 0.5*n and let the sRGB target
        // store the encoded value (skip noise, lighting, emissive and fog).
        float3 vn = float3(dot(view_row0.xyz, input.normal),
                           dot(view_row1.xyz, input.normal),
                           dot(view_row2.xyz, input.normal));
        if(!is_front) {
            vn = -vn;
        }
        float3 dbg = saturate(vn * 0.5f + 0.5f);
        return float4(SrgbToLinear(dbg), color.a);
    }
    if(extra_params.y > 0.0f) {
        float2 noise_uv = input.world_pos.xz * extra_params.x +
                          float2(input.world_pos.y * extra_params.x * 0.37f, 0.0f);
        float3 noise = noise_texture.Sample(noise_sampler, noise_uv).rgb;
        color.rgb *= 1.0f + (noise - 0.5f) * extra_params.y;
    }
    float3 lit_color = color.rgb;
    if(params.x < 0.5f) {
        float3 n = normalize(input.normal);
        if(!is_front) {
            n = -n;
        }
        float3 l = normalize(light_dir.xyz);
        float ndl = saturate(dot(n, l));
        float3 ambient = SrgbToLinear(ambient_color.rgb);
        float3 light_rgb = SrgbToLinear(light_color.rgb) * light_color.a;
        float3 accum = ambient + light_rgb * ndl;

        float3 spec_sum = float3(0.0f, 0.0f, 0.0f);
        float3 v = float3(0.0f, 0.0f, 1.0f);
        float3 to_eye = camera_pos.xyz - input.world_pos;
        float eye_dist = length(to_eye);
        if(eye_dist > 0.00001f) {
            v = to_eye / eye_dist;
        }
        float3 spec_col = (params.w > 0.5f) ? specular_color.rgb : SrgbToLinear(specular_color.rgb);
        float shininess = max(specular_color.a, 0.0001f);
        if(params2.x > 0.5f) {
            float3 h = normalize(l + v);
            float spec = pow(saturate(dot(n, h)), shininess);
            spec_sum += spec_col * light_rgb * (spec * ndl);
        }

        int light_count = (int)(params.z + 0.5f);
        for(int i = 0; i < R3D_MAX_POINT_LIGHTS; i += 1) {
            if(i >= light_count) {
                break;
            }
            float3 to_light = point_pos[i].xyz - input.world_pos;
            float dist = length(to_light);
            float range = max(point_pos[i].w, 0.001f);
            float att = saturate(1.0f - dist / range);
            att *= att;
            if(att > 0.0f) {
                float3 lp = to_light / max(dist, 0.0001f);
                float pndl = saturate(dot(n, lp));
                float3 plc = SrgbToLinear(point_color[i].rgb) * point_color[i].a;
                accum += plc * (pndl * att);
                if(params2.x > 0.5f) {
                    float3 ph = normalize(lp + v);
                    float pspec = pow(saturate(dot(n, ph)), shininess);
                    spec_sum += spec_col * plc * (pspec * pndl * att);
                }
            }
        }
        lit_color = color.rgb * accum + spec_sum;
    }
    if(params.x < 0.5f && params2.y > 0.5f) {
        float3 em_col = (params.w > 0.5f) ? emissive_color.rgb : SrgbToLinear(emissive_color.rgb);
        lit_color += em_col * emissive_color.a;
    }
    if(fog_params.x > 0.5f) {
        float fog_dist = length(camera_pos.xyz - input.world_pos);
        float fog_f = 1.0f;
        if(fog_params.x < 1.5f) {
            float span = fog_params.z - fog_params.y;
            if(span > 0.0f) {
                fog_f = saturate((fog_params.z - fog_dist) / span);
            } else {
                fog_f = fog_dist < fog_params.y ? 1.0f : 0.0f;
            }
        } else {
            float fd = fog_params.w * fog_dist;
            fog_f = saturate(exp(-(fd * fd)));
        }
        float3 fog_rgb = SrgbToLinear(fog_color.rgb);
        lit_color = lerp(fog_rgb, lit_color, fog_f);
    }
    return float4(lit_color, color.a);
}
)HLSL";

global_var const char *BLIT_SHADER = R"HLSL(
Texture2D image_texture : register(t0);
SamplerState image_sampler : register(s0);
float3 LinearToSrgb(float3 c) {
    float3 hi = 1.055 * pow(saturate(c), 1.0 / 2.4) - 0.055;
    float3 lo = c * 12.92;
    return lerp(hi, lo, step(c, 0.0031308));
}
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
    // The sRGB SRV decodes to linear; the back buffer is UNORM.
    float3 c = image_texture.Sample(image_sampler, input.uv).rgb;
    return float4(LinearToSrgb(c), 1.0f);
}
)HLSL";

typedef struct D3D11_Mesh3DConstants
{
    F32 view_proj[16];
    F32 model[16];
    F32 normal_row0[4];
    F32 normal_row1[4];
    F32 normal_row2[4];
    F32 base_color[4];
    F32 ambient_color[4];
    F32 light_dir[4];
    F32 light_color[4];
    F32 params[4]; // x: unlit, y: textured, z: point light count
    F32 point_pos[R3D_MAX_POINT_LIGHTS][4];
    F32 point_color[R3D_MAX_POINT_LIGHTS][4];
    F32 extra_params[4]; // x: noise scale, y: noise strength, z: alpha cutoff
    F32 camera_pos[4];
    F32 view_row0[4];
    F32 view_row1[4];
    F32 view_row2[4];
    F32 specular_color[4]; // rgb color, a shininess
    F32 emissive_color[4]; // rgb color, a intensity
    F32 params2[4];        // x: specular, y: emissive, z: normal debug, w: unused
    F32 fog_color[4];      // rgb sRGB
    F32 fog_params[4];     // x: mode, y: start, z: end, w: density
} D3D11_Mesh3DConstants;

static_assert(sizeof(D3D11_Mesh3DConstants) == 544, "Mesh 3D cbuffer packing changed");

function B8
D3D11_CompileShader(const char *source, const char *debug_name, const char *entry, const char *target,
                    ID3DBlob **bytecode, ErrorStatus *err)
{
    Tele_PushFunc();

    ID3DBlob *errors = NULL;
    HRESULT hr = D3DCompile(source, strlen(source),
                            NULL, NULL, NULL,
                            entry, target,
                            D3DCOMPILE_ENABLE_STRICTNESS, 0, bytecode, &errors);
    B8 compiled_src = SUCCEEDED(hr);

    if(errors)
    {
        const char *text = (const char *)ID3D10Blob_GetBufferPointer(errors);
        USize text_len = (USize)ID3D10Blob_GetBufferSize(errors);
        String8 details = {(U8 *)text, text_len};
        while(details.len > 0 && (details.data[details.len - 1] == '\n' ||
                                  details.data[details.len - 1] == '\r'))
        {
            details.len -= 1;
        }

        if(!compiled_src)
        {
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CompileShader, hr,
                                   "D3DCompile failed for %s %s (%s)",
                                   debug_name, entry, target);
            if(details.len > 0)
            {
                USize detail_len = details.len > 700 ? 700 : details.len;
                ErrorStatus_AddContext(err, "%.*s", (int)detail_len, (char *)details.data);
                Log_Write(LogLevel_Error, details);
            }
        }
        else if(details.len > 0)
        {
            Log_Write(LogLevel_Warn, details);
        }

        ID3D10Blob_Release(errors);
    }
    else if(!compiled_src)
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CompileShader, hr,
                               "D3DCompile failed for %s %s (%s)",
                               debug_name, entry, target);
    }

    Tele_PopFunc();
    return compiled_src;
}

function void
D3D11_ReleaseDisplayTarget()
{
    Tele_PushFunc();

    if (g_render.display_rtv)
    {
        ID3D11RenderTargetView_Release(g_render.display_rtv);
        g_render.display_rtv = NULL;
    }

    Tele_PopFunc();
}

function B8
D3D11_CreateDisplayTarget(ErrorStatus *err)
{
    Tele_PushFunc();

    D3D11_ReleaseDisplayTarget();

    ID3D11Texture2D *back_buffer = NULL;
    B8 ok = false;

    // IDXGISwapChain::GetBuffer is slot 9 in the COM vtable:
    // IUnknown (3) + IDXGIObject (4) + IDXGIDeviceSubObject (1) + Present (1).
    // Invoke the C ABI explicitly because this SDK configuration exposes the
    // IDXGISwapChain_GetBuffer helper with a C++ REFIID reference signature.
    typedef HRESULT(STDMETHODCALLTYPE * SwapChainGetBufferFn)(IDXGISwapChain *, UINT, const IID *, void **);
    void **swap_chain_vtable = *(void ***)g_render.swap_chain;
    SwapChainGetBufferFn get_buffer = (SwapChainGetBufferFn)swap_chain_vtable[9];

    HRESULT hr = get_buffer(g_render.swap_chain, 0, &IID_ID3D11Texture2D, (void **)&back_buffer);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateDisplayTarget, hr,
                               "IDXGISwapChain::GetBuffer failed");
        goto cleanup;
    }

    hr = ID3D11Device_CreateRenderTargetView(g_render.device, (ID3D11Resource *)back_buffer, NULL, &g_render.display_rtv);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateDisplayTarget, hr,
                               "CreateRenderTargetView(display back buffer) failed");
        goto cleanup;
    }

    ok = true;

cleanup:
    if(back_buffer) ID3D11Texture2D_Release(back_buffer);
    Tele_PopFunc();
    return ok;
}

// Applies a size recorded by WM_SIZE. Runs before a frame, either at the top of
// the main loop or directly from WM_SIZE during interactive resizing. It unbinds
// the render target first: ResizeBuffers refuses to run while anything still
// references the back buffer (the context keeps the last RTV bound after
// Present).
function B8 D3D11_CreateInternalTarget(ErrorStatus *err);

function void
D3D11_ApplyPendingResize(void)
{
    if(!g_render.has_pending_resize || !g_render.swap_chain)
    {
        return;
    }

    g_render.has_pending_resize = false;

    UINT width = g_render.pending_width;
    UINT height = g_render.pending_height;

    if(width == g_render.display_width && height == g_render.display_height && g_render.display_rtv)
    {
        return;
    }

    Tele_PushFunc();

    ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 0, NULL, NULL);
    ID3D11DeviceContext_Flush(g_render.context);
    D3D11_ReleaseDisplayTarget();

    // The flags must match the ones used at creation (waitable object), or
    // ResizeBuffers fails with E_INVALIDARG.
    HRESULT hr = IDXGISwapChain_ResizeBuffers(
        g_render.swap_chain, 0, width, height, DXGI_FORMAT_UNKNOWN,
        DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);

    persist_var B8 failure_logged = false;

    if(SUCCEEDED(hr))
    {
        failure_logged = false;
        g_render.display_width = width;
        g_render.display_height = height;

        ErrorStatus display_err = {};
        if(!D3D11_CreateDisplayTarget(&display_err))
        {
            ErrorStatus_AddContext(&display_err, "D3D11_ApplyPendingResize");
            ErrorStatus_Report(&display_err);
        }

        B8 app_mode = Render_IsApp();
        if(app_mode)
        {
            // APP mode: the internal target follows the window.
            Render_UpdateSize();
            ErrorStatus internal_err = {};
            if(!D3D11_CreateInternalTarget(&internal_err))
            {
                ErrorStatus_AddContext(&internal_err, "D3D11_ApplyPendingResize");
                ErrorStatus_Report(&internal_err);
            }
        }
    }
    else
    {
        // keep the requested size so the next frame retries; log once.
        g_render.has_pending_resize = true;

        if(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            ErrorStatus err = {};
            ErrorStatus_SetHRESULT(&err, ErrorCode_D3D11_DeviceLost, hr,
                                   "ResizeBuffers failed: device removed/reset");
            ErrorStatus_Report(&err);
            g_render.device_lost = true;
        }
        else if(!failure_logged)
        {
            failure_logged = true;
            ErrorStatus err = {};
            ErrorStatus_SetHRESULT(&err, ErrorCode_D3D11_Resize, hr,
                                   "ResizeBuffers %ux%u failed; retrying",
                                   (unsigned)width, (unsigned)height);
            ErrorStatus_Report(&err);
        }
    }

    Tele_PopFunc();
}

function void
D3D11_ReleaseInternalTarget(void)
{
    // unbind first: the context may still reference these objects.
    if(g_render.context)
    {
        ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 0, NULL, NULL);
        ID3D11ShaderResourceView *null_srv = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &null_srv);
    }

    if(g_render.internal_srv)
    {
        ID3D11ShaderResourceView_Release(g_render.internal_srv);
        g_render.internal_srv = NULL;
    }

    if(g_render.internal_rtv)
    {
        ID3D11RenderTargetView_Release(g_render.internal_rtv);
        g_render.internal_rtv = NULL;
    }

    if(g_render.msaa_texture)
    {
        ID3D11Texture2D_Release(g_render.msaa_texture);
        g_render.msaa_texture = NULL;
    }

    if(g_render.internal_texture)
    {
        ID3D11Texture2D_Release(g_render.internal_texture);
        g_render.internal_texture = NULL;
    }

    if(g_render.depth_dsv)
    {
        ID3D11DepthStencilView_Release(g_render.depth_dsv);
        g_render.depth_dsv = NULL;
    }

    if(g_render.depth_texture)
    {
        ID3D11Texture2D_Release(g_render.depth_texture);
        g_render.depth_texture = NULL;
    }

    g_render.msaa_samples = 0;
}

function B8
D3D11_CreateInternalTarget(ErrorStatus *err)
{
    Tele_PushFunc();

    Assertion(g_render.render_width > 0 && g_render.render_height > 0);

    // also used to resize: drop the previous resources first.
    D3D11_ReleaseInternalTarget();

    U32 sample_count = 1;
    U32 requested_samples = g_render.requested_msaa_samples;
    if(requested_samples > APP_CONF_MSAA_MAX) requested_samples = APP_CONF_MSAA_MAX;
    if(requested_samples < APP_CONF_MSAA_MIN) requested_samples = APP_CONF_MSAA_MIN;
    if(requested_samples > 1)
    {
        // Walk the requested count down through power-of-two candidates until
        // the device accepts the color format (and depth when enabled). Falls
        // back to 1.
        for(U32 candidate = requested_samples; candidate > 1; candidate /= 2)
        {
            UINT color_quality_levels = 0;
            HRESULT color_hr = ID3D11Device_CheckMultisampleQualityLevels(
                g_render.device, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                candidate, &color_quality_levels);
            B8 supported = SUCCEEDED(color_hr) && color_quality_levels > 0;
            if(supported && g_render.requested_depth_stencil)
            {
                UINT depth_quality_levels = 0;
                HRESULT depth_hr = ID3D11Device_CheckMultisampleQualityLevels(
                    g_render.device, DXGI_FORMAT_D24_UNORM_S8_UINT,
                    candidate, &depth_quality_levels);
                supported = SUCCEEDED(depth_hr) && depth_quality_levels > 0;
            }
            if(supported)
            {
                sample_count = candidate;
                break;
            }
        }
    }

    // Resolved target: always non-MSAA, used as blit/screenshot SRV and as the
    // render target directly when MSAA is disabled or unavailable. sRGB so UI
    // colors are written in linear light and alpha blending is done linearly.
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = g_render.render_width;
    desc.Height = g_render.render_height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    HRESULT hr = ID3D11Device_CreateTexture2D(g_render.device, &desc, NULL, &g_render.internal_texture);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateInternalTarget, hr,
                               "CreateTexture2D(internal target %ux%u) failed",
                               (unsigned)g_render.render_width, (unsigned)g_render.render_height);
        goto fail;
    }

    hr = ID3D11Device_CreateShaderResourceView(g_render.device, (ID3D11Resource *)g_render.internal_texture, NULL, &g_render.internal_srv);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateInternalTarget, hr,
                               "CreateShaderResourceView(internal target) failed");
        goto fail;
    }

    if(sample_count > 1)
    {
        D3D11_TEXTURE2D_DESC msaa_desc = {};
        msaa_desc.Width = g_render.render_width;
        msaa_desc.Height = g_render.render_height;
        msaa_desc.MipLevels = 1;
        msaa_desc.ArraySize = 1;
        msaa_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        msaa_desc.SampleDesc.Count = sample_count;
        msaa_desc.SampleDesc.Quality = 0;
        msaa_desc.Usage = D3D11_USAGE_DEFAULT;
        msaa_desc.BindFlags = D3D11_BIND_RENDER_TARGET;

        hr = ID3D11Device_CreateTexture2D(g_render.device, &msaa_desc, NULL, &g_render.msaa_texture);
        if(FAILED(hr))
        {
            Log_WriteF(LogLevel_Warn,
                       "MSAA x%u target creation failed (hr=0x%08X); falling back to 1x",
                       (unsigned)sample_count, (unsigned)hr);
            sample_count = 1;
        }
    }

    ID3D11Resource *rt_resource = sample_count > 1
                                       ? (ID3D11Resource *)g_render.msaa_texture
                                       : (ID3D11Resource *)g_render.internal_texture;
    hr = ID3D11Device_CreateRenderTargetView(g_render.device, rt_resource, NULL, &g_render.internal_rtv);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateInternalTarget, hr,
                               "CreateRenderTargetView(internal target, sample %u) failed",
                               (unsigned)sample_count);
        goto fail;
    }

    // Optional depth/stencil target. Off by default: the UI is flat 2D
    // geometry with depth test/writes disabled, so the pass never needs it;
    // enabling it allocates a full-size (and full-MSAA) D24S8 texture.
    if(g_render.requested_depth_stencil)
    {
        D3D11_TEXTURE2D_DESC depth_desc = {};
        depth_desc.Width = g_render.render_width;
        depth_desc.Height = g_render.render_height;
        depth_desc.MipLevels = 1;
        depth_desc.ArraySize = 1;
        depth_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depth_desc.SampleDesc.Count = sample_count;
        depth_desc.SampleDesc.Quality = 0;
        depth_desc.Usage = D3D11_USAGE_DEFAULT;
        depth_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

        hr = ID3D11Device_CreateTexture2D(g_render.device, &depth_desc, NULL, &g_render.depth_texture);
        if(FAILED(hr))
        {
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateInternalTarget, hr,
                                   "CreateTexture2D(depth target, sample %u) failed",
                                   (unsigned)sample_count);
            goto fail;
        }

        hr = ID3D11Device_CreateDepthStencilView(g_render.device,
                                                 (ID3D11Resource *)g_render.depth_texture,
                                                 NULL, &g_render.depth_dsv);
        if(FAILED(hr))
        {
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateInternalTarget, hr,
                                   "CreateDepthStencilView(depth target) failed");
            goto fail;
        }
    }
    g_render.msaa_samples = sample_count;

    Tele_PopFunc();
    return true;

fail:
    D3D11_ReleaseInternalTarget();
    Tele_PopFunc();
    return false;
}

// Runtime configuration of the GAME virtual resolution. In APP mode the window
// size always wins and this only stores the values.
function void
Render_SetVirtualResolution(F32 aspect_ratio, U32 reference_height)
{
    if(aspect_ratio > 0.0f) g_render.aspect_ratio = aspect_ratio;
    if(reference_height > 0) g_render.reference_height = reference_height;

    B8 game_mode = (g_render.mode == HostMode_Game);
    if(game_mode)
    {
        Render_UpdateSize();

        if(g_render.internal_texture)
        {
            ErrorStatus err = {};
            if(!D3D11_CreateInternalTarget(&err))
            {
                ErrorStatus_AddContext(&err, "Render_SetVirtualResolution");
                ErrorStatus_Report(&err);
            }
        }
    }
}

function void
D3D11_ReleasePipelineResources(void)
{
#define ReleasePipelineField(field, Type) \
    do { \
        if(g_render.field) { Type##_Release(g_render.field); g_render.field = NULL; } \
    } while(0)

    ReleasePipelineField(mesh3d_rs_state_double, ID3D11RasterizerState);
    ReleasePipelineField(mesh3d_rs_state, ID3D11RasterizerState);
    ReleasePipelineField(mesh3d_ds_state_no_write, ID3D11DepthStencilState);
    ReleasePipelineField(mesh3d_ds_state, ID3D11DepthStencilState);
    ReleasePipelineField(mesh3d_cb, ID3D11Buffer);
    ReleasePipelineField(mesh3d_layout, ID3D11InputLayout);
    ReleasePipelineField(mesh3d_ps, ID3D11PixelShader);
    ReleasePipelineField(mesh3d_vs, ID3D11VertexShader);
    ReleasePipelineField(ui_ds_state, ID3D11DepthStencilState);
    ReleasePipelineField(scissor_rs, ID3D11RasterizerState);
    ReleasePipelineField(alpha_blend, ID3D11BlendState);
    ReleasePipelineField(texture_vb, ID3D11Buffer);
    ReleasePipelineField(texture_layout, ID3D11InputLayout);
    ReleasePipelineField(texture_ps, ID3D11PixelShader);
    ReleasePipelineField(texture_vs, ID3D11VertexShader);
    ReleasePipelineField(blit_sampler, ID3D11SamplerState);
    ReleasePipelineField(blit_ps, ID3D11PixelShader);
    ReleasePipelineField(blit_vs, ID3D11VertexShader);
    g_render.texture_vb_cap = 0;

#undef ReleasePipelineField
}

function B8
D3D11_CreateBuffer(UINT byte_width, UINT bind_flags, D3D11_USAGE usage, UINT cpu_access,
                   const void *initial_data, ID3D11Buffer **out_buffer, ErrorStatus *err)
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

    HRESULT hr = ID3D11Device_CreateBuffer(g_render.device, &desc, data_ptr, out_buffer);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateBuffer(%u bytes, bind 0x%X) failed",
                               (unsigned)byte_width, (unsigned)bind_flags);
    }

    Tele_PopFunc();
    return SUCCEEDED(hr);
}

function B8
D3D11_CreateBlitPipeline(ErrorStatus *err)
{
    ID3DBlob *vs_blob = NULL;
    ID3DBlob *ps_blob = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    B8 ok = false;

    Tele_PushFunc();

    Tele_PushScope("Compile.BlitVS");
    if(!D3D11_CompileShader(BLIT_SHADER, "Blit", "VSMain", "vs_4_0", &vs_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    HRESULT hr = ID3D11Device_CreateVertexShader(g_render.device,
                                                 ID3D10Blob_GetBufferPointer(vs_blob),
                                                 ID3D10Blob_GetBufferSize(vs_blob),
                                                 NULL, &vs);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateVertexShader(blit VS) failed");
        goto cleanup;
    }

    Tele_PushScope("Compile.BlitPS");
    if(!D3D11_CompileShader(BLIT_SHADER, "Blit", "PSMain", "ps_4_0", &ps_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    hr = ID3D11Device_CreatePixelShader(g_render.device,
                                        ID3D10Blob_GetBufferPointer(ps_blob),
                                        ID3D10Blob_GetBufferSize(ps_blob),
                                        NULL, &ps);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreatePixelShader(blit PS) failed");
        goto cleanup;
    }

    g_render.blit_vs = vs;
    g_render.blit_ps = ps;
    vs = NULL;
    ps = NULL;
    ok = true;

cleanup:
    if(vs_blob) ID3D10Blob_Release(vs_blob);
    if(ps_blob) ID3D10Blob_Release(ps_blob);
    if(vs) ID3D11VertexShader_Release(vs);
    if(ps) ID3D11PixelShader_Release(ps);
    if(!ok) ErrorStatus_AddContext(err, "D3D11_CreateBlitPipeline");
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_CreateTexturePipeline(ErrorStatus *err)
{
    ID3DBlob *vs_blob = NULL;
    ID3DBlob *ps_blob = NULL;
    ID3D11InputLayout *layout = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    B8 ok = false;

    Tele_PushFunc();

    Tele_PushScope("Compile.TextureVS");
    if(!D3D11_CompileShader(TEXTURE_SHADER, "Texture", "VSMain", "vs_4_0", &vs_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT,        0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT,    0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 4, DXGI_FORMAT_R32_FLOAT,        0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    HRESULT hr = ID3D11Device_CreateInputLayout(g_render.device, elements, 7,
                                                ID3D10Blob_GetBufferPointer(vs_blob),
                                                ID3D10Blob_GetBufferSize(vs_blob), &layout);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateInputLayout(texture pipeline) failed");
        goto cleanup;
    }

    hr = ID3D11Device_CreateVertexShader(g_render.device,
                                         ID3D10Blob_GetBufferPointer(vs_blob),
                                         ID3D10Blob_GetBufferSize(vs_blob),
                                         NULL, &vs);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateVertexShader(texture VS) failed");
        goto cleanup;
    }

    Tele_PushScope("Compile.TexturePS");
    if(!D3D11_CompileShader(TEXTURE_SHADER, "Texture", "PSMain", "ps_4_0", &ps_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    hr = ID3D11Device_CreatePixelShader(g_render.device,
                                        ID3D10Blob_GetBufferPointer(ps_blob),
                                        ID3D10Blob_GetBufferSize(ps_blob),
                                        NULL, &ps);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreatePixelShader(texture PS) failed");
        goto cleanup;
    }

    g_render.texture_layout = layout;
    g_render.texture_vs = vs;
    g_render.texture_ps = ps;
    layout = NULL;
    vs = NULL;
    ps = NULL;
    ok = true;

cleanup:
    if(vs_blob) ID3D10Blob_Release(vs_blob);
    if(ps_blob) ID3D10Blob_Release(ps_blob);
    if(layout) ID3D11InputLayout_Release(layout);
    if(vs) ID3D11VertexShader_Release(vs);
    if(ps) ID3D11PixelShader_Release(ps);
    if(!ok) ErrorStatus_AddContext(err, "D3D11_CreateTexturePipeline");
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_CreateMesh3DPipeline(ErrorStatus *err)
{
    ID3DBlob *vs_blob = NULL;
    ID3DBlob *ps_blob = NULL;
    ID3D11InputLayout *layout = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11DepthStencilState *ds_state = NULL;
    ID3D11DepthStencilState *ds_no_write = NULL;
    ID3D11RasterizerState *rs_state = NULL;
    ID3D11RasterizerState *rs_double = NULL;
    ID3D11Buffer *cb = NULL;
    D3D11_DEPTH_STENCIL_DESC depth_desc = {};
    D3D11_RASTERIZER_DESC rasterizer_desc = {};
    B8 ok = false;

    Tele_PushFunc();

    Tele_PushScope("Compile.Mesh3DVS");
    if(!D3D11_CompileShader(MESH3D_SHADER, "Mesh3D", "VSMain", "vs_4_0", &vs_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    HRESULT hr = ID3D11Device_CreateInputLayout(g_render.device, elements, 4,
                                                ID3D10Blob_GetBufferPointer(vs_blob),
                                                ID3D10Blob_GetBufferSize(vs_blob), &layout);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateInputLayout(mesh 3D pipeline) failed");
        goto cleanup;
    }

    hr = ID3D11Device_CreateVertexShader(g_render.device,
                                         ID3D10Blob_GetBufferPointer(vs_blob),
                                         ID3D10Blob_GetBufferSize(vs_blob),
                                         NULL, &vs);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateVertexShader(mesh 3D VS) failed");
        goto cleanup;
    }

    Tele_PushScope("Compile.Mesh3DPS");
    if(!D3D11_CompileShader(MESH3D_SHADER, "Mesh3D", "PSMain", "ps_4_0", &ps_blob, err))
    {
        Tele_PopScope();
        goto cleanup;
    }
    Tele_PopScope();

    hr = ID3D11Device_CreatePixelShader(g_render.device,
                                        ID3D10Blob_GetBufferPointer(ps_blob),
                                        ID3D10Blob_GetBufferSize(ps_blob),
                                        NULL, &ps);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreatePixelShader(mesh 3D PS) failed");
        goto cleanup;
    }

    depth_desc.DepthEnable = TRUE;
    depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth_desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    depth_desc.StencilEnable = FALSE;
    hr = ID3D11Device_CreateDepthStencilState(g_render.device, &depth_desc, &ds_state);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateDepthStencilState(mesh 3D) failed");
        goto cleanup;
    }

    depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    hr = ID3D11Device_CreateDepthStencilState(g_render.device, &depth_desc, &ds_no_write);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateDepthStencilState(mesh 3D transparent) failed");
        goto cleanup;
    }

    rasterizer_desc.FillMode = D3D11_FILL_SOLID;
    rasterizer_desc.CullMode = D3D11_CULL_BACK;
    rasterizer_desc.FrontCounterClockwise = TRUE;
    rasterizer_desc.DepthClipEnable = TRUE;
    // Scissoring is enabled so the 3D pass can honor R3D_SetScissor; the
    // backend always sets the scissor rect (full target by default).
    rasterizer_desc.ScissorEnable = TRUE;
    hr = ID3D11Device_CreateRasterizerState(g_render.device, &rasterizer_desc, &rs_state);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateRasterizerState(mesh 3D) failed");
        goto cleanup;
    }

    rasterizer_desc.CullMode = D3D11_CULL_NONE;
    hr = ID3D11Device_CreateRasterizerState(g_render.device, &rasterizer_desc, &rs_double);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateRasterizerState(mesh 3D double-sided) failed");
        goto cleanup;
    }

    if(!D3D11_CreateBuffer((UINT)sizeof(D3D11_Mesh3DConstants), D3D11_BIND_CONSTANT_BUFFER,
                           D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, NULL, &cb, err))
    {
        goto cleanup;
    }

    g_render.mesh3d_layout = layout;
    g_render.mesh3d_vs = vs;
    g_render.mesh3d_ps = ps;
    g_render.mesh3d_ds_state = ds_state;
    g_render.mesh3d_ds_state_no_write = ds_no_write;
    g_render.mesh3d_rs_state = rs_state;
    g_render.mesh3d_rs_state_double = rs_double;
    g_render.mesh3d_cb = cb;
    layout = NULL;
    vs = NULL;
    ps = NULL;
    ds_state = NULL;
    ds_no_write = NULL;
    rs_state = NULL;
    rs_double = NULL;
    cb = NULL;
    ok = true;

cleanup:
    if(vs_blob) ID3D10Blob_Release(vs_blob);
    if(ps_blob) ID3D10Blob_Release(ps_blob);
    if(layout) ID3D11InputLayout_Release(layout);
    if(vs) ID3D11VertexShader_Release(vs);
    if(ps) ID3D11PixelShader_Release(ps);
    if(ds_state) ID3D11DepthStencilState_Release(ds_state);
    if(ds_no_write) ID3D11DepthStencilState_Release(ds_no_write);
    if(rs_state) ID3D11RasterizerState_Release(rs_state);
    if(rs_double) ID3D11RasterizerState_Release(rs_double);
    if(cb) ID3D11Buffer_Release(cb);
    if(!ok) ErrorStatus_AddContext(err, "D3D11_CreateMesh3DPipeline");
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_CreateRenderStates(ErrorStatus *err)
{
    ID3D11BlendState *alpha_blend = NULL;
    ID3D11RasterizerState *scissor_rs = NULL;
    ID3D11DepthStencilState *ui_ds_state = NULL;
    ID3D11Buffer *texture_vb = NULL;
    ID3D11SamplerState *blit_sampler = NULL;
    D3D11_BLEND_DESC blend_desc = {};
    D3D11_RASTERIZER_DESC rasterizer_desc = {};
    D3D11_DEPTH_STENCIL_DESC ui_depth_desc = {};
    D3D11_SAMPLER_DESC sampler = {};
    USize vb_cap = 6;
    B8 ok = false;

    Tele_PushFunc();

    blend_desc.RenderTarget[0].BlendEnable = TRUE;
    blend_desc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blend_desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blend_desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend_desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend_desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend_desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend_desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    HRESULT hr = ID3D11Device_CreateBlendState(g_render.device, &blend_desc, &alpha_blend);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateBlendState failed");
        goto cleanup;
    }

    // scissor-enabled rasterizer state for UI clipping (the default state has
    // scissoring disabled, which makes RSSetScissorRects a no-op).
    rasterizer_desc.FillMode = D3D11_FILL_SOLID;
    rasterizer_desc.CullMode = D3D11_CULL_NONE;
    rasterizer_desc.FrontCounterClockwise = FALSE;
    rasterizer_desc.DepthClipEnable = TRUE;
    rasterizer_desc.ScissorEnable = TRUE;

    hr = ID3D11Device_CreateRasterizerState(g_render.device, &rasterizer_desc, &scissor_rs);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateRasterizerState failed");
        goto cleanup;
    }

    // the UI is flat 2D geometry: no depth test, no depth writes.
    ui_depth_desc.DepthEnable = FALSE;
    ui_depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ui_depth_desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ui_depth_desc.StencilEnable = FALSE;

    hr = ID3D11Device_CreateDepthStencilState(g_render.device, &ui_depth_desc, &ui_ds_state);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateDepthStencilState failed");
        goto cleanup;
    }

    if(!D3D11_CreateBuffer((UINT)(sizeof(R_Vertex) * vb_cap), D3D11_BIND_VERTEX_BUFFER,
                           D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, NULL, &texture_vb, err))
    {
        goto cleanup;
    }

    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;

    hr = ID3D11Device_CreateSamplerState(g_render.device, &sampler, &blit_sampler);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreatePipeline, hr,
                               "CreateSamplerState failed");
        goto cleanup;
    }

    g_render.alpha_blend = alpha_blend;
    g_render.scissor_rs = scissor_rs;
    g_render.ui_ds_state = ui_ds_state;
    g_render.texture_vb = texture_vb;
    g_render.texture_vb_cap = vb_cap;
    g_render.blit_sampler = blit_sampler;
    alpha_blend = NULL;
    scissor_rs = NULL;
    ui_ds_state = NULL;
    texture_vb = NULL;
    blit_sampler = NULL;
    ok = true;

cleanup:
    if(alpha_blend) ID3D11BlendState_Release(alpha_blend);
    if(scissor_rs) ID3D11RasterizerState_Release(scissor_rs);
    if(ui_ds_state) ID3D11DepthStencilState_Release(ui_ds_state);
    if(texture_vb) ID3D11Buffer_Release(texture_vb);
    if(blit_sampler) ID3D11SamplerState_Release(blit_sampler);
    if(!ok) ErrorStatus_AddContext(err, "D3D11_CreateRenderStates");
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_CreateShadersAndGeometry(ErrorStatus *err)
{
    Tele_PushFunc();

    B8 ok = false;

    if(!D3D11_CreateBlitPipeline(err))
    {
        ErrorStatus_AddContext(err, "D3D11_CreateShadersAndGeometry");
        goto cleanup;
    }

    if(!D3D11_CreateTexturePipeline(err))
    {
        ErrorStatus_AddContext(err, "D3D11_CreateShadersAndGeometry");
        D3D11_ReleasePipelineResources();
        goto cleanup;
    }

    if(!D3D11_CreateRenderStates(err))
    {
        ErrorStatus_AddContext(err, "D3D11_CreateShadersAndGeometry");
        D3D11_ReleasePipelineResources();
        goto cleanup;
    }

    if(!D3D11_CreateMesh3DPipeline(err))
    {
        ErrorStatus_AddContext(err, "D3D11_CreateShadersAndGeometry");
        D3D11_ReleasePipelineResources();
        goto cleanup;
    }

    ok = true;

cleanup:
    Tele_PopFunc();
    return ok;
}

// Flip-model swap chain. D3D11CreateDeviceAndSwapChain only reliably gives the
// legacy DISCARD chain, so the flip chain is created through IDXGIFactory2.
// FLIP_DISCARD lets the DWM present and compose without the extra legacy copy,
// and the waitable object stops the CPU from rendering frames ahead.
function B8
D3D11_CreateSwapChain(HWND hwnd, ID3D11Device *device, IDXGISwapChain **out_swap_chain, ErrorStatus *err)
{
    Tele_PushFunc();

    IDXGIDevice *dxgi_device = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory = NULL;
    IDXGISwapChain1 *swap_chain1 = NULL;
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    DXGI_RGBA background = {};
    B8 ok = false;

    // This SDK exposes the IID-taking helpers with C++ reference signatures in
    // this configuration, so call them through the COM vtable (same workaround
    // as the GetBuffer call in D3D11_CreateDisplayTarget).
    typedef HRESULT (STDMETHODCALLTYPE *QueryInterfaceFn)(void *, const IID *, void **);
    typedef HRESULT (STDMETHODCALLTYPE *GetParentFn)(void *, const IID *, void **);

    void **device_vtable = *(void ***)device;
    QueryInterfaceFn query_interface = (QueryInterfaceFn)device_vtable[0];

    HRESULT hr = query_interface(device, &IID_IDXGIDevice, (void **)&dxgi_device);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateSwapChain, hr,
                               "QueryInterface(IDXGIDevice) failed");
        goto cleanup;
    }

    hr = IDXGIDevice_GetAdapter(dxgi_device, &adapter);
    IDXGIDevice_Release(dxgi_device);
    dxgi_device = NULL;
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateSwapChain, hr,
                               "IDXGIDevice::GetAdapter failed");
        goto cleanup;
    }

    void **adapter_vtable = *(void ***)adapter;
    GetParentFn adapter_get_parent = (GetParentFn)adapter_vtable[6];

    hr = adapter_get_parent(adapter, &IID_IDXGIFactory2, (void **)&factory);
    IDXGIAdapter_Release(adapter);
    adapter = NULL;
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateSwapChain, hr,
                               "IDXGIAdapter::GetParent(IDXGIFactory2) failed");
        goto cleanup;
    }

    desc.Width = g_render.display_width;
    desc.Height = g_render.display_height;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    hr = IDXGIFactory2_CreateSwapChainForHwnd(factory, (IUnknown *)device, hwnd,
                                             &desc, NULL, NULL, &swap_chain1);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateSwapChain, hr,
                               "IDXGIFactory2::CreateSwapChainForHwnd failed");
        goto cleanup;
    }

    // DXGI_SCALING_NONE fills any area outside a mismatched back buffer with
    // this color while the resize is in flight; match the frame clear color.
    background.r = 34.0f / 255.0f;
    background.g = 35.0f / 255.0f;
    background.b = 35.0f / 255.0f;
    background.a = 1.0f;
    IDXGISwapChain1_SetBackgroundColor(swap_chain1, &background);

    // one frame in flight: the lowest input latency. Raise to 2 if a given
    // machine shows more stutter than latency.
    IDXGIDevice1 *dxgi_device1 = NULL;
    hr = query_interface(device, &IID_IDXGIDevice1, (void **)&dxgi_device1);
    if(SUCCEEDED(hr))
    {
        IDXGIDevice1_SetMaximumFrameLatency(dxgi_device1, 1);
        IDXGIDevice1_Release(dxgi_device1);
    }
    else
    {
        Log_WriteF(LogLevel_Warn,
                   "IDXGIDevice1 unavailable (hr=0x%08X); using default frame latency",
                   (U32)hr);
    }

    IDXGISwapChain2 *swap_chain2 = NULL;
    // Each COM object has its own QueryInterface entry point: read the QI slot
    // from the swap chain's vtable instead of reusing the device's.
    void **swap_chain_vtable = *(void ***)swap_chain1;
    QueryInterfaceFn swap_chain_query_interface = (QueryInterfaceFn)swap_chain_vtable[0];
    hr = swap_chain_query_interface(swap_chain1, &IID_IDXGISwapChain2, (void **)&swap_chain2);
    if(SUCCEEDED(hr))
    {
        IDXGISwapChain2_SetMaximumFrameLatency(swap_chain2, 1);
        g_render.frame_latency_waitable = IDXGISwapChain2_GetFrameLatencyWaitableObject(swap_chain2);
        IDXGISwapChain2_Release(swap_chain2);
    }
    else
    {
        Log_WriteF(LogLevel_Warn,
                   "IDXGISwapChain2 unavailable (hr=0x%08X); using plain Present",
                   (U32)hr);
    }

    if(!g_render.frame_latency_waitable)
    {
        Log_WriteF(LogLevel_Warn, "frame latency waitable object unavailable; using plain Present");
    }

    *out_swap_chain = (IDXGISwapChain *)swap_chain1;
    swap_chain1 = NULL;
    ok = true;

cleanup:
    if(swap_chain1) IDXGISwapChain1_Release(swap_chain1);
    if(factory) IDXGIFactory2_Release(factory);
    if(adapter) IDXGIAdapter_Release(adapter);
    if(dxgi_device) IDXGIDevice_Release(dxgi_device);
    if(!ok) ErrorStatus_AddContext(err, "D3D11_CreateSwapChain");
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_Init(HWND hwnd, ErrorStatus *err)
{
    Tele_PushFunc();

    B8 ok = false;

    RECT client = {};
    GetClientRect(hwnd, &client);

    g_render.display_width = (UINT)(client.right - client.left);
    g_render.display_height = (UINT)(client.bottom - client.top);
    Render_UpdateSize();

    Tele_PushScope("D3D11.CreateDevice");
    RenderDriver requested_driver = g_render.driver;
    if(requested_driver != RenderDriver_Hardware && requested_driver != RenderDriver_Warp)
    {
        requested_driver = RenderDriver_Auto;
    }
    D3D_DRIVER_TYPE primary_driver = (requested_driver == RenderDriver_Warp)
                                         ? D3D_DRIVER_TYPE_WARP
                                         : D3D_DRIVER_TYPE_HARDWARE;
    B8 used_warp = (requested_driver == RenderDriver_Warp);
    D3D_FEATURE_LEVEL feature_level = {};
    HRESULT hr = D3D11CreateDevice(NULL, primary_driver, NULL,
                                   0, NULL, 0, D3D11_SDK_VERSION,
                                   &g_render.device, &feature_level, &g_render.context);
    if(FAILED(hr))
    {
        if(requested_driver == RenderDriver_Auto)
        {
            // Retry WARP for machines without a usable hardware D3D11 device.
            used_warp = true;
            HRESULT hr_hardware = hr;
            hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL,
                                   0, NULL, 0, D3D11_SDK_VERSION,
                                   &g_render.device, &feature_level, &g_render.context);
            if(FAILED(hr))
            {
                Tele_PopScope();
                ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateDevice, hr,
                                       "D3D11CreateDevice failed (hardware hr=0x%08X, WARP hr=0x%08X)",
                                       (U32)hr_hardware, (U32)hr);
                goto cleanup;
            }
        }
        else
        {
            Tele_PopScope();
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateDevice, hr,
                                   "D3D11CreateDevice failed for requested driver %s (hr=0x%08X)",
                                   used_warp ? "WARP" : "HARDWARE", (U32)hr);
            goto cleanup;
        }
    }
    Tele_PopScope();

    Log_WriteF(LogLevel_Info, "[startup] d3d driver=%s requested=%s feature_level=0x%X",
               used_warp ? "WARP" : "HARDWARE",
               requested_driver == RenderDriver_Warp ? "warp" :
               requested_driver == RenderDriver_Hardware ? "hardware" : "auto",
               (unsigned)feature_level);

    if(!D3D11_CreateSwapChain(hwnd, g_render.device, &g_render.swap_chain, err))
    {
        ErrorStatus_AddContext(err, "D3D11_Init");
        goto cleanup;
    }

    if(!D3D11_CreateDisplayTarget(err))
    {
        ErrorStatus_AddContext(err, "D3D11_Init");
        goto cleanup;
    }

    if(!D3D11_CreateInternalTarget(err))
    {
        ErrorStatus_AddContext(err, "D3D11_Init");
        goto cleanup;
    }

    Log_WriteF(LogLevel_Info, "[render] internal target %ux%u msaa=%ux",
               (unsigned)g_render.render_width, (unsigned)g_render.render_height,
               (unsigned)g_render.msaa_samples);

    if(!D3D11_CreateShadersAndGeometry(err))
    {
        ErrorStatus_AddContext(err, "D3D11_Init");
        goto cleanup;
    }

    ok = true;

cleanup:
    Tele_PopFunc();
    return ok;
}

function B8
D3D11_TextureVBEnsureCap(USize required_vertices, ErrorStatus *err)
{
    if(required_vertices <= g_render.texture_vb_cap)
    {
        return true;
    }

    USize limit = 0xFFFFFFFFu;
    USize new_cap = g_render.texture_vb_cap ? g_render.texture_vb_cap : 6;

    while(new_cap < required_vertices)
    {
        if(new_cap > limit / 2)
        {
            ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                            "Texture vertex buffer capacity overflow (%llu vertices)",
                            (unsigned long long)required_vertices);
            return false;
        }
        new_cap *= 2;
    }

    if(new_cap > limit / sizeof(R_Vertex))
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "Texture vertex buffer byte size overflow (%llu vertices)",
                        (unsigned long long)new_cap);
        return false;
    }

    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = (UINT)(sizeof(R_Vertex) * new_cap);
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    ID3D11Buffer *new_buff = NULL;
    HRESULT hr = ID3D11Device_CreateBuffer(
        g_render.device,
        &desc,
        null,
        &new_buff
    );

    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateBuffer(texture VB, %llu vertices) failed",
                               (unsigned long long)new_cap);
        return false;
    }

    if(g_render.texture_vb)
    {
        ID3D11Buffer_Release(g_render.texture_vb);
    }

    g_render.texture_vb = new_buff;
    g_render.texture_vb_cap = new_cap;
    return true;
}

function B8
D3D11_FontUpload(D3D11_Font *font, ErrorStatus *err)
{
    Assertion(font && font->data.bitmap);

    Tele_PushFunc();

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)font->data.width;
    desc.Height = (UINT)font->data.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = font->data.bitmap;
    data.SysMemPitch = (UINT)font->data.width;

    ID3D11Texture2D *texture = NULL;
    B8 ok = false;

    HRESULT hr = ID3D11Device_CreateTexture2D(g_render.device, &desc, &data, &texture);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateTexture2D(font atlas %ux%u) failed",
                               (unsigned)font->data.width, (unsigned)font->data.height);
        goto cleanup;
    }

    hr = ID3D11Device_CreateShaderResourceView(g_render.device, (ID3D11Resource *)texture, NULL, &font->srv);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateShaderResourceView(font atlas) failed");
        goto cleanup;
    }

    font->texture = texture;
    texture = NULL;
    ok = true;

cleanup:
    if(texture) ID3D11Texture2D_Release(texture);
    if(!ok && font->srv)
    {
        ID3D11ShaderResourceView_Release(font->srv);
        font->srv = NULL;
    }
    Tele_PopFunc();
    return ok;
}

// Uploads the dirty atlas region collected since the last call. Called once
// per frame after layout/draw geometry is emitted and before drawing.
function void
D3D11_FontSync(D3D11_Font *font)
{
    if(!font || !font->texture)
    {
        return;
    }

    U32 x0, y0, x1, y1;
    if(!TT_FontAtlasTakeDirty(&font->data, &x0, &y0, &x1, &y1))
    {
        return;
    }

    D3D11_BOX box = {};
    box.left = x0;
    box.top = y0;
    box.right = x1;
    box.bottom = y1;
    box.front = 0;
    box.back = 1;

    ID3D11DeviceContext_UpdateSubresource(g_render.context,
                                          (ID3D11Resource *)font->texture,
                                          0, &box,
                                          font->data.bitmap + (USize)y0 * font->data.width + x0,
                                          font->data.width, 0);
}

function void
D3D11_FontRelease(D3D11_Font *font)
{
    if (font->srv)
    {
        ID3D11ShaderResourceView_Release(font->srv);
        font->srv = null;
    }
    if (font->texture)
    {
        ID3D11Texture2D_Release(font->texture);
        font->texture = null;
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

function D3D11_TEXTURE_ADDRESS_MODE
D3D11_TextureAddressMode(R_TextureWrap wrap)
{
    switch(wrap)
    {
        case R_TextureWrap_Repeat: return D3D11_TEXTURE_ADDRESS_WRAP;
        case R_TextureWrap_Mirror: return D3D11_TEXTURE_ADDRESS_MIRROR;
        case R_TextureWrap_Clamp:
        default: return D3D11_TEXTURE_ADDRESS_CLAMP;
    }
}

function D3D11_FILTER
D3D11_TextureFilterFromOptions(const R_TextureOptions *options)
{
    B8 min_linear = options->min_filter == R_TextureFilter_Linear;
    B8 mag_linear = options->mag_filter == R_TextureFilter_Linear;
    B8 mip_linear = options->mip_filter == R_TextureMipFilter_Linear;
    if(min_linear)
    {
        if(mag_linear)
        {
            return mip_linear ? D3D11_FILTER_MIN_MAG_MIP_LINEAR
                              : D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        }
        return mip_linear ? D3D11_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR
                          : D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
    }
    if(mag_linear)
    {
        return mip_linear ? D3D11_FILTER_MIN_POINT_MAG_MIP_LINEAR
                          : D3D11_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT;
    }
    return mip_linear ? D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR
                      : D3D11_FILTER_MIN_MAG_MIP_POINT;
}

// Crea textura + SRV + sampler a partir de píxeles RGBA8. El sampler se crea
// por textura para que distintas imágenes convivan en una misma draw list.
// El formato del SRV decide el espacio de color (UNORM_SRGB decodifica en
// hardware; UNORM deja los bytes crudos). Con generate_mipmaps la cadena se
// downsamplea en CPU (en lineal si es sRGB) y se sube en la textura inmutable.
function B8
D3D11_TextureFromPixelsOptions(const void *pixels, U32 width, U32 height,
                               R_TextureOptions options, R_Texture *out, ErrorStatus *err)
{
    Assertion(out != null);

    B8 args_valid = pixels != NULL && width > 0 && height > 0 &&
                    width <= 16384u && height <= 16384u;
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "D3D11_TextureFromPixels: invalid image %ux%u",
                        (unsigned)width, (unsigned)height);
        return false;
    }

    ID3D11Texture2D *texture = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11SamplerState *sampler = NULL;
    U8 *mip_storage = NULL;
    B8 ok = false;
    HRESULT hr = S_OK;

    D3D11_TEXTURE2D_DESC desc = {};
    D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
    D3D11_SAMPLER_DESC sampler_desc = {};

    U32 level_count = options.generate_mipmaps ? R_TextureMipCount(width, height) : 1u;
    U32 level_widths[16] = {};
    U32 level_heights[16] = {};
    USize level_offsets[16] = {};
    USize mip_total_bytes = 0;

    level_widths[0] = width;
    level_heights[0] = height;
    for(U32 level = 1; level < level_count; level += 1)
    {
        U32 lw = width >> level;
        U32 lh = height >> level;
        if(lw == 0) lw = 1;
        if(lh == 0) lh = 1;
        level_widths[level] = lw;
        level_heights[level] = lh;
        level_offsets[level] = mip_total_bytes;
        mip_total_bytes += (USize)lw * (USize)lh * 4u;
    }

    D3D11_SUBRESOURCE_DATA subresources[16] = {};
    subresources[0].pSysMem = pixels;
    subresources[0].SysMemPitch = width * 4u;

    if(mip_total_bytes > 0)
    {
        mip_storage = (U8 *)Platform_MemAlloc(mip_total_bytes);
        B8 mip_alloc_ok = mip_storage != NULL;
        if(!mip_alloc_ok)
        {
            ErrorStatus_Set(err, ErrorCode_OutOfMemory,
                            "D3D11_TextureFromPixels: mip allocation failed (%llu bytes)",
                            (unsigned long long)mip_total_bytes);
            goto cleanup;
        }

        B8 srgb = options.color_space == R_TextureColorSpace_Srgb;
        for(U32 level = 1; level < level_count; level += 1)
        {
            U8 *dst = mip_storage + level_offsets[level];
            const U8 *src = (level == 1)
                                ? (const U8 *)pixels
                                : (const U8 *)(mip_storage + level_offsets[level - 1]);
            R_TextureDownsampleRGBA8(dst, level_widths[level], level_heights[level],
                                     src, level_widths[level - 1], level_heights[level - 1],
                                     srgb);
            subresources[level].pSysMem = dst;
            subresources[level].SysMemPitch = level_widths[level] * 4u;
        }
    }

    // D3D11 fully typed resources are not castable between UNORM and sRGB
    // views: the resource itself must use _UNORM_SRGB for sRGB textures so the
    // hardware decodes and filters/mips in linear space. Linear data keeps
    // plain UNORM bytes.
    DXGI_FORMAT texture_format = options.color_space == R_TextureColorSpace_Srgb
                                     ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                                     : DXGI_FORMAT_R8G8B8A8_UNORM;

    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = level_count;
    desc.ArraySize = 1;
    desc.Format = texture_format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    hr = ID3D11Device_CreateTexture2D(g_render.device, &desc, subresources, &texture);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateTexture2D(texture %ux%u, %u mip levels) failed",
                               (unsigned)width, (unsigned)height, (unsigned)level_count);
        goto cleanup;
    }

    srv_desc.Format = texture_format;
    srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Texture2D.MostDetailedMip = 0;
    srv_desc.Texture2D.MipLevels = level_count;

    hr = ID3D11Device_CreateShaderResourceView(g_render.device, (ID3D11Resource *)texture,
                                               &srv_desc, &srv);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateShaderResourceView(texture %ux%u) failed",
                               (unsigned)width, (unsigned)height);
        goto cleanup;
    }

    if(options.anisotropic)
    {
        sampler_desc.Filter = D3D11_FILTER_ANISOTROPIC;
        U32 max_aniso = options.max_anisotropy ? (U32)options.max_anisotropy : 8u;
        if(max_aniso < 1u) max_aniso = 1u;
        if(max_aniso > 16u) max_aniso = 16u;
        sampler_desc.MaxAnisotropy = (UINT)max_aniso;
    }
    else
    {
        sampler_desc.Filter = D3D11_TextureFilterFromOptions(&options);
        sampler_desc.MaxAnisotropy = 1;
    }
    sampler_desc.AddressU = D3D11_TextureAddressMode(options.wrap_u);
    sampler_desc.AddressV = D3D11_TextureAddressMode(options.wrap_v);
    sampler_desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler_desc.MinLOD = 0.0f;
    sampler_desc.MaxLOD = D3D11_FLOAT32_MAX;
    sampler_desc.MipLODBias = 0.0f;

    hr = ID3D11Device_CreateSamplerState(g_render.device, &sampler_desc, &sampler);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateSamplerState(texture) failed");
        goto cleanup;
    }

    out->srv = srv;
    out->sampler = sampler;
    out->width = width;
    out->height = height;
    srv = NULL;
    sampler = NULL;
    ok = true;

cleanup:
    if(texture) ID3D11Texture2D_Release(texture);
    if(srv) ID3D11ShaderResourceView_Release(srv);
    if(sampler) ID3D11SamplerState_Release(sampler);
    if(mip_storage) Platform_MemFree(mip_storage);
    return ok;
}

function B8
D3D11_TextureFromPixelsEx(const void *pixels, U32 width, U32 height, B8 nearest, B8 repeat,
                          R_Texture *out, ErrorStatus *err)
{
    R_TextureOptions options = R_TextureOptionsFromLegacy(nearest, repeat);
    return D3D11_TextureFromPixelsOptions(pixels, width, height, options, out, err);
}

function B8
D3D11_TextureFromPixels(const void *pixels, U32 width, U32 height, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromPixelsEx(pixels, width, height, nearest, false, out, err);
}

function B8
D3D11_TextureLoadImage(Arena *arena, String8 path, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    Assertion(out != null);

    if(!arena || !path.data || path.len == 0)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "D3D11_TextureLoadImage: empty path");
        return false;
    }

    ArenaTemp temp = ArenaTemp_Begin(arena);

    String16 wide_path = {};
    if(!String16_FromUTF8(arena, path, &wide_path))
    {
        ErrorStatus_Set(err, ErrorCode_Text_InvalidUtf8,
                        "Image path is not valid UTF-8");
        ArenaTemp_End(&temp);
        return false;
    }

    U16 *wide_z = PushArray(arena, U16, wide_path.len + 1);
    if(wide_path.len)
    {
        Platform_MemCopy(wide_z, wide_path.data, wide_path.len * sizeof(U16));
    }
    wide_z[wide_path.len] = 0;

    FILE *file = _wfopen((const wchar_t *)wide_z, L"rb");
    if(!file)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetLoad,
                        "Could not open image '%.*s' (errno %d)",
                        (int)path.len, (char *)path.data, errno);
        ArenaTemp_End(&temp);
        return false;
    }

    S32 width = 0;
    S32 height = 0;
    S32 channels = 0;
    U8 *pixels = stbi_load_from_file(file, &width, &height, &channels, 4);
    fclose(file);

    B8 ok = false;
    if(!pixels || width <= 0 || height <= 0)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode,
                        "Could not decode image '%.*s'",
                        (int)path.len, (char *)path.data);
        if(pixels) stbi_image_free(pixels);
    }
    else
    {
        ok = D3D11_TextureFromPixels(pixels, (U32)width, (U32)height, nearest, out, err);
        stbi_image_free(pixels);
    }

    ArenaTemp_End(&temp);
    return ok;
}

function B8
D3D11_TextureFromImageMemoryOptions(const void *bytes, USize size, R_TextureOptions options,
                                    R_Texture *out, ErrorStatus *err)
{
    Assertion(out != null);
    if(!bytes || size == 0 || size > 0x7FFFFFFF)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "D3D11_TextureFromImageMemory: invalid image data");
        return false;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc *pixels = stbi_load_from_memory((const stbi_uc *)bytes, (int)size, &width, &height, &channels, 4);
    if(!pixels || width <= 0 || height <= 0)
    {
        ErrorStatus_Set(err, ErrorCode_Platform_AssetDecode, "Could not decode image from memory");
        if(pixels) stbi_image_free(pixels);
        return false;
    }

    B8 ok = D3D11_TextureFromPixelsOptions(pixels, (U32)width, (U32)height, options, out, err);
    stbi_image_free(pixels);
    return ok;
}

function B8
D3D11_TextureFromImageMemory(const void *bytes, USize size, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    R_TextureOptions options = R_TextureOptionsFromLegacy(nearest, false);
    return D3D11_TextureFromImageMemoryOptions(bytes, size, options, out, err);
}

// Backend-agnostic texture boundary declared in render2d.h.
function void
R_TextureRelease(R_Texture *texture)
{
    if(!texture) return;
    D3D11_TextureRelease(texture);
}

function B8
R_TextureFromPixels(const void *pixels, U32 width, U32 height, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromPixels(pixels, width, height, nearest, out, err);
}

function B8
R_TextureFromPixelsRepeat(const void *pixels, U32 width, U32 height, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromPixelsEx(pixels, width, height, nearest, true, out, err);
}

function B8
R_TextureFromImageMemory(const void *bytes, USize size, B8 nearest, R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromImageMemory(bytes, size, nearest, out, err);
}

function B8
R_TextureFromPixelsEx(const void *pixels, U32 width, U32 height, R_TextureOptions options,
                      R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromPixelsOptions(pixels, width, height, options, out, err);
}

function B8
R_TextureFromImageMemoryEx(const void *bytes, USize size, R_TextureOptions options,
                           R_Texture *out, ErrorStatus *err)
{
    return D3D11_TextureFromImageMemoryOptions(bytes, size, options, out, err);
}

//
// R3D GPU MESHES
//

function B8 D3D11_DynamicBufferUpload(ID3D11Buffer *buffer, const void *data, USize bytes,
                                     const char *label, ErrorStatus *err);

// Backend boundary declared in render3d.h. Static meshes use immutable
// vertex/index buffers; DynamicVertex meshes use a D3D11 dynamic vertex buffer
// that can be refreshed each frame with R3D_GPUMeshUpdateVertices (CPU
// skinning). Per-frame draws still only update the constant buffer.
function B8
R3D_GPUMeshCreateEx(const R3D_MeshData *data, R3D_MeshUsage usage,
                    R3D_GPUMesh *out, ErrorStatus *err)
{
    if(out)
    {
        Platform_MemZero(out, sizeof(*out));
    }

    B8 usage_valid = usage == R3D_MeshUsage_Static || usage == R3D_MeshUsage_DynamicVertex;
    if(!usage_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshCreateEx: invalid mesh usage %d", (int)usage);
        return false;
    }

    B8 pointers_valid = data != NULL && out != NULL;
    B8 allow_null_vertices = usage == R3D_MeshUsage_DynamicVertex;
    B8 vertices_valid = pointers_valid && (data->vertices != NULL || allow_null_vertices);
    B8 arrays_valid = vertices_valid && pointers_valid && data->indices != NULL;
    if(!arrays_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshCreateEx: invalid mesh data");
        return false;
    }

    B8 vertex_count_valid = data->vertex_count > 0 && data->vertex_count <= 65536u;
    B8 index_count_valid = data->index_count > 0 && data->index_count <= 0x7FFFFFFFu;
    B8 counts_valid = vertex_count_valid && index_count_valid;
    if(!counts_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshCreateEx: invalid counts (%u vertices, %u indices)",
                        (unsigned)data->vertex_count, (unsigned)data->index_count);
        return false;
    }

    B8 topology_valid = R3D_TopologyIsValid(data->topology, data->index_count);
    if(!topology_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshCreateEx: invalid topology/index count (%d, %u indices)",
                        (int)data->topology, (unsigned)data->index_count);
        return false;
    }

    Tele_PushFunc();

    ID3D11Buffer *vb = NULL;
    ID3D11Buffer *ib = NULL;
    B8 ok = false;

    D3D11_USAGE vb_usage = usage == R3D_MeshUsage_DynamicVertex
                               ? D3D11_USAGE_DYNAMIC
                               : D3D11_USAGE_IMMUTABLE;
    UINT vb_cpu_access = usage == R3D_MeshUsage_DynamicVertex
                             ? D3D11_CPU_ACCESS_WRITE
                             : 0;
    if(!D3D11_CreateBuffer((UINT)(sizeof(R3D_Vertex) * data->vertex_count),
                           D3D11_BIND_VERTEX_BUFFER, vb_usage, vb_cpu_access,
                           data->vertices, &vb, err))
    {
        goto cleanup;
    }

    if(!D3D11_CreateBuffer((UINT)(sizeof(U16) * data->index_count),
                           D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE, 0,
                           data->indices, &ib, err))
    {
        goto cleanup;
    }

    out->vb = vb;
    out->ib = ib;
    out->vertex_count = data->vertex_count;
    out->index_count = data->index_count;
    out->topology = data->topology;
    out->usage = usage;
    vb = NULL;
    ib = NULL;
    ok = true;

cleanup:
    if(vb) ID3D11Buffer_Release(vb);
    if(ib) ID3D11Buffer_Release(ib);
    if(!ok)
    {
        if(out) Platform_MemZero(out, sizeof(*out));
        ErrorStatus_AddContext(err, "R3D_GPUMeshCreateEx");
    }
    Tele_PopFunc();
    return ok;
}

function B8
R3D_GPUMeshCreate(const R3D_MeshData *data, R3D_GPUMesh *out, ErrorStatus *err)
{
    return R3D_GPUMeshCreateEx(data, R3D_MeshUsage_Static, out, err);
}

function B8
R3D_GPUMeshUpdateVertices(R3D_GPUMesh *mesh, const R3D_Vertex *vertices,
                          U32 vertex_count, ErrorStatus *err)
{
    B8 pointers_valid = mesh != NULL && vertices != NULL;
    if(!pointers_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshUpdateVertices: invalid argument");
        return false;
    }

    B8 dynamic_mesh = mesh->usage == R3D_MeshUsage_DynamicVertex && mesh->vb != NULL;
    if(!dynamic_mesh)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshUpdateVertices: mesh is not DynamicVertex");
        return false;
    }

    B8 count_matches = vertex_count == mesh->vertex_count;
    if(!count_matches)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument,
                        "R3D_GPUMeshUpdateVertices: vertex count %u does not match mesh count %u",
                        (unsigned)vertex_count, (unsigned)mesh->vertex_count);
        return false;
    }

    USize bytes = (USize)sizeof(R3D_Vertex) * (USize)vertex_count;
    B8 uploaded = D3D11_DynamicBufferUpload((ID3D11Buffer *)mesh->vb, vertices, bytes,
                                            "R3D_GPUMesh vertex buffer", err);
    if(!uploaded)
    {
        ErrorStatus_AddContext(err, "R3D_GPUMeshUpdateVertices");
        return false;
    }
    return true;
}

function void
R3D_GPUMeshRelease(R3D_GPUMesh *mesh)
{
    if(!mesh)
    {
        return;
    }
    if(mesh->vb)
    {
        ID3D11Buffer_Release((ID3D11Buffer *)mesh->vb);
    }
    if(mesh->ib)
    {
        ID3D11Buffer_Release((ID3D11Buffer *)mesh->ib);
    }
    Platform_MemZero(mesh, sizeof(*mesh));
}

//
// ICONS
//

global_var R_Texture g_icon_texture;

function Rng2F32
Icon_UV(Icon_Kind kind)
{
    F32 atlas_w = (F32)((U32)Icon_Count * ICON_W);
    return Rng2F32_FromXYWH((F32)((U32)kind * ICON_W) / atlas_w, 0.0f,
                           (F32)ICON_W / atlas_w, 1.0f);
}

// Expande los bitmaps de texto a un atlas RGBA horizontal y lo sube a la GPU.
function B8
Icon_Init(Arena *arena, ErrorStatus *err)
{
    U32 atlas_w = (U32)Icon_Count * ICON_W;
    U32 atlas_h = ICON_H;

    ArenaTemp temp = ArenaTemp_Begin(arena);
    U8 *rgba = PushArrayZero(arena, U8, (USize)atlas_w * atlas_h * 4);

    for(U32 icon = 0; icon < Icon_Count; icon += 1)
    {
        for(U32 row = 0; row < ICON_H; row += 1)
        {
            const char *line = g_icon_rows[icon][row];
            Assertion(String8_FromCString(line).len == ICON_W);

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

    B8 ok = D3D11_TextureFromPixels(rgba, atlas_w, atlas_h, true, &g_icon_texture, err);
    ArenaTemp_End(&temp);
    return ok;
}

function void
D3D11_DrawDrawList(R_DrawList *dl)
{
    Tele_PushFunc();

    B8 early_return = dl->vertex_count == 0 || dl->cmd_count == 0;
    B8 _continue = !early_return;

    ErrorStatus draw_err = {};
    if(_continue)
    {
        _continue = D3D11_TextureVBEnsureCap((USize)dl->vertex_count, &draw_err);
    }


    if(_continue)
    {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        HRESULT hr = ID3D11DeviceContext_Map(g_render.context, (ID3D11Resource *)g_render.texture_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if(FAILED(hr))
        {
            if(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            {
                ErrorStatus_SetHRESULT(&draw_err, ErrorCode_D3D11_DeviceLost, hr,
                                       "Map(texture VB) failed: device removed/reset");
                g_render.device_lost = true;
            }
            else
            {
                ErrorStatus_SetHRESULT(&draw_err, ErrorCode_D3D11_Map, hr,
                                       "Map(texture VB) failed");
            }
            _continue = false;
        }

        if(_continue)
        {
            Platform_MemCopy(mapped.pData, dl->v, dl->vertex_count * sizeof(R_Vertex));
            ID3D11DeviceContext_Unmap(g_render.context, (ID3D11Resource *)g_render.texture_vb, 0);
        }
    }

    if(!ErrorStatus_IsNone(&draw_err))
    {
        ErrorStatus_AddContext(&draw_err, "D3D11_DrawDrawList");
        ErrorStatus_Report(&draw_err);
    }

    if(_continue)
    {
        UINT stride = sizeof(R_Vertex), offset = 0;
        ID3D11DeviceContext_IASetInputLayout(g_render.context, g_render.texture_layout);
        ID3D11DeviceContext_IASetVertexBuffers(g_render.context, 0, 1, &g_render.texture_vb, &stride, &offset);
        ID3D11DeviceContext_IASetIndexBuffer(g_render.context, NULL, DXGI_FORMAT_UNKNOWN, 0);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_render.context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(g_render.context, g_render.texture_vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(g_render.context, g_render.texture_ps, NULL, 0);

        const float blend_factor[4] = {0, 0, 0, 0};
        ID3D11DeviceContext_OMSetBlendState(g_render.context, g_render.alpha_blend, blend_factor, 0xffffffff);
        ID3D11DeviceContext_OMSetDepthStencilState(g_render.context, g_render.ui_ds_state, 0);
        ID3D11DeviceContext_RSSetState(g_render.context, g_render.scissor_rs);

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
                ID3D11SamplerState *sampler = texture ? (ID3D11SamplerState *)texture->sampler : g_render.blit_sampler;

                ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &srv);
                ID3D11DeviceContext_PSSetSamplers(g_render.context, 0, 1, &sampler);
                last_texture = texture;
            }

            D3D11_RECT scissor;
            F32 pixel_scale = dl->pixel_scale > 0.0f ? dl->pixel_scale : 1.0f;
            S32 target_w = (S32)g_render.render_width;
            S32 target_h = (S32)g_render.render_height;
            LONG sl = (LONG)Floor((F32)cmd->x0 * pixel_scale);
            LONG st = (LONG)Floor((F32)cmd->y0 * pixel_scale);
            LONG sr = (LONG)(-Floor(-((F32)cmd->x1 * pixel_scale)));
            LONG sb = (LONG)(-Floor(-((F32)cmd->y1 * pixel_scale)));
            if(sl < 0) sl = 0;
            if(st < 0) st = 0;
            if(sr > target_w) sr = target_w;
            if(sb > target_h) sb = target_h;
            if(sr < sl) sr = sl;
            if(sb < st) sb = st;
            scissor.left = sl;
            scissor.top = st;
            scissor.right = sr;
            scissor.bottom = sb;

            ID3D11DeviceContext_RSSetScissorRects(g_render.context, 1, &scissor);
            ID3D11DeviceContext_Draw(g_render.context, (UINT)cmd->vertex_count, (UINT)cmd->first_vertex);
        }

        D3D11_RECT full;
        F32 pixel_scale = dl->pixel_scale > 0.0f ? dl->pixel_scale : 1.0f;
        full.left = 0;
        full.top = 0;
        full.right = (LONG)(-Floor(-((F32)dl->width * pixel_scale)));
        full.bottom = (LONG)(-Floor(-((F32)dl->height * pixel_scale)));
        if(full.right > (LONG)g_render.render_width) full.right = (LONG)g_render.render_width;
        if(full.bottom > (LONG)g_render.render_height) full.bottom = (LONG)g_render.render_height;
        ID3D11DeviceContext_RSSetScissorRects(g_render.context, 1, &full);
        ID3D11DeviceContext_RSSetState(g_render.context, NULL);
        ID3D11DeviceContext_OMSetDepthStencilState(g_render.context, NULL, 0);

        ID3D11ShaderResourceView *null_srv = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &null_srv);
        ID3D11DeviceContext_OMSetBlendState(g_render.context, NULL, blend_factor, 0xffffffff);

        for(U64 cmd_index = 0; cmd_index < dl->cmd_count; ++cmd_index)
        {
            if(dl->cmds[cmd_index].vertex_count > 0) g_render.render_metrics.draw_calls += 1;
        }

        g_render.render_metrics.commands += dl->cmd_count;
        g_render.render_metrics.vertices += dl->vertex_count;
    }

    Tele_PopFunc();
}

function B8
D3D11_DynamicBufferUpload(ID3D11Buffer *buffer, const void *data, USize bytes,
                          const char *label, ErrorStatus *err)
{
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    HRESULT hr = ID3D11DeviceContext_Map(g_render.context, (ID3D11Resource *)buffer,
                                         0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if(FAILED(hr))
    {
        if(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_DeviceLost, hr,
                                   "Map(%s) failed: device removed/reset", label);
            g_render.device_lost = true;
        }
        else
        {
            ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_Map, hr, "Map(%s) failed", label);
        }
        return false;
    }

    Platform_MemCopy(mapped.pData, (void *)data, bytes);
    ID3D11DeviceContext_Unmap(g_render.context, (ID3D11Resource *)buffer, 0);
    return true;
}

// 3D viewport/scissor are specified in render-target pixels with a top-left
// origin. Viewport coordinates are clamped to the target and kept at least 1 px
// large; scissor bounds round to integer pixels and clamp to the target.
function void
D3D11_Set3DViewport(const R3D_DrawList *dl)
{
    F32 target_w = (F32)g_render.render_width;
    F32 target_h = (F32)g_render.render_height;
    Rng2F32 rect = Rng2F32_FromXYWH(0.0f, 0.0f, target_w, target_h);
    B8 has_viewport = dl->has_viewport;
    if(has_viewport)
    {
        rect = dl->viewport;
    }
    F32 x0 = Clamp(0.0f, rect.p0.x, target_w - 1.0f);
    F32 y0 = Clamp(0.0f, rect.p0.y, target_h - 1.0f);
    F32 x1 = Clamp(x0 + 1.0f, rect.p1.x, target_w);
    F32 y1 = Clamp(y0 + 1.0f, rect.p1.y, target_h);

    D3D11_VIEWPORT viewport = {};
    viewport.TopLeftX = x0;
    viewport.TopLeftY = y0;
    viewport.Width = x1 - x0;
    viewport.Height = y1 - y0;
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(g_render.context, 1, &viewport);
}

function void
D3D11_Set3DScissor(const R3D_DrawList *dl)
{
    LONG target_w = (LONG)g_render.render_width;
    LONG target_h = (LONG)g_render.render_height;
    Rng2F32 rect = Rng2F32_FromXYWH(0.0f, 0.0f, (F32)target_w, (F32)target_h);
    B8 has_scissor = dl->has_scissor;
    if(has_scissor)
    {
        rect = dl->scissor;
    }

    LONG sl = (LONG)Floor(rect.p0.x);
    LONG st = (LONG)Floor(rect.p0.y);
    LONG sr = (LONG)(-Floor(-rect.p1.x));
    LONG sb = (LONG)(-Floor(-rect.p1.y));

    if(sl < 0) sl = 0;
    if(st < 0) st = 0;
    if(sl > target_w) sl = target_w;
    if(st > target_h) st = target_h;
    if(sr < 0) sr = 0;
    if(sb < 0) sb = 0;
    if(sr > target_w) sr = target_w;
    if(sb > target_h) sb = target_h;
    if(sr < sl) sr = sl;
    if(sb < st) sb = st;

    D3D11_RECT scissor = {};
    scissor.left = sl;
    scissor.top = st;
    scissor.right = sr;
    scissor.bottom = sb;
    ID3D11DeviceContext_RSSetScissorRects(g_render.context, 1, &scissor);
}

function void
D3D11_Draw3DDrawList(R3D_DrawList *dl)
{
    B8 has_work = dl != NULL && dl->cmd_count > 0;
    if(!has_work)
    {
        return;
    }

    R3D_SortCommands(dl);
    D3D11_Set3DViewport(dl);
    D3D11_Set3DScissor(dl);

    Tele_PushFunc();

    ErrorStatus draw_err = {};

    UINT stride = sizeof(R3D_Vertex);
    UINT offset = 0;
    ID3D11DeviceContext_IASetInputLayout(g_render.context, g_render.mesh3d_layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_render.context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_render.context, g_render.mesh3d_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_render.context, g_render.mesh3d_ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_render.context, 0, 1, &g_render.mesh3d_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g_render.context, 0, 1, &g_render.mesh3d_cb);

    const float blend_factor[4] = {0, 0, 0, 0};

    B8 has_depth = g_render.depth_dsv != NULL;

    const R3D_GPUMesh *last_mesh = NULL;
    R_Texture *last_texture = NULL;
    Vec3F32 light_dir = Vec3F32_Normalize(dl->light_dir);

    U32 point_light_count = dl->point_light_count;
    if(point_light_count > R3D_MAX_POINT_LIGHTS)
    {
        point_light_count = R3D_MAX_POINT_LIGHTS;
    }

    B8 has_noise_texture = dl->noise_texture && dl->noise_texture->srv &&
                           dl->noise_strength > 0.0f;
    if(has_noise_texture)
    {
        ID3D11ShaderResourceView *noise_srv =
            (ID3D11ShaderResourceView *)dl->noise_texture->srv;
        ID3D11SamplerState *noise_sampler =
            (ID3D11SamplerState *)dl->noise_texture->sampler;
        if(!noise_sampler)
        {
            noise_sampler = g_render.blit_sampler;
        }
        ID3D11DeviceContext_PSSetShaderResources(g_render.context, 1, 1, &noise_srv);
        ID3D11DeviceContext_PSSetSamplers(g_render.context, 1, 1, &noise_sampler);
    }

    for(U32 cmd_index = 0; cmd_index < dl->cmd_count; cmd_index += 1)
    {
        R3D_Cmd *cmd = &dl->cmds[cmd_index];
        B8 cmd_valid = cmd->mesh != NULL && cmd->mesh->vb != NULL &&
                       cmd->mesh->ib != NULL && cmd->mesh->index_count > 0;
        if(!cmd_valid)
        {
            continue;
        }
        B8 mesh_topology_valid = R3D_TopologyIsValid(cmd->mesh->topology, cmd->mesh->index_count);
        if(!mesh_topology_valid)
        {
            continue;
        }

        D3D11_Mesh3DConstants constants = {};
        Platform_MemCopy(constants.view_proj, dl->view_proj.m, sizeof(constants.view_proj));
        Platform_MemCopy(constants.model, cmd->model.m, sizeof(constants.model));
        constants.normal_row0[0] = cmd->normal_matrix.m[0];
        constants.normal_row0[1] = cmd->normal_matrix.m[3];
        constants.normal_row0[2] = cmd->normal_matrix.m[6];
        constants.normal_row1[0] = cmd->normal_matrix.m[1];
        constants.normal_row1[1] = cmd->normal_matrix.m[4];
        constants.normal_row1[2] = cmd->normal_matrix.m[7];
        constants.normal_row2[0] = cmd->normal_matrix.m[2];
        constants.normal_row2[1] = cmd->normal_matrix.m[5];
        constants.normal_row2[2] = cmd->normal_matrix.m[8];
        constants.base_color[0] = cmd->color.r;
        constants.base_color[1] = cmd->color.g;
        constants.base_color[2] = cmd->color.b;
        constants.base_color[3] = cmd->color.a;
        constants.ambient_color[0] = dl->ambient_color.r;
        constants.ambient_color[1] = dl->ambient_color.g;
        constants.ambient_color[2] = dl->ambient_color.b;
        constants.ambient_color[3] = dl->ambient_color.a;
        constants.light_dir[0] = light_dir.x;
        constants.light_dir[1] = light_dir.y;
        constants.light_dir[2] = light_dir.z;
        constants.light_color[0] = dl->light_color.r;
        constants.light_color[1] = dl->light_color.g;
        constants.light_color[2] = dl->light_color.b;
        constants.light_color[3] = dl->light_color.a;

        for(U32 li = 0; li < point_light_count; li += 1)
        {
            const R3D_PointLight *light = &dl->point_lights[li];
            constants.point_pos[li][0] = light->position.x;
            constants.point_pos[li][1] = light->position.y;
            constants.point_pos[li][2] = light->position.z;
            constants.point_pos[li][3] = light->range;
            constants.point_color[li][0] = light->color.r;
            constants.point_color[li][1] = light->color.g;
            constants.point_color[li][2] = light->color.b;
            constants.point_color[li][3] = light->color.a;
        }
        constants.extra_params[0] = dl->noise_scale;
        constants.extra_params[1] = has_noise_texture ? dl->noise_strength : 0.0f;
        constants.extra_params[2] = cmd->alpha_cutoff;

        constants.camera_pos[0] = dl->camera_pos.x;
        constants.camera_pos[1] = dl->camera_pos.y;
        constants.camera_pos[2] = dl->camera_pos.z;
        constants.camera_pos[3] = 1.0f;
        // Mat4F32 is column-major (element(row, col) = m[col*4 + row]); the
        // shader dots each view row against the world-space normal.
        constants.view_row0[0] = dl->view.m[0];
        constants.view_row0[1] = dl->view.m[4];
        constants.view_row0[2] = dl->view.m[8];
        constants.view_row0[3] = 0.0f;
        constants.view_row1[0] = dl->view.m[1];
        constants.view_row1[1] = dl->view.m[5];
        constants.view_row1[2] = dl->view.m[9];
        constants.view_row1[3] = 0.0f;
        constants.view_row2[0] = dl->view.m[2];
        constants.view_row2[1] = dl->view.m[6];
        constants.view_row2[2] = dl->view.m[10];
        constants.view_row2[3] = 0.0f;

        constants.specular_color[0] = cmd->specular_color.x;
        constants.specular_color[1] = cmd->specular_color.y;
        constants.specular_color[2] = cmd->specular_color.z;
        constants.specular_color[3] = cmd->shininess;
        constants.emissive_color[0] = cmd->emissive.x;
        constants.emissive_color[1] = cmd->emissive.y;
        constants.emissive_color[2] = cmd->emissive.z;
        constants.emissive_color[3] = cmd->emissive_intensity;

        B8 is_unlit = (cmd->flags & R3D_MaterialFlag_Unlit) != 0;
        B8 wants_texture = (cmd->flags & R3D_MaterialFlag_Textured) != 0;
        B8 has_texture = wants_texture && cmd->texture && cmd->texture->srv;
        B8 is_linear_color = (cmd->flags & R3D_MaterialFlag_LinearColor) != 0;
        B8 is_double_sided = (cmd->flags & R3D_MaterialFlag_DoubleSided) != 0;
        B8 is_transparent = (cmd->flags & R3D_MaterialFlag_Transparent) != 0;
        B8 is_specular = (cmd->flags & R3D_MaterialFlag_Specular) != 0;
        B8 is_emissive = (cmd->flags & R3D_MaterialFlag_Emissive) != 0;
        B8 is_normal_debug = (cmd->flags & R3D_MaterialFlag_NormalDebug) != 0;
        B8 is_lines = cmd->mesh->topology == R3D_Topology_Lines;
        // Line fragments are always unlit so lighting/normal never affects them.
        B8 force_unlit = is_unlit || is_lines;
        constants.params[0] = force_unlit ? 1.0f : 0.0f;
        constants.params[1] = has_texture ? 1.0f : 0.0f;
        constants.params[2] = (F32)point_light_count;
        constants.params[3] = is_linear_color ? 1.0f : 0.0f;

        constants.params2[0] = is_specular ? 1.0f : 0.0f;
        constants.params2[1] = is_emissive ? 1.0f : 0.0f;
        constants.params2[2] = is_normal_debug ? 1.0f : 0.0f;
        constants.params2[3] = 0.0f;

        B8 has_fog = dl->has_fog != 0;
        constants.fog_color[0] = dl->fog_color.r;
        constants.fog_color[1] = dl->fog_color.g;
        constants.fog_color[2] = dl->fog_color.b;
        constants.fog_color[3] = dl->fog_color.a;
        constants.fog_params[0] = has_fog ? (F32)dl->fog_mode : 0.0f;
        constants.fog_params[1] = dl->fog_start;
        constants.fog_params[2] = dl->fog_end;
        constants.fog_params[3] = dl->fog_density;

        if(!D3D11_DynamicBufferUpload(g_render.mesh3d_cb, &constants, sizeof(constants),
                                      "mesh3d CB", &draw_err))
        {
            break;
        }

        if(cmd->mesh != last_mesh)
        {
            ID3D11Buffer *vb = (ID3D11Buffer *)cmd->mesh->vb;
            ID3D11Buffer *ib = (ID3D11Buffer *)cmd->mesh->ib;
            D3D11_PRIMITIVE_TOPOLOGY primitive_topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
            if(is_lines)
            {
                primitive_topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
            }
            ID3D11DeviceContext_IASetVertexBuffers(g_render.context, 0, 1, &vb, &stride, &offset);
            ID3D11DeviceContext_IASetIndexBuffer(g_render.context, ib, DXGI_FORMAT_R16_UINT, 0);
            ID3D11DeviceContext_IASetPrimitiveTopology(g_render.context, primitive_topology);
            last_mesh = cmd->mesh;
        }

        B8 texture_changed = has_texture && cmd->texture != last_texture;
        if(texture_changed)
        {
            ID3D11ShaderResourceView *srv = (ID3D11ShaderResourceView *)cmd->texture->srv;
            ID3D11SamplerState *sampler = (ID3D11SamplerState *)cmd->texture->sampler;
            if(!sampler)
            {
                sampler = g_render.blit_sampler;
            }
            ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &srv);
            ID3D11DeviceContext_PSSetSamplers(g_render.context, 0, 1, &sampler);
            last_texture = cmd->texture;
        }

        B8 cull_none = is_lines || is_double_sided;
        ID3D11RasterizerState *rs_state = cull_none
                                              ? g_render.mesh3d_rs_state_double
                                              : g_render.mesh3d_rs_state;
        ID3D11DepthStencilState *ds_state = g_render.mesh3d_ds_state;
        if(!has_depth)
        {
            ds_state = g_render.ui_ds_state;
        }
        else if(is_transparent)
        {
            ds_state = g_render.mesh3d_ds_state_no_write;
        }
        ID3D11BlendState *blend_state = is_transparent ? g_render.alpha_blend : NULL;

        ID3D11DeviceContext_RSSetState(g_render.context, rs_state);
        ID3D11DeviceContext_OMSetDepthStencilState(g_render.context, ds_state, 0);
        ID3D11DeviceContext_OMSetBlendState(g_render.context, blend_state, blend_factor, 0xffffffff);

        ID3D11DeviceContext_DrawIndexed(g_render.context, cmd->mesh->index_count, 0, 0);
        g_render.render_metrics.draw_calls += 1;
        g_render.render_metrics.vertices += cmd->mesh->vertex_count;
    }

    g_render.render_metrics.commands += dl->cmd_count;

    if(!ErrorStatus_IsNone(&draw_err))
    {
        ErrorStatus_AddContext(&draw_err, "D3D11_Draw3DDrawList");
        ErrorStatus_Report(&draw_err);
    }

    Tele_PopFunc();
}

// Reads back the resolved internal target into a tight RGBA8 buffer in arena.
function B8
D3D11_ReadbackInternal(Arena *arena, U32 *out_w, U32 *out_h, U8 **out_rgba, ErrorStatus *err)
{
    Tele_PushFunc();

    B8 ok = false;
    ID3D11Texture2D *staging = NULL;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    D3D11_TEXTURE2D_DESC desc = {};
    B8 mapped_ok = false;

    if(out_w) *out_w = 0;
    if(out_h) *out_h = 0;
    if(out_rgba) *out_rgba = null;

    if(!arena || !out_w || !out_h || !out_rgba)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "D3D11_ReadbackInternal: invalid argument");
        goto cleanup;
    }

    B8 has_target = g_render.internal_texture != NULL &&
                    g_render.device != NULL &&
                    g_render.context != NULL;
    if(!has_target)
    {
        ErrorStatus_Set(err, ErrorCode_D3D11_CreateResource,
                        "D3D11_ReadbackInternal: internal render target unavailable");
        goto cleanup;
    }

    ID3D11Texture2D_GetDesc(g_render.internal_texture, &desc);
    U32 width = desc.Width;
    U32 height = desc.Height;
    if(width == 0 || height == 0)
    {
        ErrorStatus_Set(err, ErrorCode_D3D11_CreateResource,
                        "D3D11_ReadbackInternal: empty internal render target");
        goto cleanup;
    }

    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;

    HRESULT hr = ID3D11Device_CreateTexture2D(g_render.device, &desc, NULL, &staging);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_CreateResource, hr,
                               "CreateTexture2D(readback staging %ux%u) failed",
                               (unsigned)width, (unsigned)height);
        goto cleanup;
    }

    ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 0, NULL, NULL);
    ID3D11DeviceContext_CopyResource(g_render.context,
                                     (ID3D11Resource *)staging,
                                     (ID3D11Resource *)g_render.internal_texture);
    hr = ID3D11DeviceContext_Map(g_render.context, (ID3D11Resource *)staging,
                                 0, D3D11_MAP_READ, 0, &mapped);
    if(FAILED(hr))
    {
        ErrorStatus_SetHRESULT(err, ErrorCode_D3D11_Map, hr,
                               "Map(readback staging) failed");
        goto cleanup;
    }
    mapped_ok = true;

    USize tight_pitch = (USize)width * 4;
    U8 *pixels = PushArray(arena, U8, (USize)height * tight_pitch);
    for(U32 y = 0; y < height; y += 1)
    {
        Platform_MemCopy(pixels + (USize)y * tight_pitch,
                         (void *)((U8 *)mapped.pData + (USize)y * (USize)mapped.RowPitch),
                         tight_pitch);
    }

    *out_w = width;
    *out_h = height;
    *out_rgba = pixels;
    ok = true;

cleanup:
    if(mapped_ok)
    {
        ID3D11DeviceContext_Unmap(g_render.context, (ID3D11Resource *)staging, 0);
    }
    if(staging)
    {
        ID3D11Texture2D_Release(staging);
    }
    Tele_PopFunc();
    return ok;
}

// dumps the internal render target to a png file (F12 / auto screenshot).
function B8
D3D11_SaveScreenshot(char *path)
{
    Tele_PushFunc();

    B8 ok = false;
    B8 has_path = path != null && path[0] != '\0';
    if(!has_path)
    {
        Log_WriteF(LogLevel_Error, "[capture] screenshot path is empty");
    }
    else
    {
        Arena temp = Arena_Alloc(0, 0);
        U32 width = 0;
        U32 height = 0;
        U8 *rgba = null;
        ErrorStatus err = {};
        if(D3D11_ReadbackInternal(&temp, &width, &height, &rgba, &err))
        {
            int written = stbi_write_png(path, (int)width, (int)height, 4,
                                         rgba, (int)((USize)width * 4));
            if(written)
            {
                ok = true;
            }
            else
            {
                Log_WriteF(LogLevel_Error, "[capture] failed to encode PNG '%s'", path);
            }
        }
        else
        {
            ErrorStatus_AddContext(&err, "D3D11_SaveScreenshot");
            ErrorStatus_Report(&err);
        }
        Arena_Release(&temp);
    }

    Tele_PopFunc();
    return ok;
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

    if (g_render.context)
    {
        ID3D11DeviceContext_ClearState(g_render.context);
    }

    SAFE_RELEASE(g_render.mesh3d_rs_state_double, ID3D11RasterizerState);
    SAFE_RELEASE(g_render.mesh3d_rs_state, ID3D11RasterizerState);
    SAFE_RELEASE(g_render.mesh3d_ds_state_no_write, ID3D11DepthStencilState);
    SAFE_RELEASE(g_render.mesh3d_ds_state, ID3D11DepthStencilState);
    SAFE_RELEASE(g_render.mesh3d_cb, ID3D11Buffer);
    SAFE_RELEASE(g_render.mesh3d_layout, ID3D11InputLayout);
    SAFE_RELEASE(g_render.mesh3d_ps, ID3D11PixelShader);
    SAFE_RELEASE(g_render.mesh3d_vs, ID3D11VertexShader);
    SAFE_RELEASE(g_render.ui_ds_state, ID3D11DepthStencilState);
    SAFE_RELEASE(g_render.scissor_rs, ID3D11RasterizerState);
    SAFE_RELEASE(g_render.alpha_blend, ID3D11BlendState);
    SAFE_RELEASE(g_render.texture_vb, ID3D11Buffer);
    SAFE_RELEASE(g_render.texture_layout, ID3D11InputLayout);
    SAFE_RELEASE(g_render.texture_ps, ID3D11PixelShader);
    SAFE_RELEASE(g_render.texture_vs, ID3D11VertexShader);
    SAFE_RELEASE(g_render.blit_sampler, ID3D11SamplerState);
    SAFE_RELEASE(g_render.blit_ps, ID3D11PixelShader);
    SAFE_RELEASE(g_render.blit_vs, ID3D11VertexShader);
    SAFE_RELEASE(g_render.depth_dsv, ID3D11DepthStencilView);
    SAFE_RELEASE(g_render.depth_texture, ID3D11Texture2D);
    SAFE_RELEASE(g_render.internal_srv, ID3D11ShaderResourceView);
    SAFE_RELEASE(g_render.internal_rtv, ID3D11RenderTargetView);
    SAFE_RELEASE(g_render.msaa_texture, ID3D11Texture2D);
    SAFE_RELEASE(g_render.internal_texture, ID3D11Texture2D);
    SAFE_RELEASE(g_render.display_rtv, ID3D11RenderTargetView);
    SAFE_RELEASE(g_render.swap_chain, IDXGISwapChain);
    SAFE_RELEASE(g_render.context, ID3D11DeviceContext);
    SAFE_RELEASE(g_render.device, ID3D11Device);

#undef SAFE_RELEASE
}

// Draws the internal target, blits it stretched to the display and presents.
function void
D3D11_DrawAndPresent(R_DrawList *dl, R3D_DrawList *scene3d, B8 sync_present)
{
    // Background comes from the live UI palette: linear for the sRGB internal
    // target, sRGB-encoded for the UNORM display back buffer. A scene clear
    // color overrides only the internal target and arrives in sRGB, so it is
    // converted with the same transfer curve as the shader.
    float clear_color[4] = {Theme_BgLinear.r, Theme_BgLinear.g, Theme_BgLinear.b, 1.0f};
    B8 has_scene_clear = scene3d != NULL && scene3d->has_clear_color;
    if(has_scene_clear)
    {
        clear_color[0] = R3D_SrgbToLinear(scene3d->clear_color.r);
        clear_color[1] = R3D_SrgbToLinear(scene3d->clear_color.g);
        clear_color[2] = R3D_SrgbToLinear(scene3d->clear_color.b);
        clear_color[3] = scene3d->clear_color.a;
    }
    const float display_clear_color[4] = {Theme_Bg.r, Theme_Bg.g, Theme_Bg.b, 1.0f};
    D3D11_VIEWPORT internal_viewport = {};
    internal_viewport.Width = (float)g_render.render_width;
    internal_viewport.Height = (float)g_render.render_height;
    internal_viewport.MinDepth = 0.0f;
    internal_viewport.MaxDepth = 1.0f;

    ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 1, &g_render.internal_rtv, g_render.depth_dsv);
    ID3D11DeviceContext_RSSetViewports(g_render.context, 1, &internal_viewport);
    ID3D11DeviceContext_ClearRenderTargetView(g_render.context, g_render.internal_rtv, clear_color);
    if(g_render.depth_dsv)
    {
        ID3D11DeviceContext_ClearDepthStencilView(g_render.context, g_render.depth_dsv,
                                                   D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
                                                   1.0f, 0);
    }
    ID3D11DeviceContext_IASetPrimitiveTopology(g_render.context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    D3D11_FontSync(&g_font);
    D3D11_Draw3DDrawList(scene3d);

    // D3D11_DrawDrawList sets per-command scissor but assumes the full target
    // viewport; restore both after the 3D pass may have changed them.
    D3D11_RECT full_scissor = {};
    full_scissor.left = 0;
    full_scissor.top = 0;
    full_scissor.right = (LONG)g_render.render_width;
    full_scissor.bottom = (LONG)g_render.render_height;
    ID3D11DeviceContext_RSSetViewports(g_render.context, 1, &internal_viewport);
    ID3D11DeviceContext_RSSetScissorRects(g_render.context, 1, &full_scissor);

    D3D11_DrawDrawList(dl);

    // Unbind the render target before resolving and before using the resolved
    // texture as the blit source.
    ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 0, NULL, NULL);
    if(g_render.msaa_texture)
    {
        ID3D11DeviceContext_ResolveSubresource(g_render.context,
                                               (ID3D11Resource *)g_render.internal_texture, 0,
                                               (ID3D11Resource *)g_render.msaa_texture, 0,
                                               DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    }

    // Headless capture: the resolved internal target is the final image.
    if(g_render.headless)
    {
        return;
    }

    // A failed resize leaves no display target; skip the display pass instead
    // of binding null and presenting garbage.
    if(!g_render.display_rtv)
    {
        return;
    }

    ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &g_render.internal_srv);
    ID3D11DeviceContext_OMSetRenderTargets(g_render.context, 1, &g_render.display_rtv, NULL);

    D3D11_VIEWPORT display_viewport = {};
    display_viewport.Width = (float)g_render.display_width;
    display_viewport.Height = (float)g_render.display_height;
    display_viewport.MinDepth = 0.0f;
    display_viewport.MaxDepth = 1.0f;

    ID3D11DeviceContext_RSSetViewports(g_render.context, 1, &display_viewport);
    ID3D11DeviceContext_ClearRenderTargetView(g_render.context, g_render.display_rtv, display_clear_color);
    ID3D11DeviceContext_IASetInputLayout(g_render.context, NULL);
    ID3D11DeviceContext_IASetVertexBuffers(g_render.context, 0, 0, NULL, NULL, NULL);
    ID3D11DeviceContext_IASetIndexBuffer(g_render.context, NULL, DXGI_FORMAT_UNKNOWN, 0);
    ID3D11DeviceContext_VSSetShader(g_render.context, g_render.blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_render.context, g_render.blit_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(g_render.context, 0, 1, &g_render.blit_sampler);
    ID3D11DeviceContext_Draw(g_render.context, 3, 0);

    ID3D11ShaderResourceView *null_srv = NULL;
    ID3D11DeviceContext_PSSetShaderResources(g_render.context, 0, 1, &null_srv);

    Tele_PushScope("D3D.Present");
    // Event-triggered and live-resize frames present immediately (no vblank
    // wait); only continuous animations/telemetry capture keep vsync pacing.
    UINT sync_interval = (g_render.vsync && sync_present) ? 1 : 0;
    HRESULT present_hr = IDXGISwapChain_Present(g_render.swap_chain, sync_interval, 0);
    Tele_PopScope();

    if(FAILED(present_hr))
    {
        ErrorStatus present_err = {};
        if(present_hr == DXGI_ERROR_DEVICE_REMOVED || present_hr == DXGI_ERROR_DEVICE_RESET)
        {
            ErrorStatus_SetHRESULT(&present_err, ErrorCode_D3D11_DeviceLost, present_hr,
                                   "Present failed: device removed/reset");
            g_render.device_lost = true;
        }
        else
        {
            ErrorStatus_SetHRESULT(&present_err, ErrorCode_D3D11_Present, present_hr,
                                   "Present failed");
        }
        ErrorStatus_AddContext(&present_err, "D3D11_DrawAndPresent");
        ErrorStatus_Report(&present_err);
    }
}
