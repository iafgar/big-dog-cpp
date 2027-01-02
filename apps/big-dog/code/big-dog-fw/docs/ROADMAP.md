# ROADMAP — paridad funcional con three.js

Objetivo: evaluar qué capacidades de three.js nos faltan y decidir cuáles
conviene implementar en big-dog-fw. No buscamos paridad literal con un motor de
escena generalista: el criterio es utilidad para demos 2D/3D sencillas y
costo/riesgo de testearlas con nuestra infraestructura actual.

## Base actual

- Math 3D: `Vec3`, `Mat4`/`Mat3` column-major, perspectiva/ortho D3D `0..1`,
  `lookAt`, inversa, normal matrix.
- Geometría CPU: box/plane/sphere procedural, mallas GLB vía `cgltf` con
  skinning/animación mínima CPU (`Walk` del elefante) y VB dinámico, índice U16.
- Pipeline 3D: depth test/write, cull back, Lambert con ambiente + 1
  directional + hasta 4 point lights, unlit, textura base, vertex color, flag
  de color lineal para glTF, sampler Perlin con wrap; extensiones Phong
  specular, emissive, normal debug, fog linear/exp2 y metadata emissive de GLB.
  Tone mapping sigue diferido.
- Renderer 2D/UI batched: primitivas, SDF, texto FreeType, scissor, alpha blend,
  texturas con `R_TextureOptions` (filtros min/mag/mip, wrap clamp/repeat/mirror,
  anisotropía, SRV sRGB/UNORM y mipmaps CPU).
- Target interno sRGB, MSAA opcional, screenshot, WARP fallback, tests de
  consola, loader GLB estático (`gltf.h`, `cgltf`).

---

## Progreso

- [x] **Math/cámara/frustum/picking**: `QuatF32`, `Box3F32`, `SphereF32`,
  `FrustumF32`, `Camera3DF32`, `Ray3F32` (`math3d.h`, `tests/math3d_test.cpp`).
- [x] **Cámara orbital + ray picking (demo 3D)**: estado orbital en
  `Demo3DState` (target/yaw/pitch/distancia/auto-orbit, defaults equivalentes a
  la vista original), drag derecho = orbitar, drag medio = pan, rueda = zoom,
  botones "Auto-orbit"/"Reset cámara" y gating contra el rect del contenido UI;
  `R3D_RaycastMesh` CPU en `render3d.h` con selección por click de piso, cubo,
  esfera, árbol y elefante skinned, info en sidebar y marcador de impacto
  (`tests/render3d_test.cpp`, `docs/RENDER3D.md`). Faltan controles genéricos
  (`OrbitControls`/`TransformControls`), raycast por bounds/BVH y gizmos.
- [x] **Infra de tests 3D**: rasterizador CPU determinístico con depth, culling,
  UV, alpha blend y Lambert (`tests/raster3d.h`, `tests/raster3d_test.cpp` +
  PNG en `BUILD.out/Raster3D_test.png`).
- [x] **Loader GLB — metadatos**: `alphaMode`/`alphaCutoff`, `doubleSided`,
  `unlit`, extracción de bytes/mime/sampler de `baseColorTexture` embebida
  (`gltf.h`, `tests/gltf_test.cpp`, `docs/GLTF.md`). Falta decodificar/subir la
  textura y aplicar el estado en el renderer.
- [x] **Skinning + animación mínima (elefante `Walk`)** (parcial): el loader
  extrae tabla de nodos, skins (joints + IBM), `JOINTS_0`/`WEIGHTS_0`
  normalizados y animaciones TRS `LINEAR`/`STEP` (rechaza `CUBICSPLINE`,
  `JOINTS_1`/`WEIGHTS_1`, canales sobre nodos `matrix`; omite morph weights).
  Evaluación de pose (`GLTF_PoseAlloc`, `GLTF_EvaluatePose`,
  `QuatF32_Slerp`), `GLTF_ComputeSkinMatrices`, `GLTF_SkinMeshCPU` y VB
  dinámico (`R3D_MeshUsage_DynamicVertex`, `R3D_GPUMeshCreateEx`,
  `R3D_GPUMeshUpdateVertices`). El demo anima el elefante en CPU y lo togglea
  con "Animar elefante" (`tests/gltf_test.cpp`, `tests/skin_test.cpp`,
  `tests/math3d_test.cpp`, `docs/GLTF.md`). Faltan morph targets, blend/
  crossfade, skinning GPU y más de 4 influencias por vértice.
- [x] **Buffers GPU estáticos por mesh**: `R3D_GPUMesh` sube vértices/índices
  una vez a buffers D3D11 inmutables (`D3D11_USAGE_IMMUTABLE`, U16); los
  comandos por frame sólo guardan puntero a malla y estado, sin copiar
  geometría al arena.
- [x] **Texturas — opciones/samplers** (parcial): `texture.h` + `R_TextureOptions`
  con filtros min/mag/mip, wrap clamp/repeat/mirror, anisotropía, SRV
  `_SRGB`/UNORM y cadena de mipmaps CPU sRGB-aware; `GLTF_TextureOptions` mapea
  samplers glTF (`tests/texture_test.cpp`, `tests/gltf_test.cpp`). Falta LOD
  bias, UV transform, sampler cacheado y texturas comprimidas/arrays.
- [x] **Estado de material y renderer 3D** (parcial): alpha test, blend
  transparente con depth write off, double-sided, líneas/wireframe, clear/
  background por escena (`R3D_SetClearColor`, sRGB→lineal al target interno) y
  viewport/scissor 3D en píxeles con restauración de estado del target antes
  del pase 2D. Faltan estados por material más finos (depth func/mask
  configurables, color mask, polygon offset, stencil, alpha-to-coverage),
  two-pass de double-sided transparente y wireframe de mallas triangle en el
  pipeline base (hoy vía `R3D_MakeWireframe`/líneas).
- [x] **Materiales Phong/emissive/normal debug + fog simple** (parcial):
  flags `Specular`/`Emissive`/`NormalDebug` y campos en `R3D_Material`,
  resolución en `R3D_PushGPUMesh`, CB de 544 bytes, shader Blinn-Phong aditivo
  (directional + point lights), emissive aditivo, normal debug en view space
  (`0.5+0.5*n`) y fog linear/exp2 por escena con `R3D_SetFogLinear/Exp2/
  ClearFog` y factores CPU (`R3D_FogFactorLinear/Exp2`) en `render3d.h` +
  `render_d3d11.h` + `tests/raster3d.h`/tests. Toggles en la demo 3D
  ("Specular", "Normal debug", "Niebla"), sin tocar cámara/picking/skinning.
  `RENDER3D.md` documenta fórmulas y CB. Faltan tone mapping y mapas
  (normal/emissive texture); PBR sigue fuera de objetivo.
- [x] **GLB emissive metadata**: `GLTF_Mesh.emissive`/`has_emissive` combinan
  `emissiveFactor` lineal con `KHR_materials_emissive_strength` (default 1) y
  la demo lo mapea al flag `Emissive` (`gltf.h`, `tests/gltf_test.cpp`,
  `docs/GLTF.md`). `emissiveTexture` no soportada.
- [x] **Sorting transparente**: `R3D_SortCommands` estable in-place al inicio
  del pase 3D; opacos primero en orden original y transparentes back-to-front
  por profundidad NDC aproximada del origen del modelo (`sort_depth`) con
  `sort_index` como tie-break (`tests/render3d_test.cpp`). Falta sorting
  front-to-back de opacos y sorting por triángulo/bounds.
- [x] **Líneas 3D + edges/wireframe + helpers** (parcial): `LINELIST` con
  `R3D_Topology`, `R3D_MaterialLine`, `R3D_PushLines`, generadores
  `R3D_MakeBoxEdges`/`R3D_MakeEdges`/`R3D_MakeWireframe`/`R3D_MakeGrid`/
  `R3D_MakeAxes`, rasterizador CPU de líneas y toggles en la demo. D3D11 dibuja
  líneas de 1 píxel: faltan grosor configurable, `LineLoop`/strips y `Points`.
- [x] **Scene graph mínimo** (parcial): `scene3d.h` con `Scene3D_Node` (parent,
  TRS, `local`/`world`, `mesh`, `material`, `pick_mesh`, `name`, `visible`) y
  `Scene3D_Scene` en array contiguo con `Scene3D_Begin/AddNode/SetNodeTRS/
  SetMesh/SetMaterial/SetVisible/UpdateWorld/BuildDrawList/Raycast`; update
  lineal parent-before-child con múltiples raíces, draw vía `R3D_PushGPUMesh`
  (triángulos y líneas) y raycast CPU sobre `pick_mesh`. La demo 3D usa nodos
  para todos sus objetos (con `Aristas`/`Wireframe` hijos del cubo) y picking
  por `Scene3D_Raycast` (`tests/scene3d_test.cpp`, `docs/SCENE3D.md`). Faltan
  eventos, layers, `userData`, clone/serialización, tipos de objeto avanzados,
  multi-material/groups, dirty caches, reparenting/borrado y frustum culling.
- [x] **Captura/verificación headless/CLI + readback** (parcial): flags CLI
  (`--headless`, `--tab`, `--frames`, `--fixed-dt`, `--exit-after-ms`,
  `--screenshot`, `--probe`, `--d3d-driver`, `--size`, `--msaa`, `--log-file`),
  loop determinista oculto, `D3D11_ReadbackInternal`/`D3D11_SaveScreenshot` con
  retorno, probes RGBA y smoke GPU opt-in (`test_gpu.bat` +
  `tests/png_diff_test.cpp`, ver `HOST.md`). Falta input replay, goldens
  versionados y verificación de más escenas/estados.

---

## 1. Scene graph / modelo de objetos

### Falta
- `Object3D`/`Group`: jerarquía, `matrixWorld`, dirty flags,
  `updateMatrixWorld`, `traverse`.
- `visible`, `layers`, `renderOrder`, `groupOrder`, `userData`, eventos,
  clone/serialización.
- Tipos de objeto: `Mesh`, `Line`, `LineSegments`, `Points`, `Sprite`, `Camera`
  como nodos.
- `Scene`: background, fog, `overrideMaterial`, environment.
- Multi-material por `groups`/submeshes.

### Evaluación
- **No conviene** portar el `Object3D` completo (eventos, layers, cloning,
  `userData`).
- **Sí conviene a futuro** una lista plana de `RenderItem { mesh, material,
  transform }` con sorting opaque/transparent y, si los demos dejan de ser 2–3
  objetos hardcodeados, una jerarquía mínima opcional (parent + local transform).
- Los transforms de nodos GLB ya se aplanan al cargar; para animar huesos/nodos
  en runtime haría falta una jerarquía mínima, no el scene graph completo.

## 2. Cámaras, frustum y rayos

### Falta
- Structs de cámara (`PerspectiveCamera`/`OrthographicCamera`) con proyección y
  view automáticos.
- `Quaternion`/`Euler` (hoy sólo matrices de rotación).
- `Box3`/`Sphere`/bounds, `Plane`, `Frustum`, frustum culling.
- `Ray`, `unproject`, picking; `Spherical` para cámara orbital.
- Curvas/`Shape`/`Path`, utilidades de color/color management completo.

### Evaluación
- **Sí, bajo costo y alto valor:** `Quat`/`Euler`, AABB/sphere bounds, frustum
  culling simple, cámara con `lookAt`, ray picking para mouse (unproject +
  AABB/sphere/triángulo), cámara orbital (~100 líneas).
- **Evaluar:** `Raycaster` genérico con soporte por tipo de objeto; mejor un
  picking concreto para mesh/triángulo.
- **No:** curvas, `Shape`, `SphericalHarmonics`, `ColorManagement` completo.

## 3. Geometría y buffers GPU

### Falta
- Recursos GPU persistentes: hoy `R3D_PushMesh` copia todos los vértices e
  índices a un VB/IB dinámico **cada frame**. three.js sube una vez por
  geometría y cachea VAO/buffers.
- Atributos extra: tangentes, UV1..3, múltiples colores, skinIndex/skinWeight,
  colores normalizados.
- `drawRange`, grupos, morph targets, `SkinnedMesh`/`Skeleton`.
- `InstancedMesh`, `BatchedMesh`, indirect/multi-draw, LOD.
- Primitivas: líneas, puntos, strips/fans.
- Generadores: círculo, cilindro, cono, torus, cápsula, anillo, lathe, extrude,
  polyhedra, tube, torus knot.
- `EdgesGeometry`/`WireframeGeometry`, merge/weld de geometrías.

### Evaluación
- **Sí, pronto:** buffers GPU estáticos por mesh (subir una vez, no por frame) y
  **líneas 3D** (`LINELIST`) para wireframe/edges/grid. Es barato, testeable y
  mejora performance/escala de modelos.
- **Evaluar:** círculo/cilindro/cono (generadores triviales),
  `EdgesGeometry`/wireframe.
- **Sólo si se necesita:** instancing (`DrawIndexedInstanced`) cuando haya
  muchos duplicados; skinning/morphs sólo si queremos el `Walk` del elefante.
- **No:** `BatchedMesh`, LOD, todos los generadores avanzados, múltiples UV
  sets/tangentes.

## 4. Materiales y shaders

### Falta
- Materiales clásicos: `MeshBasicMaterial`, `MeshLambertMaterial`,
  `MeshPhongMaterial`, `MeshNormalMaterial`, `MeshDepthMaterial`,
  `LineBasicMaterial`, `SpriteMaterial`, `PointsMaterial`.
- Propiedades: emissive, specular/shininess, opacity, alphaTest, premultiplied
  alpha, side Front/Back/Double, flat shading, wireframe, fog, vertex colors,
  tone mapping.
- Mapas: alpha, AO, light, emissive, normal, bump, displacement,
  roughness/metalness, environment.
- PBR: `MeshStandardMaterial`/`MeshPhysicalMaterial`, IBL/PMREM, clearcoat,
  transmisión, etc.
- `ShaderMaterial`/`RawShaderMaterial` y el sistema de permutaciones/cache de
  shaders de three.js.
- Múltiples directional lights (hoy hay una).

### Evaluación
- **Sí, barato:** alpha test (`clip`), blending transparente, side Double,
  depth write off, wireframe; un `MeshNormalMaterial`/debug y un
  `MeshBasicMaterial` ya están casi cubiertos por flags.
- **Evaluar:** Phong specular simple y emissive; `ShaderMaterial`/escape hatch
  HLSL propio si aparece una demo que lo pida.
- **No:** PBR (`Standard`/`Physical`), IBL/PMREM/env maps, sistema de
  permutaciones, todos los mapas PBR, tone mapping complejo. Son caros y
  difíciles de testear con nuestra infra actual.

## 5. Luces y sombras

### Falta
- `SpotLight`, `HemisphereLight`, `RectAreaLight`, `LightProbe`, múltiples
  direccionales.
- Shadows: shadow maps, PCF/PCSS, cascadas, sombras de point/spot, VSM.
- Unidades físicas/intensidad/decay/cutoff de three.js.

### Evaluación
- **Evaluar:** hemisphere o spot simple si una demo lo pide; múltiples
  direccionales.
- **No por ahora:** shadow maps y todo su subsistema (render targets, bias,
  face culling, MSAA/PCF, test visual frágil). Es de las features más caras de
  three.js y poco rentable para una demo chica.

## 6. Texturas, samplers y color

### Falta
- Mipmaps y `GenerateMips`, filtrado anisotrópico, LOD/bias.
- SRV en formato `_SRGB` (hoy todo es UNORM y el shader decodifica a mano;
  sirve, pero no es paridad).
- Wrap: mirrored, clamp border; repeat ya se agregó para noise.
- `DataTexture`, `CubeTexture`, texturas 3D/arrays, comprimidas
  (KTX2/Basis/DDS/BCn).
- Render-to-texture/offscreen targets, MRT, cubemaps.
- Transform de textura (offset/repeat/rotation/center), `alphaMap`, `flipY`,
  subida parcial/subimage.
- `TextureLoader` con flipY/colorSpace; hoy `stbi` + `R_Texture*`.

### Evaluación
- **Sí, pronto:** mipmaps + anisotropía + SRV sRGB + más modos de wrap. Es muy
  visible en modelos/texturas y relativamente testeable.
- **Evaluar:** UV transform (offset/repeat), alpha map.
- **Sólo si hace falta:** render targets/offscreen para minimap/mirror/post;
  texturas cubemap/3D/compressed.
- **No:** KTX2/Draco/streaming de texturas, arrays bindless.

## 7. Renderer / estado / targets / post-processing

### Falta
- Render targets offscreen y MRT.
- Control de clear color/background/alpha por escena; `autoClear`.
- Viewport/scissor de 3D (hoy scissor es sólo 2D/UI).
- Estado por material: depth func/mask/test, color mask, polygon offset,
  stencil, alpha-to-coverage, dithering.
- Post-processing (`EffectComposer`, bloom, FXAA, SSAO, DOF, etc.), tone mapping
  (ACES/Reinhard/AgX), color space de salida.
- Reverse-Z/log depth, clipping planes, `renderer.info`, pixel ratio/DPI para
  3D.
- Sorting opaque/transparent, two-pass double-sided transparent.

### Evaluación
- **Sí, barato y útil:** background/clear color configurable, viewport/scissor
  3D, sorting transparente + blend, contadores de draw calls/triangles.
- **Evaluar:** tone mapping simple (ACES) y un post simple si se justifica;
  render target offscreen si queremos screenshot/headless o minimap.
- **No:** MRT, EffectComposer completo, SSAO/DOF/bloom, stencil, clipping
  planes, log/reverse depth hasta que haya una necesidad medida.

## 8. Loaders / assets

### Falta
- GLB: materiales/texturas, alpha, doubleSided, PBR; escena/jerarquía rica;
  skins/animaciones; extensiones Draco/meshopt/KTX2/Basis/unis.
- Otros formatos: OBJ/MTL, FBX, USDZ, Collada, PLY/STL, JSON `ObjectLoader`,
  `BufferGeometryLoader`, `TextureLoader`/imágenes de navegador.
- Compresión/decodificación asincrónica, workers, cache de assets.

### Evaluación
- **Sí, siguiente paso natural del loader:** texturas/materiales base del GLB,
  alphaMode/doubleSided, y quizás soporte de nodos/hierarchy si se necesita; ya
  tenemos vertex colors y mallas.
- **Sólo si hace falta:** animación/skinning GLB (para el `Walk` del elefante),
  `KHR_materials_unlit`, OBJ subset (barato) si aparece un asset OBJ.
- **No:** GLTF completo con todas las extensiones, FBX/USD/Collada,
  Draco/KTX2/meshopt hasta tener un asset concreto que lo pida.

## 9. Animación

### Falta
- `AnimationMixer`/`AnimationAction`/`AnimationClip`, `KeyframeTrack`,
  `PropertyBinding`, interpolantes, blending/crossfade, morph weights,
  animación de huesos.
- Sólo tenemos `sim_time` con paso fijo para el demo.

### Evaluación
- **No conviene** portar el sistema de animación por keyframes/property binding
  de three.js.
- **Evaluar sólo con objetivo concreto:** si queremos el `Walk` del elefante,
  hacer un sampler mínimo de canales glTF (translation/rotation/scale) +
  skinning CPU/GPU. Es una feature acotada y testeable con matrices/poses; el
  `AnimationMixer` genérico no hace falta.

## 10. Interacción / controles / picking

### Falta
- `OrbitControls`, `MapControls`, `TrackballControls`, `PointerLockControls`,
  `TransformControls`, `DragControls`.
- `Raycaster` y raycast por objeto.
- Helpers: `AxesHelper`, `GridHelper`, `ArrowHelper`, `Box3Helper`, etc.
- Gizmos, stats/GUI.

### Evaluación
- **Sí, barato:** cámara orbital propia con input existente, ray picking
  básico, grid/axes helpers generados como líneas.
- **No:** portar la librería de controls completa, `TransformControls`,
  `PointerLockControls`, gizmos editables.

## 11. Líneas, puntos, sprites, texto 3D y overlays

### Falta
- `Line`/`LineSegments`/`LineLoop`/`LineBasicMaterial` en 3D.
- `Points`/`PointsMaterial` (D3D11 no tiene point size nativo; habría que
  expandir quads).
- `Sprite`/`SpriteMaterial` billboard.
- `TextGeometry`/`FontLoader` 3D.
- `CSS2DRenderer`/`SVGRenderer`, canvas textures/video textures.

### Evaluación
- **Sí:** líneas 3D (`LINELIST`) para wireframe/edges/grid; sprites simples con
  quads/billboard o reutilizando el pase 2D.
- **Evaluar:** `TextGeometry` sólo si hace falta texto en mundo 3D; canvas
  texture requiere render-to-texture.
- **No:** points con size attenuation emulados, CSS2D/SVG/video textures.

## 12. Backends / GPU avanzado / XR

### Falta
- WebGPU/TSL/NodeMaterial (todo `src/nodes`, `WebGPURenderer`).
- Multi-backend WebGL/Vulkan/GL/Metal; fallback WebGL.
- WebXR, `ArrayCamera`, `CubeCamera`, `StereoCamera`.
- Compute shaders, GPU culling/occlusion queries, indirect draw, bindless,
  texture arrays.
- Uploads asincrónicos, workers, `OffscreenCanvas`.

### Evaluación
- **No conviene** nada de esto para el objetivo actual. Nuestro diseño de
  backend único D3D11 es una ventaja; agregar WebGPU/TSL sería otro proyecto.
- **Evaluar sólo por perfilado:** instancing si hay muchísimos objetos
  repetidos; buffer ring/state cache si el CPU se vuelve cuello de botella.

## 13. Misceláneo de escena

### Falta
- `Fog`/`FogExp2`, background/skybox, environment maps, clipping planes.
- Layer/visibility filtering, sorting por `renderOrder`/material, transparent
  two-pass.
- Audio 3D/positional audio (three.js tiene `AudioListener`/`PositionalAudio`;
  nuestro audio es 2D/sink, no espacial).
- `EventDispatcher`, serialización, `clone/copy`.

### Evaluación
- **Evaluar:** fog simple (2–3 uniforms + mix), background color configurable;
  audio posicional sólo si una demo lo pide.
- **No:** environment maps/skybox PBR, clipping planes, eventos/serialización
  de escena.

---

## Infraestructura que falta y condiciona todo

Antes de agregar features “caras”, lo que más falta no es de three.js pero
define qué podemos permitirnos:

- **Captura/verificación headless o por CLI (parcial):** ya hay flags CLI,
  loop determinista, readback/screenshot, probes por píxel y smoke GPU opt-in;
  faltan input replay y comparación de goldens como flujo por defecto.
- **Rasterizador CPU de 3D** (aunque sea mínimo) o probes por píxeles para
  math/winding/depth/color, como ya existe en 2D con `font_test`.
- **Readback/offscreen target** para poder testear sin presentar ventana.
- **Scopes/contadores de render** (draw calls, triángulos, estado) para detectar
  regresiones.

Invertir aquí habilita testear features como transparencia, skinning o post sin
depender de inspección visual manual.

---

## Prioridades

### Implementaría pronto (bajo costo, buen retorno, testeable)

1. Buffers GPU estáticos por mesh (dejar de copiar todo por frame).
2. Mipmaps + anisotropía + sRGB SRV + wrap modes.
3. Estado de material: alpha test, transparent sorting/blend, double-sided,
   depth write off, wireframe; clear/background configurable; viewport/scissor
   3D.
4. `Quat`/`Euler`, bounds AABB/sphere, frustum culling, cámara orbital, ray
   picking.
5. Líneas 3D + edges/wireframe + grid/axes helpers.
6. Extender GLB: texturas/material base, alphaMode/doubleSided.
7. Infra de tests: offscreen/readback y probes deterministas.

### Evaluaría según demo concreta (costo medio o retorno incierto)

- Jerarquía mínima / lista plana de render items con sorting.
- Phong specular/emissive y un material de debug de normales.
- Skinning + sampler mínimo de animación glTF (para el elefante caminando).
- Render target/offscreen para minimap o post simple; tone mapping ACES.
- Instancing si hay muchos duplicados; hemisferio/spot lights; fog simple; OBJ
  subset.
- Sprites billboard / texto 3D.

### Evitaría (caro, frágil de testear o fuera de objetivo)

- PBR `Standard`/`Physical`, IBL/PMREM/env maps.
- Shadow maps y todo el subsistema de sombras.
- Sistema de permutaciones de shaders, `ShaderMaterial` genérico,
  `NodeMaterial`/TSL/WebGPU.
- `AnimationMixer` completo, morph targets, `BatchedMesh`, LOD,
  `CubeCamera`/XR.
- Loaders FBX/USD/Collada/Draco/KTX2/meshopt, stack de loaders asincrónico.
- Post-processing pesado (SSAO/DOF/bloom), MRT, stencil, clipping planes,
  log/reverse depth.
- Scene graph completo con eventos/layers/serialización y controles/gizmos
  genéricos.

## Resumen

Para paridad total faltaría prácticamente un motor de escena entero, pero para
nuestro objetivo (demos simples, deterministas y testeables) el núcleo faltante
real es: **buffers GPU estáticos, texturas con mipmaps/sRGB, estado de
material/transparencia, picking/cámara, líneas y un poco de infraestructura de
test**. El resto conviene dejarlo fuera hasta que una demo concreta lo
justifique.
