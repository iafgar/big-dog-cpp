// GLB loader tests: asset decode into R3D_MeshData, attributes/ranges and
// error paths. Uses the tree/elephant fixtures under assets/models.

#include "../code/big-dog-fw/base.h"
#define PLATFORM_CUSTOM_LOG
#include "../code/big-dog-fw/platform.h"
#include "../code/big-dog-fw/gltf.h"

#include <stdio.h>

static int g_checks = 0;
static int g_failures = 0;

function void
Platform_LogWrite(LogLevel level, String8 message)
{
    (void)level;
    (void)message;
}

function void
Platform_ErrorDialog(String8 title, String8 message)
{
    (void)title;
    (void)message;
}

#define Check(expr) \
    do { \
        g_checks += 1; \
        if(!(expr)) { \
            g_failures += 1; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        } \
    } while(false)

function B8
Near(F32 a, F32 b, F32 eps)
{
    return Abs(a - b) <= eps;
}

function void
CheckMeshBasics(const GLTF_Mesh *mesh)
{
    Check(mesh->data.vertices != null);
    Check(mesh->data.indices != null);
    Check(mesh->data.vertex_count > 0);
    Check(mesh->data.index_count > 0);
    Check((mesh->data.index_count % 3u) == 0u);
    Check(mesh->data.vertex_count <= 65535u);
    Check(Near(mesh->base_color.r, 1.0f, 0.0001f));
    Check(Near(mesh->base_color.g, 1.0f, 0.0001f));
    Check(Near(mesh->base_color.b, 1.0f, 0.0001f));
    Check(Near(mesh->base_color.a, 1.0f, 0.0001f));
    Check(!mesh->double_sided);
    Check(!mesh->unlit);
    Check(mesh->alpha_mode == GLTF_AlphaMode_Opaque);
    Check(Near(mesh->alpha_cutoff, 0.5f, 0.0001f));
    Check(!mesh->has_base_color_texture);
    Check(mesh->base_color_texcoord == 0);
    Check(mesh->base_color_image_bytes == null);
    Check(mesh->base_color_image_size == 0);
    Check(mesh->base_color_image_mime == null);
    Check(mesh->base_color_sampler.wrap_s == GLTF_WrapMode_Repeat);
    Check(mesh->base_color_sampler.wrap_t == GLTF_WrapMode_Repeat);
    Check(mesh->base_color_sampler.min_filter == GLTF_FilterMode_Undefined);
    Check(mesh->base_color_sampler.mag_filter == GLTF_FilterMode_Undefined);
    Check(!mesh->has_emissive);
    Check(Near(mesh->emissive.x, 0.0f, 0.0001f));
    Check(Near(mesh->emissive.y, 0.0f, 0.0001f));
    Check(Near(mesh->emissive.z, 0.0f, 0.0001f));

    for(U32 i = 0; i < mesh->data.index_count; i += 1)
    {
        if(mesh->data.indices[i] >= mesh->data.vertex_count)
        {
            Check(false);
            return;
        }
    }
    for(U32 i = 0; i < mesh->data.vertex_count; i += 1)
    {
        R3D_Vertex v = mesh->data.vertices[i];
        F32 nlen = Vec3F32_Length(V3(v.nx, v.ny, v.nz));
        Check(Near(nlen, 1.0f, 0.001f));
        Check(v.r >= 0.0f && v.r <= 1.0f);
        Check(v.g >= 0.0f && v.g <= 1.0f);
        Check(v.b >= 0.0f && v.b <= 1.0f);
        Check(Near(v.a, 1.0f, 0.0001f));
        Check(Near(v.u, 0.0f, 0.0001f));
        Check(Near(v.v, 0.0f, 0.0001f));
        if(g_failures > 20)
        {
            return;
        }
    }
}

function void
ComputeBounds(const R3D_MeshData *mesh, Vec3F32 *out_min, Vec3F32 *out_max)
{
    Vec3F32 mn = V3(1.0e9f, 1.0e9f, 1.0e9f);
    Vec3F32 mx = V3(-1.0e9f, -1.0e9f, -1.0e9f);
    for(U32 i = 0; i < mesh->vertex_count; i += 1)
    {
        R3D_Vertex v = mesh->vertices[i];
        if(v.x < mn.x) mn.x = v.x;
        if(v.y < mn.y) mn.y = v.y;
        if(v.z < mn.z) mn.z = v.z;
        if(v.x > mx.x) mx.x = v.x;
        if(v.y > mx.y) mx.y = v.y;
        if(v.z > mx.z) mx.z = v.z;
    }
    *out_min = mn;
    *out_max = mx;
}

static const U8 kTestImageBytes[12] = {
    0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 't', 'e', 's', 't'
};

function void
WriteU32LE(U8 *dst, U32 value)
{
    dst[0] = (U8)(value & 0xFFu);
    dst[1] = (U8)((value >> 8) & 0xFFu);
    dst[2] = (U8)((value >> 16) & 0xFFu);
    dst[3] = (U8)((value >> 24) & 0xFFu);
}

function U8 *
BuildSyntheticGlb(Arena *arena, const char *json, USize json_len,
                  const U8 *bin, USize bin_len, USize *out_size)
{
    USize json_padded = (json_len + 3) & ~(USize)3;
    USize bin_padded = (bin_len + 3) & ~(USize)3;
    USize total_size = 12 + 8 + json_padded + 8 + bin_padded;
    U8 *glb = PushArrayZero(arena, U8, total_size);

    WriteU32LE(glb + 0, 0x46546C67u); // "glTF"
    WriteU32LE(glb + 4, 2u);
    WriteU32LE(glb + 8, (U32)total_size);

    WriteU32LE(glb + 12, (U32)json_padded);
    WriteU32LE(glb + 16, 0x4E4F534Au); // "JSON"
    Platform_MemCopy(glb + 20, (void *)json, json_len);
    Platform_MemSet(glb + 20 + json_len, ' ', json_padded - json_len);

    U8 *bin_chunk = glb + 20 + json_padded;
    WriteU32LE(bin_chunk + 0, (U32)bin_padded);
    WriteU32LE(bin_chunk + 4, 0x004E4942u); // "BIN\0"
    Platform_MemCopy(bin_chunk + 8, (void *)bin, bin_len);
    Platform_MemSet(bin_chunk + 8 + bin_len, 0, bin_padded - bin_len);

    *out_size = total_size;
    return glb;
}

function void
TestTextureOptions(void)
{
    GLTF_SamplerInfo defaults = {};
    R_TextureOptions opt = GLTF_TextureOptions(&defaults);
    Check(opt.wrap_u == R_TextureWrap_Repeat);
    Check(opt.wrap_v == R_TextureWrap_Repeat);
    Check(opt.color_space == R_TextureColorSpace_Srgb);
    Check(opt.min_filter == R_TextureFilter_Linear);
    Check(opt.mag_filter == R_TextureFilter_Linear);
    Check(opt.mip_filter == R_TextureMipFilter_Linear);
    Check(opt.generate_mipmaps);
    Check(!opt.anisotropic);
    Check(opt.max_anisotropy == 0);

    // Null sampler behaves like the glTF defaults.
    R_TextureOptions null_opt = GLTF_TextureOptions(NULL);
    Check(null_opt.wrap_u == R_TextureWrap_Repeat);
    Check(null_opt.wrap_v == R_TextureWrap_Repeat);
    Check(null_opt.color_space == R_TextureColorSpace_Srgb);
    Check(null_opt.min_filter == R_TextureFilter_Linear);
    Check(null_opt.mag_filter == R_TextureFilter_Linear);
    Check(null_opt.mip_filter == R_TextureMipFilter_Linear);
    Check(null_opt.generate_mipmaps);
    Check(!null_opt.anisotropic);
    Check(null_opt.max_anisotropy == 0);

    GLTF_SamplerInfo wraps = {};
    wraps.wrap_s = GLTF_WrapMode_ClampToEdge;
    wraps.wrap_t = GLTF_WrapMode_MirroredRepeat;
    wraps.min_filter = GLTF_FilterMode_Linear;
    wraps.mag_filter = GLTF_FilterMode_Nearest;
    R_TextureOptions wrap_opt = GLTF_TextureOptions(&wraps);
    Check(wrap_opt.wrap_u == R_TextureWrap_Clamp);
    Check(wrap_opt.wrap_v == R_TextureWrap_Mirror);
    Check(wrap_opt.mag_filter == R_TextureFilter_Nearest);
    Check(wrap_opt.min_filter == R_TextureFilter_Linear);
    Check(wrap_opt.mip_filter == R_TextureMipFilter_Linear);
    Check(!wrap_opt.generate_mipmaps);
    Check(wrap_opt.color_space == R_TextureColorSpace_Srgb);
    Check(!wrap_opt.anisotropic);
    Check(wrap_opt.max_anisotropy == 0);

    wraps.wrap_s = GLTF_WrapMode_Repeat;
    wraps.wrap_t = GLTF_WrapMode_ClampToEdge;
    R_TextureOptions wrap_opt2 = GLTF_TextureOptions(&wraps);
    Check(wrap_opt2.wrap_u == R_TextureWrap_Repeat);
    Check(wrap_opt2.wrap_v == R_TextureWrap_Clamp);

    struct MinFilterCase
    {
        GLTF_FilterMode mode;
        R_TextureFilter min_filter;
        R_TextureMipFilter mip_filter;
        B8 mips;
    };
    MinFilterCase min_cases[] = {
        {GLTF_FilterMode_Undefined, R_TextureFilter_Linear, R_TextureMipFilter_Linear, true},
        {GLTF_FilterMode_Nearest, R_TextureFilter_Nearest, R_TextureMipFilter_Linear, false},
        {GLTF_FilterMode_Linear, R_TextureFilter_Linear, R_TextureMipFilter_Linear, false},
        {GLTF_FilterMode_NearestMipmapNearest, R_TextureFilter_Nearest, R_TextureMipFilter_Nearest, true},
        {GLTF_FilterMode_LinearMipmapNearest, R_TextureFilter_Linear, R_TextureMipFilter_Nearest, true},
        {GLTF_FilterMode_NearestMipmapLinear, R_TextureFilter_Nearest, R_TextureMipFilter_Linear, true},
        {GLTF_FilterMode_LinearMipmapLinear, R_TextureFilter_Linear, R_TextureMipFilter_Linear, true},
    };
    for(U32 i = 0; i < ArrayCount(min_cases); i += 1)
    {
        GLTF_SamplerInfo sampler = {};
        sampler.min_filter = min_cases[i].mode;
        R_TextureOptions min_opt = GLTF_TextureOptions(&sampler);
        Check(min_opt.min_filter == min_cases[i].min_filter);
        Check(min_opt.mip_filter == min_cases[i].mip_filter);
        Check(min_opt.generate_mipmaps == min_cases[i].mips);
        Check(min_opt.mag_filter == R_TextureFilter_Linear);
        Check(min_opt.color_space == R_TextureColorSpace_Srgb);
        Check(!min_opt.anisotropic);
        Check(min_opt.max_anisotropy == 0);
    }

    GLTF_SamplerInfo mag = {};
    mag.mag_filter = GLTF_FilterMode_Nearest;
    Check(GLTF_TextureOptions(&mag).mag_filter == R_TextureFilter_Nearest);
    mag.mag_filter = GLTF_FilterMode_Linear;
    Check(GLTF_TextureOptions(&mag).mag_filter == R_TextureFilter_Linear);
    mag.mag_filter = GLTF_FilterMode_Undefined;
    Check(GLTF_TextureOptions(&mag).mag_filter == R_TextureFilter_Linear);
    mag.mag_filter = GLTF_FilterMode_LinearMipmapLinear;
    Check(GLTF_TextureOptions(&mag).mag_filter == R_TextureFilter_Linear);
}

function void
TestMaterialTexture(Arena *arena)
{
    static const char kJson[] =
        "{"
        "\"asset\":{\"version\":\"2.0\"},"
        "\"extensionsUsed\":[\"KHR_materials_unlit\",\"KHR_materials_emissive_strength\"],"
        "\"buffers\":[{\"byteLength\":128}],"
        "\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":108,\"byteLength\":6,\"target\":34963},"
        "{\"buffer\":0,\"byteOffset\":116,\"byteLength\":12}"
        "],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
        "\"min\":[0,0,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":3,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}"
        "],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"COLOR_0\":2},"
        "\"indices\":3,\"material\":0},"
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"COLOR_0\":2},"
        "\"indices\":3,\"material\":1},"
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"COLOR_0\":2},"
        "\"indices\":3,\"material\":2}"
        "]}],"
        "\"materials\":["
        "{\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.25,0.5,0.75,0.5],"
        "\"baseColorTexture\":{\"index\":0,\"texCoord\":0}"
        "},"
        "\"emissiveFactor\":[0.25,0.5,0.75],"
        "\"alphaMode\":\"MASK\",\"alphaCutoff\":0.25,\"doubleSided\":true,"
        "\"extensions\":{\"KHR_materials_unlit\":{},"
        "\"KHR_materials_emissive_strength\":{\"emissiveStrength\":2.0}}},"
        "{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1]},"
        "\"alphaMode\":\"BLEND\"},"
        "{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.5,0.5,0.5,1]},"
        "\"emissiveFactor\":[0.1,0.2,0.3]}"
        "],"
        "\"textures\":[{\"source\":0,\"sampler\":0}],"
        "\"images\":[{\"bufferView\":4,\"mimeType\":\"image/png\"}],"
        "\"samplers\":[{\"wrapS\":10497,\"wrapT\":33071,"
        "\"magFilter\":9729,\"minFilter\":9987}]"
        "}";

    U8 bin[128] = {};
    F32 positions[9] = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f
    };
    F32 normals[9] = {
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f
    };
    F32 colors[9] = {
        0.25f, 0.5f, 0.75f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f
    };
    U16 indices[3] = {0, 1, 2};

    Platform_MemCopy(bin + 0, positions, sizeof(positions));
    Platform_MemCopy(bin + 36, normals, sizeof(normals));
    Platform_MemCopy(bin + 72, colors, sizeof(colors));
    Platform_MemCopy(bin + 108, indices, sizeof(indices));
    Platform_MemCopy(bin + 116, (void *)kTestImageBytes, sizeof(kTestImageBytes));

    USize glb_size = 0;
    U8 *glb = BuildSyntheticGlb(arena, kJson, sizeof(kJson) - 1,
                                bin, sizeof(bin), &glb_size);

    GLTF_Model model = {};
    ErrorStatus err = {};
    Check(GLTF_LoadFromMemory(arena, glb, glb_size, &model, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(model.mesh_count == 3);
    if(model.mesh_count != 3)
    {
        return;
    }

    const GLTF_Mesh *textured = &model.meshes[0];
    Check(textured->data.vertices != null);
    Check(textured->data.indices != null);
    Check(textured->data.vertex_count == 3);
    Check(textured->data.index_count == 3);
    Check(!textured->skinned);
    Check(textured->double_sided);
    Check(textured->unlit);
    Check(textured->alpha_mode == GLTF_AlphaMode_Mask);
    Check(Near(textured->alpha_cutoff, 0.25f, 0.0001f));
    Check(Near(textured->base_color.r, 0.25f, 0.0001f));
    Check(Near(textured->base_color.g, 0.5f, 0.0001f));
    Check(Near(textured->base_color.b, 0.75f, 0.0001f));
    Check(Near(textured->base_color.a, 0.5f, 0.0001f));

    Check(textured->has_emissive);
    Check(Near(textured->emissive.x, 0.5f, 0.0001f));
    Check(Near(textured->emissive.y, 1.0f, 0.0001f));
    Check(Near(textured->emissive.z, 1.5f, 0.0001f));
    Check(textured->has_base_color_texture);
    Check(textured->base_color_texcoord == 0);
    Check(textured->base_color_image_bytes != null);
    Check(textured->base_color_image_size == sizeof(kTestImageBytes));
    B8 image_size_matches = textured->base_color_image_bytes != null &&
                            textured->base_color_image_size == sizeof(kTestImageBytes);
    B8 image_bytes_match = image_size_matches;
    if(image_bytes_match)
    {
        for(USize i = 0; i < sizeof(kTestImageBytes); i += 1)
        {
            if(textured->base_color_image_bytes[i] != kTestImageBytes[i])
            {
                image_bytes_match = false;
                break;
            }
        }
    }
    Check(image_bytes_match);

    Check(textured->base_color_image_mime != null);
    B8 mime_matches = false;
    if(textured->base_color_image_mime != null)
    {
        String8 mime = String8_FromCString(textured->base_color_image_mime);
        mime_matches = String8_Equal(mime, S("image/png"));
    }
    Check(mime_matches);
    Check(textured->base_color_sampler.wrap_s == GLTF_WrapMode_Repeat);
    Check(textured->base_color_sampler.wrap_t == GLTF_WrapMode_ClampToEdge);
    Check(textured->base_color_sampler.mag_filter == GLTF_FilterMode_Linear);
    Check(textured->base_color_sampler.min_filter == GLTF_FilterMode_LinearMipmapLinear);

    R_TextureOptions textured_options = GLTF_TextureOptions(&textured->base_color_sampler);
    Check(textured_options.wrap_u == R_TextureWrap_Repeat);
    Check(textured_options.wrap_v == R_TextureWrap_Clamp);
    Check(textured_options.mag_filter == R_TextureFilter_Linear);
    Check(textured_options.min_filter == R_TextureFilter_Linear);
    Check(textured_options.mip_filter == R_TextureMipFilter_Linear);
    Check(textured_options.generate_mipmaps);
    Check(textured_options.color_space == R_TextureColorSpace_Srgb);
    Check(!textured_options.anisotropic);

    B8 can_check_vertices = textured->data.vertices != null &&
                            textured->data.indices != null &&
                            textured->data.vertex_count == 3 &&
                            textured->data.index_count == 3;
    if(can_check_vertices)
    {
        const R3D_Vertex *v0 = &textured->data.vertices[0];
        Check(Near(v0->x, 0.0f, 0.0001f));
        Check(Near(v0->y, 0.0f, 0.0001f));
        Check(Near(v0->z, 0.0f, 0.0001f));
        Check(Near(v0->nx, 0.0f, 0.0001f));
        Check(Near(v0->ny, 0.0f, 0.0001f));
        Check(Near(v0->nz, 1.0f, 0.0001f));
        Check(Near(v0->u, 0.0f, 0.0001f));
        Check(Near(v0->v, 0.0f, 0.0001f));
        Check(Near(v0->r, 0.25f, 0.0001f));
        Check(Near(v0->g, 0.5f, 0.0001f));
        Check(Near(v0->b, 0.75f, 0.0001f));
        Check(Near(v0->a, 1.0f, 0.0001f));

        const R3D_Vertex *v1 = &textured->data.vertices[1];
        Check(Near(v1->x, 1.0f, 0.0001f));
        Check(Near(v1->y, 0.0f, 0.0001f));
        Check(Near(v1->r, 1.0f, 0.0001f));
        Check(Near(v1->g, 0.0f, 0.0001f));

        Check(textured->data.indices[0] == 0);
        Check(textured->data.indices[1] == 1);
        Check(textured->data.indices[2] == 2);
    }

    const GLTF_Mesh *plain = &model.meshes[1];
    Check(plain->data.vertex_count == 3);
    Check(plain->data.index_count == 3);
    Check(!plain->skinned);
    Check(!plain->double_sided);
    Check(!plain->unlit);
    Check(plain->alpha_mode == GLTF_AlphaMode_Blend);
    Check(Near(plain->alpha_cutoff, 0.5f, 0.0001f));
    Check(Near(plain->base_color.r, 1.0f, 0.0001f));
    Check(Near(plain->base_color.g, 0.0f, 0.0001f));
    Check(Near(plain->base_color.b, 0.0f, 0.0001f));
    Check(Near(plain->base_color.a, 1.0f, 0.0001f));
    Check(!plain->has_base_color_texture);
    Check(plain->base_color_texcoord == 0);
    Check(plain->base_color_image_bytes == null);
    Check(plain->base_color_image_size == 0);
    Check(plain->base_color_image_mime == null);
    Check(plain->base_color_sampler.wrap_s == GLTF_WrapMode_Repeat);
    Check(plain->base_color_sampler.wrap_t == GLTF_WrapMode_Repeat);
    Check(plain->base_color_sampler.min_filter == GLTF_FilterMode_Undefined);
    Check(plain->base_color_sampler.mag_filter == GLTF_FilterMode_Undefined);
    Check(!plain->has_emissive);
    Check(Near(plain->emissive.x, 0.0f, 0.0001f));
    Check(Near(plain->emissive.y, 0.0f, 0.0001f));
    Check(Near(plain->emissive.z, 0.0f, 0.0001f));

    // Emissive without KHR_materials_emissive_strength uses strength 1.
    const GLTF_Mesh *emissive_only = &model.meshes[2];
    Check(emissive_only->data.vertex_count == 3);
    Check(emissive_only->data.index_count == 3);
    Check(emissive_only->has_emissive);
    Check(Near(emissive_only->emissive.x, 0.1f, 0.0001f));
    Check(Near(emissive_only->emissive.y, 0.2f, 0.0001f));
    Check(Near(emissive_only->emissive.z, 0.3f, 0.0001f));
}

function void
TestErrors(Arena *arena)
{
    GLTF_Model model = {};
    ErrorStatus err = {};

    Check(!GLTF_LoadFromMemory(null, null, 0, &model, &err));
    Check(err.code == ErrorCode_InvalidArgument);
    Check(model.meshes == null && model.mesh_count == 0);

    err = {};
    U8 garbage[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    Check(!GLTF_LoadFromMemory(arena, garbage, sizeof(garbage), &model, &err));
    Check(err.code == ErrorCode_GLTF_Parse);
    Check(model.meshes == null && model.mesh_count == 0);

    err = {};
    Check(!GLTF_LoadFile(arena, S("assets\\models\\does_not_exist.glb"), &model, &err));
    Check(err.code == ErrorCode_Platform_FileNotFound);
}

function void
TestSyntheticSkin(Arena *arena)
{
    static const char kSkinJson[] =
        "{"
        "\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"byteLength\":204}],"
        "\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":12,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":84,\"byteLength\":48,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":132,\"byteLength\":6,\"target\":34963},"
        "{\"buffer\":0,\"byteOffset\":140,\"byteLength\":64}"
        "],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
        "\"min\":[0,0,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5121,\"count\":3,\"type\":\"VEC4\"},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
        "{\"bufferView\":4,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},"
        "{\"bufferView\":5,\"componentType\":5126,\"count\":1,\"type\":\"MAT4\"}"
        "],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"JOINTS_0\":2,\"WEIGHTS_0\":3},"
        "\"indices\":4}"
        "]}],"
        "\"skins\":[{\"joints\":[1],\"inverseBindMatrices\":5}],"
        "\"nodes\":[{\"mesh\":0,\"skin\":0},{\"name\":\"joint\"}],"
        "\"scenes\":[{\"nodes\":[0,1]}]"
        "}";

    static const char kMissingWeightsJson[] =
        "{"
        "\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"byteLength\":204}],"
        "\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":12,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":84,\"byteLength\":48,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":132,\"byteLength\":6,\"target\":34963},"
        "{\"buffer\":0,\"byteOffset\":140,\"byteLength\":64}"
        "],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
        "\"min\":[0,0,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5121,\"count\":3,\"type\":\"VEC4\"},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
        "{\"bufferView\":4,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},"
        "{\"bufferView\":5,\"componentType\":5126,\"count\":1,\"type\":\"MAT4\"}"
        "],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"JOINTS_0\":2},"
        "\"indices\":4}"
        "]}],"
        "\"skins\":[{\"joints\":[1],\"inverseBindMatrices\":5}],"
        "\"nodes\":[{\"mesh\":0,\"skin\":0},{\"name\":\"joint\"}],"
        "\"scenes\":[{\"nodes\":[0,1]}]"
        "}";

    U8 bin[204] = {};
    F32 positions[9] = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
    };
    F32 normals[9] = {
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
    };
    U8 joints_bytes[12] = {};
    F32 weights[12] = {
        1.0f, 3.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 2.0f,
        1.0f, 1.0f, 1.0f, 1.0f,
    };
    U16 indices[3] = {0, 1, 2};
    F32 ibm[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    Platform_MemCopy(bin + 0, positions, sizeof(positions));
    Platform_MemCopy(bin + 36, normals, sizeof(normals));
    Platform_MemCopy(bin + 72, joints_bytes, sizeof(joints_bytes));
    Platform_MemCopy(bin + 84, weights, sizeof(weights));
    Platform_MemCopy(bin + 132, indices, sizeof(indices));
    Platform_MemCopy(bin + 140, ibm, sizeof(ibm));

    USize glb_size = 0;
    U8 *glb = BuildSyntheticGlb(arena, kSkinJson, sizeof(kSkinJson) - 1,
                                bin, sizeof(bin), &glb_size);
    GLTF_Model model = {};
    ErrorStatus err = {};
    Check(GLTF_LoadFromMemory(arena, glb, glb_size, &model, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(model.mesh_count == 1);
    Check(model.node_count == 2);
    Check(model.skin_count == 1);
    Check(model.animation_count == 0);

    B8 model_ok = model.mesh_count == 1 && model.skin_count == 1 &&
                  model.skins != null && model.nodes != null;
    if(!model_ok)
    {
        return;
    }

    const GLTF_Mesh *mesh = &model.meshes[0];
    const GLTF_Skin *skin = &model.skins[0];
    Check(mesh->skinned);
    Check(mesh->skin_index == 0);
    Check(mesh->skin_vertices != null);
    Check(skin->joint_count == 1);
    Check(skin->joints != null && skin->joints[0] == 1);
    Check(skin->inverse_bind_matrices != null);
    if(skin->inverse_bind_matrices != null)
    {
        Check(Near(skin->inverse_bind_matrices[0].m[0], 1.0f, 0.0001f));
        Check(Near(skin->inverse_bind_matrices[0].m[5], 1.0f, 0.0001f));
        Check(Near(skin->inverse_bind_matrices[0].m[10], 1.0f, 0.0001f));
        Check(Near(skin->inverse_bind_matrices[0].m[15], 1.0f, 0.0001f));
    }
    Check(model.nodes[0].parent == -1);
    Check(model.nodes[1].parent == -1);

    if(mesh->skin_vertices != null && mesh->data.vertex_count == 3)
    {
        const GLTF_VertexSkin *v0 = &mesh->skin_vertices[0];
        Check(v0->joints[0] == 0 && v0->joints[1] == 0);
        Check(Near(v0->weights[0], 0.25f, 0.0001f));
        Check(Near(v0->weights[1], 0.75f, 0.0001f));
        Check(Near(v0->weights[2], 0.0f, 0.0001f));
        Check(Near(v0->weights[3], 0.0f, 0.0001f));

        const GLTF_VertexSkin *v1 = &mesh->skin_vertices[1];
        Check(Near(v1->weights[0], 0.0f, 0.0001f));
        Check(Near(v1->weights[1], 0.0f, 0.0001f));
        Check(Near(v1->weights[2], 0.0f, 0.0001f));
        Check(Near(v1->weights[3], 1.0f, 0.0001f));

        const GLTF_VertexSkin *v2 = &mesh->skin_vertices[2];
        for(U32 ki = 0; ki < GLTF_SKIN_MAX_INFLUENCES; ki += 1)
        {
            Check(Near(v2->weights[ki], 0.25f, 0.0001f));
        }
    }

    // Out-of-range joint index in JOINTS_0 must fail as InvalidData.
    U8 bad_bin[sizeof(bin)];
    Platform_MemCopy(bad_bin, bin, sizeof(bin));
    bad_bin[72] = 2; // vertex 0, joint slot 0 = 2 >= joint_count (1)
    USize bad_glb_size = 0;
    U8 *bad_glb = BuildSyntheticGlb(arena, kSkinJson, sizeof(kSkinJson) - 1,
                                    bad_bin, sizeof(bad_bin), &bad_glb_size);
    GLTF_Model bad_model = {};
    err = {};
    Check(!GLTF_LoadFromMemory(arena, bad_glb, bad_glb_size, &bad_model, &err));
    Check(err.code == ErrorCode_GLTF_InvalidData);
    Check(bad_model.mesh_count == 0 && bad_model.meshes == null);
    Check(bad_model.node_count == 0 && bad_model.nodes == null);
    Check(bad_model.skin_count == 0 && bad_model.skins == null);
    Check(bad_model.animation_count == 0 && bad_model.animations == null);

    // Missing WEIGHTS_0 must fail as InvalidData.
    USize missing_glb_size = 0;
    U8 *missing_glb = BuildSyntheticGlb(arena, kMissingWeightsJson,
                                        sizeof(kMissingWeightsJson) - 1,
                                        bin, sizeof(bin), &missing_glb_size);
    GLTF_Model missing_model = {};
    err = {};
    Check(!GLTF_LoadFromMemory(arena, missing_glb, missing_glb_size, &missing_model, &err));
    Check(err.code == ErrorCode_GLTF_InvalidData);
    Check(missing_model.mesh_count == 0 && missing_model.meshes == null);
}

function void
TestTree(Arena *arena)
{
    GLTF_Model model = {};
    ErrorStatus err = {};
    Check(GLTF_LoadFile(arena, S("assets\\models\\tree.glb"), &model, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(model.mesh_count == 1);
    if(model.mesh_count != 1)
    {
        return;
    }

    const GLTF_Mesh *mesh = &model.meshes[0];
    CheckMeshBasics(mesh);
    Check(!mesh->skinned);
    Check(mesh->skin_vertices == null);
    Check(mesh->skin_index == 0);
    Check(model.skin_count == 0);
    Check(model.animation_count == 0);
    Check(mesh->data.vertex_count == 3046);
    Check(mesh->data.index_count == 3222);

    Vec3F32 mn = {}, mx = {};
    ComputeBounds(&mesh->data, &mn, &mx);
    Check(Near(mn.x, -2.6469705f, 0.001f));
    Check(Near(mx.x, 2.6218650f, 0.001f));
    Check(Near(mn.y, -0.0324437f, 0.001f));
    Check(Near(mx.y, 5.9299998f, 0.001f));
    Check(Near(mn.z, -2.0963328f, 0.001f));
    Check(Near(mx.z, 2.0903513f, 0.001f));
}

function void
TestElephant(Arena *arena)
{
    GLTF_Model model = {};
    ErrorStatus err = {};
    Check(GLTF_LoadFile(arena, S("assets\\models\\elephant.glb"), &model, &err));
    Check(ErrorStatus_IsNone(&err));
    Check(model.mesh_count == 1);
    if(model.mesh_count != 1)
    {
        return;
    }

    const GLTF_Mesh *mesh = &model.meshes[0];
    CheckMeshBasics(mesh);
    Check(mesh->skinned);
    Check(mesh->skin_index == 0);
    Check(mesh->skin_vertices != null);
    Check(mesh->data.vertex_count == 3426);
    Check(mesh->data.index_count == 4542);

    Check(model.node_count == 28);
    Check(model.nodes != null);
    if(model.nodes != null)
    {
        for(U32 ni = 0; ni < model.node_count; ni += 1)
        {
            S32 parent = model.nodes[ni].parent;
            B8 parent_ok = parent == -1 || (parent >= 0 && (U32)parent < model.node_count);
            Check(parent_ok);
        }
    }

    Check(model.skin_count == 1);
    Check(model.skins != null);
    if(model.skins != null && model.skin_count == 1)
    {
        const GLTF_Skin *skin = &model.skins[0];
        Check(skin->joint_count == 26);
        Check(skin->joints != null);
        Check(skin->inverse_bind_matrices != null);
        for(U32 ji = 0; ji < skin->joint_count && skin->joints != null; ji += 1)
        {
            Check(skin->joints[ji] < model.node_count);
            if(skin->inverse_bind_matrices != null)
            {
                Mat4F32 ibm = skin->inverse_bind_matrices[ji];
                for(U32 mi = 0; mi < 16; mi += 1)
                {
                    F32 value = ibm.m[mi];
                    Check(value == value && value > -1000.0f && value < 1000.0f);
                }
            }
        }
    }

    B8 has_skin_vertices = mesh->skin_vertices != null &&
                           model.skin_count == 1 && model.skins[0].joints != null;
    if(has_skin_vertices)
    {
        U32 joint_count = model.skins[0].joint_count;
        for(U32 vi = 0; vi < mesh->data.vertex_count; vi += 1)
        {
            const GLTF_VertexSkin *sv = &mesh->skin_vertices[vi];
            F32 sum = 0.0f;
            for(U32 ki = 0; ki < GLTF_SKIN_MAX_INFLUENCES; ki += 1)
            {
                Check(sv->joints[ki] < joint_count);
                Check(sv->weights[ki] >= 0.0f);
                sum += sv->weights[ki];
            }
            Check(Near(sum, 1.0f, 0.0001f));
            if(g_failures > 30)
            {
                return;
            }
        }
    }

    Check(model.animations != null);
    Check(model.animation_count == 1);
    if(model.animations != null && model.animation_count == 1)
    {
        const GLTF_Animation *anim = &model.animations[0];
        Check(anim->name != null);
        if(anim->name != null)
        {
            Check(String8_Equal(String8_FromCString(anim->name), S("Walk")));
        }
        Check(Near(anim->duration, 1.0f, 0.01f));
        Check(anim->channel_count == 78);
        Check(anim->sampler_count == 78);
        Check(anim->channels != null);
        Check(anim->samplers != null);
        Check(GLTF_FindAnimation(&model, S("Walk")) == 0);
        Check(GLTF_FindAnimation(&model, S("Missing")) == -1);
        for(U32 si = 0; si < anim->sampler_count && anim->samplers != null; si += 1)
        {
            const GLTF_AnimationSampler *sampler = &anim->samplers[si];
            Check(sampler->interpolation == GLTF_AnimationInterpolation_Linear);
            Check(sampler->key_count == 25);
            Check(sampler->times != null);
            Check(sampler->values != null);
            Check(sampler->components == 3 || sampler->components == 4);
            if(sampler->times != null && sampler->key_count == 25)
            {
                Check(Near(sampler->times[0], 0.0f, 0.0001f));
                Check(Near(sampler->times[24], 1.0f, 0.001f));
                for(U32 ki = 1; ki < sampler->key_count; ki += 1)
                {
                    Check(sampler->times[ki] >= sampler->times[ki - 1]);
                }
            }
            if(sampler->values != null && sampler->key_count > 1)
            {
                U32 last = sampler->key_count - 1u;
                for(U32 ci = 0; ci < sampler->components; ci += 1)
                {
                    F32 first_value = sampler->values[ci];
                    F32 last_value = sampler->values[last * sampler->components + ci];
                    Check(Near(first_value, last_value, 0.0001f));
                }
            }
            if(g_failures > 30)
            {
                return;
            }
        }
        for(U32 ci = 0; ci < anim->channel_count && anim->channels != null; ci += 1)
        {
            const GLTF_AnimationChannel *channel = &anim->channels[ci];
            Check(channel->node < model.node_count);
            Check(channel->sampler < anim->sampler_count);
            B8 path_and_sampler_valid = anim->samplers != null &&
                                        channel->sampler < anim->sampler_count;
            if(path_and_sampler_valid)
            {
                U32 expected = channel->path == GLTF_AnimationPath_Rotation ? 4u : 3u;
                Check(anim->samplers[channel->sampler].components == expected);
            }
            B8 has_matrix_node = model.nodes != null &&
                                 channel->node < model.node_count &&
                                 model.nodes[channel->node].has_matrix;
            Check(!has_matrix_node);
        }
    }

    Vec3F32 mn = {}, mx = {};
    ComputeBounds(&mesh->data, &mn, &mx);
    Check(Near(mn.x, -1.1336f, 0.001f));
    Check(Near(mx.x, 1.1336f, 0.001f));
    Check(Near(mn.y, 0.0f, 0.001f));
    Check(Near(mx.y, 2.215f, 0.001f));
    Check(Near(mn.z, -1.3823044f, 0.001f));
    Check(Near(mx.z, 2.2151794f, 0.001f));

    // Bind pose is static standing pose; vertex colors are linear and include
    // very dark eyes, so some channel must be below 0.05.
    F32 min_channel = 1.0f;
    F32 max_channel = 0.0f;
    for(U32 i = 0; i < mesh->data.vertex_count; i += 1)
    {
        R3D_Vertex v = mesh->data.vertices[i];
        if(v.r < min_channel) min_channel = v.r;
        if(v.g < min_channel) min_channel = v.g;
        if(v.b < min_channel) min_channel = v.b;
        if(v.r > max_channel) max_channel = v.r;
        if(v.g > max_channel) max_channel = v.g;
        if(v.b > max_channel) max_channel = v.b;
    }
    Check(min_channel < 0.05f);
    Check(max_channel > 0.5f);
}

int main(void)
{
    Arena arena = Arena_Alloc(Mebibyte(16), 8);

    TestErrors(&arena);
    TestTree(&arena);
    TestElephant(&arena);
    TestTextureOptions();
    TestMaterialTexture(&arena);
    TestSyntheticSkin(&arena);

    Arena_Release(&arena);

    if(g_failures != 0)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
