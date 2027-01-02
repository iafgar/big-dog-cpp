# Renderer 2D (`render2d.h` + backend D3D11)

Documenta cómo funciona la capa de render 2D: `render2d.h` construye una lista de
geometría (`R_DrawList`) en CPU y el backend D3D11 de `render_d3d11.h`
(`D3D11_DrawDrawList`) la consume. La carga/medición de fuentes vive en `font.h`.
El renderer 3D mínimo (`render3d.h`, pase previo a la UI) está documentado en
[`RENDER3D.md`](RENDER3D.md).

> **Nota sobre telemetry:** `telemetry.h` y las métricas que dependen de él (`R_Metrics`,
> scopes `Tele_*`, captura CSV) son **temporales** y en breve se van a reemplazar. La
> instrumentación actual no forma parte del contrato del renderer.

## 1. Responsabilidades y capas

```
ui.h / canvas / game          emiten primitivas en píxeles
        │
render2d.h (R_Push*)          batchea vértices + comandos en R_DrawList
        │
render_d3d11.h (D3D11_*)            sube vértices, bindea shader/textura/scissor y dibuja
        │
D3D11 / swap chain            present
```

- `render2d.h` **no conoce D3D11**: no incluye headers de D3D ni toca handles nativos.
  `R_Texture` es opaca para el renderer (`void *srv`, `void *sampler`) más `width/height`;
  el backend es quien la interpreta (`ID3D11ShaderResourceView*`, `ID3D11SamplerState*`).
- Un único `R_DrawList` por frame sirve para todo: mundo 2D + HUD/UI se emiten juntos en
  orden de pintado (lo último queda encima). En `fw_host.h`, `Host_DrawFrame` hace
  `R_Begin(&ui_list, &g_host.frame, w, h, &g_font_texture)`, `UI_Draw(&ui_list)` y luego
  `D3D11_DrawDrawList(&ui_list)`. El mundo (canvas/polygon demo) se emite en la misma
  lista antes/mezclado con la UI.
- `font.h` no tiene dependencia D3D: rasteriza el atlas con `stb_truetype` y da métricas
  y glifos; `fw_host.h` sube el bitmap a una textura (`g_font_texture`).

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

FreeType 2.13.3 vendorizado en `code/big-dog-fw/deps/freetype/` (ver su `README.md`):
compilado como TU C aparte por `build.bat` (`/MP`, en paralelo con el TU de la app) y
linkeado, con el build del framework añadiendo el `/I` de sus cabeceras. La memoria
interna de FreeType vive en un pool respaldado por el arena del proyecto
(`Font_MemPool`), sin `malloc` por frame.

### Atlas, caras y caché

- `Font_Atlas` es la biblioteca (`FT_Library`) más una cadena de hasta
  `FONT_MAX_FACES` caras (face 0 = primaria; `TT_FontAtlasAddFace` añade fallbacks).
  Los blobs se cargan con `Platform_FileLoad` y `FT_New_Memory_Face` (soporta `.ttc`).
- Una única página R8 (`FONT_ATLAS_PAGE_SIZE = 2048`, `bitmap/width/height`) con packer
  shelf y 1 px de padding por glifo. No hay filas blancas: la geometría sólida usa
  `tex_weight = 0`.
- `TT_FontAtSize(atlas, size)` / `TT_FontAtSizeFace(atlas, face, size)` crean o
  retornan un `Font` por (cara primaria, tamaño lógico pedido `F32`, 6..128) con
  métricas `F32` en píxeles lógicos (`ascent`, `descent` negativo, `line_gap`,
  `line_height`). El raster usa `px64 = size * ui_scale * 64` (tamaño exacto 26.6
  en píxeles de dispositivo); `TT_FontAtlasSetScale` fija `ui_scale` (DPI/96) y
  resetea página, cachés y records.
- Rasterizado: `FT_Load_Glyph` + `FT_Render_Glyph(NORMAL)` con `FT_LOAD_TARGET_LIGHT`;
  el pen horizontal se cuantiza a buckets de 1/4 px **en píxeles de dispositivo** y
  ese offset se hornea con `FT_Set_Transform` en el bitmap. Se cachea por
  `(face, px64, glyph_id, bucket)`. Los avances y el kerning (`FT_Get_Kerning`,
  `kern` legacy + GPOS básico TrueType vía `TT_CONFIG_OPTION_GPOS_KERNING`) se
  consultan sin hint en píxeles de dispositivo y se convierten a lógicos con
  `1 / ui_scale`.
- Cachés en tablas open-addressing con tope (`metrics`, `rasters`, `kerns`,
  `codepoints`); se vacían al llenarse sin invalidar la página. Si se acaba el espacio
  de la página se marca `overflow` y `TT_FontAtlasBeginFrame` (llamado una vez por frame
  en `fw_host.h`) resetea página y cachés antes de construir el frame siguiente.
- Resolución de codepoint: primero la cara primaria del `Font`; si no tiene el
  glifo se prueban las demás caras de la cadena y, si ninguna lo tiene, se usa el
  glifo 0 (`.notdef`) de la cara primaria. `TT_FontMeasureText`,
  `TT_FontGetStringWidth` y `TT_FontGetTextWidth` miden con el mismo iterador.

### Layout y emisión

- `Font_TextIterInit` / `Font_TextIterNext` es el único camino de layout: devuelve
  `Font_TextItem` (codepoint, `glyph_id`, cara, bytes, `advance` y `kern` en px de
  destino, o `FONT_ITEM_NEWLINE`). Lo usan medición, dibujo, `R_TextXFromIndex`,
  truncado y el hit-test de caret de `UI_TextIndexFromPos`.
- `R_PushTextRange(dl, font, x, baseline_y, text, max_bytes, color)` y
  `R_PushTextScaled(..., scale, ...)` comparten `R_PushTextEx`: `\n` salta de línea
  (`line_height * scale`), `\r` se ignora. `R_PushTextScaled` pide los glifos al tamaño
  efectivo `font->size * scale` (no magnifica un bitmap horneado). El bucket de
  subpíxel y el origen del quad se calculan en píxeles de dispositivo (base en x
  fraccionaria cuantizada a 1/4 px, baseline redondeada a píxel de dispositivo) y el
  quad se emite en unidades lógicas; a 1.25×/1.5× el bitmap cae 1:1 sobre el píxel físico.
- Cada glifo es un quad con UVs a la página R8 y `tex_weight = 2` (modo cobertura:
  el pixel shader usa `.r` como alpha). Glifos vacíos (espacios) avanzan sin quad.
- Variantes con truncado por ancho: `R_PushTextLineClipped` (una línea, agrega `...`
  si no entra), `R_PushTextClippedScaled` (multi-línea, corta cada línea con `...` y
  escala) y `R_PushTextClipped` (wrapper sin escala). El truncado es geométrico.
- En `fw_host.h`/`render_d3d11.h` `g_font_texture` es un `R_Texture` con el SRV de la página y el sampler
  linear de `blit_sampler`.

## 6. Texturas y backend D3D11 (`render_d3d11.h`)

### `R_Texture` y ciclo de vida

- `R_Texture { void *srv; void *sampler; U32 width, height; }`. La app usa el borde
  agnóstico declarado en `render2d.h` e implementado en `render_d3d11.h`:
  - `R_TextureFromPixelsEx(pixels, width, height, options, &out, &err)` y
    `R_TextureFromImageMemoryEx(bytes, size, options, &out, &err)` crean textura + SRV +
    sampler con `R_TextureOptions` (`texture.h`, incluido por `render2d.h`).
  - Wrappers legacy: `R_TextureFromPixels`, `R_TextureFromPixelsRepeat`,
    `R_TextureFromImageMemory` mapean con `R_TextureOptionsFromLegacy(nearest, repeat)`:
    filtros linear/nearest, wrap clamp/repeat, color Space sRGB, sin mips ni anisotropía.
  - `D3D11_TextureLoadImage(path, nearest, &out, &err)` carga imagen (PNG vía stb_image) y
    delega en el camino legacy; `D3D11_TextureRelease(&tex)` / `R_TextureRelease(&tex)`
    liberan sampler y SRV.
- `R_TextureOptions` (zero-init = linear/linear/mip linear, clamp/clamp, sRGB, sin mips,
  sin anisotropía): `min_filter`/`mag_filter` (`Linear`/`Nearest`), `mip_filter`
  (`Linear`/`Nearest`), `wrap_u`/`wrap_v` (`Clamp`/`Repeat`/`Mirror`), `color_space`
  (`Srgb`/`Linear`), `generate_mipmaps`, `anisotropic` y `max_anisotropy` (0/omitido usa 8,
  clamp 1..16).
- Creación D3D11 (`D3D11_TextureFromPixelsOptions`):
  - Textura inmutable (`MipLevels = levels`, `ArraySize = 1`, `SampleDesc.Count = 1`)
    con formato `R8G8B8A8_UNORM_SRGB` para `Srgb` o `R8G8B8A8_UNORM` para `Linear`
    (D3D11 no permite crear un SRV `_SRGB` sobre un recurso tipado `UNORM`, así que el
    formato del recurso sigue a `color_space`). Si `generate_mipmaps`, se genera la
    cadena CPU con `R_TextureDownsampleRGBA8` (box 2×2 con clamp de bordes impares;
    decodifica/recodifica sRGB por canal según `color_space`, alpha lineal) y se sube
    hasta 15 subrecursos; el buffer temporal se libera después del upload.
  - SRV con el mismo formato que el recurso (`_SRGB` decodifica y filtra/mipea en lineal;
    `UNORM` deja bytes crudos); `MostDetailedMip = 0`, `MipLevels = levels`.
  - Sampler: `AddressU/V` según `wrap_u/v` (CLAMP/WRAP/MIRROR), `AddressW = CLAMP`;
    `Filter` mapea las combinaciones min/mag/mip a `D3D11_FILTER_*` o
    `D3D11_FILTER_ANISOTROPIC` si `anisotropic`; `MinLOD = 0`, `MaxLOD = FLT_MAX`,
    `MipLODBias = 0`. Errores de creación liberan textura/SRV/sampler/mips y reportan
    `ErrorStatus`.
- El sampler viaja **dentro** de `R_Texture`: la UI usa linear y los sprites pixel art
  pueden usar nearest sin cambiar el pipeline. El backend bindea `srv` + `sampler` por
  comando cuando cambia la textura.
- La fuente (`g_font_texture`) es un `R_Texture` especial armado en `fw_host.h` a partir
  del atlas R8 (`D3D11_FontUpload` crea la textura `R8_UNORM`; `D3D11_FontSync` sube el
  bbox sucio con `UpdateSubresource` antes de dibujar el draw list). El shader de
  textura/UI y el pipeline de display son separados (el display pasa el render target
  interno a la swap chain).
- Escalado DPI: el proceso es per-monitor DPI aware (`Platform_EnableDpiAwareness`,
  `WM_DPICHANGED` en `fw_host.h`). En APP mode el render target y la swap chain usan
  píxeles físicos del cliente; la UI trabaja en unidades lógicas (`render_size /
  Render_UiScale()`) y `R_DrawList.pixel_scale` escala el scissor en el backend. El
  ratón se convierte a lógico con `Render_DisplayToRender`. Al cambiar de DPI se
  actualiza `g_render.ui_scale` y `TT_FontAtlasSetScale` (resetea caché de glifos).
- El target interno es `R8G8B8A8_UNORM_SRGB`: el shader de UI convierte colores de
  vértice sRGB a lineal en el vertex shader; las muestras de textura ya llegan lineales
  desde el SRV `_SRGB` (o crudas si la textura es `Linear`), sin decodificación manual en
  el pixel shader. El blend ocurre en lineal y el hardware escribe sRGB. El blit
  convierte lineal→sRGB antes de escribir en el back buffer UNORM. Los glifos son
  cobertura pura (`tex_weight = 2`), así que su alpha se compone en lineal sin parches de
  contraste.
- Con `msaa_samples` configurado en `AppConfig` (default `APP_CONF_MSAA_DEFAULT=1`), el
  render target interno usa MSAA en color. El depth/stencil target es opcional:
  `depth_stencil` en `AppConfig` (default off,
  `APP_CONF_DEPTH_STENCIL_DEFAULT=0`). Apagado no se asigna textura de depth y el pase
  bindea un DSV nulo; encendido se aloca una textura `D24_UNORM_S8_UINT` con el mismo
  sample count (y el conteo MSAA exige soporte de color y depth), se bindea y se limpia
  cada frame. La UI sigue dibujando con depth test/writes deshabilitados. Al
  terminar el frame se hace `ResolveSubresource` a una textura RGBA8 no-MSAA con SRV, que
  es la que se usa para el blit al display y para `D3D11_SaveScreenshot`. Si el
  dispositivo no soporta el conteo pedido, se prueban conteos menores hasta 1x; una falla
  de creación de MSAA loguea warning y cae a 1x.

### `D3D11_DrawDrawList(R_DrawList *dl)`

Contrato de consumo (lo que cualquier backend debe replicar):

1. Early-out si `vertex_count == 0` o `cmd_count == 0`.
2. Asegura capacidad del vertex buffer dinámico D3D11 y sube `dl->v`
   (`vertex_count * sizeof(R_Vertex)`) con `Map(WRITE_DISCARD)`. Un fallo de `Map`
   distingue **device lost** (`DXGI_ERROR_DEVICE_REMOVED/RESET` →
   `ErrorCode_D3D11_DeviceLost` + `g_render.device_lost = true`) de error normal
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
- El pipeline de UI no genera mipmaps por defecto (sampler linear con `MaxLOD` alto); las
  texturas creadas con `R_TextureOptions.generate_mipmaps` usan la cadena CPU generada al
  subirlas. Sin LOD bias, UV transform ni texturas comprimidas/arrays.
- `R_Metrics`/tiempos dependen de telemetry, que es **temporal** y se reemplazará.
- La memoria de `R_DrawList` y de sus arrays crece en el arena del frame y se descarta al
  resetearlo.
