#pragma once

// Minimal scene graph over render3d.h: a flat contiguous array of nodes with
// parent-before-child hierarchy, local TRS/world matrices, optional GPU mesh +
// material + CPU pick mesh, and visibility. Per frame the caller updates
// transforms/materials/visibility, calls Scene3D_UpdateWorld, optionally
// Scene3D_Raycast for picking, then Scene3D_BuildDrawList into an
// R3D_DrawList. No dirty flags, events, layers, cloning or serialization.

#include "base.h"
#include "render3d.h"

// Zero-initialization contract:
// - Scene3D_Scene zero-init is a valid empty scene (no arena, no nodes):
//   UpdateWorld/BuildDrawList/Raycast are no-ops and AddNode returns -1.
//   Scene3D_Begin initializes it with an arena.
// - Scene3D_Node zero-init is a valid hidden identity-ish node: visible = 0 so
//   it is skipped by draw and raycast, parent = 0 is treated as invalid/root if
//   self/forward, mesh/pick_mesh/name are empty. Nodes created with AddNode are
//   visible = true and have arena-owned names.
// - `parent` must be -1 (root) or an existing node index < the new node index.
//   UpdateWorld treats out-of-range/self/forward parents as roots.
// - Node pointers returned by NodeAt (or internal references) are invalidated
//   when AddNode grows the node array; indices stay valid.
typedef struct Scene3D_Node
{
    S32 parent;             // -1 = root; parent must be < this node's index
    Vec3F32 translation;
    QuatF32 rotation;
    Vec3F32 scale;
    Mat4F32 local;          // T * R * S, recomputed by UpdateWorld
    Mat4F32 world;          // parent.world * local (or local for roots)
    const R3D_GPUMesh *mesh; // persistent GPU mesh, null = draw skipped
    R3D_Material material;  // stored by value; copied when building draw list
    const R3D_MeshData *pick_mesh; // optional CPU mesh for raycast; null = not pickable
    String8 name;           // arena-owned, NUL-terminated clone of the AddNode name
    B8 visible;             // gates both drawing and raycast; AddNode sets true
} Scene3D_Node;

typedef struct Scene3D_Scene
{
    Arena *arena;
    Scene3D_Node *nodes;
    U32 node_count;
    U32 node_cap;
} Scene3D_Scene;

function void
Scene3D_Begin(Scene3D_Scene *scene, Arena *arena)
{
    if(!scene)
    {
        return;
    }

    Platform_MemZero(scene, sizeof(*scene));
    scene->arena = arena;

    B8 has_arena = arena != null;
    if(has_arena)
    {
        U32 initial_cap = 16u;
        scene->nodes = PushArrayZero(arena, Scene3D_Node, initial_cap);
        scene->node_cap = initial_cap;
    }
}

function Scene3D_Node *
Scene3D_NodeAt(Scene3D_Scene *scene, S32 index)
{
    B8 scene_valid = scene != null;
    B8 index_valid = scene_valid && index >= 0 && (U32)index < scene->node_count;
    if(!index_valid)
    {
        return null;
    }
    return &scene->nodes[index];
}

// Appends a node. `parent` is -1 or an existing node index (< new index).
// Copies `name` into the scene arena with a NUL terminator. New nodes default
// to visible = true with null mesh/material/pick_mesh. Returns the new index,
// or -1 on invalid scene/arena/parent/capacity.
function S32
Scene3D_AddNode(Scene3D_Scene *scene, S32 parent, Vec3F32 translation,
                QuatF32 rotation, Vec3F32 scale, String8 name)
{
    B8 scene_valid = scene != null && scene->arena != null;
    if(!scene_valid)
    {
        return -1;
    }

    B8 parent_valid = parent == -1 ||
                      (parent >= 0 && (U32)parent < scene->node_count);
    if(!parent_valid)
    {
        return -1;
    }

    B8 index_capacity_ok = scene->node_count <= (U32)S32_Max;
    if(!index_capacity_ok)
    {
        return -1;
    }

    B8 needs_grow = scene->node_count >= scene->node_cap;
    if(needs_grow)
    {
        U32 new_cap = scene->node_cap ? scene->node_cap * 2u : 16u;
        B8 grow_ok = new_cap > scene->node_cap && new_cap <= (U32)S32_Max + 1u;
        if(!grow_ok)
        {
            return -1;
        }
        Scene3D_Node *new_nodes = PushArrayZero(scene->arena, Scene3D_Node, new_cap);
        if(scene->node_count > 0)
        {
            Platform_MemCopy(new_nodes, scene->nodes,
                             scene->node_count * sizeof(Scene3D_Node));
        }
        scene->nodes = new_nodes;
        scene->node_cap = new_cap;
    }

    S32 index = (S32)scene->node_count;
    Scene3D_Node *node = &scene->nodes[scene->node_count];
    scene->node_count += 1u;
    Platform_MemZero(node, sizeof(*node));

    node->parent = parent;
    node->translation = translation;
    node->rotation = rotation;
    node->scale = scale;
    node->local = Mat4F32_Compose(translation, rotation, scale);
    node->world = node->local;
    node->name = String8_CloneZ(scene->arena, name);
    node->visible = true;
    return index;
}

function void
Scene3D_SetNodeTRS(Scene3D_Scene *scene, S32 index, Vec3F32 translation,
                   QuatF32 rotation, Vec3F32 scale)
{
    Scene3D_Node *node = Scene3D_NodeAt(scene, index);
    if(!node)
    {
        return;
    }

    node->translation = translation;
    node->rotation = rotation;
    node->scale = scale;
    node->local = Mat4F32_Compose(translation, rotation, scale);
}

function void
Scene3D_SetMesh(Scene3D_Scene *scene, S32 index, const R3D_GPUMesh *mesh,
                R3D_Material material, const R3D_MeshData *pick_mesh)
{
    Scene3D_Node *node = Scene3D_NodeAt(scene, index);
    if(!node)
    {
        return;
    }

    node->mesh = mesh;
    node->material = material;
    node->pick_mesh = pick_mesh;
}

function void
Scene3D_SetMaterial(Scene3D_Scene *scene, S32 index, R3D_Material material)
{
    Scene3D_Node *node = Scene3D_NodeAt(scene, index);
    if(!node)
    {
        return;
    }

    node->material = material;
}

function void
Scene3D_SetVisible(Scene3D_Scene *scene, S32 index, B8 visible)
{
    Scene3D_Node *node = Scene3D_NodeAt(scene, index);
    if(!node)
    {
        return;
    }

    node->visible = visible;
}

// Recomputes local = Compose(T, R, S) and world = parent.world * local (or
// local for roots) in node array order. Because AddNode enforces parent < index,
// a single linear pass resolves the whole hierarchy. Invalid/self/forward
// parents fall back to root behavior.
function void
Scene3D_UpdateWorld(Scene3D_Scene *scene)
{
    B8 scene_valid = scene != null;
    if(!scene_valid)
    {
        return;
    }

    for(U32 i = 0; i < scene->node_count; i += 1u)
    {
        Scene3D_Node *node = &scene->nodes[i];
        node->local = Mat4F32_Compose(node->translation, node->rotation, node->scale);

        B8 has_parent = node->parent >= 0;
        B8 parent_in_range = has_parent && (U32)node->parent < i;
        if(parent_in_range)
        {
            const Scene3D_Node *parent = &scene->nodes[node->parent];
            node->world = Mat4F32_Multiply(parent->world, node->local);
        }
        else
        {
            node->world = node->local;
        }
    }
}

// Pushes one command per visible node with a non-null mesh and index_count > 0,
// in node array order. Uses R3D_PushGPUMesh so triangles and lines both work
// (use an Unlit material for lines); transparent sorting stays in the backend.
function void
Scene3D_BuildDrawList(Scene3D_Scene *scene, R3D_DrawList *dl)
{
    B8 scene_valid = scene != null;
    B8 args_valid = scene_valid && dl != null;
    if(!args_valid)
    {
        return;
    }

    for(U32 i = 0; i < scene->node_count; i += 1u)
    {
        Scene3D_Node *node = &scene->nodes[i];
        B8 has_mesh = node->mesh != null;
        B8 mesh_drawable = has_mesh && node->mesh->index_count > 0;
        B8 should_draw = node->visible != 0 && mesh_drawable;
        if(should_draw)
        {
            R3D_PushGPUMesh(dl, node->mesh, node->world, node->material);
        }
    }
}

// CPU raycast against visible nodes with a non-null pick_mesh, using the node's
// current world matrix and R3D_RaycastMesh. Keeps the nearest positive t;
// ties keep the earlier node in array order. Outputs are written only on a hit
// (both may be null). Returns true when any node was hit.
function B8
Scene3D_Raycast(const Scene3D_Scene *scene, Ray3F32 ray, F32 *out_t, S32 *out_node)
{
    B8 scene_valid = scene != null && scene->node_count > 0;
    if(!scene_valid)
    {
        return false;
    }

    F32 best_t = 1.0e30f;
    S32 best_node = -1;
    B8 any_hit = false;

    for(U32 i = 0; i < scene->node_count; i += 1u)
    {
        const Scene3D_Node *node = &scene->nodes[i];
        B8 pickable = node->visible != 0 && node->pick_mesh != null;
        if(!pickable)
        {
            continue;
        }

        F32 t = 0.0f;
        B8 hit = R3D_RaycastMesh(node->pick_mesh, node->world, ray, &t);
        B8 closer = hit && t < best_t;
        if(closer)
        {
            best_t = t;
            best_node = (S32)i;
            any_hit = true;
        }
    }

    B8 found_hit = any_hit && best_node >= 0;
    if(found_hit)
    {
        if(out_t)
        {
            *out_t = best_t;
        }
        if(out_node)
        {
            *out_node = best_node;
        }
    }
    return found_hit;
}
