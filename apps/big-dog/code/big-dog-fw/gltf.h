#pragma once

// Minimal GLB/glTF static mesh loader on top of cgltf. Converts triangle
// primitives into R3D_MeshData (pos3 + normal3 + uv2 + color4, U16 indices)
// and keeps per-primitive material metadata: linear baseColorFactor, alpha
// mode/cutoff, doubleSided, KHR_materials_unlit and the embedded baseColor
// texture bytes plus sampler/texcoord metadata. Also extracts the flat node
// table, skins (joints + inverse bind matrices), skin vertex data and linear/
// step TRS animations, plus a tiny CPU pose evaluator and CPU skinning helper
// (used by the demo's elephant Walk). Images are not decoded and no GPU
// resources are created here; morph targets, cubic spline interpolation,
// multiple joint/weight sets and free-form scene graphs are not supported.
// Non-skinned mesh node world transforms are flattened into vertex data at
// load time (skinned mesh node transforms are ignored per glTF spec).

#include "base.h"
#include "platform.h"
#include "render3d.h"
#include "texture.h"

#ifndef CGLTF_IMPLEMENTATION
#define CGLTF_IMPLEMENTATION
#endif
#include "deps/cgltf/cgltf.h"
#undef CGLTF_IMPLEMENTATION

typedef enum GLTF_AlphaMode
{
    GLTF_AlphaMode_Opaque = 0,
    GLTF_AlphaMode_Mask = 1,
    GLTF_AlphaMode_Blend = 2,
} GLTF_AlphaMode;

typedef enum GLTF_WrapMode
{
    GLTF_WrapMode_Repeat = 0,
    GLTF_WrapMode_ClampToEdge = 1,
    GLTF_WrapMode_MirroredRepeat = 2,
} GLTF_WrapMode;

typedef enum GLTF_FilterMode
{
    GLTF_FilterMode_Undefined = 0, // glTF omitted the filter; backend chooses
    GLTF_FilterMode_Nearest = 1,
    GLTF_FilterMode_Linear = 2,
    GLTF_FilterMode_NearestMipmapNearest = 3,
    GLTF_FilterMode_LinearMipmapNearest = 4,
    GLTF_FilterMode_NearestMipmapLinear = 5,
    GLTF_FilterMode_LinearMipmapLinear = 6,
} GLTF_FilterMode;

typedef struct GLTF_SamplerInfo
{
    GLTF_WrapMode wrap_s;      // U coordinate; glTF default repeat
    GLTF_WrapMode wrap_t;      // V coordinate; glTF default repeat
    GLTF_FilterMode min_filter;
    GLTF_FilterMode mag_filter;
} GLTF_SamplerInfo;

#define GLTF_SKIN_MAX_INFLUENCES 4u

// Flat node table entry. `parent` is -1 for roots (loader output; zero-init
// is not a valid parent but PoseAlloc/Evaluate handle invalid/cyclic parents
// safely). rest_local is the node's local matrix (matrix or TRS as authored).
typedef struct GLTF_Node
{
    S32 parent;
    Vec3F32 translation;
    QuatF32 rotation;
    Vec3F32 scale;
    Mat4F32 rest_local;
    B8 has_matrix;
} GLTF_Node;

// joints[] maps skin joint slots -> GLTF_Model.nodes indices. IBM matches the
// joint slot order; missing inverse bind matrices default to identity.
typedef struct GLTF_Skin
{
    U32 *joints;
    U32 joint_count;
    Mat4F32 *inverse_bind_matrices;
} GLTF_Skin;

typedef struct GLTF_VertexSkin
{
    U16 joints[GLTF_SKIN_MAX_INFLUENCES];
    F32 weights[GLTF_SKIN_MAX_INFLUENCES];
} GLTF_VertexSkin;

typedef enum GLTF_AnimationInterpolation
{
    GLTF_AnimationInterpolation_Linear = 0,
    GLTF_AnimationInterpolation_Step = 1,
} GLTF_AnimationInterpolation;

typedef enum GLTF_AnimationPath
{
    GLTF_AnimationPath_Translation = 0,
    GLTF_AnimationPath_Rotation = 1,
    GLTF_AnimationPath_Scale = 2,
} GLTF_AnimationPath;

typedef struct GLTF_AnimationSampler
{
    GLTF_AnimationInterpolation interpolation;
    U32 key_count;
    F32 *times;
    F32 *values; // key_count * components floats (T/S = 3, R = 4)
    U32 components;
} GLTF_AnimationSampler;

typedef struct GLTF_AnimationChannel
{
    U32 node;
    U32 sampler;
    GLTF_AnimationPath path;
} GLTF_AnimationChannel;

typedef struct GLTF_Animation
{
    const char *name; // arena-owned NUL-terminated name, or null
    GLTF_AnimationChannel *channels;
    U32 channel_count;
    GLTF_AnimationSampler *samplers;
    U32 sampler_count;
    F32 duration; // max key time across samplers
} GLTF_Animation;

// Pose buffers allocated from an arena for animation evaluation + skinning.
typedef struct GLTF_Pose
{
    U32 node_count;
    U32 *order; // parents before children
    Vec3F32 *translation;
    QuatF32 *rotation;
    Vec3F32 *scale;
    Mat4F32 *local;
    Mat4F32 *world;
} GLTF_Pose;

typedef struct GLTF_Mesh
{
    R3D_MeshData data;
    Vec4F32 base_color;       // linear RGBA from pbrMetallicRoughness.baseColorFactor
    B8 skinned;               // source primitive had a skin
    B8 double_sided;          // material.doubleSided
    B8 unlit;                 // KHR_materials_unlit (material->unlit)
    GLTF_AlphaMode alpha_mode;
    F32 alpha_cutoff;         // material.alphaCutoff (0.5 default when absent)
    B8 has_base_color_texture; // true when embedded baseColorTexture bytes were copied
    U32 base_color_texcoord;  // TEXCOORD set index used by baseColorTexture
    const U8 *base_color_image_bytes; // arena-owned encoded image (PNG/JPEG/etc.)
    USize base_color_image_size;
    const char *base_color_image_mime; // arena-owned NUL-terminated mime type, or null
    GLTF_SamplerInfo base_color_sampler; // meaningful when has_base_color_texture
    U32 skin_index;            // GLTF_Model.skins index when skinned
    GLTF_VertexSkin *skin_vertices; // one per vertex when skinned
    Vec3F32 emissive;          // linear rgb: emissiveFactor * emissiveStrength
    B8 has_emissive;           // true when any emissive component is > 0
} GLTF_Mesh;

typedef struct GLTF_Model
{
    GLTF_Mesh *meshes;
    U32 mesh_count;
    GLTF_Node *nodes;
    U32 node_count;
    GLTF_Skin *skins;
    U32 skin_count;
    GLTF_Animation *animations;
    U32 animation_count;
} GLTF_Model;

function const char *
GLTF_ResultName(cgltf_result result)
{
    switch(result)
    {
        case cgltf_result_success: return "success";
        case cgltf_result_data_too_short: return "data_too_short";
        case cgltf_result_unknown_format: return "unknown_format";
        case cgltf_result_invalid_json: return "invalid_json";
        case cgltf_result_invalid_gltf: return "invalid_gltf";
        case cgltf_result_invalid_options: return "invalid_options";
        case cgltf_result_file_not_found: return "file_not_found";
        case cgltf_result_io_error: return "io_error";
        case cgltf_result_out_of_memory: return "out_of_memory";
        case cgltf_result_legacy_gltf: return "legacy_gltf";
        default: return "unknown_error";
    }
}

function GLTF_AlphaMode
GLTF_MapAlphaMode(cgltf_alpha_mode mode)
{
    switch(mode)
    {
        case cgltf_alpha_mode_mask: return GLTF_AlphaMode_Mask;
        case cgltf_alpha_mode_blend: return GLTF_AlphaMode_Blend;
        case cgltf_alpha_mode_opaque:
        default: return GLTF_AlphaMode_Opaque;
    }
}

function GLTF_WrapMode
GLTF_MapWrapMode(cgltf_wrap_mode mode)
{
    switch(mode)
    {
        case cgltf_wrap_mode_clamp_to_edge: return GLTF_WrapMode_ClampToEdge;
        case cgltf_wrap_mode_mirrored_repeat: return GLTF_WrapMode_MirroredRepeat;
        case cgltf_wrap_mode_repeat:
        default: return GLTF_WrapMode_Repeat;
    }
}

function GLTF_FilterMode
GLTF_MapFilterMode(cgltf_filter_type filter)
{
    switch(filter)
    {
        case cgltf_filter_type_nearest: return GLTF_FilterMode_Nearest;
        case cgltf_filter_type_linear: return GLTF_FilterMode_Linear;
        case cgltf_filter_type_nearest_mipmap_nearest: return GLTF_FilterMode_NearestMipmapNearest;
        case cgltf_filter_type_linear_mipmap_nearest: return GLTF_FilterMode_LinearMipmapNearest;
        case cgltf_filter_type_nearest_mipmap_linear: return GLTF_FilterMode_NearestMipmapLinear;
        case cgltf_filter_type_linear_mipmap_linear: return GLTF_FilterMode_LinearMipmapLinear;
        case cgltf_filter_type_undefined:
        default: return GLTF_FilterMode_Undefined;
    }
}

function R_TextureWrap
GLTF_MapTextureWrap(GLTF_WrapMode wrap)
{
    switch(wrap)
    {
        case GLTF_WrapMode_ClampToEdge: return R_TextureWrap_Clamp;
        case GLTF_WrapMode_MirroredRepeat: return R_TextureWrap_Mirror;
        case GLTF_WrapMode_Repeat:
        default: return R_TextureWrap_Repeat;
    }
}

// Maps a glTF sampler to texture creation options. glTF baseColor textures are
// sRGB; an omitted sampler (or omitted filters) uses Repeat wrap, linear
// min/mag and mipmaps. Mipmapped filter modes request CPU mip generation.
function R_TextureOptions
GLTF_TextureOptions(const GLTF_SamplerInfo *sampler)
{
    GLTF_SamplerInfo defaults = {};
    if(sampler == NULL)
    {
        sampler = &defaults;
    }

    R_TextureOptions options = {};
    options.wrap_u = GLTF_MapTextureWrap(sampler->wrap_s);
    options.wrap_v = GLTF_MapTextureWrap(sampler->wrap_t);
    options.color_space = R_TextureColorSpace_Srgb;
    options.mag_filter = sampler->mag_filter == GLTF_FilterMode_Nearest
                             ? R_TextureFilter_Nearest
                             : R_TextureFilter_Linear;
    options.min_filter = R_TextureFilter_Linear;
    options.mip_filter = R_TextureMipFilter_Linear;
    options.generate_mipmaps = false;

    switch(sampler->min_filter)
    {
        case GLTF_FilterMode_Nearest:
        {
            options.min_filter = R_TextureFilter_Nearest;
        } break;
        case GLTF_FilterMode_NearestMipmapNearest:
        {
            options.min_filter = R_TextureFilter_Nearest;
            options.mip_filter = R_TextureMipFilter_Nearest;
            options.generate_mipmaps = true;
        } break;
        case GLTF_FilterMode_LinearMipmapNearest:
        {
            options.min_filter = R_TextureFilter_Linear;
            options.mip_filter = R_TextureMipFilter_Nearest;
            options.generate_mipmaps = true;
        } break;
        case GLTF_FilterMode_NearestMipmapLinear:
        {
            options.min_filter = R_TextureFilter_Nearest;
            options.mip_filter = R_TextureMipFilter_Linear;
            options.generate_mipmaps = true;
        } break;
        case GLTF_FilterMode_LinearMipmapLinear:
        {
            options.min_filter = R_TextureFilter_Linear;
            options.mip_filter = R_TextureMipFilter_Linear;
            options.generate_mipmaps = true;
        } break;
        case GLTF_FilterMode_Undefined:
        {
            options.min_filter = R_TextureFilter_Linear;
            options.mip_filter = R_TextureMipFilter_Linear;
            options.generate_mipmaps = true;
        } break;
        case GLTF_FilterMode_Linear:
        default:
        {
            options.min_filter = R_TextureFilter_Linear;
        } break;
    }

    options.anisotropic = false;
    options.max_anisotropy = 0;
    return options;
}

// Resolve pbrMetallicRoughness.baseColorTexture into arena-owned bytes plus
// sampler/texcoord metadata. Only embedded bufferView images are supported;
// external/data URIs leave has_base_color_texture false. A referenced embedded
// image with missing/out-of-bounds backing data is an invalid-data error.
function B8
GLTF_LoadBaseColorTexture(Arena *arena, const cgltf_texture_view *texture_view,
                          GLTF_Mesh *out, ErrorStatus *err)
{
    const cgltf_texture *texture = texture_view->texture;
    if(!texture)
    {
        return true;
    }

    const cgltf_image *image = texture->image;
    B8 has_embedded_image = image != NULL && image->buffer_view != NULL;
    if(!has_embedded_image)
    {
        return true;
    }

    const cgltf_buffer_view *image_view = image->buffer_view;
    if(image_view->size == 0)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                        "GLTF base color image buffer view is empty");
        return false;
    }

    if(image_view->data == NULL)
    {
        const cgltf_buffer *buffer = image_view->buffer;
        B8 has_buffer_data = buffer != NULL && buffer->data != NULL;
        if(!has_buffer_data)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF base color image buffer view has no backing data");
            return false;
        }
        B8 in_bounds = image_view->offset <= buffer->size &&
                       image_view->size <= buffer->size - image_view->offset;
        if(!in_bounds)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF base color image buffer view is out of bounds");
            return false;
        }
    }

    const U8 *image_bytes = cgltf_buffer_view_data(image_view);
    if(image_bytes == NULL)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                        "GLTF base color image data could not be resolved");
        return false;
    }

    out->base_color_image_bytes =
        (const U8 *)Arena_PushCopy(arena, (void *)image_bytes, (USize)image_view->size, 0);
    out->base_color_image_size = (USize)image_view->size;

    out->base_color_image_mime = NULL;
    if(image->mime_type != NULL)
    {
        String8 mime_src = String8_FromCString(image->mime_type);
        String8 mime_clone = String8_CloneZ(arena, mime_src);
        out->base_color_image_mime = (const char *)mime_clone.data;
    }

    out->base_color_texcoord =
        texture_view->texcoord >= 0 ? (U32)texture_view->texcoord : 0u;

    GLTF_SamplerInfo sampler = {};
    sampler.wrap_s = GLTF_WrapMode_Repeat;
    sampler.wrap_t = GLTF_WrapMode_Repeat;
    sampler.min_filter = GLTF_FilterMode_Undefined;
    sampler.mag_filter = GLTF_FilterMode_Undefined;
    if(texture->sampler != NULL)
    {
        sampler.wrap_s = GLTF_MapWrapMode(texture->sampler->wrap_s);
        sampler.wrap_t = GLTF_MapWrapMode(texture->sampler->wrap_t);
        sampler.min_filter = GLTF_MapFilterMode(texture->sampler->min_filter);
        sampler.mag_filter = GLTF_MapFilterMode(texture->sampler->mag_filter);
    }
    out->base_color_sampler = sampler;
    out->has_base_color_texture = true;
    return true;
}

function S32
GLTF_CgltfArrayIndex(const void *base, cgltf_size count, USize element_size,
                     const void *element)
{
    B8 valid_args = base != NULL && element != NULL && count > 0 && element_size > 0;
    if(!valid_args)
    {
        return -1;
    }
    UIntPtr base_addr = (UIntPtr)base;
    UIntPtr element_addr = (UIntPtr)element;
    B8 before_base = element_addr < base_addr;
    if(before_base)
    {
        return -1;
    }
    UIntPtr offset = element_addr - base_addr;
    B8 aligned = (offset % (UIntPtr)element_size) == 0;
    if(!aligned)
    {
        return -1;
    }
    UIntPtr index = offset / (UIntPtr)element_size;
    B8 in_range = index < (UIntPtr)count && index <= (UIntPtr)S32_Max;
    if(!in_range)
    {
        return -1;
    }
    return (S32)index;
}

function B8
GLTF_ExtractNodes(Arena *arena, const cgltf_data *data,
                  GLTF_Node **out_nodes, U32 *out_count, ErrorStatus *err)
{
    *out_nodes = NULL;
    *out_count = 0;

    B8 too_many_nodes = data->nodes_count > 0xFFFFFFFFu;
    if(too_many_nodes)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                        "GLTF node count is too large");
        return false;
    }

    U32 node_count = (U32)data->nodes_count;
    if(node_count == 0)
    {
        return true;
    }

    GLTF_Node *nodes = PushArrayZero(arena, GLTF_Node, node_count);
    for(U32 ni = 0; ni < node_count; ni += 1)
    {
        const cgltf_node *src = &data->nodes[ni];
        GLTF_Node *dst = &nodes[ni];

        dst->parent = -1;
        if(src->parent != NULL)
        {
            S32 parent_index = GLTF_CgltfArrayIndex(data->nodes, data->nodes_count,
                                                    sizeof(cgltf_node), src->parent);
            B8 parent_valid = parent_index >= 0;
            if(!parent_valid)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF node %u has invalid parent", (unsigned)ni);
                return false;
            }
            dst->parent = parent_index;
        }

        dst->translation = V3(src->translation[0], src->translation[1], src->translation[2]);
        dst->rotation.x = src->rotation[0];
        dst->rotation.y = src->rotation[1];
        dst->rotation.z = src->rotation[2];
        dst->rotation.w = src->rotation[3];
        dst->scale = V3(src->scale[0], src->scale[1], src->scale[2]);

        cgltf_float local_matrix[16] = {};
        cgltf_node_transform_local(src, local_matrix);
        Platform_MemCopy(dst->rest_local.m, local_matrix, sizeof(local_matrix));
        dst->has_matrix = src->has_matrix != 0;
    }

    *out_nodes = nodes;
    *out_count = node_count;
    return true;
}

function B8
GLTF_ExtractSkins(Arena *arena, const cgltf_data *data,
                  GLTF_Skin **out_skins, U32 *out_count, ErrorStatus *err)
{
    *out_skins = NULL;
    *out_count = 0;

    B8 too_many_skins = data->skins_count > 0xFFFFFFFFu;
    if(too_many_skins)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                        "GLTF skin count is too large");
        return false;
    }

    U32 skin_count = (U32)data->skins_count;
    if(skin_count == 0)
    {
        return true;
    }

    GLTF_Skin *skins = PushArrayZero(arena, GLTF_Skin, skin_count);
    for(U32 si = 0; si < skin_count; si += 1)
    {
        const cgltf_skin *src = &data->skins[si];
        GLTF_Skin *dst = &skins[si];

        B8 joint_count_ok = src->joints_count <= 65535u;
        if(!joint_count_ok)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF skin %u has %llu joints (max 65535)",
                            (unsigned)si, (unsigned long long)src->joints_count);
            return false;
        }

        U32 joint_count = (U32)src->joints_count;
        dst->joint_count = joint_count;
        if(joint_count == 0)
        {
            continue;
        }

        B8 has_joints = src->joints != NULL;
        if(!has_joints)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF skin %u has no joint array", (unsigned)si);
            return false;
        }

        dst->joints = PushArrayZero(arena, U32, joint_count);
        dst->inverse_bind_matrices = PushArrayZero(arena, Mat4F32, joint_count);
        for(U32 ji = 0; ji < joint_count; ji += 1)
        {
            const cgltf_node *joint_node = src->joints[ji];
            S32 node_index = GLTF_CgltfArrayIndex(data->nodes, data->nodes_count,
                                                  sizeof(cgltf_node), joint_node);
            B8 joint_valid = node_index >= 0;
            if(!joint_valid)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF skin %u joint %u references an invalid node",
                                (unsigned)si, (unsigned)ji);
                return false;
            }
            dst->joints[ji] = (U32)node_index;
            dst->inverse_bind_matrices[ji] = Mat4F32_Identity();
        }

        const cgltf_accessor *ibm_acc = src->inverse_bind_matrices;
        if(ibm_acc != NULL)
        {
            B8 ibm_type_ok = ibm_acc->type == cgltf_type_mat4;
            B8 ibm_count_ok = ibm_acc->count == src->joints_count;
            if(!ibm_type_ok || !ibm_count_ok)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF skin %u inverseBindMatrices must be %u MAT4 values",
                                (unsigned)si, (unsigned)joint_count);
                return false;
            }
            for(U32 ji = 0; ji < joint_count; ji += 1)
            {
                F32 values[16] = {};
                B8 read_ok = cgltf_accessor_read_float(ibm_acc, (cgltf_size)ji, values, 16) != 0;
                if(!read_ok)
                {
                    ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                    "GLTF skin %u inverseBindMatrices read failed at %u",
                                    (unsigned)si, (unsigned)ji);
                    return false;
                }
                Platform_MemCopy(dst->inverse_bind_matrices[ji].m, values, sizeof(values));
            }
        }
    }

    *out_skins = skins;
    *out_count = skin_count;
    return true;
}

function B8
GLTF_ExtractAnimations(Arena *arena, const cgltf_data *data,
                       const GLTF_Node *nodes, U32 node_count,
                       GLTF_Animation **out_animations, U32 *out_count,
                       ErrorStatus *err)
{
    *out_animations = NULL;
    *out_count = 0;

    B8 too_many_animations = data->animations_count > 0xFFFFFFFFu;
    if(too_many_animations)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                        "GLTF animation count is too large");
        return false;
    }

    U32 animation_count = (U32)data->animations_count;
    if(animation_count == 0)
    {
        return true;
    }

    GLTF_Animation *animations = PushArrayZero(arena, GLTF_Animation, animation_count);
    for(U32 ai = 0; ai < animation_count; ai += 1)
    {
        const cgltf_animation *src = &data->animations[ai];
        GLTF_Animation *dst = &animations[ai];

        if(src->name != NULL)
        {
            String8 name = String8_FromCString(src->name);
            String8 name_clone = String8_CloneZ(arena, name);
            dst->name = (const char *)name_clone.data;
        }

        B8 too_many_samplers = src->samplers_count > 0xFFFFFFFFu;
        if(too_many_samplers)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF animation %u sampler count is too large", (unsigned)ai);
            return false;
        }
        U32 sampler_count = (U32)src->samplers_count;
        dst->sampler_count = sampler_count;
        if(sampler_count > 0)
        {
            B8 has_samplers = src->samplers != NULL;
            if(!has_samplers)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u has no sampler array", (unsigned)ai);
                return false;
            }
            dst->samplers = PushArrayZero(arena, GLTF_AnimationSampler, sampler_count);
        }

        for(U32 si = 0; si < sampler_count; si += 1)
        {
            const cgltf_animation_sampler *src_sampler = &src->samplers[si];
            GLTF_AnimationSampler *dst_sampler = &dst->samplers[si];

            B8 supported_interpolation = false;
            if(src_sampler->interpolation == cgltf_interpolation_type_linear)
            {
                dst_sampler->interpolation = GLTF_AnimationInterpolation_Linear;
                supported_interpolation = true;
            }
            else if(src_sampler->interpolation == cgltf_interpolation_type_step)
            {
                dst_sampler->interpolation = GLTF_AnimationInterpolation_Step;
                supported_interpolation = true;
            }
            if(!supported_interpolation)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                                "GLTF animation %u sampler %u interpolation %d is not supported",
                                (unsigned)ai, (unsigned)si, (int)src_sampler->interpolation);
                return false;
            }

            const cgltf_accessor *input_acc = src_sampler->input;
            const cgltf_accessor *output_acc = src_sampler->output;
            B8 accessors_present = input_acc != NULL && output_acc != NULL;
            if(!accessors_present)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u sampler %u is missing input/output accessor",
                                (unsigned)ai, (unsigned)si);
                return false;
            }

            B8 input_scalar = input_acc->type == cgltf_type_scalar;
            B8 input_count_ok = input_acc->count >= 1 && input_acc->count <= 0xFFFFFFFFu;
            if(!input_scalar || !input_count_ok)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u sampler %u input must be SCALAR with >= 1 key",
                                (unsigned)ai, (unsigned)si);
                return false;
            }

            cgltf_size components = cgltf_num_components(output_acc->type);
            B8 components_ok = components == 3 || components == 4;
            if(!components_ok)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                                "GLTF animation %u sampler %u output type has %llu components",
                                (unsigned)ai, (unsigned)si, (unsigned long long)components);
                return false;
            }

            B8 output_count_ok = output_acc->count == input_acc->count;
            if(!output_count_ok)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u sampler %u output count does not match keys",
                                (unsigned)ai, (unsigned)si);
                return false;
            }

            U32 key_count = (U32)input_acc->count;
            dst_sampler->key_count = key_count;
            dst_sampler->components = (U32)components;
            dst_sampler->times = PushArray(arena, F32, key_count);
            for(U32 ki = 0; ki < key_count; ki += 1)
            {
                F32 time = 0.0f;
                B8 read_ok = cgltf_accessor_read_float(input_acc, (cgltf_size)ki, &time, 1) != 0;
                if(!read_ok)
                {
                    ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                    "GLTF animation %u sampler %u key time read failed at %u",
                                    (unsigned)ai, (unsigned)si, (unsigned)ki);
                    return false;
                }
                B8 non_decreasing = ki == 0 || time >= dst_sampler->times[ki - 1];
                if(!non_decreasing)
                {
                    ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                    "GLTF animation %u sampler %u times are not non-decreasing",
                                    (unsigned)ai, (unsigned)si);
                    return false;
                }
                dst_sampler->times[ki] = time;
            }

            USize value_count = (USize)key_count * (USize)components;
            dst_sampler->values = PushArray(arena, F32, value_count);
            for(U32 ki = 0; ki < key_count; ki += 1)
            {
                F32 *out_values = dst_sampler->values + (USize)ki * (USize)components;
                B8 read_ok = cgltf_accessor_read_float(output_acc, (cgltf_size)ki,
                                                       out_values, components) != 0;
                if(!read_ok)
                {
                    ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                    "GLTF animation %u sampler %u key value read failed at %u",
                                    (unsigned)ai, (unsigned)si, (unsigned)ki);
                    return false;
                }
            }

            F32 last_time = dst_sampler->times[key_count - 1];
            if(last_time > dst->duration)
            {
                dst->duration = last_time;
            }
        }

        B8 too_many_channels = src->channels_count > 0xFFFFFFFFu;
        if(too_many_channels)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF animation %u channel count is too large", (unsigned)ai);
            return false;
        }
        U32 src_channel_count = (U32)src->channels_count;
        GLTF_AnimationChannel *channels = NULL;
        if(src_channel_count > 0)
        {
            B8 has_channels = src->channels != NULL;
            if(!has_channels)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u has no channel array", (unsigned)ai);
                return false;
            }
            channels = PushArrayZero(arena, GLTF_AnimationChannel, src_channel_count);
        }

        U32 channel_count = 0;
        for(U32 ci = 0; ci < src_channel_count; ci += 1)
        {
            const cgltf_animation_channel *src_channel = &src->channels[ci];
            B8 is_morph_weights = src_channel->target_path == cgltf_animation_path_type_weights;
            if(is_morph_weights)
            {
                continue;
            }

            GLTF_AnimationPath path = GLTF_AnimationPath_Translation;
            U32 expected_components = 3;
            B8 path_ok = true;
            if(src_channel->target_path == cgltf_animation_path_type_translation)
            {
                path = GLTF_AnimationPath_Translation;
                expected_components = 3;
            }
            else if(src_channel->target_path == cgltf_animation_path_type_rotation)
            {
                path = GLTF_AnimationPath_Rotation;
                expected_components = 4;
            }
            else if(src_channel->target_path == cgltf_animation_path_type_scale)
            {
                path = GLTF_AnimationPath_Scale;
                expected_components = 3;
            }
            else
            {
                path_ok = false;
            }
            if(!path_ok)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                                "GLTF animation %u channel %u target path %d is not supported",
                                (unsigned)ai, (unsigned)ci, (int)src_channel->target_path);
                return false;
            }

            S32 sampler_index = GLTF_CgltfArrayIndex(src->samplers, src->samplers_count,
                                                     sizeof(cgltf_animation_sampler),
                                                     src_channel->sampler);
            B8 sampler_valid = sampler_index >= 0;
            if(!sampler_valid)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u channel %u references an invalid sampler",
                                (unsigned)ai, (unsigned)ci);
                return false;
            }

            S32 node_index = GLTF_CgltfArrayIndex(data->nodes, data->nodes_count,
                                                  sizeof(cgltf_node), src_channel->target_node);
            B8 node_valid = node_index >= 0 && (U32)node_index < node_count;
            if(!node_valid)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u channel %u references an invalid node",
                                (unsigned)ai, (unsigned)ci);
                return false;
            }

            const GLTF_Node *target_node = &nodes[node_index];
            B8 target_has_matrix = target_node->has_matrix != 0;
            if(target_has_matrix)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                                "GLTF animation %u channel %u targets a matrix node",
                                (unsigned)ai, (unsigned)ci);
                return false;
            }

            const GLTF_AnimationSampler *sampler = &dst->samplers[sampler_index];
            B8 components_match = sampler->components == expected_components;
            if(!components_match)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF animation %u channel %u output components do not match path",
                                (unsigned)ai, (unsigned)ci);
                return false;
            }

            channels[channel_count].node = (U32)node_index;
            channels[channel_count].sampler = (U32)sampler_index;
            channels[channel_count].path = path;
            channel_count += 1;
        }
        if(channel_count > 0)
        {
            dst->channels = channels;
            dst->channel_count = channel_count;
        }
    }

    *out_animations = animations;
    *out_count = animation_count;
    return true;
}

function B8
GLTF_ConvertPrimitive(Arena *arena, const cgltf_primitive *primitive,
                      Mat4F32 model, B8 has_transform, B8 skinned,
                      U32 skin_index, const cgltf_skin *skin,
                      GLTF_Mesh *out, ErrorStatus *err)
{
    if(primitive->type != cgltf_primitive_type_triangles)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                        "GLTF primitive mode %d is not supported (triangles only)",
                        (int)primitive->type);
        return false;
    }

    const cgltf_accessor *pos_acc =
        cgltf_find_accessor(primitive, cgltf_attribute_type_position, 0);
    if(!pos_acc || pos_acc->type != cgltf_type_vec3)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                        "GLTF primitive has no VEC3 POSITION attribute");
        return false;
    }
    if(pos_acc->count == 0 || pos_acc->count > 65536)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                        "GLTF primitive vertex count %llu is out of range",
                        (unsigned long long)pos_acc->count);
        return false;
    }

    const cgltf_accessor *normal_acc =
        cgltf_find_accessor(primitive, cgltf_attribute_type_normal, 0);
    const cgltf_accessor *uv_acc =
        cgltf_find_accessor(primitive, cgltf_attribute_type_texcoord, 0);
    const cgltf_accessor *color_acc =
        cgltf_find_accessor(primitive, cgltf_attribute_type_color, 0);

    U32 vertex_count = (U32)pos_acc->count;
    U32 index_count = 0;
    if(primitive->indices)
    {
        if(primitive->indices->count > 0xFFFFFFFFu)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF primitive index count is too large");
            return false;
        }
        index_count = (U32)primitive->indices->count;
    }
    else
    {
        index_count = vertex_count;
    }

    B8 indices_are_triangles = (index_count % 3u) == 0u;
    if(!indices_are_triangles)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                        "GLTF primitive index count %u is not a multiple of 3",
                        (unsigned)index_count);
        return false;
    }

    const cgltf_accessor *joints_acc = NULL;
    const cgltf_accessor *weights_acc = NULL;
    GLTF_VertexSkin *skin_vertices = NULL;
    if(skinned)
    {
        B8 skin_present = skin != NULL && skin->joints != NULL && skin->joints_count > 0;
        if(!skin_present)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF skinned primitive has no valid skin joints");
            return false;
        }

        joints_acc = cgltf_find_accessor(primitive, cgltf_attribute_type_joints, 0);
        weights_acc = cgltf_find_accessor(primitive, cgltf_attribute_type_weights, 0);
        B8 has_skin_attributes = joints_acc != NULL && weights_acc != NULL;
        if(!has_skin_attributes)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF skinned primitive requires JOINTS_0 and WEIGHTS_0");
            return false;
        }

        const cgltf_accessor *joints1_acc =
            cgltf_find_accessor(primitive, cgltf_attribute_type_joints, 1);
        const cgltf_accessor *weights1_acc =
            cgltf_find_accessor(primitive, cgltf_attribute_type_weights, 1);
        B8 has_extra_skin_sets = joints1_acc != NULL || weights1_acc != NULL;
        if(has_extra_skin_sets)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF JOINTS_1/WEIGHTS_1 are not supported");
            return false;
        }

        B8 skin_attributes_vec4 = joints_acc->type == cgltf_type_vec4 &&
                                  weights_acc->type == cgltf_type_vec4;
        if(!skin_attributes_vec4)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF JOINTS_0 and WEIGHTS_0 must be VEC4");
            return false;
        }

        B8 skin_counts_match = joints_acc->count == pos_acc->count &&
                               weights_acc->count == pos_acc->count;
        if(!skin_counts_match)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF JOINTS_0/WEIGHTS_0 counts must match POSITION count");
            return false;
        }
        skin_vertices = PushArrayZero(arena, GLTF_VertexSkin, vertex_count);
    }

    R3D_Vertex *vertices = PushArrayZero(arena, R3D_Vertex, vertex_count);
    U16 *indices = PushArray(arena, U16, index_count);

    Mat3F32 normal_mat = {};
    B8 apply_transform = has_transform;
    if(apply_transform)
    {
        normal_mat = Mat3F32_NormalFromMat4(model);
    }

    for(U32 vi = 0; vi < vertex_count; vi += 1)
    {
        F32 p[3] = {};
        if(!cgltf_accessor_read_float(pos_acc, (cgltf_size)vi, p, 3))
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF POSITION read failed at vertex %u", (unsigned)vi);
            return false;
        }
        Vec3F32 position = V3(p[0], p[1], p[2]);

        Vec3F32 normal = V3(0.0f, 1.0f, 0.0f);
        if(normal_acc && normal_acc->type == cgltf_type_vec3)
        {
            F32 n[3] = {};
            if(!cgltf_accessor_read_float(normal_acc, (cgltf_size)vi, n, 3))
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF NORMAL read failed at vertex %u", (unsigned)vi);
                return false;
            }
            normal = V3(n[0], n[1], n[2]);
        }

        Vec2F32 uv = V2(0.0f, 0.0f);
        if(uv_acc && uv_acc->type == cgltf_type_vec2)
        {
            F32 t[2] = {};
            if(!cgltf_accessor_read_float(uv_acc, (cgltf_size)vi, t, 2))
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF TEXCOORD_0 read failed at vertex %u", (unsigned)vi);
                return false;
            }
            uv = V2(t[0], t[1]);
        }

        F32 color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        if(color_acc)
        {
            cgltf_size comps = cgltf_num_components(color_acc->type);
            if(comps != 3 && comps != 4)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                                "GLTF COLOR_0 with %u components is not supported",
                                (unsigned)comps);
                return false;
            }
            if(!cgltf_accessor_read_float(color_acc, (cgltf_size)vi, color, comps))
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF COLOR_0 read failed at vertex %u", (unsigned)vi);
                return false;
            }
        }

        if(apply_transform)
        {
            position = Mat4F32_TransformPoint(model, position);
            normal = Vec3F32_Normalize(Mat3F32_TransformDirection(normal_mat, normal));
        }
        else
        {
            normal = Vec3F32_Normalize(normal);
        }
        if(Vec3F32_Length(normal) <= 0.000001f)
        {
            normal = V3(0.0f, 1.0f, 0.0f);
        }

        if(skinned)
        {
            cgltf_uint joint_indices[GLTF_SKIN_MAX_INFLUENCES] = {};
            F32 weight_values[GLTF_SKIN_MAX_INFLUENCES] = {};
            B8 joints_read = cgltf_accessor_read_uint(joints_acc, (cgltf_size)vi,
                                                      joint_indices,
                                                      GLTF_SKIN_MAX_INFLUENCES) != 0;
            if(!joints_read)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF JOINTS_0 read failed at vertex %u", (unsigned)vi);
                return false;
            }
            B8 weights_read = cgltf_accessor_read_float(weights_acc, (cgltf_size)vi,
                                                        weight_values,
                                                        GLTF_SKIN_MAX_INFLUENCES) != 0;
            if(!weights_read)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF WEIGHTS_0 read failed at vertex %u", (unsigned)vi);
                return false;
            }

            GLTF_VertexSkin skin_vertex = {};
            F32 weight_sum = 0.0f;
            for(U32 ki = 0; ki < GLTF_SKIN_MAX_INFLUENCES; ki += 1)
            {
                B8 joint_in_range = joint_indices[ki] < skin->joints_count;
                if(!joint_in_range)
                {
                    ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                    "GLTF joint index %u out of range at vertex %u",
                                    (unsigned)joint_indices[ki], (unsigned)vi);
                    return false;
                }
                skin_vertex.joints[ki] = (U16)joint_indices[ki];
                F32 weight = weight_values[ki];
                B8 weight_positive = weight > 0.0f;
                if(weight_positive)
                {
                    skin_vertex.weights[ki] = weight;
                    weight_sum += weight;
                }
            }

            B8 weight_sum_valid = weight_sum > 0.00000001f;
            if(!weight_sum_valid)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF skin weights sum to zero at vertex %u", (unsigned)vi);
                return false;
            }
            F32 inv_weight_sum = 1.0f / weight_sum;
            for(U32 ki = 0; ki < GLTF_SKIN_MAX_INFLUENCES; ki += 1)
            {
                skin_vertex.weights[ki] *= inv_weight_sum;
            }
            skin_vertices[vi] = skin_vertex;
        }

        vertices[vi] = {
            position.x, position.y, position.z,
            normal.x, normal.y, normal.z,
            uv.x, uv.y,
            color[0], color[1], color[2], 1.0f
        };
    }

    for(U32 ii = 0; ii < index_count; ii += 1)
    {
        U32 index = 0;
        if(primitive->indices)
        {
            cgltf_size raw = cgltf_accessor_read_index(primitive->indices, (cgltf_size)ii);
            if(raw > 0xFFFFFFFFu)
            {
                ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                "GLTF index read overflow at %u", (unsigned)ii);
                return false;
            }
            index = (U32)raw;
        }
        else
        {
            index = ii;
        }
        if(index >= vertex_count || index > 65535u)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_Unsupported,
                            "GLTF index %u out of U16 range (vertex count %u)",
                            (unsigned)index, (unsigned)vertex_count);
            return false;
        }
        indices[ii] = (U16)index;
    }

    Vec4F32 base_color = V4(1.0f, 1.0f, 1.0f, 1.0f);
    B8 double_sided = false;
    B8 unlit = false;
    GLTF_AlphaMode alpha_mode = GLTF_AlphaMode_Opaque;
    F32 alpha_cutoff = 0.5f;
    Vec3F32 emissive = V3(0.0f, 0.0f, 0.0f);
    B8 has_emissive = false;
    if(primitive->material)
    {
        const cgltf_material *material = primitive->material;
        const cgltf_float *factor = material->pbr_metallic_roughness.base_color_factor;
        base_color = V4(factor[0], factor[1], factor[2], factor[3] > 0.0f ? factor[3] : 1.0f);
        double_sided = material->double_sided != 0;
        unlit = material->unlit != 0;
        alpha_mode = GLTF_MapAlphaMode(material->alpha_mode);
        alpha_cutoff = material->alpha_cutoff;

        F32 emissive_strength = 1.0f;
        B8 has_emissive_strength_ext = material->has_emissive_strength != 0;
        if(has_emissive_strength_ext)
        {
            emissive_strength = material->emissive_strength.emissive_strength;
        }
        const cgltf_float *emissive_factor = material->emissive_factor;
        F32 emissive_r = emissive_factor[0] * emissive_strength;
        F32 emissive_g = emissive_factor[1] * emissive_strength;
        F32 emissive_b = emissive_factor[2] * emissive_strength;
        B8 emissive_nonzero = emissive_r > 0.0f || emissive_g > 0.0f || emissive_b > 0.0f;
        if(emissive_nonzero)
        {
            emissive = V3(emissive_r, emissive_g, emissive_b);
            has_emissive = true;
        }
        if(!GLTF_LoadBaseColorTexture(arena,
                                      &material->pbr_metallic_roughness.base_color_texture,
                                      out, err))
        {
            return false;
        }
    }

    out->data.vertices = vertices;
    out->data.vertex_count = vertex_count;
    out->data.indices = indices;
    out->data.index_count = index_count;
    out->base_color = base_color;
    out->skinned = skinned;
    out->double_sided = double_sided;
    out->unlit = unlit;
    out->alpha_mode = alpha_mode;
    out->alpha_cutoff = alpha_cutoff;
    out->skin_index = skinned ? skin_index : 0u;
    out->skin_vertices = skin_vertices;
    out->emissive = emissive;
    out->has_emissive = has_emissive;
    return true;
}

function B8
GLTF_LoadFromMemory(Arena *arena, const void *bytes, USize size, GLTF_Model *out, ErrorStatus *err)
{
    if(out)
    {
        *out = {};
    }

    B8 args_valid = arena != null && out != null && bytes != null && size > 0;
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "GLTF_LoadFromMemory: invalid argument");
        return false;
    }

    cgltf_options options = {};
    cgltf_data *data = NULL;
    cgltf_result result = cgltf_parse(&options, bytes, (cgltf_size)size, &data);
    if(result != cgltf_result_success)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Parse, "GLTF parse failed: %s", GLTF_ResultName(result));
        return false;
    }

    B8 ok = false;

    result = cgltf_load_buffers(&options, data, NULL);
    if(result != cgltf_result_success)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_Parse,
                        "GLTF buffer load failed: %s", GLTF_ResultName(result));
        goto cleanup;
    }

    result = cgltf_validate(data);
    if(result != cgltf_result_success)
    {
        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                        "GLTF validation failed: %s", GLTF_ResultName(result));
        goto cleanup;
    }

    {
        GLTF_Node *nodes = NULL;
        U32 node_count = 0;
        GLTF_Skin *skins = NULL;
        U32 skin_count = 0;
        GLTF_Animation *animations = NULL;
        U32 animation_count = 0;

        B8 nodes_ok = GLTF_ExtractNodes(arena, data, &nodes, &node_count, err);
        if(!nodes_ok)
        {
            goto cleanup;
        }
        B8 skins_ok = GLTF_ExtractSkins(arena, data, &skins, &skin_count, err);
        if(!skins_ok)
        {
            goto cleanup;
        }
        B8 animations_ok = GLTF_ExtractAnimations(arena, data, nodes, node_count,
                                                  &animations, &animation_count, err);
        if(!animations_ok)
        {
            goto cleanup;
        }

        U32 primitive_count = 0;
        for(cgltf_size ni = 0; ni < data->nodes_count; ni += 1)
        {
            const cgltf_node *node = &data->nodes[ni];
            if(node->mesh)
            {
                primitive_count += (U32)node->mesh->primitives_count;
            }
        }
        if(primitive_count == 0)
        {
            for(cgltf_size mi = 0; mi < data->meshes_count; mi += 1)
            {
                primitive_count += (U32)data->meshes[mi].primitives_count;
            }
        }
        if(primitive_count == 0)
        {
            ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                            "GLTF has no mesh primitives");
            goto cleanup;
        }

        GLTF_Mesh *meshes = PushArrayZero(arena, GLTF_Mesh, primitive_count);
        U32 mesh_count = 0;
        B8 has_node_meshes = false;
        for(cgltf_size ni = 0; ni < data->nodes_count; ni += 1)
        {
            if(data->nodes[ni].mesh)
            {
                has_node_meshes = true;
                break;
            }
        }

        if(has_node_meshes)
        {
            for(cgltf_size ni = 0; ni < data->nodes_count; ni += 1)
            {
                const cgltf_node *node = &data->nodes[ni];
                if(!node->mesh)
                {
                    continue;
                }

                B8 skinned = node->skin != NULL;
                U32 skin_index = 0;
                if(skinned)
                {
                    S32 skin_index_raw = GLTF_CgltfArrayIndex(data->skins, data->skins_count,
                                                              sizeof(cgltf_skin), node->skin);
                    B8 skin_valid = skin_index_raw >= 0 && (U32)skin_index_raw < skin_count;
                    if(!skin_valid)
                    {
                        ErrorStatus_Set(err, ErrorCode_GLTF_InvalidData,
                                        "GLTF node %llu references an invalid skin",
                                        (unsigned long long)ni);
                        goto cleanup;
                    }
                    skin_index = (U32)skin_index_raw;
                }

                B8 apply_transform = !skinned;
                Mat4F32 model = Mat4F32_Identity();
                if(apply_transform)
                {
                    cgltf_float cm[16];
                    cgltf_node_transform_world(node, cm);
                    Platform_MemCopy(model.m, cm, sizeof(model.m));
                }

                for(cgltf_size pi = 0; pi < node->mesh->primitives_count; pi += 1)
                {
                    if(!GLTF_ConvertPrimitive(arena, &node->mesh->primitives[pi],
                                              model, apply_transform, skinned,
                                              skin_index, node->skin,
                                              &meshes[mesh_count], err))
                    {
                        goto cleanup;
                    }
                    mesh_count += 1;
                }
            }
        }
        else
        {
            for(cgltf_size mi = 0; mi < data->meshes_count; mi += 1)
            {
                const cgltf_mesh *mesh = &data->meshes[mi];
                for(cgltf_size pi = 0; pi < mesh->primitives_count; pi += 1)
                {
                    if(!GLTF_ConvertPrimitive(arena, &mesh->primitives[pi],
                                              Mat4F32_Identity(), false, false, 0, NULL,
                                              &meshes[mesh_count], err))
                    {
                        goto cleanup;
                    }
                    mesh_count += 1;
                }
            }
        }

        out->meshes = meshes;
        out->mesh_count = mesh_count;
        out->nodes = nodes;
        out->node_count = node_count;
        out->skins = skins;
        out->skin_count = skin_count;
        out->animations = animations;
        out->animation_count = animation_count;
        ok = true;
    }

cleanup:
    if(data)
    {
        cgltf_free(data);
    }
    return ok;
}

function B8
GLTF_LoadFile(Arena *arena, String8 path, GLTF_Model *out, ErrorStatus *err)
{
    if(out)
    {
        *out = {};
    }
    B8 args_valid = arena != null && out != null && path.data != null && path.len > 0;
    if(!args_valid)
    {
        ErrorStatus_Set(err, ErrorCode_InvalidArgument, "GLTF_LoadFile: invalid argument");
        return false;
    }

    File file = {};
    if(!Platform_FileLoad(arena, path, &file, err))
    {
        return false;
    }
    return GLTF_LoadFromMemory(arena, file.content, file.size, out, err);
}

// ---------------------------------------------------------------------------
// Pose evaluation + CPU skinning
// ---------------------------------------------------------------------------

// Allocates pose buffers in `arena` and builds a parents-before-children order.
// Roots, invalid parent indices and cycles are handled safely: cycle entries
// are broken deterministically so every node appears once. Invalid input
// returns a zero-initialized pose.
function GLTF_Pose
GLTF_PoseAlloc(Arena *arena, const GLTF_Model *model)
{
    GLTF_Pose pose = {};
    B8 args_valid = arena != NULL && model != NULL;
    if(!args_valid)
    {
        return pose;
    }
    B8 nodes_valid = model->node_count == 0 ||
                     (model->node_count > 0 && model->nodes != NULL);
    if(!nodes_valid)
    {
        return pose;
    }

    U32 node_count = model->node_count;
    if(node_count == 0)
    {
        return pose;
    }

    pose.node_count = node_count;
    pose.order = PushArrayZero(arena, U32, node_count);
    pose.translation = PushArrayZero(arena, Vec3F32, node_count);
    pose.rotation = PushArrayZero(arena, QuatF32, node_count);
    pose.scale = PushArrayZero(arena, Vec3F32, node_count);
    pose.local = PushArrayZero(arena, Mat4F32, node_count);
    pose.world = PushArrayZero(arena, Mat4F32, node_count);

    B8 arrays_allocated = pose.order != NULL && pose.translation != NULL &&
                          pose.rotation != NULL && pose.scale != NULL &&
                          pose.local != NULL && pose.world != NULL;
    if(!arrays_allocated)
    {
        GLTF_Pose empty = {};
        return empty;
    }

    U8 *emitted = PushArrayZero(arena, U8, node_count);
    if(emitted == NULL)
    {
        GLTF_Pose empty = {};
        return empty;
    }

    U32 order_count = 0;
    while(order_count < node_count)
    {
        B8 progress = false;
        for(U32 ni = 0; ni < node_count; ni += 1)
        {
            B8 already_emitted = emitted[ni] != 0;
            if(already_emitted)
            {
                continue;
            }
            S32 parent = model->nodes[ni].parent;
            B8 parent_in_range = parent >= 0 && (U32)parent < node_count;
            B8 is_self_parent = parent == (S32)ni;
            B8 parent_ready = true;
            if(parent_in_range)
            {
                parent_ready = emitted[(U32)parent] != 0;
            }
            if(is_self_parent)
            {
                parent_ready = true;
            }
            if(parent_ready)
            {
                pose.order[order_count++] = ni;
                emitted[ni] = 1;
                progress = true;
            }
        }
        if(!progress)
        {
            // Break a cycle deterministically by emitting its first pending node.
            for(U32 ni = 0; ni < node_count; ni += 1)
            {
                B8 pending = emitted[ni] == 0;
                if(pending)
                {
                    pose.order[order_count++] = ni;
                    emitted[ni] = 1;
                    break;
                }
            }
        }
    }
    return pose;
}

function S32
GLTF_FindAnimation(const GLTF_Model *model, String8 name)
{
    B8 args_valid = model != NULL && model->animations != NULL && name.data != NULL;
    if(!args_valid)
    {
        return -1;
    }
    for(U32 ai = 0; ai < model->animation_count; ai += 1)
    {
        const GLTF_Animation *animation = &model->animations[ai];
        B8 has_name = animation->name != NULL;
        if(!has_name)
        {
            continue;
        }
        String8 animation_name = String8_FromCString(animation->name);
        B8 name_matches = String8_Equal(animation_name, name);
        if(name_matches)
        {
            return (S32)ai;
        }
    }
    return -1;
}

function void
GLTF_EvaluatePose(const GLTF_Model *model, S32 animation_index, F32 time_seconds,
                  B8 loop, GLTF_Pose *pose)
{
    B8 args_valid = model != NULL && pose != NULL;
    if(!args_valid)
    {
        return;
    }
    U32 node_count = model->node_count;
    B8 count_matches = pose->node_count == node_count;
    if(!count_matches)
    {
        return;
    }
    if(node_count == 0)
    {
        return;
    }
    B8 model_nodes_valid = model->nodes != NULL;
    B8 pose_arrays_valid = pose->order != NULL && pose->translation != NULL &&
                           pose->rotation != NULL && pose->scale != NULL &&
                           pose->local != NULL && pose->world != NULL;
    if(!model_nodes_valid || !pose_arrays_valid)
    {
        return;
    }

    for(U32 ni = 0; ni < node_count; ni += 1)
    {
        const GLTF_Node *node = &model->nodes[ni];
        pose->translation[ni] = node->translation;
        pose->rotation[ni] = node->rotation;
        pose->scale[ni] = node->scale;
        pose->local[ni] = node->rest_local;
        pose->world[ni] = Mat4F32_Identity();
    }

    B8 animation_in_range = animation_index >= 0 && model->animations != NULL &&
                            (U32)animation_index < model->animation_count;
    const GLTF_Animation *animation = animation_in_range
                                          ? &model->animations[(U32)animation_index]
                                          : NULL;
    B8 animation_arrays_valid = animation != NULL &&
                                (animation->channel_count == 0 || animation->channels != NULL) &&
                                (animation->sampler_count == 0 || animation->samplers != NULL);
    B8 animation_valid = animation_in_range && animation_arrays_valid;

    if(animation_valid)
    {
        B8 time_valid = time_seconds == time_seconds &&
                        time_seconds > -1.0e30f && time_seconds < 1.0e30f;
        F32 safe_time = time_valid ? time_seconds : 0.0f;
        F32 duration = animation->duration;
        F32 t = 0.0f;
        if(duration > 0.0f)
        {
            if(loop)
            {
                t = safe_time - floorf(safe_time / duration) * duration;
                B8 wrapped_negative = t < 0.0f;
                if(wrapped_negative)
                {
                    t = 0.0f;
                }
                B8 wrapped_past_end = t >= duration;
                if(wrapped_past_end)
                {
                    t = 0.0f;
                }
            }
            else
            {
                t = safe_time;
                if(t < 0.0f) t = 0.0f;
                if(t > duration) t = duration;
            }
        }

        for(U32 ci = 0; ci < animation->channel_count; ci += 1)
        {
            const GLTF_AnimationChannel *channel = &animation->channels[ci];
            B8 node_in_range = channel->node < node_count;
            B8 sampler_in_range = channel->sampler < animation->sampler_count;
            if(!node_in_range || !sampler_in_range)
            {
                continue;
            }
            const GLTF_AnimationSampler *sampler = &animation->samplers[channel->sampler];
            B8 sampler_valid = sampler->key_count > 0 && sampler->times != NULL &&
                               sampler->values != NULL;
            if(!sampler_valid)
            {
                continue;
            }
            U32 expected_components = channel->path == GLTF_AnimationPath_Rotation ? 4u : 3u;
            B8 components_ok = sampler->components == expected_components;
            if(!components_ok)
            {
                continue;
            }

            U32 key_count = sampler->key_count;
            U32 key0 = 0;
            U32 key1 = 0;
            F32 alpha = 0.0f;
            B8 is_step = sampler->interpolation == GLTF_AnimationInterpolation_Step;
            if(key_count > 1)
            {
                if(t <= sampler->times[0])
                {
                    key0 = 0;
                    key1 = 0;
                }
                else if(t >= sampler->times[key_count - 1])
                {
                    key0 = key_count - 1;
                    key1 = key_count - 1;
                }
                else
                {
                    U32 interval = 0;
                    for(U32 ki = 0; ki + 1 < key_count; ki += 1)
                    {
                        B8 in_interval = t < sampler->times[ki + 1];
                        if(in_interval)
                        {
                            interval = ki;
                            break;
                        }
                    }
                    B8 clipped_interval = interval >= key_count - 1;
                    if(clipped_interval)
                    {
                        interval = key_count - 2;
                    }
                    key0 = interval;
                    key1 = is_step ? interval : interval + 1;
                    if(!is_step)
                    {
                        F32 dt = sampler->times[key1] - sampler->times[key0];
                        B8 dt_valid = dt > 0.0000001f;
                        if(dt_valid)
                        {
                            alpha = (t - sampler->times[key0]) / dt;
                            if(alpha < 0.0f) alpha = 0.0f;
                            if(alpha > 1.0f) alpha = 1.0f;
                        }
                    }
                }
            }

            const F32 *v0 = sampler->values + (USize)key0 * (USize)sampler->components;
            const F32 *v1 = sampler->values + (USize)key1 * (USize)sampler->components;
            if(channel->path == GLTF_AnimationPath_Translation)
            {
                Vec3F32 a = V3(v0[0], v0[1], v0[2]);
                Vec3F32 b = V3(v1[0], v1[1], v1[2]);
                Vec3F32 result = a;
                if(!is_step && key0 != key1)
                {
                    result = V3(a.x + (b.x - a.x) * alpha,
                                a.y + (b.y - a.y) * alpha,
                                a.z + (b.z - a.z) * alpha);
                }
                pose->translation[channel->node] = result;
            }
            else if(channel->path == GLTF_AnimationPath_Scale)
            {
                Vec3F32 a = V3(v0[0], v0[1], v0[2]);
                Vec3F32 b = V3(v1[0], v1[1], v1[2]);
                Vec3F32 result = a;
                if(!is_step && key0 != key1)
                {
                    result = V3(a.x + (b.x - a.x) * alpha,
                                a.y + (b.y - a.y) * alpha,
                                a.z + (b.z - a.z) * alpha);
                }
                pose->scale[channel->node] = result;
            }
            else if(channel->path == GLTF_AnimationPath_Rotation)
            {
                QuatF32 a = {};
                a.x = v0[0];
                a.y = v0[1];
                a.z = v0[2];
                a.w = v0[3];
                QuatF32 result = a;
                if(!is_step && key0 != key1)
                {
                    QuatF32 b = {};
                    b.x = v1[0];
                    b.y = v1[1];
                    b.z = v1[2];
                    b.w = v1[3];
                    result = QuatF32_Slerp(a, b, alpha);
                }
                pose->rotation[channel->node] = result;
            }
        }
    }

    for(U32 ni = 0; ni < node_count; ni += 1)
    {
        const GLTF_Node *node = &model->nodes[ni];
        B8 use_rest_matrix = node->has_matrix != 0;
        if(use_rest_matrix)
        {
            pose->local[ni] = node->rest_local;
        }
        else
        {
            pose->local[ni] = Mat4F32_Compose(pose->translation[ni],
                                              pose->rotation[ni],
                                              pose->scale[ni]);
        }
    }

    for(U32 oi = 0; oi < node_count; oi += 1)
    {
        U32 ni = pose->order[oi];
        B8 node_in_range = ni < node_count;
        if(!node_in_range)
        {
            continue;
        }
        S32 parent = model->nodes[ni].parent;
        B8 parent_in_range = parent >= 0 && (U32)parent < node_count;
        if(parent_in_range)
        {
            pose->world[ni] = Mat4F32_Multiply(pose->world[(U32)parent], pose->local[ni]);
        }
        else
        {
            pose->world[ni] = pose->local[ni];
        }
    }
}

function B8
GLTF_ComputeSkinMatrices(const GLTF_Model *model, U32 skin_index,
                          const GLTF_Pose *pose, Mat4F32 *out_matrices)
{
    B8 args_valid = model != NULL && pose != NULL && out_matrices != NULL;
    if(!args_valid)
    {
        return false;
    }
    B8 skin_index_valid = model->skins != NULL && skin_index < model->skin_count;
    if(!skin_index_valid)
    {
        return false;
    }
    B8 pose_count_matches = pose->node_count == model->node_count;
    B8 pose_world_valid = pose->node_count == 0 || pose->world != NULL;
    if(!pose_count_matches || !pose_world_valid)
    {
        return false;
    }

    const GLTF_Skin *skin = &model->skins[skin_index];
    U32 joint_count = skin->joint_count;
    if(joint_count == 0)
    {
        return true;
    }
    B8 joints_valid = skin->joints != NULL;
    if(!joints_valid)
    {
        return false;
    }

    for(U32 ji = 0; ji < joint_count; ji += 1)
    {
        U32 joint_node = skin->joints[ji];
        B8 joint_valid = joint_node < pose->node_count;
        if(!joint_valid)
        {
            return false;
        }
        Mat4F32 inverse_bind = skin->inverse_bind_matrices != NULL
                                   ? skin->inverse_bind_matrices[ji]
                                   : Mat4F32_Identity();
        out_matrices[ji] = Mat4F32_Multiply(pose->world[joint_node], inverse_bind);
    }
    return true;
}

function B8
GLTF_SkinMeshCPU(const GLTF_Mesh *mesh, const Mat4F32 *joint_matrices,
                 R3D_Vertex *out_vertices)
{
    B8 args_valid = mesh != NULL && joint_matrices != NULL && out_vertices != NULL;
    if(!args_valid)
    {
        return false;
    }
    U32 vertex_count = mesh->data.vertex_count;
    if(vertex_count == 0)
    {
        return true;
    }
    B8 arrays_valid = mesh->data.vertices != NULL && mesh->skin_vertices != NULL;
    if(!arrays_valid)
    {
        return false;
    }

    for(U32 vi = 0; vi < vertex_count; vi += 1)
    {
        const R3D_Vertex *bind_vertex = &mesh->data.vertices[vi];
        const GLTF_VertexSkin *vertex_skin = &mesh->skin_vertices[vi];
        Vec3F32 bind_position = V3(bind_vertex->x, bind_vertex->y, bind_vertex->z);
        Vec3F32 bind_normal = V3(bind_vertex->nx, bind_vertex->ny, bind_vertex->nz);
        Vec3F32 position = V3(0.0f, 0.0f, 0.0f);
        Vec3F32 normal = V3(0.0f, 0.0f, 0.0f);

        for(U32 ki = 0; ki < GLTF_SKIN_MAX_INFLUENCES; ki += 1)
        {
            F32 weight = vertex_skin->weights[ki];
            B8 positive_weight = weight > 0.0f;
            if(!positive_weight)
            {
                continue;
            }
            U32 joint = vertex_skin->joints[ki];
            Mat4F32 joint_matrix = joint_matrices[joint];
            Vec3F32 transformed_position = Mat4F32_TransformPoint(joint_matrix, bind_position);
            Vec3F32 transformed_normal = Mat4F32_TransformDirection(joint_matrix, bind_normal);
            position = Vec3F32_Add(position, Vec3F32_Scale(transformed_position, weight));
            normal = Vec3F32_Add(normal, Vec3F32_Scale(transformed_normal, weight));
        }

        Vec3F32 normalized = Vec3F32_Normalize(normal);
        B8 normal_too_small = Vec3F32_Length(normalized) <= 0.000001f;
        if(normal_too_small)
        {
            normalized = V3(0.0f, 1.0f, 0.0f);
        }

        R3D_Vertex vertex = {};
        vertex.x = position.x;
        vertex.y = position.y;
        vertex.z = position.z;
        vertex.nx = normalized.x;
        vertex.ny = normalized.y;
        vertex.nz = normalized.z;
        vertex.u = bind_vertex->u;
        vertex.v = bind_vertex->v;
        vertex.r = bind_vertex->r;
        vertex.g = bind_vertex->g;
        vertex.b = bind_vertex->b;
        vertex.a = bind_vertex->a;
        out_vertices[vi] = vertex;
    }
    return true;
}
