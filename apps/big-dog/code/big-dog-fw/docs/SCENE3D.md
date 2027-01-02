# Scene graph mínimo (`scene3d.h`)

Capa mínima sobre `render3d.h` para ordenar objetos 3D en una escena con
jerarquía simple, transformaciones locales/mundiales, visibilidad, dibujo y
picking CPU. No es el `Object3D` completo de three.js: solo cubre lo que usa la
demo 3D y lo que se puede testear sin GPU.

## 1. Estructuras

```c
typedef struct Scene3D_Node
{
    S32 parent;                 // -1 = raíz; debe ser < índice del nodo
    Vec3F32 translation;
    QuatF32 rotation;
    Vec3F32 scale;
    Mat4F32 local;              // T * R * S
    Mat4F32 world;              // parent.world * local (o local en raíces)
    const R3D_GPUMesh *mesh;    // malla GPU persistente; null = no se dibuja
    R3D_Material material;      // por valor; se copia al construir el draw list
    const R3D_MeshData *pick_mesh; // malla CPU opcional para raycast; null = no pickable
    String8 name;               // copia arena-owned con NUL (String8_CloneZ)
    B8 visible;                 // gatea dibujo y raycast
} Scene3D_Node;

typedef struct Scene3D_Scene
{
    Arena *arena;
    Scene3D_Node *nodes;
    U32 node_count;
    U32 node_cap;
} Scene3D_Scene;
```

Semántica de zero-init (ver `DESIGN.md §3.1`):

- `Scene3D_Scene s = {};` es una escena vacía válida: `UpdateWorld`,
  `BuildDrawList` y `Raycast` son no-ops y `AddNode` devuelve `-1`.
  `Scene3D_Begin(&s, arena)` la inicializa con un arena y reserva capacidad
  inicial (16 nodos).
- `Scene3D_Node n = {};` es un nodo oculto válido (`visible == 0`), sin malla ni
  `pick_mesh`, con nombre vacío. `AddNode` crea nodos con `visible = true` y el
  nombre copiado al arena de la escena; los nodos agregados son siempre
  visibles hasta llamar `Scene3D_SetVisible`.
- Los nodos viven en un array contiguo que crece duplicando capacidad en el
  arena (`PushArrayZero` + `MemCopy`) y queda abandonado hasta el reset del
  arena. Los **índices** de nodo son estables; los **punteros** devueltos por
  `Scene3D_NodeAt` quedan invalidados al agregar nodos.
- `parent` debe ser `-1` o un índice existente menor al índice nuevo
  (parent-before-child). `AddNode` rechaza cualquier otro valor con `-1`.
  `UpdateWorld` tolera datos corruptos: un `parent` negativo distinto de `-1`,
  igual al propio índice o mayor/igual al índice se trata como raíz.
- `String8` del nombre: `AddNode` clona con `String8_CloneZ`, así que
  `name.data[name.len] == 0` siempre (incluso para nombre vacío).

## 2. API

- `Scene3D_Begin(scene, arena)`: zero-init + arena + capacidad inicial.
- `Scene3D_NodeAt(scene, index)`: puntero al nodo o `null` si el índice no es
  válido. No retener punteros a través de `AddNode`.
- `Scene3D_AddNode(scene, parent, translation, rotation, scale, name)`: agrega
  un nodo, devuelve el índice nuevo o `-1` si la escena/arena/parent/capacidad
  no son válidos. `mesh`, `material` y `pick_mesh` arrancan vacíos; se cargan
  con `SetMesh`.
- `Scene3D_SetNodeTRS(scene, index, translation, rotation, scale)`: actualiza
  T/R/S y `local`; `world` se recalcula en `UpdateWorld`.
- `Scene3D_SetMesh(scene, index, mesh, material, pick_mesh)`: setea malla GPU,
  material por valor y malla CPU de picking. `pick_mesh` puede ser `null`
  (nodo no pickable). `mesh` puede ser `null` (no se dibuja).
- `Scene3D_SetMaterial(scene, index, material)`: cambia solo el material; útil
  para toggles por frame (`Specular`, `NormalDebug`, etc.) sin tocar la malla.
- `Scene3D_SetVisible(scene, index, visible)`: prende/apaga el nodo. La
  visibilidad es **por nodo**, no se hereda a los hijos.
- `Scene3D_UpdateWorld(scene)`: recorre los nodos en orden lineal, recalcula
  `local = Mat4F32_Compose(T, R, S)` y `world = parent.world * local` (o
  `local` si es raíz). Como `parent < index`, una sola pasada resuelve toda la
  jerarquía; se permiten múltiples raíces (`parent = -1`). Un cuaternión cero
  se comporta como identidad (comportamiento de `Mat4F32_Compose`).
- `Scene3D_BuildDrawList(scene, dl)`: por cada nodo en orden de array, si
  `visible && mesh && mesh->index_count > 0`, llama
  `R3D_PushGPUMesh(dl, mesh, world, material)`. El nodo con malla inválida
  (topología/paridad) es rechazado por `R3D_PushGPUMesh` sin emitir comando y
  el resto sigue. El orden de nodos es el orden de emisión; los opacos
  conservan ese orden y los transparentes se ordenan en el backend con
  `R3D_SortCommands`. Líneas funcionan naturalmente si la malla tiene
  `R3D_Topology_Lines` y el material es `R3D_MaterialLine`/`Unlit`.
- `Scene3D_Raycast(scene, ray, out_t, out_node)`: recorre los nodos en orden,
  ignora `visible == 0` y `pick_mesh == null`, y llama
  `R3D_RaycastMesh(node->pick_mesh, node->world, ray, &t)` con el `world`
  actual (llamar antes a `UpdateWorld`). Se queda con el `t` positivo más
  cercano; empates conservan el nodo anterior en orden de array. Devuelve `true`
  si hay impacto y escribe `out_t`/`out_node` solo en ese caso (ambos pueden ser
  `null`). En miss no modifica las salidas.

## 3. Flujo por frame

```c
// Init (arena de assets):
Scene3D_Scene scene = {};
Scene3D_Begin(&scene, &assets);
S32 node = Scene3D_AddNode(&scene, -1, V3(0, 0, 0), QuatF32_Identity(),
                           V3(1, 1, 1), S("Cubo"));
Scene3D_SetMesh(&scene, node, &gpu_mesh, R3D_MaterialLit(V4(1, 1, 1, 1)),
                &cpu_mesh);

// Cada frame:
Scene3D_SetNodeTRS(&scene, node, pos, rot, V3(1, 1, 1));
Scene3D_SetMaterial(&scene, node, material);
Scene3D_UpdateWorld(&scene);
Scene3D_Raycast(&scene, pick_ray, &t, &hit_node); // opcional, tras UpdateWorld
Scene3D_BuildDrawList(&scene, &draw_list);
```

El `R3D_DrawList` sigue siendo el dueño de cámara, luces, clear, fog, noise,
viewport/scissor y límites de point lights; el scene graph no guarda estado de
escena ni de render. El material se guarda por valor en el nodo, así que si un
toggle cambia el material hay que llamar `SetMaterial` (o `SetMesh`) antes de
`BuildDrawList`. No hay dirty flags ni caché: `UpdateWorld` recalcula todo
linealmente cada frame, suficiente para las decenas de nodos de la demo.

## 4. Uso en la demo 3D

`demos/demo_3d.h` construye una `Scene3D_Scene` en `Demo3D_Init` con nodos para
todos los objetos de la demo, en el mismo orden de dibujo anterior:

- `"Piso"`: plano 24×24 en `y=-1.5`, `pick_mesh = cpu_plane`.
- `"Grilla"` y `"Ejes"`: mallas Lines con `R3D_MaterialLine` blanco, sin
  `pick_mesh`; visibilidad ligada a los checkboxes.
- `"Árbol"` y `"Elefante"`: un nodo por primitiva GLB, con el material derivado
  de la metadata glTF. El elefante usa `pick_mesh` con copia de la malla CPU y
  puntero a `elephant_skinned_vertices` para la malla skinneada; el buffer de
  vértices se actualiza en CPU y el `pick_mesh` apunta al mismo array vivo.
- `"Esfera"` y `"Cubo"`: nodos dinámicos con TRS actualizado por frame
  (`Cubo` con cuaternión `qy * qx` equivalente a `RotateY * RotateX`), material
  recalculado por frame para `Specular`/`NormalDebug`.
- `"Aristas"` y `"Wireframe"`: hijos del nodo `"Cubo"` con `translation = 0` y
  `scale = 1.002`; el `world` resultante es `cube_world * Scale(1.002)`,
  equivalente al overlay anterior.
- `"Luz"` ×3: marcadores esfera unlit en las posiciones de las point lights;
  ocultos cuando `Point lights` está apagado. Sin `pick_mesh`.
- `"Selección"`: marcador esfera unlit amarillo en el punto de impacto;
  oculto salvo `has_selection`. Sin `pick_mesh`.

El picking de la demo (`Demo3D_PickAt`) hace un único `Scene3D_Raycast` y usa
el nombre del nodo impactado como texto de selección (`"Piso"`, `"Cubo"`,
`"Esfera"`, `"Árbol"`, `"Elefante"` o `"Nada"`). Los nodos de líneas,
marcadores y selección tienen `pick_mesh = null`, así que no son pickables. El
resto de la demo (cámara orbital, auto-orbit/reset, toggles de fog/normal
debug/specular, walk del elefante, UI de selección) se mantiene igual.

## 5. Tests

`tests/scene3d_test.cpp` (en `test.bat`, consola sin D3D):

- Zero-init de `Scene3D_Scene`/`Scene3D_Node`, `Begin`, `AddNode` raíz/hijo,
  rechazo de parents inválidos, nombre copiado y con NUL, crecimiento del array
  preservando datos e índices, `NodeAt` inválido.
- Contrato de nodo zero-init: oculto, no dibuja ni pickea; al hacerlo visible
  dibuja con su matriz calculada (escala cero sigue siendo singular para
  raycast).
- `local`/`world` con jerarquía padre-hijo-nieto, rotación/escala no uniforme,
  múltiples raíces, cuaternión cero, cambio de TRS + `UpdateWorld`, índices
  inválidos en setters y parents corruptos tratados como raíz.
- `BuildDrawList`: skips por oculto/sin malla/malla vacía/malla inválida,
  orden de nodos, malla apuntada, `model = world`, material/flags/textura,
  líneas con topología `Lines`, updates de visibilidad/material/TRS y `SetMesh`
  con `null`.
- `Raycast`: caja/plano transformados, jerarquía con `world`, más cercano entre
  dos nodos, empate por orden, ignorar ocultos/`pick_mesh` nulo/malla Lines,
  `out_t`/`out_node` opcionales, miss sin tocar salidas, rayo degenerado,
  escena nula y visibilidad no heredada a hijos.

## 6. Fuera de alcance (intencional)

- `Object3D` completo: eventos, `layers`, `userData`, `clone`,
  serialización, `traverse`, `renderOrder`/`groupOrder`, `Scene.background`,
  `overrideMaterial`, environment.
- Tipos de objeto (`Mesh`, `Line`, `Points`, `Sprite`, `Camera` como nodos),
  multi-material por `groups`/submeshes, morphs/skinning en nodos.
- Dirty flags/caché de matrices, reparenting/borrado/inserción arbitraria,
  búsqueda por nombre, ordenamiento topológico general.
- Frustum culling, bounds por nodo, BVH, layers de raycast, sorting
  front-to-back de opacos.
- Estado de escena (clear/fog/luces/point lights) dentro del scene graph: sigue
  viviendo en `R3D_DrawList` (`render3d.h`).
