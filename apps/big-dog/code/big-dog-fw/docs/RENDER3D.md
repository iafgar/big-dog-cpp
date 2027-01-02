# Renderer 3D mínimo (`math3d.h` + `render3d.h` + backend D3D11)

Capa mínima para una demo 3D: matemática de cámara, geometría procedural CPU,
mallas GPU persistentes (VB estático o dinámico para skinning CPU), un
pipeline D3D11 con depth buffer real y una lista de draws por frame. No es un
motor de escena completo: no hay PBR, sombras ni animación en GPU; el
scene graph mínimo opcional (nodos/jerarquía/visibilidad/draw list/raycast)
vive en `scene3d.h` (ver [`SCENE3D.md`](SCENE3D.md)), el loader glTF y el
sampler mínimo de keyframes viven en `gltf.h`, y la demo anima el `Walk` del
elefante con skinning CPU + VB dinámico.

## 1. Capas

```
app/demo                    arma R3D_DrawList (arena de frame)
        │
render3d.h (R3D_*)          geometría CPU, mallas GPU opacas, comandos
        │
render_d3d11.h              VB/IB estáticos por malla, CB dinámico, shader,
                            depth/cull/blend
        │
D3D11 / target sRGB         se dibuja antes del pase 2D/UI
```

- `math3d.h` (incluido desde `base.h`): `Vec3F32`, `QuatF32`, `Mat4F32`/`Mat3F32`
  column-major, `Vec3F32_*`, `QuatF32_*` (incluye `QuatF32_Slerp` de camino
  corto), `Mat4F32_Identity/Multiply/Translate/Scale/RotateX/Y/Z`,
  `Mat4F32_PerspectiveD3D`, `Mat4F32_OrthoD3D`, `Mat4F32_LookAt`, `Mat4F32_Inverse`,
  `Mat4F32_TransformPoint/Direction` y `Mat3F32_NormalFromMat4`.
- `render3d.h`: `R3D_Vertex`, `R3D_Topology`, `R3D_MeshUsage`, `R3D_MeshData`, `R3D_GPUMesh`,
  `R3D_Material`, `R3D_Cmd`, `R3D_DrawList`,
  `R3D_TopologyIsValid`, `R3D_Begin/SetCamera/SetLighting/AddPointLight/SetNoise/SetClearColor/SetViewport/SetScissor/PushGPUMesh/PushLines/SortCommands`,
  `R3D_SrgbToLinear`, `R3D_GPUMeshCreate/R3D_GPUMeshCreateEx/R3D_GPUMeshUpdateVertices/R3D_GPUMeshRelease`, generadores `R3D_MakeBox`,
  `R3D_MakePlane`, `R3D_MakeSphere`, `R3D_RaycastMesh` (raycast CPU contra
  triángulos) y generadores de líneas
  `R3D_MakeBoxEdges`, `R3D_MakeEdges`, `R3D_MakeWireframe`, `R3D_MakeGrid`,
  `R3D_MakeAxes`.
- `noise.h`: Perlin 2D tileable determinístico (`Perlin_Noise2D`) y generador de
  textura RGBA8 fbm (`Perlin_MakeTextureRGBA8`); la usa la demo para el sampler
  de ruido del shader 3D.
- `gltf.h` + `deps/cgltf/` (`cgltf` v1.15): carga GLB/glTF a `GLTF_Mesh` planos
  (`R3D_MeshData` + metadata de material y bytes de `baseColorTexture`), ver
  [`GLTF.md`](GLTF.md).
- `scene3d.h`: scene graph mínimo opcional (`Scene3D_Node`/`Scene3D_Scene`,
  `Scene3D_Begin/AddNode/SetNodeTRS/SetMesh/SetMaterial/SetVisible/UpdateWorld/BuildDrawList/Raycast`);
  la demo lo usa para dibujar y pickear, ver [`SCENE3D.md`](SCENE3D.md).
- Backend: `D3D11_Draw3DDrawList` ordena los comandos y consume el
  `R3D_DrawList` en `D3D11_DrawAndPresent`, después del clear y antes de
  `D3D11_DrawDrawList` (UI/2D); luego restaura viewport/scissor completos del
  target interno. El hook de app es `App_DrawScene(&scene3d, frame)`.

## 2. Convenciones

- Cámara right-handed, +Y arriba, mira hacia -Z. Proyección con profundidad
  D3D `0..1`, clear depth `1.0`, comparación `LESS_EQUAL`.
- Matrices column-major; se suben tal cual al constant buffer y el shader usa
  `mul(M, v)`.
- Geometría con winding CCW visto desde afuera. El rasterizer usa
  `CullMode = BACK` y `FrontCounterClockwise = TRUE` (en D3D11 el viewport
  invierte Y; verificado por captura). `R3D_MaterialFlag_DoubleSided` usa
  `CullMode = NONE` y el shader invierte la normal en caras traseras.
- Colores de material/luz son sRGB de entrada; el shader los pasa a lineal,
  ilumina en lineal y escribe al target `UNORM_SRGB` (igual que el pase UI).
  `R3D_MaterialFlag_LinearColor` indica que vertex color y base color ya están
  en lineal (mallas importadas de glTF) y saltea esa conversión.
- Fórmula de luz: `albedo * (ambient + saturate(dot(N, L)) * dirLight)`
  más hasta `R3D_MAX_POINT_LIGHTS` (4) luces puntuales con atenuación suave
  `saturate(1 - dist/range)^2` y `N·L`; sin el `/PI` de three.js, a propósito
  para que la demo sea fácil de ajustar. En `R3D_PointLight.color`, `rgb` es el
  color sRGB y `a` la intensidad.
- Noise: si hay `noise_texture` y `noise_strength > 0`, el pixel shader muestrea
  la textura en `t1` con coordenadas de mundo
  `(world_pos.xz + world_pos.y * 0.37) * noise_scale` y modula `color.rgb` con
  `1 + (noise - 0.5) * noise_strength`. La textura de la demo es un Perlin fbm
  tileable 128×128 creado con `R_TextureFromPixelsEx` en espacio **Linear**
  (UNORM crudo, sin decodificación sRGB), wrap Repeat y filtro linear, así que el
  patrón también cubre mallas sin UV y no se altera por color space.
- Materiales: `R3D_MaterialFlag_Unlit` saltea la iluminación; `Textured`
  muestrea `texture`; `LinearColor` saltea sRGB→lineal; `AlphaTest` descarta
  fragmentos con `color.a < alpha_cutoff` (default `0.5` si `<= 0`);
  `DoubleSided` desactiva backface culling; `Transparent` activa blending
  (`alpha_blend`) y escribe depth off. El cutoff viaja en `extra_params.z` del
  constant buffer.
- Extensiones de material (bits nuevos `1u<<6..1u<<8`, sin renumerar los
  anteriores; campos agregados al final de `R3D_Material` con cero = apagado):
  - `R3D_MaterialFlag_Specular` (`specular_color` + `shininess`, default `32` si
    `shininess <= 0`; helper `R3D_MaterialPhong(color, specular, shininess)`):
    Blinn-Phong aditivo para la directional y cada point light:
    `pow(saturate(dot(N,H)), shininess) * spec_color * light_color * ndl` con
    `H = normalize(L + V)`, `V = normalize(camera_pos - world_pos)`. El color
    especular sigue el espacio de `color` (`LinearColor` → crudo, si no
    `SrgbToLinear`); la directional incluye `light_color.a` y las point lights
    usan atenuación e intensidad. No se divide por PI y el highlight no se
    multiplica por el albedo. `spec_color`/shininess se limpian a cero si el
    flag no está (en `R3D_PushGPUMesh`).
  - `R3D_MaterialFlag_Emissive` (`emissive` + `emissive_intensity`, default `1`
    si `<= 0`): suma `emissive * intensity` después del lit; se ignora si
    `Unlit` está activo (resuelve a cero en `R3D_PushGPUMesh`). Mismo espacio
    de color que `Specular`.
  - `R3D_MaterialFlag_NormalDebug` (helper `R3D_MaterialNormalDebug(color)`):
    después de base color/textura y alpha discard, transforma la normal a view
    space con las filas de `dl->view`, la invierte si es back face y escribe
    `SrgbToLinear(vn * 0.5 + 0.5)` con `color.a` (el target es sRGB, por lo que
    el PNG resultante guarda `0.5 + 0.5*n` directo). Saltea noise, luces,
    emissive y fog.
  - `R3D_Cmd` resuelve `specular_color/shininess/emissive/emissive_intensity`
    al hacer push; `R3D_PushGPUMesh` no cambia el orden de los flags
    existentes. `R3D_Begin` guarda `dl->view = identidad` y `R3D_SetCamera`
    almacena la view recibida.
- Fog simple por escena (zero-init `has_fog == false` = sin fog):
  `R3D_SetFogLinear(dl, color, start, end)` (modo 1; si `end <= start` se
  clampea `end = start + 1e-3`), `R3D_SetFogExp2(dl, color, density)` (modo 2;
  `density` negativa se clampea a 0) y `R3D_ClearFog(dl)`. `fog_color` es sRGB
  como luces/materiales. Factores CPU: `R3D_FogFactorLinear(dist, start, end) =
  saturate((end - dist) / (end - start))` y `R3D_FogFactorExp2(dist, density) =
  saturate(exp(-(density * dist)^2))` (mismas fórmulas que three.js). En el
  shader el fog se aplica después de lit/emissive a todos los draws 3D
  (incluidos unlit y líneas), con `dist = length(camera_pos - world_pos)`:
  `lerp(SrgbToLinear(fog_color.rgb), lit_color, f)`; `NormalDebug` lo saltea y
  el alpha no cambia.
- Constant buffer 3D (`Mesh3DConstants` / `D3D11_Mesh3DConstants`, 544 bytes,
  `static_assert` de tamaño): después de `extra_params` (offset 400) agrega en
  orden `camera_pos`, `view_row0/1/2`, `specular_color` (rgb, a=shininess),
  `emissive_color` (rgb, a=intensidad), `params2` (x specular, y emissive, z
  normal debug, w sin uso/0) y `fog_color`/`fog_params` (x modo 0/1/2, y start,
  z end, w density). Las filas de view se suben desde la `Mat4F32` column-major
  (`row0 = m[0],m[4],m[8]`, etc.); los colores de material respetan
  `params.w` (`LinearColor`).
- UVs usan la convención de textura D3D (`v=0` arriba). Las texturas usan
  `R_TextureOptions` (`texture.h`): SRV `_SRGB` para texturas sRGB (el hardware
  decodifica y filtra/mipea en lineal; el shader ya no llama `SrgbToLinear` sobre
  la muestra) o UNORM para datos `Linear`, con wrap clamp/repeat/mirror, filtros
  min/mag/mip, anisotropía opcional y mipmaps CPU opcionales. Las luces y colores
  de vértice sRGB siguen convirtiéndose en el shader.
- Clear/background por escena: `R3D_SetClearColor(dl, color)` guarda un color
  sRGB (mismo espacio que los colores de material) en `dl->clear_color` y marca
  `dl->has_clear_color`. Sin llamada (zero-init, `has_clear_color == false`) el
  target interno se limpia con `Theme_BgLinear` como hasta ahora. Si hay override,
  el backend convierte sRGB→lineal en CPU con `R3D_SrgbToLinear` (misma curva que
  `SrgbToLinear` del shader) antes de `ClearRenderTargetView` sobre el target
  interno `UNORM_SRGB`; el alpha se pasa tal cual. El clear sigue cubriendo el
  target completo y depth/stencil se limpia igual (depth 1.0, stencil 0). El back
  buffer de display y el pase UI/2D no cambian (la UI se dibuja encima; en la
  pestaña 3D el color se ve detrás de la UI).
- Viewport/scissor 3D: `R3D_SetViewport(dl, rect)` y `R3D_SetScissor(dl, rect)`
  reciben `Rng2F32` en píxeles físicos del render target con origen arriba-
  izquierda (no en unidades lógicas de UI), y marcan `has_viewport`/`has_scissor`.
  Sin llamada (zero-init) usan el target completo. El backend normaliza: el
  viewport se clampea a `render_width/render_height` con ancho/alto mínimo de
  1 px; el scissor se redondea a píxeles enteros (`floor` del mínimo, `ceil` del
  máximo) y se clampea al target. Los dos rasterizer states 3D
  (`mesh3d_rs_state`/`mesh3d_rs_state_double`) se crean con
  `ScissorEnable = TRUE`; `D3D11_Draw3DDrawList` aplica
  `RSSetViewports`/`RSSetScissorRects` antes de los draws. Después del pase 3D,
  antes de `D3D11_DrawDrawList`, se restauran el viewport completo del target
  interno y el scissor rect completo (el pase 2D fija scissor por comando pero
  asume viewport completo). El clear de `D3D11_DrawAndPresent` sigue siendo del
  target completo.
- Sorting transparente: `R3D_SortCommands(dl)` es un insertion sort estable
  in-place (sin allocación) que reordena `dl->cmds`; `D3D11_Draw3DDrawList` lo
  llama automáticamente al inicio y queda expuesto para tests CPU. Los comandos
  opacos van primero en su orden relativo original (sin sort front-to-back
  todavía); los `Transparent` van después, ordenados back-to-front por
  `sort_depth` descendente y con `sort_index` (índice de push original) como
  tie-break determinista. `R3D_PushGPUMesh` calcula `sort_depth` como
  profundidad NDC aproximada del origen del modelo:
  `Mat4F32_TransformPoint(dl->view_proj, Mat4F32_TransformPoint(model, (0,0,0))).z`
  (cae a 0 si no es finito). Es una aproximación por objeto (no por triángulo,
  centro de bounds ni distancia de cámara) pensada para ordenar objetos
  transparentes simples; `Transparent` sigue usando `alpha_blend` y depth write
  off, así que el orden back-to-front es el que compone correctamente capas
  sucesivas.
- `R_Vertex`/`R_DrawList` 2D no cambian. El pase 3D usa su propio vertex layout
  (`pos3 + normal3 + uv2 + color4` = 48 bytes), índice U16 y un constant buffer
  de 544 bytes actualizado por draw.
- Topología: `R3D_Topology_Triangles = 0` (default por zero-init) y
  `R3D_Topology_Lines = 1` (lista de segmentos independientes, `LINELIST`). El
  índice debe ser múltiplo de 3 o de 2 respectivamente y mínimo 3/2;
  `R3D_TopologyIsValid` lo valida y tanto `R3D_GPUMeshCreate` como
  `R3D_PushGPUMesh` rechazan mallas inválidas (el backend también ignora
  comandos con topología inválida). `R3D_MaterialLine(color)` es un material
  `Unlit` sRGB; `R3D_PushLines(dl, mesh, model, color)` exige topología `Lines`
  (topología incorrecta o paridad inválida devuelve `false` sin emitir comando;
  malla nula/vacía es no-op y devuelve `true`).
- Líneas en el backend: se bindea VB/IB y se fija la primitive topology
  (`TRIANGLELIST`/`LINELIST`) cuando cambia la malla; las líneas usan
  `mesh3d_rs_state_double` (cull none) y fuerzan `params[0] = 1` (unlit) en el
  constant buffer para que la iluminación/normal nunca afecte al fragmento. El
  material `Transparent` sigue activando blend/depth-write off. D3D11 dibuja
  líneas de 1 píxel: no hay grosor configurable.
- Generadores de líneas (arena, determinísticos, `topology = Lines`, normales
  `(0,1,0)`, UV 0, color blanco salvo grid/axes, `vertex_count <= 65536`):
  `R3D_MakeBoxEdges` (8 vértices, 12 aristas), `R3D_MakeEdges(mesh, grados)`
  (solda posiciones con tolerancia `1e-4` y emite aristas de borde, no-manifold
  o con ángulo entre normales adyacentes `dot <= cos(grados)`; ignora triángulos
  degenerados y devuelve malla Lines vacía para input vacío/no-triángulo o
  índices de triángulo inválidos), `R3D_MakeWireframe` (todas las aristas únicas
  soldadas, p.ej. caja = 18),
  `R3D_MakeGrid` (plano XZ `y=0`, `divisions` clampeada 1..256,
  `4*(divisions+1)` vértices/índices; las dos líneas centrales usan
  `axis_color` si `divisions` es par, si no todas `line_color`) y
  `R3D_MakeAxes` (3 segmentos origen→+X/+Y/+Z en rojo/verde/azul sRGB, 6
  vértices/6 índices; `length <= 0` da malla Lines vacía).

## 3. Uso

```c
// Una vez por malla, típicamente en init (arena de assets):
R3D_MeshData cpu = R3D_MakeBox(&assets, 1.0f, 1.0f, 1.0f);
R3D_GPUMesh mesh = {};
R3D_GPUMeshCreate(&cpu, &mesh, &err);

// Cada frame:
R3D_DrawList scene = {};
R3D_Begin(&scene, &g_host.frame);
R3D_SetCamera(&scene, projection, view, eye);
R3D_SetLighting(&scene, ambient, light_dir, light_color);
R3D_PushGPUMesh(&scene, &mesh, model, R3D_MaterialTexturedLit(color, &texture));

// O un helper de líneas (malla Lines ya subida con R3D_GPUMeshCreate):
// R3D_PushLines(&scene, &axes, Mat4F32_Translate(V3(0, -1.49f, 0)), V4(1,1,1,1));

// Al cerrar:
R3D_GPUMeshRelease(&mesh);
```

- `R3D_GPUMeshCreate` valida data, conteos positivos, topología/paridad de
  índices y sube vértices/índices a buffers D3D11 inmutables
  (`D3D11_USAGE_IMMUTABLE`, U16); guarda `topology` en el handle. Es un wrapper
  de `R3D_GPUMeshCreateEx(data, R3D_MeshUsage_Static, ...)`.
  `R3D_GPUMeshCreateEx` acepta `R3D_MeshUsage_Static` (comportamiento anterior)
  o `R3D_MeshUsage_DynamicVertex`: VB `D3D11_USAGE_DYNAMIC` +
  `D3D11_CPU_ACCESS_WRITE` (puede crearse sin datos iniciales con
  `vertices == NULL`) e IB inmutable; guarda `usage` en el handle. Ante fallo deja
  la salida en cero, libera buffers parciales y reporta `ErrorStatus`
  (`InvalidArgument` / `D3D11_CreateResource`).
  `R3D_GPUMeshUpdateVertices(mesh, vertices, vertex_count, err)` reemplaza los
  vértices de una malla `DynamicVertex` (valida punteros, `usage`, `vb != NULL`
  y `vertex_count == mesh->vertex_count`) con `Map(WRITE_DISCARD)` vía
  `D3D11_DynamicBufferUpload`; no cambia shaders, constant buffer ni draw list.
  `R3D_GPUMeshRelease` libera ambos buffers y es seguro con handles vacíos.
- `R3D_PushGPUMesh` sólo agrega un `R3D_Cmd` (puntero a la malla, modelo,
  normal matrix, color, textura, flags, cutoff y `sort_depth`/`sort_index`
  aproximados); mallas vacías o nulas son no-op y topología/índices inválidos
  devuelven `false`. `R3D_PushLines` agrega un comando `Lines` con material
  `R3D_MaterialLine` (unlit sRGB); ver arriba para el contrato de retorno. Ya no
  se copian vértices/índices al arena de frame; el límite U16 es por malla
  (hasta 65536 vértices).
- `R3D_RaycastMesh(mesh, model, ray, out_t)` hacer picking CPU contra una
  `R3D_MeshData` triangular (sin allocar): valida que la malla sea de triángulos
  con índices/paridad válidos, invierte `model` (modelo singular o rayo nulo
  devuelven `false`) y transforma el rayo al espacio local sin renormalizar la
  dirección, de modo que `t` queda en las mismas unidades que el rayo mundial.
  Recorre todos los triángulos con `Ray3F32_IntersectTriangle` (doble cara),
  ignora índices fuera de rango y devuelve el `t >= 0` más cercano; `out_t`
  puede ser null. No usa bounds/aceleración: pensado para clicks puntuales en
  escenas de demo.
- El backend hace un solo upload dinámico del constant buffer por draw y bindea
  VB/IB y primitive topology sólo cuando cambia la malla. Estados:
  `mesh3d_rs_state` (back cull) / `mesh3d_rs_state_double` (cull none, usado por
  `DoubleSided` y por líneas); `mesh3d_ds_state` (LEQUAL + depth write) /
  `mesh3d_ds_state_no_write` (transparentes); `alpha_blend` sólo si
  `Transparent`. Sin depth target cae a `ui_ds_state` (depth deshabilitado,
  orden de emisión). Las líneas usan cull none y unlit forzado en
  `constants.params[0]`; el resto del estado de material sigue igual.
- Orden de pintado: el pase 3D ordena sus comandos (opacos en orden de emisión,
  transparentes back-to-front) y va antes de la UI; la UI siempre queda encima.
  El contenido 2D/UI conserva su pipeline, scissor y blending; el backend
  restaura viewport/scissor completos entre ambos pases.

## 4. Demo y tests

- `demos/demo_3d.h`: crea mallas GPU persistentes de box/plane/sphere en
  `Demo3D_Init` (guardando también sus `R3D_MeshData` CPU en `Demo3DState` para
  picking) y las libera en `Demo3D_Shutdown`. Árbol y elefante GLB
  (transforms hardcodeados) se cargan con `GLTF_LoadFile`; la demo sube
  una `R3D_GPUMesh` por primitiva (el elefante skinned usa
  `R3D_MeshUsage_DynamicVertex` + `R3D_GPUMeshCreateEx`; el árbol queda
  estático) y decodifica `baseColorTexture` embebida con
  `R_TextureFromImageMemoryEx` usando `GLTF_TextureOptions(&mesh->base_color_sampler)`
  (sRGB, wrap/filtros/mips del sampler glTF; si falla sólo loguea warning y
  sigue con vertex/base color). La metadata glTF se mapea
  a `R3D_Material`: `LinearColor`, `Unlit`, `DoubleSided`, `Textured`,
  `AlphaTest` + `alpha_cutoff` (`Mask`) y `Transparent` (`Blend`); si
  `mesh->has_emissive` agrega `Emissive` con `mesh->emissive` (lineal, strength
  ya plegada) e `emissive_intensity = 1`. Si falla la
  carga GLB o la creación de alguna malla GPU, el modelo queda no cargado y se
  liberan las mallas parciales. También hay cubo texturizado con checker
  procedural, esfera, piso, tres point lights de colores orbitando, modulación
  Perlin y cámara orbital con paso fijo (`DEMO3D_FIXED_STEP`). Se muestra en la
  pestaña "Escena 3D" (`g_demo_main_tab == 2`); "Animar", "Animar elefante",
  "Point lights" y "Perlin noise" permiten pausar/cambiar el demo. Los toggles
  "Specular" (default on; `R3D_MaterialPhong` en esfera y flag Specular en el
  cubo; los GLB quedan Lambert), "Normal debug" (default off; agrega el flag a
  esfera/cubo) y "Niebla" (default off; `R3D_SetFogLinear` con color y rango de
  escena) se agregan al sidebar sin tocar cámara/picking/skinning. Para el
  elefante, tras cargarlo se prepara `GLTF_Pose`, se busca `Walk` (fallback
  índice 0), y se reservan matrices de joints + vértices skinned en el arena de
  assets; cada frame `Demo3D_UpdateElephant(sim_time)` evalúa la pose (animación
  activa o `-1` si "Animar elefante" está apagado), calcula matrices de skin,
  skinea en CPU y sube los vértices con `R3D_GPUMeshUpdateVertices` antes de
  pushear el elefante. También sube mallas Lines para
  la grilla XZ (`R3D_MakeGrid`, 8 de extensión, 16 divisiones), los ejes RGB
  (`R3D_MakeAxes`, 1.2), las aristas de la caja (`R3D_MakeBoxEdges`) y su
  wireframe (`R3D_MakeWireframe`); se dibujan como nodos de escena con
  `R3D_MaterialLine` vía `Scene3D_BuildDrawList` (grilla en `y=-1.5`, ejes en
  `y=-1.49`, overlays hijos del cubo con escala local 1.002) y se liberan en
  `Demo3D_Shutdown`. Los checkboxes "Grilla" y "Ejes" arrancan activos;
  "Aristas" y "Wireframe" apagados. Ver [`SCENE3D.md`](SCENE3D.md) para el
  detalle de nodos, jerarquía y picking.
- Cámara orbital de la demo (`Demo3DState`): `cam_target` (default
  `(0, -0.35, 0)`), `cam_yaw` (0.55), `cam_pitch` (~0.447, `atan2(3.55, 7.4)`),
  `cam_distance` (~8.21) y `cam_auto_orbit` (default `true`). Con auto-orbit el
  yaw efectivo es `cam_yaw + sim_time * 0.16`, por lo que sin input la vista
  coincide con la órbita original y el loop headless sigue siendo determinista.
  `Demo3D_MakeCamera` arma el ojo esférico alrededor de `cam_target` y llama
  `Camera3DF32_MakePerspective` con FOV 50°, near 0.1, far 100 y aspect de
  `Render_TargetAspect()`. `Demo3D_ClampCamera` limita pitch a `[-1.4, 1.4]` y
  distancia a `[1.5, 30]`. Controles en la vista 3D: botón derecho arrastra
  para orbitar (desactiva auto-orbit), botón medio arrastra para pan del target
  en el plano de cámara, rueda hace zoom sobre el contenido 3D, y click izquierdo
  (sin arrastre mayor a 5 px lógicos) hace picking. El sidebar 3D suma los
  controles "Auto-orbit" y "Reset cámara" (`Demo3D_ResetCamera`), muestra
  `Selección: <nombre>`, punto y distancia del impacto, y ayuda de controles.
  `Demo3D_SyncAutoOrbitAngle` compensa `cam_yaw` al activar/desactivar
  auto-orbit para que la vista no salte (el checkbox del sidebar y el inicio del
  drag derecho lo usan).
- Gating de input vs UI: `DemoUI_Build` guarda la key del box
  `###demo_3d_content` (`g_demo3d_view_key`, `g_demo3d_view_active`).
  `App_ProcessInput` obtiene con `UI_BoxFromKey` el rect del layout anterior (en
  unidades lógicas de UI), convierte el mouse con `Render_DisplayToRender` y
  solo marca `g_demo3d_view_hovered` dentro de ese rect; los clicks/drags/rueda
  sobre sidebar, tabs o widgets no tocan la cámara ni seleccionan, y la rueda
  sobre el contenido no scrollea el sidebar. El input crudo llega por
  `HostInput` (`App_ProcessInput`); drifts, releases fuera de vista y
  `focus_lost` cancelan drags/click pendientes. Para el rayo, el mouse lógico se
  pasa a píxeles físicos del render target con `Render_UiScale` (el viewport 3D
  cubre todo el target detrás de la UI), se calcula NDC con `y` invertida
  (`ndc_y = 1 - 2*py/h`) y se usa
  `Ray3F32_FromNdc(Mat4F32_Inverse(view_proj), eye, ndc_x, ndc_y)`.
- Picking de la demo: los objetos viven como nodos de `Scene3D_Scene`
  (`scene3d.h`) con `mesh`, `material`, `pick_mesh` y nombre; `Demo3D_PickAt`
  llama a `Scene3D_Raycast` con el rayo de cámara y usa el nombre del nodo
  impactado ("Piso", "Cubo", "Esfera", "Árbol", "Elefante" o "Nada"). Cada
  nodo pickable guarda su malla CPU: `cpu_plane` (24×24 en `y=-1.5`), `cpu_box`,
  `cpu_sphere`, las mallas del árbol y del elefante (para la malla skinneada el
  `pick_mesh` apunta a `elephant_skinned_vertices` cuando
  `elephant_skin_ready`, si no a los vértices bind). Líneas, luces y el
  marcador de selección tienen `pick_mesh = null`. Guarda
  `selection_point`/`selection_distance` y el nodo `"Selección"` dibuja el
  marcador esfera unlit amarillo (depth tested) sin mutar materiales. Solo se
  actualiza con click; sin input no hay selección.
- `tests/render3d_test.cpp` (en `test.bat`): matrices (perspectiva `0..1`,
  lookAt, inversa, normal matrix), winding/normales de box/plane/sphere,
  validez de topología, `R3D_MaterialLine`, caja de aristas/`MakeEdges` con
  umbral monótono en box/plane/sphere/`MakeWireframe`/grid/axes, y emisión de
  `R3D_DrawList` con `R3D_PushGPUMesh`/`R3D_PushLines` (handles fake, puntero de
  malla, modelo/normal matrix, flags/colores, cutoff default/explicito, mesh
  vacía/nula como no-op y rechazo de topología/paridad inválidas), y
  `R3D_RaycastMesh` (hit/miss/nearest en caja, piso, esfera y modelo
  trasladado/rotado/escalado, doble cara, rayo desde `Ray3F32_FromNdc` con
  `Camera3DF32`, y rechazo de malla nula/rayo degenerado/modelo singular/líneas).
- `tests/scene3d_test.cpp` (en `test.bat`): zero-init, `AddNode`/jerarquía y
  crecimiento del array, `local`/`world`, visibilidad/draw list y raycast por
  nodo; ver [`SCENE3D.md`](SCENE3D.md).
- `tests/skin_test.cpp` (en `test.bat`): pose/animación de prueba
  (jerarquía, T/R/S, STEP, loop/clamp, slerp), `world * IBM`, blend ponderado
  0.25/0.75 y normales, e integración con `elephant.glb` (rest = identidad,
  `Walk` mueve vértices, wrap/clamp, bounds/normales/colores/UV); genera
  `BUILD.out/Elephant_walk_test.png` (rest vs Walk con el rasterizador CPU).
- `tests/raster3d.h` + `tests/raster3d_test.cpp`: rasterizador CPU determinístico
  con depth, culling, UV, alpha blend y Lambert; `Raster3D_DrawLinesIndexed`
  aproxima `LINELIST` con cobertura de 1 px (centro de píxel a distancia
  `<= 0.5 px` del segmento), depth LEQUAL/write, color perspective-correct,
  blend opcional e ignora `cull_back`; el artefacto `BUILD.out/Raster3D_test.png`
  incluye un cubo con wireframe. Es una aproximación determinística a las líneas
  D3D11, no una réplica exacta del rasterizador de líneas del driver.
- La captura visual se hace con el mecanismo existente (`F12` o
  `auto_screenshot_seconds`), con MSAA 1x para mantenerla determinista.

## 5. Límites actuales

- Picking limitado a `R3D_RaycastMesh` lineal sobre triángulos (sin BVH,
  bounds ni filtrado por layers); la demo consulta los nodos visibles con
  `pick_mesh` vía `Scene3D_Raycast` (scene graph mínimo en `scene3d.h`, sin
  eventos/layers/serialización ni dirty caches). No hay `OrbitControls`/gizmos
  genéricos. La cámara orbital y el arrastre viven en
  `Demo3DState`/`App_ProcessInput`, no en un módulo reutilizable.
- Sin frustum culling, sorting front-to-back de opacos (conservan orden de
  emisión) ni sorting transparente por triángulo/bounds (se ordena por origen
  aproximado del objeto), LOD bias/UV transform, sampler cacheado/compartido,
  material variants/permutations, GPU skinning, morphs, instancing ni sombras.
  El loader GLB soporta triángulos y skinning/animaciones mínimas (ver
  `GLTF.md`) y entrega la textura base como bytes; la app la decodifica. El
  skinning actual es CPU + VB dinámico (un upload completo de vértices por
  frame del elefante), suficiente para la demo; agregar GPU skinning/morphs/etc.
  sólo si una demo concreta lo justifica y se puede testear.
- Líneas 3D limitadas a `LINELIST` de 1 píxel: sin grosor configurable
  (`LineBasicMaterial.linewidth` no aplica en D3D11), sin `LineLoop`/`LineStrip`
  ni `Points`, sin stipple/dashes. `R3D_MakeEdges` usa soldadura O(n²) con
  tolerancia fija `1e-4` pensada para mallas de demo chicas; no es un weld
  general para modelos GLB grandes.
- Un directional light + ambiente + hasta 4 point lights sin sombras; Phong
  specular/emissive son extensiones simples por material (no PBR ni tone
  mapping; tone mapping queda diferido).
- Los draw commands no hacen batching por material/estado todavía: cada malla
  es un draw call con su propio update de constant buffer.
- `D3D11_Mesh3DConstants` debe mantenerse en sync con `Mesh3DConstants` del
  HLSL (hay `static_assert` de tamaño 544 bytes).
