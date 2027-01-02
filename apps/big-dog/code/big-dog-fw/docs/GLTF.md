# GLB/glTF (`gltf.h` + `deps/cgltf`)

Carga mínima de mallas GLB/glTF 2.0 sobre `cgltf` v1.15
(`deps/cgltf/cgltf.h`, MIT). Convierte primitivas de triángulos a `R3D_MeshData`
(pos3 + normal3 + uv2 + color4, índices U16) y devuelve por primitiva la
metadata de material: `baseColorFactor` lineal, `alphaMode`/`alphaCutoff`,
`doubleSided`, `KHR_materials_unlit`, `emissiveFactor`/`KHR_materials_emissive_strength`
(metadata lineal, sin `emissiveTexture`) y la textura `baseColorTexture` embebida
(bytes codificados + sampler + texcoord). Además extrae tabla plana de nodos,
skins (`JOINTS_0`/`WEIGHTS_0` + inverse bind matrices) y animaciones TRS
`LINEAR`/`STEP`, y expone evaluación de pose + skinning CPU (`GLTF_*_Pose`,
`GLTF_SkinMeshCPU`). No decodifica imágenes ni crea recursos GPU; no hay morph
targets, interpolación `CUBICSPLINE`, `JOINTS_1`/`WEIGHTS_1` ni scene graph
libre (más allá de la jerarquía plana padre/hijo de los nodos).

## API

```c
typedef enum GLTF_AlphaMode {
    GLTF_AlphaMode_Opaque = 0,
    GLTF_AlphaMode_Mask = 1,
    GLTF_AlphaMode_Blend = 2,
} GLTF_AlphaMode;

typedef enum GLTF_WrapMode {
    GLTF_WrapMode_Repeat = 0,        // default glTF
    GLTF_WrapMode_ClampToEdge = 1,
    GLTF_WrapMode_MirroredRepeat = 2,
} GLTF_WrapMode;

typedef enum GLTF_FilterMode {
    GLTF_FilterMode_Undefined = 0,   // filtro omitido en glTF; el backend elige
    GLTF_FilterMode_Nearest = 1,
    GLTF_FilterMode_Linear = 2,
    GLTF_FilterMode_NearestMipmapNearest = 3,
    GLTF_FilterMode_LinearMipmapNearest = 4,
    GLTF_FilterMode_NearestMipmapLinear = 5,
    GLTF_FilterMode_LinearMipmapLinear = 6,
} GLTF_FilterMode;

typedef struct GLTF_SamplerInfo {
    GLTF_WrapMode wrap_s;      // U; default Repeat
    GLTF_WrapMode wrap_t;      // V; default Repeat
    GLTF_FilterMode min_filter;
    GLTF_FilterMode mag_filter;
} GLTF_SamplerInfo;

typedef struct GLTF_Mesh {
    R3D_MeshData data;
    Vec4F32 base_color;         // RGBA lineal de pbrMetallicRoughness.baseColorFactor
    B8 skinned;                 // la primitiva tenía skin; se dibuja en bind pose
    B8 double_sided;            // material.doubleSided
    B8 unlit;                   // extensión KHR_materials_unlit
    GLTF_AlphaMode alpha_mode;  // OPAQUE default
    F32 alpha_cutoff;           // material.alphaCutoff (default 0.5)
    B8 has_base_color_texture;  // true si se copiaron bytes embebidos
    U32 base_color_texcoord;    // set TEXCOORD usado por baseColorTexture
    const U8 *base_color_image_bytes; // bytes codificados en el arena
    USize base_color_image_size;
    const char *base_color_image_mime; // mime NUL-terminado en el arena, o null
    GLTF_SamplerInfo base_color_sampler;
    U32 skin_index;            // índice en model->skins cuando skinned
    GLTF_VertexSkin *skin_vertices; // uno por vértice cuando skinned
    Vec3F32 emissive;          // RGB lineal: emissiveFactor * emissiveStrength
    B8 has_emissive;           // true si algún componente de emissive es > 0
} GLTF_Mesh;

#define GLTF_SKIN_MAX_INFLUENCES 4u

typedef struct GLTF_Node {
    S32 parent;                // índice en model->nodes, -1 = raíz
    Vec3F32 translation;
    QuatF32 rotation;
    Vec3F32 scale;
    Mat4F32 rest_local;        // matriz local (matrix o TRS) tal cual
    B8 has_matrix;             // nodo definido con matrix (no animable T/R/S)
} GLTF_Node;

typedef struct GLTF_Skin {
    U32 *joints;               // slot -> índice de nodo del modelo
    U32 joint_count;           // máximo 65535
    Mat4F32 *inverse_bind_matrices; // uno por slot; identidad si faltaba
} GLTF_Skin;

typedef struct GLTF_VertexSkin {
    U16 joints[4];             // slots de skin (no índices de nodo)
    F32 weights[4];            // normalizados, suma 1
} GLTF_VertexSkin;

typedef enum GLTF_AnimationInterpolation {
    GLTF_AnimationInterpolation_Linear = 0,
    GLTF_AnimationInterpolation_Step = 1,
} GLTF_AnimationInterpolation;

typedef enum GLTF_AnimationPath {
    GLTF_AnimationPath_Translation = 0,
    GLTF_AnimationPath_Rotation = 1,
    GLTF_AnimationPath_Scale = 2,
} GLTF_AnimationPath;

typedef struct GLTF_AnimationSampler {
    GLTF_AnimationInterpolation interpolation;
    U32 key_count;
    F32 *times;
    F32 *values; // key_count * components floats (T/S = 3, R = 4)
    U32 components;
} GLTF_AnimationSampler;

typedef struct GLTF_AnimationChannel {
    U32 node;
    U32 sampler;
    GLTF_AnimationPath path;
} GLTF_AnimationChannel;

typedef struct GLTF_Animation {
    const char *name;
    GLTF_AnimationChannel *channels;
    U32 channel_count;
    GLTF_AnimationSampler *samplers;
    U32 sampler_count;
    F32 duration;              // máximo tiempo de key entre samplers
} GLTF_Animation;

typedef struct GLTF_Pose {
    U32 node_count;
    U32 *order;                // padres antes que hijos
    Vec3F32 *translation;
    QuatF32 *rotation;
    Vec3F32 *scale;
    Mat4F32 *local;
    Mat4F32 *world;
} GLTF_Pose;

typedef struct GLTF_Model {
    GLTF_Mesh *meshes;
    U32 mesh_count;
    GLTF_Node *nodes;
    U32 node_count;
    GLTF_Skin *skins;
    U32 skin_count;
    GLTF_Animation *animations;
    U32 animation_count;
} GLTF_Model;

function B8 GLTF_LoadFromMemory(Arena *arena, const void *bytes, USize size,
                                GLTF_Model *out, ErrorStatus *err);
function B8 GLTF_LoadFile(Arena *arena, String8 path, GLTF_Model *out, ErrorStatus *err);
function R_TextureOptions GLTF_TextureOptions(const GLTF_SamplerInfo *sampler);

function GLTF_Pose GLTF_PoseAlloc(Arena *arena, const GLTF_Model *model);
function S32 GLTF_FindAnimation(const GLTF_Model *model, String8 name);
function void GLTF_EvaluatePose(const GLTF_Model *model, S32 animation_index,
                                F32 time_seconds, B8 loop, GLTF_Pose *pose);
function B8 GLTF_ComputeSkinMatrices(const GLTF_Model *model, U32 skin_index,
                                     const GLTF_Pose *pose, Mat4F32 *out_matrices);
function B8 GLTF_SkinMeshCPU(const GLTF_Mesh *mesh, const Mat4F32 *joint_matrices,
                             R3D_Vertex *out_vertices);
```

- La salida vive en el `arena` pasado (normalmente `assets`), incluidos los
  bytes de imagen y el string de mime. Se copian **antes** de `cgltf_free`, ya
  que los datos de `cgltf` apuntan al buffer de entrada o al heap interno.
- `err` distingue `ErrorCode_GLTF_Parse`, `ErrorCode_GLTF_InvalidData` y
  `ErrorCode_GLTF_Unsupported` (triángulos only, límite U16 de 65536 vértices).
- `GLTF_LoadFile` usa `Platform_FileLoad`; los GLB embebidos se parsean desde
  memoria y `cgltf_load_buffers` engancha el chunk BIN.
- Se itera cada nodo con `mesh` (si no hay nodos con mesh, todas las mallas) y
  se genera un `GLTF_Mesh` por primitiva; cada primitiva recibe la metadata de
  su propio material.
- **Zero-init**: un `GLTF_Mesh` a cero es un material opaco, no double-sided,
  lit, sin textura, sampler Repeat/Repeat + filtros `Undefined` y
  `alpha_cutoff = 0`. El loader siempre escribe `alpha_cutoff = 0.5` cuando no
  hay material o `alphaCutoff` no está presente.

### Material y textura base

- `base_color` es `pbrMetallicRoughness.baseColorFactor` en **lineal**
  (default `[1,1,1,1]`). `roughness`/`metallic` no se exponen todavía.
- `alpha_mode` mapea `OPAQUE`/`MASK`/`BLEND`; `alpha_cutoff` es el
  `alphaCutoff` de glTF (default `0.5`). La app decide el estado GPU:
  `Opaque` ignora alpha, `Mask` descarta fragmentos con alpha < cutoff,
  `Blend` usa blending transparente (normalmente depth write off).
- `double_sided` indica desactivar cull (o dibujar ambas caras); por defecto
  glTF es single-sided (`false`).
- `unlit` viene de `extensions.KHR_materials_unlit` en el material; la app
  debería usar un material unlit/basic en vez de iluminarlo.
- `emissive`/`has_emissive`: `emissiveFactor` lineal multiplicado por
  `KHR_materials_emissive_strength.emissiveStrength` (o `1` si la extensión no
  está); `has_emissive` es true si el resultado tiene algún componente `> 0`.
  `emissiveTexture` no se extrae todavía. Zero-init/default = `(0,0,0)` y
  `false` (los fixtures `tree.glb`/`elephant.glb` no tienen emisivo). La demo
  3D mapea `has_emissive` al flag `Emissive` de `R3D_Material` con intensidad 1
  y `LinearColor`.
- `baseColorTexture`:
  - Se resuelve `pbrMetallicRoughness.baseColorTexture.texture` →
    `texture->image` (y `texture->sampler` opcional) más
    `baseColorTexture.texCoord` (default `0`).
  - Sólo se soportan imágenes embebidas en un `bufferView` (caso GLB). Se
    copia el rango `view->offset .. view->offset + view->size` al arena; el
    loader **no** decodifica PNG/JPEG ni valida que los bytes sean una imagen
    válida.
  - `base_color_image_mime` es el `mimeType` del `image` copiado al arena (o
    `null` si no venía). `base_color_texcoord` es el índice de `TEXCOORD_n`
    (el loader sólo carga `TEXCOORD_0` en `R3D_Vertex`).
  - `base_color_sampler` traduce `wrapS`/`wrapT`/`minFilter`/`magFilter` a los
    enums propios; si la textura no tiene sampler se usan los defaults glTF
    (Repeat/Repeat, filtros `Undefined`).
  - Si la textura apunta a una imagen con **URI externo/data URI** (sin
    `bufferView`), no hay soporte de IO de imágenes: `has_base_color_texture`
    queda `false` y el resto de campos de textura quedan en default. No es un
    error de carga.
  - Si la imagen referenciada tiene `bufferView` pero sus datos faltan, están
    fuera de rango o el view está vacío, se falla con
    `ErrorCode_GLTF_InvalidData`.
  - Cuando `has_base_color_texture == false`, `base_color_texcoord`,
    `base_color_image_*` y `base_color_sampler` no son significativos (quedan
    en sus defaults).
- **Espacio de color**: `COLOR_0` y `baseColorFactor` de glTF son **lineales**.
  El loader los deja lineales; la app debe construir el material con
  `R3D_MaterialFlag_LinearColor` para que el shader no los decodifique como
  sRGB. Los bytes de `baseColorTexture` PNG/JPEG están codificados en **sRGB**
  según glTF: la app debe subirlos con `R_TextureColorSpace_Srgb` (SRV `_SRGB`,
  decodificación en hardware) antes de multiplicarlos por `base_color`.
- **`GLTF_TextureOptions(sampler)`**: traduce `GLTF_SamplerInfo` a
  `R_TextureOptions` para pasar a `R_TextureFromImageMemoryEx`:
  - `wrap_s/wrap_t`: `Repeat→Repeat`, `ClampToEdge→Clamp`,
    `MirroredRepeat→Mirror`.
  - `color_space = Srgb`; `anisotropic = false`, `max_anisotropy = 0`.
  - `magFilter`: `Nearest→Nearest`; el resto (incluido `Undefined`) →`Linear`.
  - `minFilter`:

    | glTF minFilter | min | mip | `generate_mipmaps` |
    | --- | --- | --- | --- |
    | `Undefined` | Linear | Linear | sí |
    | `Nearest` | Nearest | Linear | no |
    | `Linear` | Linear | Linear | no |
    | `NearestMipmapNearest` | Nearest | Nearest | sí |
    | `LinearMipmapNearest` | Linear | Nearest | sí |
    | `NearestMipmapLinear` | Nearest | Linear | sí |
    | `LinearMipmapLinear` | Linear | Linear | sí |

  Un sampler nulo (o el `GLTF_SamplerInfo` zero-init) produce los defaults glTF:
  Repeat/Repeat, Linear/Linear, mips activados y espacio sRGB. La demo 3D usa
  esta función al crear las texturas embebidas de los GLB.
- **Color de vértice/UV**: `COLOR_0` VEC3/VEC4 (float o entero normalizado) se
  lee con `cgltf_accessor_read_float`; si falta queda blanco. UV faltante queda
  en 0.
- **Transform de nodo**: se aplana al cargar (posición y normal matrix). En
  nodos con `skin` se ignora el transform del nodo (regla glTF) y se carga la
  malla tal cual (bind pose). Para los fixtures actuales ambos nodos son
  identidad y el bind pose del elefante es la pose estática de pie.
- **Winding**: glTF es right-handed CCW; coincide con el pipeline R3D
  (`CullMode = BACK`, `FrontCounterClockwise = TRUE`), sin invertir índices.
- **Índices**: se leen con `cgltf_accessor_read_index`. Si la primitiva no trae
  índices se generan 0..vertex_count-1; el conteo debe ser múltiplo de 3.
- `skinned` queda informativo para la app.

### Nodos, skin y animaciones

- **Nodos**: se copian todos los nodos a una tabla plana (`GLTF_Node`);
  `parent` se resuelve con `cgltf_node_index` (-1 para raíces), la TRS rest se
  toma de `translation`/`rotation`/`scale` y `rest_local` de
  `cgltf_node_transform_local` (copia a `Mat4F32.m`, column-major).
  `has_matrix` marca nodos con `matrix`. Los transforms de nodos con `skin` se
  siguen ignorando al cargar vértices (regla glTF: quedan en bind pose).
- **Skins**: cada `GLTF_Skin` mapea slots de joint a índices de `model->nodes`
  y guarda `inverse_bind_matrices` (leídas con 16 floats column-major; si el
  accessor falta se usa identidad). Se rechaza `joint_count > 65535`
  (`Unsupported`) y un accessor IBM que no sea `MAT4`/cantidad coincidente
  (`InvalidData`). Los `joints` de vértice (`GLTF_VertexSkin`) se validan
  contra `skin->joints_count` (`InvalidData`) y usan `U16`.
- **Skinning por primitiva**: si el nodo tiene `skin`, la primitiva debe traer
  `JOINTS_0` y `WEIGHTS_0` (VEC4, misma cantidad que `POSITION`); faltantes o
  cantidades/tipos inválidos dan `InvalidData`. Presencia de
  `JOINTS_1`/`WEIGHTS_1` da `Unsupported`. Los pesos `<= 0` se ignoran y el
  resto se normaliza a suma 1; una suma `<= 1e-8` es `InvalidData`. La malla
  queda con `skinned = true`, `skin_index` y `skin_vertices`; las no-skinned
  conservan el camino anterior (transform de mundo aplanado, sin datos de
  skin).
- **Animaciones**: se copian nombre (NUL-terminado en arena si existe),
  samplers y canales. Interpolación `LINEAR` y `STEP`; `CUBICSPLINE` se rechaza
  con `Unsupported`. Cada sampler exige input `SCALAR` con `>= 1` clave y
  tiempos no decrecientes, output de igual cantidad de claves y componentes
  VEC3 (translation/scale) o VEC4 (rotation). Los canales validan nodo y
  sampler en rango y componentes según path; los canales de morph weights se
  omiten y un canal que apunta a un nodo con `matrix` se rechaza con
  `Unsupported`. `duration` es el máximo tiempo de clave entre samplers.
- **Evaluación de pose (`GLTF_PoseAlloc` / `GLTF_EvaluatePose`)**:
  `PoseAlloc` reserva los arrays en el arena y arma `order` padres-antes-que-
  hijos (raíces, índices inválidos y ciclos se rompen de forma determinística;
  input inválido devuelve pose zero-init). `EvaluatePose` copia la TRS rest y,
  si `animation_index` es válido, muestrea cada canal: `key_count == 1` usa
  clave 0; tiempos antes de la primera/después de la última clave clampean;
  búsqueda lineal de intervalo; `STEP` copia la clave anterior y `LINEAR`
  interpola T/S lineal y R con `QuatF32_Slerp`. Tiempo: `duration <= 0` usa 0;
  con `loop` envuelve con `t - floor(t/duration)*duration` (clamp `>= 0`,
  duración exacta vuelve a 0); sin loop clampea a `[0, duration]`. Luego
  recompone `local` (`has_matrix ? rest_local : Mat4F32_Compose(t,r,s)`) y
  `world` en orden de `order`. Si `animation_index < 0` o es inválido queda la
  pose rest/bind.
- **Skinning CPU**: `GLTF_ComputeSkinMatrices` calcula
  `world[joint] * inverse_bind_matrix` por slot (identidad si falta IBM).
  `GLTF_SkinMeshCPU` recorre cada vértice y suma
  `weight * Mat4F32_TransformPoint(joint_matrix, bind_pos)` y
  `weight * Mat4F32_TransformDirection(joint_matrix, bind_normal)` (upper 3x3,
  igual que three.js), normaliza la normal resultante con fallback `(0,1,0)`
  si es diminuta, y copia UV/color. `QuatF32_Slerp` (en `math3d.h`) usa camino
  corto (`dot < 0` niega el segundo), lerp normalizado si `dot > 0.9995` y
  pesos `sin` en el resto; quaterniones cero se normalizan a identidad.

## Assets de test

`apps/big-dog/assets/models/` contiene `tree.glb` (1.074 tris, estático) y
`elephant.glb` (1.514 tris, 26 huesos, 28 nodos, animación `Walk` de 1.0 s con
78 canales lineales de 25 claves; skinning CPU en runtime desde el demo).
Ambos usan `COLOR_0` VEC3 float lineal, sin UVs ni texturas.

`tests/gltf_test.cpp` (en `test.bat`) valida errores de parseo/archivo faltante,
conteos de vértices/índices, rangos de índices, normales unitarias, UV cero,
colores lineales, bounds, flags de skinning y defaults de material de ambos
fixtures; para el elefante verifica nodos/skin/IBM, pesos normalizados e
índices de joint válidos, animación `Walk` (duración, 78 canales/samplers
lineales, 25 claves, componentes, primera/última clave iguales). Además
construye en memoria GLBs sintéticos para `baseColorFactor` lineal,
`alphaMode`/`alphaCutoff`, `doubleSided`, `KHR_materials_unlit`,
`emissiveFactor` con y sin `KHR_materials_emissive_strength` (p.ej.
`[0.25,0.5,0.75] * 2 -> [0.5,1.0,1.5]`), `baseColorTexture` embebida (bytes,
tamaño, mime, texcoord y sampler), una segunda primitiva `BLEND` sin textura,
normalización de pesos
`[1,3,0,0] -> [.25,.75,0,0]`, y errores `InvalidData` por joint fuera de rango
o `WEIGHTS_0` faltante. También cubre `GLTF_TextureOptions` para sampler
nulo/undefined, wrap clamp/mirror, los seis filtros de minificación y
`magFilter` nearest/linear. `tests/skin_test.cpp` cubre evaluación de pose,
matrices de skin, blend ponderado y la integración con `elephant.glb`
(pose rest vs `Walk`, wrap/loop/clamp, artefacto
`BUILD.out/Elephant_walk_test.png`).

## No soportado (por ahora)

- Morph targets (`targets`, canales `weights` se omiten), interpolación
  `CUBICSPLINE`, `JOINTS_1`/`WEIGHTS_1` (más de 4 influencias), canales de
  animación sobre nodos con `matrix`, blend/crossfade de animaciones,
  instancing y scene graph genérico (sólo tabla plana de nodos + jerarquía
  padre/hijo para pose/skinning).
- Primitivas no-triángulo (strips/fans, líneas, puntos).
- Decodificación de imágenes, creación de texturas GPU y carga de imágenes por
  URI externo/data URI (la app decodifica con `R_TextureFromImageMemoryEx`);
  mapas PBR (metallic/roughness, normal, occlusion, `emissiveTexture`),
  `emissiveFactor` escalar/strength ya cubierto como metadata, y
  `KHR_texture_transform`.
- Más de 65536 vértices por primitiva (límite del índice U16 del pipeline R3D).
- Extensiones (Draco, meshopt, KTX2/Basis, etc.).
