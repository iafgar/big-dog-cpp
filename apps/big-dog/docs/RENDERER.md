# Renderer 2D (`render2d.h` + backend D3D11)

Documenta cómo funciona la capa de render 2D: `render2d.h` construye una lista de
geometría (`R_DrawList`) en CPU y el backend D3D11 de `main.cpp`
(`D3D11_DrawDrawList`) la consume. La carga/medición de fuentes vive en `font.h`.

> **Nota sobre telemetry:** `telemetry.h` y las métricas que dependen de él (`R_Metrics`,
> scopes `Tele_*`, captura CSV) son **temporales** y en breve se van a reemplazar. La
> instrumentación actual no forma parte del contrato del renderer.

## 1. Responsabilidades y capas

```
ui.h / canvas / game          emiten primitivas en píxeles
        │
render2d.h (R_Push*)          batchea vértices + comandos en R_DrawList
        │
main.cpp (D3D11_*)            sube vértices, bindea shader/textura/scissor y dibuja
        │
D3D11 / swap chain            present
```

- `render2d.h` **no conoce D3D11**: no incluye headers de D3D ni toca handles nativos.
  `R_Texture` es opaca para el renderer (`void *srv`, `void *sampler`) más `width/height`;
  el backend es quien la interpreta (`ID3D11ShaderResourceView*`, `ID3D11SamplerState*`).
- Un único `R_DrawList` por frame sirve para todo: mundo 2D + HUD/UI se emiten juntos en
  orden de pintado (lo último queda encima). En `main.cpp`, `App_DrawFrame` hace
  `R_Begin(&ui_list, &g_app.frame, w, h, &g_font_texture)`, `UI_Draw(&ui_list)` y luego
  `D3D11_DrawDrawList(&ui_list)`. El mundo (canvas/polygon demo) se emite en la misma
  lista antes/mezclado con la UI.
- `font.h` no tiene dependencia D3D: rasteriza el atlas con `stb_truetype` y da métricas
  y glifos; `main.cpp` sube el bitmap a una textura (`g_font_texture`).

## 2. Modelo de datos

### `R_Vertex`

```c
struct R_Vertex {
    F32 x, y, z;       // clip space (-1..1)
    F32 u, v;          // coordenadas de textura
    F32 r, g, b, a;    // color (interpolado por vértice)
    F32 tex_weight;    // 0 = color sólido (ignora textura), 1 = muestrea textura
    F32 local_x, local_y; // posición del vértice relativa al centro de la forma (px)
    F32 shape_hw, shape_hh; // medias extensiones de la forma (px)
    F32 shape_radius;  // radio de esquina (px)
    F32 shape_param;   // kind 1: grosor de borde; kind 2: distancia de blur
    F32 shape_kind;    // 0 = plano, 1 = relleno/borde redondeado, 2 = sombra suave
};
```

- `z` es siempre 0; el orden de pintado es el orden de emisión (el backend dibuja con
  depth deshabilitado y alpha blending).
- `tex_weight` permite intercalar rects sólidos y texto/imágenes sin cambiar de textura:
  el pixel shader mezcla color sólido vs. muestra de textura según `tex_weight`.
- Las primitivas planas dejan los campos de forma en cero (`shape_kind = 0`); el pixel
  shader toma el camino simple sin SDF. Las formas redondeadas evalúan un SDF de rounded
  box en píxeles, con cobertura antialias por `fwidth(d)`; las sombras usan el mismo SDF
  con falloff `smoothstep`. Los datos de forma son `nointerpolation` en el VSOut.

### `R_Cmd`

```c
struct R_Cmd {
    U64 first_vertex, vertex_count;
    S32 x0, y0, x1, y1; // scissor en píxeles
    R_Texture *texture;
};
```

Un comando agrupa un rango contiguo de vértices con el mismo scissor y la misma textura.
Se abre un comando nuevo solo cuando cambia el scissor o la textura (`R_SetClip`,
`R_SetTexture`).

### `R_DrawList`

Campos: arena dueña, array de vértices (`v`, `vertex_count`, `vertex_cap`), array de
comandos (`cmds`, `cmd_count`, `cmd_cap`), `width/height` del target, `clip[4]` actual,
`font_texture` (textura por defecto para texto), `texture` actual y `white_uv`
(compatibilidad).

- Toda la memoria sale del **arena** pasado a `R_Begin` (normalmente el arena de frame):
  al llegar a la capacidad se duplica y se copia el bloque anterior; el bloque viejo
  queda abandonado hasta el reset del arena.
- `R_Begin(dl, arena, width, height, font_texture)`: pone todo a cero, fija tamaño, textura
  inicial = `font_texture`, clip = viewport completo y abre el primer comando.

### `R_Metrics`

`{ draw_calls, vertices, commands, build_ms, layout_ms, draw_ms, fps }`. El backend suma
`draw_calls` (solo comandos no vacíos), `commands` y `vertices`; los tiempos/FPS los
alimenta el loop principal desde telemetry (**temporal**, ver nota arriba).

## 3. Coordenadas y scissor

- La API trabaja en **píxeles con origen arriba-izquierda** (`rect.p0` = min,
  `p1` = max, `Rng2F32`). La conversión a clip space se hace al emitir:
  `x' = 2*x/width - 1`, `y' = 1 - 2*y/height`.
- `R_SetClip(dl, rect)` redondea: `floor` para el mínimo, `floor(+0.999)` para el máximo,
  clampa a `[0, width] x [0, height]`, normaliza si queda invertido y, si el rect entero
  no cambió, **no** abre comando. El scissor se aplica a todos los vértices emitidos
  después.
- `R_SetTexture(dl, tex)` solo abre comando si la textura es distinta. `R_PushImage` y
  las de texto la llaman solas; los rects sólidos (`tex_weight 0`) no necesitan textura
  válida.
- No hay transformación de modelo, rotación ni perspectiva: toda la geometría es
  axis-aligned o triángulos explícitos en píxeles. El zoom/pan del canvas se hace
  transformando coordenadas antes de emitir.

## 4. Primitivas de emisión

| Función | Descripción |
| --- | --- |
| `R_PushVertices(dl, count)` | Reserva `count` vértices (crece duplicando en arena) y los suma al comando actual |
| `R_PushQuadUV(dl, rect, uv, color, tex_weight)` | Quad como 2 triángulos (6 vértices); ignora rect vacío |
| `R_PushRect(dl, rect, color)` | Rect sólido (`tex_weight 0`); early-out si `alpha <= 0` o rect vacío |
| `R_PushRectGradient(dl, rect, tl, tr, bl, br)` | Quad con color por esquina (gradiente por interpolación de vértices) |
| `R_PushRoundRect(dl, rect, radius, color)` | Rect redondeado antialiasado por SDF (`shape_kind = 1`, `shape_param = 0`); radio 0 delega a `R_PushRect` |
| `R_PushRoundRectOutline(dl, rect, radius, thickness, color)` | Borde redondeado interior antialiasado (`shape_kind = 1`, `shape_param = thickness`); radio 0 cae a 4 rects |
| `R_PushSoftShadow(dl, rect, radius, offset_y, blur, color)` | Sombra suave SDF (`shape_kind = 2`); el quad se expande `blur` px alrededor del rect desplazado |
| `R_PushImage(dl, texture, rect, uv, tint)` | Textura con UV normalizado; cambia textura; early-out si textura null/alpha 0 |
| `R_PushImageRounded(dl, texture, rect, uv, tint, radius)` | Quad texturizado con máscara SDF redondeada; radio 0 delega a `R_PushQuadUV` |
| `R_NineSliceMake(l,t,r,b)` + `R_PushNineSlice(dl, texture, rect, uv, slice, tint)` | 9 quads: corners fijos, bordes estirados en un eje, centro en ambos. `slice` en **texels** de la fuente; los dst insets se claman a la mitad del rect |
| `R_PushTri(dl, a, b, c, color)` | Triángulo sólido en píxeles |
| `R_PushLine(dl, a, b, thickness, color)` | Segmento como quad con tapas cuadradas; extiende medio grosor en cada punta para solapar juntas |
| `R_PushPolyline(dl, points, count, closed, thickness, color)` | Polilínea de segmentos; opcionalmente cierra |
| `R_PushPolygonFill(dl, points, count, color)` | Relleno de polígono simple (cóncavo permitido) por ear clipping; acepta cualquier winding; máximo `R_POLYGON_MAX_POINTS` (256); devuelve `false` si es degenerado o no encuentra ear (p. ej. self-intersecting) |

Notas:

- Los rects sólidos no llaman `R_SetTexture`; por eso fondo/borde/texto/imágenes pueden
  intercalarse sin romper el batch salvo cuando cambia de textura o clip.
- `R_PushNineSlice` dibuja las 9 celdas como quads con la misma textura y UV
  normalizados derivados de `slice` en texels y `texture->width/height`.

## 5. Texto y fuentes (`font.h`)

### Atlas y `Font`

- `Font_Atlas` contiene el bitmap de todas las tallas soportadas (`FONT_SIZE_MIN = 10` a
  `FONT_SIZE_MAX = 26`) en un único atlas `1024 x 2048` (RGB/gris). Cada `Font` (uno por
  tamaño, `atlas->fonts[size - FONT_SIZE_MIN]`) guarda métricas (`ascent`, `descent`,
  `line_gap`, `line_height`, `scale`, `size`) y la tabla de `Font_Glyph` con el
  `stbtt_packedchar` + avances/coordenadas.
- Las `FONT_ATLAS_WHITE_ROWS` (4) filas inferiores del atlas se rellenan de blanco sólido
  para dibujar geometría sólida por el pipeline de texto (compatibilidad con `white_uv`);
  la UI actual usa `tex_weight = 0` para rects.
- `TT_FontAtlasLoad(arena, filepath, &atlas, &err)` carga con `stb_truetype`, aplica
  contraste de alpha (`FONT_ALPHA_CONTRAST`) y empaqueta. **Importante:** `Font.info`
  apunta al blob de la fuente, así que el arena dueño del archivo debe sobrevivir al
  atlas (la función deja la arena temporal abierta a propósito).
- `TT_FontAtSize(atlas, size)` devuelve el `Font*` clampeado al rango válido;
  `TT_FontGetGlyph(font, codepoint)`; `TT_FontGetKerning(font, left, right)`.
- Medición: `TT_FontMeasureString`, `TT_FontMeasureText(font, String8)` (multi-línea,
  length-bounded, sin `\0`), `TT_FontGetStringWidth`, `TT_FontGetTextWidth`.
- En `main.cpp` el atlas se sube como `g_font_texture` (mismo `srv` que `g_font.srv`, con
  sampler linear de `blit_sampler`). No se re-sube por frame.

### Emisión de texto

- `R_PushTextRange(dl, font, x, baseline_y, text, max_bytes, color)` → devuelve la pen x
  final. `\n` salta de línea (suma `line_height`), `\r` se ignora, decodifica UTF-8 con
  `String8_DecodeAt`, busca glifo (fallback `'?'`), aplica kerning entre glifos y avanza
  la pen con `glyph->advance` (misma matemática que `TT_FontMeasureText` y
  `R_TextXFromIndex` para que caret/selección coincidan con los glifos). Los glifos
  vacíos (espacios) avanzan sin emitir quad. Cada glifo es un quad texturizado con
  `tex_weight = 1` usando `dl->font_texture`.
- `R_PushText(dl, font, x, baseline_y, text, color)`: wrapper de `Range` con
  `max_bytes = text.len`. `x` es el borde izquierdo; `baseline_y` la línea base.
- `R_PushTextScaled(...)`: igual pero escala los quads alrededor de la pen/línea base
  (texto del mundo que sigue el zoom de la cámara) sin re-rasterizar el atlas.
- `R_TextXFromIndex(font, x, text, byte_index)`: x alcanzada tras maquetar el prefijo
  (se detiene en `\n`). Sirve para caret/selección.
- Variantes con truncado por ancho: `R_PushTextLineClipped` (una línea, agrega `...` si no
  entra), `R_PushTextClippedScaled` (multi-línea, corta cada línea con `...` y escala) y
  `R_PushTextClipped` (wrapper sin escala). El truncado es geométrico (no usa scissor
  aparte).

## 6. Texturas y backend D3D11 (`main.cpp`)

### `R_Texture` y ciclo de vida

- `R_Texture { void *srv; void *sampler; U32 width, height; }`. La app usa el borde
  agnóstico `R_TextureFromPixels`, `R_TextureFromImageMemory` y `R_TextureRelease`
  (declarados en `render2d.h`), implementados sobre el backend en `main.cpp`:
  - `D3D11_TextureFromPixels(pixels, width, height, nearest, &out, &err)`: crea textura
    RGBA8, SRV y sampler (point si `nearest`, linear si no; address CLAMP).
  - `D3D11_TextureLoadImage(path, nearest, &out, &err)`: carga imagen (PNG vía
    stb_image) y delega en `FromPixels`.
  - `D3D11_TextureRelease(&tex)`: libera sampler y SRV.
- El sampler viaja **dentro** de `R_Texture`: la UI usa linear y los sprites pixel art
  pueden usar nearest sin cambiar el pipeline. El backend bindea `srv` + `sampler` por
  comando cuando cambia la textura.
- La fuente (`g_font_texture`) es un `R_Texture` especial armado en `main.cpp` a partir
  del atlas; el shader de textura/UI y el pipeline de display son separados (el display
  pasa el render target interno a la swap chain).
- Con `APP_MSAA_4` activo (default `1`, se puede compilar con `/DAPP_MSAA_4=0`), el
  render target interno usa **MSAA x4** en color y depth. Al terminar el frame se hace
  `ResolveSubresource` a una textura RGBA8 no-MSAA con SRV, que es la que se usa para el
  blit al display y para `D3D11_SaveScreenshot`. Si el dispositivo no soporta 4x, o el
  macro está en 0, se usa 1x; una falla de creación de MSAA loguea warning y cae a 1x.

### `D3D11_DrawDrawList(R_DrawList *dl)`

Contrato de consumo (lo que cualquier backend debe replicar):

1. Early-out si `vertex_count == 0` o `cmd_count == 0`.
2. Asegura capacidad del vertex buffer dinámico D3D11 y sube `dl->v`
   (`vertex_count * sizeof(R_Vertex)`) con `Map(WRITE_DISCARD)`. Un fallo de `Map`
   distingue **device lost** (`DXGI_ERROR_DEVICE_REMOVED/RESET` →
   `ErrorCode_D3D11_DeviceLost` + `g_app.device_lost = true`) de error normal
   (`ErrorCode_D3D11_Map`); se reporta con `ErrorStatus_Report` y contexto.
3. Fija input layout (`x,y,z,u,v,r,g,b,a,tex_weight,local_x,local_y,shape_hw,shape_hh,
   shape_radius,shape_param,shape_kind`), vertex buffer, topología
   `TRIANGLELIST`, VS/PS de textura, blend alpha, depth-stencil deshabilitado, rasterizer
   con scissor habilitado.
4. Por cada `R_Cmd`: salta comandos con `vertex_count == 0`; si `cmd->texture` es null o
   sin `srv`, usa `g_font_texture`; bindea SRV+sampler solo si cambió respecto al último;
   fija el scissor `{x0,y0,x1,y1}`; `Draw(cmd->vertex_count, cmd->first_vertex)`.
5. Restaura scissor/viewport completo, estados null y SRV null; suma métricas
   (`draw_calls`, `commands`, `vertices`).

- El vertex buffer es dinámico y se reutiliza cada frame; los datos viven en `dl->v`
  (arena de frame), no en GPU persistente.
- El backend también tiene `D3D11_SaveScreenshot` (F12) para inspección visual y maneja
  resize/device lost fuera de `DrawDrawList`.

## 7. Relación con la UI

- `UI_Draw(&dl)` recorre `root`, `popup_root`, `tooltip_root` y, por cada box, llama a
  `R_SetClip` (clip acumulado de los `UI_BoxFlag_Clip`), `R_PushRect`/`R_PushRoundRect`/
  `R_PushRoundRectOutline`/`R_PushSoftShadow` (fondos, bordes, sombra y efectos según
  `corner_radius`), `R_PushImage`/`R_PushImageRounded`/`R_PushNineSlice` (imágenes/fondos),
  `custom_draw` (recibe el `R_DrawList`) y las funciones de texto de §5.
- El mismo draw list lleva el contenido del juego (polígonos, líneas, canvas) y la UI; el
  orden de emisión define la superposición.
- El renderer no conoce boxes, keys ni layout: solo píxeles, scissor, textura y color.

## 8. Añadir otro backend

Un backend alternativo (Vulkan/GL/Metal) debe:

- Recibir un `R_DrawList` ya construido por `render2d.h` (sin tocar `ui.h`).
- Subir los vértices con el layout de `R_Vertex` y un shader que mezcle color sólido vs.
  textura según `tex_weight` (o dos pipelines equivalentes).
- Interpretar `R_Command`: rango de vértices, scissor en píxeles, textura opaca
  (`R_Texture`) con su sampler; respetar orden de comandos, alpha blending y depth
  deshabilitado.
- Proveer la creación/liberación de texturas (`R_Texture` con `srv`/`sampler` propios del
  backend) y el upload del atlas de fuente.

## 9. Limitaciones y notas

- Sin índices: cada quad son 6 vértices; no hay index buffer.
- Sin rotations/transforms de modelo: primitivas axis-aligned o triángulos explícitos.
- Un batch se corta por cambio de textura o de scissor; no hay atlas packing automático
  de sprites ni merge de comandos.
- El texto se trunca geométricamente con `...`; el clipping duro es por scissor
  (`R_SetClip`).
- No hay mipmaps explícitos en el pipeline de UI (sampler linear con `MaxLOD` alto).
- `R_Metrics`/tiempos dependen de telemetry, que es **temporal** y se reemplazará.
- La memoria de `R_DrawList` y de sus arrays crece en el arena del frame y se descarta al
  resetearlo.
