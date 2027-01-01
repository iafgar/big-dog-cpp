# Sistema de UI (`ui.h`)

Documenta cómo funciona el sistema de UI immediate-mode de `apps/big-dog/code/big-dog-fw/ui.h`.
El código de ejemplo vivo está en `demos/demo_ui.h` y el punto de integración en `fw_host.h`.

> **Nota sobre telemetry:** `telemetry.h` es una solución **temporal** y en breve se va a
> reemplazar. Los `Tele_PushFunc` / `Tele_PushScope` que aparecen en `ui.h` y en el loop
> principal son solo instrumentación provisional; no forman parte del contrato del sistema
> de UI.

## 1. Idea general

- **Tema en runtime** (`ui_palette.h`): los tokens `Theme_*` son estado mutable;
  `Theme_SetMode(ThemeMode_Light/Dark)` o `Theme_Toggle()` cambian la paleta y el
  clear color del renderer. El modo claro es el default y el modo oscuro se activa
  desde el checkbox "Modo oscuro" del demo. `UI_FontFace`/`UI_TextSize` y el resto de
  estilos se reconstruyen cada frame con los tokens vigentes.
- **Immediate mode + cache por key.** Cada frame el código de la aplicación ("builder")
  vuelve a declarar el árbol de cajas llamando a `UI_BoxMake` y a los helpers de widgets.
  Las cajas no se guardan en variables globales: se buscan en una tabla `key -> UI_Box`.
  Lo que el builder configura cada frame (flags, tamaños, colores, texto) se reconstruye;
  solo sobrevive el estado de interacción/scroll (ver §4).
- **Un solo header** (`ui.h`), pensado para unity build. Depende de `base.h`, `font.h` y
  `render2d.h`. La API de builder está migrando a propiedades CSS-like
  (`UI_SetNextWidth`, `UI_SetNextFlexDirection`, `UI_SetNextBorders`, ...); los nombres
  viejos viven temporalmente en `ui_legacy.h` (ver §13).
- **Interacción con geometría del frame anterior, dibujo con la actual.** Los hit-tests y
  la occlusión usan los rects calculados en el frame anterior; el layout nuevo se calcula
  al final del frame y `UI_Draw` pinta con esos rects frescos.
- **Separación build / end / draw.** El builder solo declara; el layout, la animación, el
  hot/active, la confirmación de foco/popup/scroll y la limpieza se resuelven en `UI_End`;
  la geometría se emite en `UI_Draw` hacia un `R_DrawList`.
- **Contrato de mutación.** Entre `UI_Begin` y `UI_Draw` inclusive, el estado autoritativo
  de la app/modelo es solo lectura. Las mutaciones de la app ocurren en una única ventana
  al inicio del frame (antes del build, p. ej. al aplicar acciones encoladas); durante el
  build solo muta estado local de UI (buffers de edición, flags de gesto, hover/active de
  cajas, cachés derivadas). El core registra pedidos de foco/popup/scroll y los confirma
  juntos en `UI_End`; `UI_Draw` solo lee.

## 2. Ciclo de un frame

El host (`fw_host.h`, `Host_RenderFrame`/`Host_DrawFrame`) ejecuta este orden:

```c
R_Begin(&ui_list, &g_host.frame, w, h, &g_font_texture);

UI_Begin(&g_font.data, default_font_size, viewport, ui_input, dt_real, dt_anim);
App_Update(&frame);  // builder: UI_BoxMake / widgets / UI_SetNext*
UI_End();            // scroll, tooltips, layout, hot/active, foco, animación, prune

UI_Draw(&ui_list);   // emite geometría con los rects ya actualizados
App_DrawFrame(&ui_list, &frame); // hook opcional de dibujo propio
D3D11_DrawAndPresent(&ui_list, sync_present);
```

En la app (`contador-desktop`) las acciones emitidas por widgets durante `App_Update` se
encolan (`ContadorActionQueue`) y se aplican al inicio del `Contador_Build` siguiente,
antes de construir UI. Así el frame actual (build → layout → draw) siempre ve un estado
coherente, y el frame siguiente dibuja el resultado cuando `Host_RequestFrame()` despierta
el loop.

### Nota sobre state tearing

**Definición informal:** es lo que pasa cuando un frame se dibuja con una mezcla de estado
viejo y nuevo porque el estado de la app se muta mientras se construye o dibuja la UI. Si
un mismo dato aparece en dos widgets, uno puede mostrar el valor anterior y el otro el
nuevo dentro del mismo frame (por ejemplo, el topbar todavía dice "Guardado" mientras el
inspector ya muestra el texto recién editado). La regla es simple: entre el build y el
draw el estado autoritativo es de solo lectura; las mutaciones van en una ventana aparte.

Hay dos approaches clásicos para mitigarlo:

1. **Doble corrida (double run):** construir la UI juntando las acciones/intenciones sin
   dibujar, aplicar las mutaciones y volver a construir (o al menos rehacer layout y
   draw) en el mismo frame con el estado ya actualizado. No hay latencia de un frame, pero
   se paga build/layout duplicado en los frames con acciones y el builder debe ser
   idempotente y sin efectos laterales. Es la idea de "run the app logic twice" de Raph
   Levien; conviene cuando la latencia de un frame importa mucho.
2. **Un frame de retraso (1 frame delay):** el frame N construye y dibuja con el estado
   confirmado al inicio; los widgets solo encolan acciones. Al inicio del frame N+1,
   antes de construir UI, se aplican todas juntas y se pide otro frame con
   `Host_RequestFrame()`. Cada frame es coherente por separado; el costo es ~1 frame de
   latencia (~16 ms a 60 Hz). Es el approach que usamos hoy (`ContadorActionQueue` +
   `Contador_ApplyPendingActions`), complementado con los pedidos de foco/popup/scroll
   del core que se confirman en `UI_End` para no mutar estado compartido a mitad del build.

### `UI_Begin`

- Inicializa el estado si hace falta (`UI_Init` una sola vez).
- Incrementa `build_index` y resetea la **arena de frame** (strings y datos por frame).
- Guarda `font_atlas`, `viewport`, `input`, `dt`; acumula `time`.
- Resuelve la occlusión del puntero con la geometría del frame anterior
  (`UI_PointerOwnerResolve`, ver §8).
- Prepara eventos de teclado/texto del frame, guarda la instantánea de popup/foco
  confirmada y limpia el estado por-frame de popups, tooltips, hot candidato y pedidos.
- Crea las tres **capas** (raíces del árbol, todas del tamaño del viewport) y deja activa
  la capa principal:
  - `root`: UI normal.
  - `popup_root`: popups, dropdowns y menús contextuales.
  - `tooltip_root`: tooltips automáticos y manuales.
  Las capas se pintan en ese orden: root → popups → tooltips.

### Builder

- Se construye con `UI_BoxMake(flags, string)` / `UI_BoxMakeFromKey(flags, key)`.
- El padre actual es el tope del **parent stack** (`UI_Parent(box) { ... }`).
- Los estilos se heredan por el **style stack** (`UI_Bg`, `UI_Pad`, `UI_TextSize`, …).
- Las propiedades del *siguiente* box se fijan con `UI_SetNext*(...)`; se consumen al
  crear el box y se limpian (`UI_NextClear`) en `UI_BoxMakeFromKey`.
- El builder lee el estado de interacción confirmado (`focus_key`, `open_popup_key`,
  `hot_key`, `active_key`, offsets de scroll) y registra pedidos para el final del frame:
  `UI_FocusSet/Clear`, `UI_PopupRequestOpen/Close`, pedidos de scrollbar. Los widgets de
  conveniencia que reciben punteros (`UI_Checkbox`, `UI_Slider`, etc.) mutan solo estado
  local pasado por el caller; el estado autoritativo de la app no se toca acá.

### `UI_End`

1. `UI_ScrollUpdate()`: aplica los pedidos de scrollbar/página encolados en el build, la
   rueda del ratón y el suavizado de `view_off`, antes del layout.
2. `UI_HoverTextFlush()`: construye el tooltip automático si corresponde.
3. `UI_LayoutRoot()` para las tres capas (ver §6).
4. `UI_TextBoxScrollUpdate()`: calcula `text_scroll_x/y` de los `TextInput` ya con el
   layout nuevo (para que `UI_Draw` no mute estado).
5. Actualiza `hot_key` con el candidato del frame y resuelve `active_key` según
   `left_pressed` / `left_released`.
6. Confirma los pedidos de foco (`focus_key`) y de popup (`open_popup_key` y submenús).
7. Ciclo de vida de popups: Escape cierra, click fuera cierra y traga el resto del click,
   un popup que no se construyó este frame desaparece.
8. `UI_FocusUpdate()`: navegación de foco por Tab/flechas en orden de build.
9. `UI_Animate()`: interpola `hot_t` / `active_t` exponencialmente.
10. `UI_Prune()`: libera las cajas que no se construyeron este frame.

### `UI_Draw`

Recorre `root`, `popup_root` y `tooltip_root` en orden y, para cada box en orden de build
(padre antes que hijos; hijos en orden de lista), emite fondo, imagen, `custom_draw`,
scrollbar/slider/check, borde, grip, focus ring, texto y luego recursa en los hijos.
El orden de build **es** el orden de pintado: lo construido después tapa lo anterior.
`UI_Draw` no muta el árbol ni el estado de interacción (los offsets de texto y scroll ya
quedaron resueltos en `UI_End`); los `custom_draw` deben leer estado inmutable durante el
frame.

## 3. Estado y cache

Todo el estado global vive en `g_ui` (`UI_State`) y en las arenas:

- `g_ui_arena`: persistente mientras viva la app (cajas, entradas de cache, arrays que
  crecen). Se libera en `UI_Shutdown`.
- `g_ui_frame_arena`: se resetea en cada `UI_Begin`; contiene strings formateados y copias
  de labels del frame. **Los `String8` apuntados por un box solo son válidos hasta el
  siguiente `UI_Begin`.**

### Cache key → box

- `UI_Key` es un hash de 64 bits (`U64`). `UI_BoxMake` deriva la key del string del label
  con seed = key del padre (`UI_KeyFromString(seed, string)`).
- Convenciones del string de label:
  - `"Label"`: se hashea todo y se muestra todo.
  - `"Label##id"`: el hash (y por tanto la identidad) ignora `##id`; el texto mostrado es
    solo `Label`. Útil para labels repetidos o dinámicos que deben mantener estado.
  - `"###id"`: todo el string hashea y **no se muestra nada** (contenedores/paneles).
- Boxes sin label (spacers, contenedores anónimos) reciben una key sintética por índice
  de hermano (`##box_<n>`). Insertar o quitar hermanos anónimos condicionalmente cambia
  su identidad entre frames; si necesitan estado, dales nombre.
- La tabla es un hash abierto (`table[hash % 4096]` con encadenado). Las entradas y los
  `UI_Box` se reciclan con free-lists en `UI_Prune`/`UI_BoxFree`.
- **Duplicado en el mismo frame:** dos boxes con la misma key disparan un contador
  `key_collisions`, un `printf` y una `Assertion` (es un bug del builder). Colisiones de
  hash entre strings distintos son posibles pero raras: la key es solo un `U64`.

### Persistencia entre frames (`UI_BoxReset`)

Cada frame, al reencontrar un box por su key, se hace `Platform_MemZero` y se restauran
solo:

- `hot_t`, `active_t`, `hover_time`
- `scroll_drag`, `view_off`, `view_off_target`
- `first_touched_build_index` (y se actualiza `last_touched_build_index`)
- `rect`, `computed_size`, `computed_rel_position`, `view_bounds` del frame anterior
  (para hit-tests antes del layout nuevo)
- `text_scroll_x`, `text_scroll_y`, `pointer_chain`

Todo lo demás (flags, estilo, texto, `background`, `custom_draw`, …) se re-declara en el
frame. `UI_Prune` borra las cajas cuyo `last_touched_build_index` no es el build actual.

## 4. Árbol, estilos y overrides

### Parent stack

`UI_PushParent` / `UI_PopParent` manejan una pila de hasta `UI_STACK_CAP` (64) boxes. La
forma idiomática es la macro con scope:

```c
UI_Box *panel = UI_BoxMake(UI_BoxFlag_DrawBackground | UI_BoxFlag_Clip, S("###panel"));
UI_Parent(panel)
{
    UI_Text(S("Hola"));
    UI_Button(S("Click"));
}
```

Al final de `UI_End` se asserta que las pilas quedaron como las encontró el builder.

### Style stack

`UI_PushStyle` / `UI_PopStyle` copian el `UI_Style` del tope y permiten sobrescribir
propiedades heredadas (fondo, color de texto/borde, padding, gap, alineación, opacidad,
escala de texto, tamaño de fuente, flags extra, layout). Las macros con scope usan
`DeferLoop` para hacer push/pop automáticamente:

```c
UI_Bg(color) UI_TextColor(vec4) UI_BorderColor(vec4) UI_CornerRadius(px)
UI_Pad(p) UI_Padding(insets) UI_Gap(gap)
UI_Border(width) UI_Borders(insets) UI_Width(size) UI_Height(size)
UI_FlexDirectionStyle(direction) UI_JustifyStyle(justify)
UI_AlignX(align) UI_AlignY(align)
UI_Opacity(v) UI_TextScale(s) UI_TextSize(px)
UI_TextVAlignStyle(v) UI_TextAlignStyle(a) UI_Flags(flags)
UI_Parent(box)
```

Las macros viejas `UI_ChildLayoutAxis`, `UI_PrefWidth`, `UI_PrefHeight`,
`UI_WidthFill` y `UI_HeightFill` quedaron en `ui_legacy.h`; usan
`UI_SetNextWidth/Height` y `UI_SetNextFlexDirection` por debajo. `UI_JustifyStyle`
solo implementa Start/Center/End por ahora (ver §13).

### Next-box overrides (`UI_SetNext*`)

Afectan solo al próximo box creado:

| Función | Efecto |
| --- | --- |
| `UI_SetNextWidth(size)` / `UI_SetNextHeight(size)` | Tamaño preferido por eje (CSS `width`/`height`) |
| `UI_SetNextFlags(flags)` | OR de flags extra |
| `UI_SetNextFlexDirection(dir)` | `UI_FlexDirection_Column` / `UI_FlexDirection_Row` |
| `UI_SetNextOverlay()` | Modo overlay propio (apila todos los hijos) |
| `UI_SetNextJustify(justify)` | `justify-content` del eje principal: `UI_Justify_Start/Center/End` |
| `UI_SetNextAlignItems(align)` | `align-items` del eje cruzado |
| `UI_SetNextAlignSelf(align)` | `align-self` del box dentro de su padre (`UI_Align_*`) |
| `UI_SetNextPad(px)` / `UI_SetNextPadding(insets)` / `UI_SetNextGap(px)` | Layout interno |
| `UI_SetNextBorder(width)` / `UI_SetNextBorders(insets)` | Anchos de borde por lado (color uniforme) |
| `UI_SetNextBg(color)` / `UI_SetNextBackground(bg)` / `UI_SetNextImage(image)` | Fondo e imagen |
| `UI_SetNextTextColor` / `UI_SetNextBorderColor` / `UI_SetNextOpacity` | Colores y opacidad |
| `UI_SetNextCornerRadius(px)` | Radio de esquinas uniforme (0 = recto) |
| `UI_SetNextShadow(offset_y, blur, alpha)` | Activa la sombra suave y fija offset, blur y alpha |
| `UI_SetNextTextSize(px)` / `UI_SetNextTextScale(f)` / `UI_SetNextTextVAlign(v)` | Texto |
| `UI_SetNextFixedPos(p)` | Posición fija (box flotante) |
| `UI_SetNextAttach(attach)` / `UI_SetNextAttachViewport(self, parent, offset)` | Anclaje |
| `UI_SetNextHoverText(text)` / `UI_SetNextHoverTextF(fmt, ...)` | Tooltip automático |
| `UI_SetNextViewSize(size)` | Extensión de scroll override (listas virtuales) |
| `UI_SetNextCustomDraw(fn, user)` | Callback de dibujo propio |

Los wrappers de compatibilidad (`UI_SetNextPrefSize`, `UI_SetNextLayoutKind`,
`UI_SetNextChildLayoutAxis`, `UI_SetNextAlign`, `UI_SetNextSelfAlign`) viven en
`ui_legacy.h` y mapean a estas propiedades.

### Flags importantes (`UI_BoxFlags`)

En `ui.h` quedan los flags de comportamiento y los bits internos de pintado/layout
(prefijo `Internal`). Los nombres viejos de presentación (`DrawBackground`,
`DrawBorder`, `DrawText`, `Clip`, `Scroll*`, `AllowOverflow*`, etc.) están en
`ui_legacy.h` y se retiran a medida que migramos:

- Comportamiento: `Clickable`, `Disabled`, `Focusable`, `FocusOnClick`,
  `FocusRingOnClick`, `CapturePointer`, `PointerPassthrough`, `KeepOnScreen`,
  `FloatingX/Y` (y `Floating`), `SkipViewOffX/Y`, `Slider`, `CheckMark`, `TextInput`,
  `TextMultiline`, `DisableTrunc`, `DrawGrip`, `TableBody`.
- Internos (no usar en código nuevo): `InternalDraw*`, `InternalClip`,
  `InternalScroll*`, `InternalAllowOverflow*`, `InternalLayoutRow`,
  `InternalTextCenter`, `InternalTextRight`, `InternalScrollbar*`,
  `InternalScrollbarGutter`.

## 5. Tamaños y layout

### Tamaños (`UI_Size`)

| Constructor | `UI_SizeKind` | Comportamiento |
| --- | --- | --- |
| `UI_SizeAuto()` | `Null` | Hug: suma hijos si es contenedor, si no tamaño del texto, si no 0 |
| `UI_Px(v, strict)` | `Pixels` | Valor fijo en píxeles |
| `UI_TextContent(extra, strict)` | `TextContent` | Tamaño del texto renderizado + padding + extra |
| `UI_Pct(v, strict)` | `ParentPct` | `v` (0..1) del ancestro fijo más cercano o del viewport |
| `UI_ChildrenSum(strict)` | `ChildrenSum` | Suma de hijos a lo largo del eje de layout + gaps (o máximo cruzado / overlay) |
| `UI_Fill(weight, strict)` | `Fill` | Reparte el espacio libre del padre (flex con peso) |
| `UI_EmSize(factor, strict)` | `Pixels` | `factor * line_height` de la fuente activa |

- `strictness` (0..1) indica cuánto del tamaño calculado se defiende al faltar espacio:
  `min = strictness * computed_size` (salvo `min` explícito).
- `UI_SizeMinMax(size, min, max)` fija cotas explícitas; `weight` solo aplica a `Fill`.
- `UI_Em(factor)` se evalúa con la fuente activa: next-box override > style actual >
  default (`APP_CONF_FONT_SIZE_DEFAULT = 17`, clamp `APP_CONF_FONT_SIZE_MIN..MAX`).

### Layout modes

- `UI_SetNextFlexDirection(UI_FlexDirection_Column)` (eje Y) y
  `UI_SetNextFlexDirection(UI_FlexDirection_Row)` (eje X): apilan hijos en el eje
  principal y los alinean en el cruzado con `align-items` (`child_align`).
- `UI_SetNextJustify(UI_Justify_Start/Center/End)` controla `justify-content` en el eje
  principal. `SpaceBetween`/`Around`/`Evenly` están pendientes (ver §13).
- `UI_SetNextAlignItems(align)` y `UI_SetNextAlignSelf(align)` son los nombres CSS-like
  para la alineación del eje cruzado; internamente usan `child_align`/`self_align`.
- `UI_SetNextOverlay()` mantiene `UI_Layout_Overlay`: todos los hijos se superponen y se
  alinean con `self_align` por eje. `UI_Align_Stretch` llena el eje.
- `child_gap` separa hijos en el eje de layout (no en overlay).
- **Modelo de caja:** `border_width` (por lado) y `padding` consumen espacio interior. El
  rect del box sigue siendo el border-box exterior y el contenido/hijos empiezan después
  de `border + padding` (`UI_ContentInset`/`UI_PadStart/End`).
- **No hay `margin`** (ver §13); el espaciado externo se hace con `gap`, `padding` del
  contenedor o `UI_SetNextFixedPos`/attach.
- Boxes `Floating` quedan fuera del flujo: usan `fixed_position` relativa al padre, o
  `attach` para anclarse a un punto del padre o del viewport
  (`UI_Anchor_*` + `offset`). `KeepOnScreen` los clampa al viewport.

### Pasadas de layout

`UI_LayoutRoot` resuelve cada eje por separado (`Axis2_X`, luego `Axis2_Y`):

1. **Standalone** (`UI_CalcSizesStandalone`): asigna `Pixels` y `TextContent`; `Null` con
   texto toma el tamaño del texto; `Fill` parte de 0.
2. **Upwards** (`UI_CalcSizesUpwards`): resuelve `ParentPct` contra el ancestro más
   cercano de tamaño fijo (`Pixels`/`TextContent`/`ParentPct`) o el viewport. Ojo: un
   `UI_Pct` dentro de un contenedor auto se resuelve contra ese ancestro, no contra el
   padre inmediato; usar `Pixels`/`Fill`/`ChildrenSum` dentro de padres auto.
3. **Downwards** (`UI_CalcSizesDownwards`, post-order): contenedores auto o
   `ChildrenSum` suman (eje principal) o toman el máximo (eje cruzado/overlay) de sus
   hijos, más padding y gaps.
4. **Flex** (`UI_ResolveFlex`): reparte el contenido del padre entre los hijos `Fill` (y
   `Stretch`/`Fill` según alinear en cruzado u overlay). Los hijos `Fill` del eje
   principal usan un algoritmo iterativo (hasta 8 pasadas) con `weight`, respetando
   min/max y congelando a los que se clampan.
5. **Constraints** (`UI_EnforceConstraints`): si el padre no tiene
   `AllowOverflow<eje>`, encoge a los hijos que exceden el contenido. En el eje de layout
   el recorte es proporcional a la parte flexible (`size - min`), para que los boxes
   estrictos conserven su tamaño.
6. **Posición** (`UI_PositionRec`): asigna `computed_rel_position` según layout,
   alineación y `view_off` (scroll), aplica `attach`/`fixed_position`/`KeepOnScreen` y
   redondea a píxeles (`floor` inicio, `ceil` fin para no truncar texto). Calcula
   `view_bounds` (extensión del contenido) que alimenta scrollbars y scroll.

## 6. Dibujo

`UI_Draw` → `UI_DrawBox` (recursivo). Para cada box:

- `Clip` intersecta el clip de hijos con el rect; si el clip queda vacío, se poda la rama.
- `R_SetClip` fija el scissor; el fondo se modula por `hot_t`/`active_t` si están los
  flags de efectos, y todo por `opacity`.
- Drop shadow (si está el flag) se pinta fuera del clip propio pero dentro del del padre.
- Orden de pintado del box: background → imagen (`InternalDrawImage`) → `custom_draw` →
  scrollbar/slider/check → borde → grip → texto → hijos → focus ring.
- Focus ring: se dibuja para foco de teclado/accesibilidad (`focus_key` +
  `accessibility_mode`), o para widgets con `FocusRingOnClick` desde que tienen foco.
  Se pinta al final, después de los hijos, sobre el `rect` exterior del box (mismo radio
  y grosor), para que coincida con su tamaño y no quede tapado ni atravesando el
  contenido. Un click de mouse solo activa el anillo si el widget tiene
  `FocusRingOnClick`.
- Borde: `UI_SetNextBorders(insets)` dibuja tiras por lado con un color uniforme. Si los
  cuatro anchos son iguales y `corner_radius > 0`, usa el contorno redondeado existente;
  si los anchos son distintos, se dibuja recto por ahora (ver §13). El borde se dibuja
  dentro del rect y consume espacio interior en el layout.
- `custom_draw(dl, box, rect, clip, user)` permite dibujo arbitrario sin salir del
  sistema (lo usan canvas, color picker, scrollbars de canvas, etc.).
- Texto: `UI_TextLabelDraw` o `UI_TextBoxDraw` si es `TextInput`; usa `box->font`
  resuelto por `(font_face, font_size)` (`F32` en píxeles lógicos 6..128; FreeType
  rasteriza al tamaño efectivo de dispositivo `size * ui_scale`). `UI_FontFace(idx)` /
  `UI_SetNextFontFace(idx)` eligen la cara primaria dentro del `Font_Atlas` (el panel de
  textos del demo carga varias fuentes del sistema y las ofrece en un `UI_Select`). El
  caret y el hit-test usan `R_TextXFromIndex` / `Font_TextIter`, la misma matemática que
  el dibujo.

Las capas se pintan completas en orden: `root`, `popup_root`, `tooltip_root`.

## 7. Interacción

### Input (`UI_Input`)

- Ratón por polling: `mouse`, `mouse_delta`, `left_down/pressed/released`,
  `right_pressed`, `middle_pressed`, `wheel`, `shift_down`.
- Teclado/acción: `tab_pressed`, `nav_prev_pressed`, `nav_next_pressed`,
  `accept_pressed`, `cancel_pressed`.
- Eventos de teclado/texto: `events` / `event_count` (`UI_Event`: `Key` con virtual key y
  mods, o `Text` con codepoint), up to `UI_MAX_EVENTS` (256). Se marcan como consumidos
  en `event_eaten[]`; `key_events_eaten` y `accept_eaten` avisan que un widget ya los usó.
- `time`, `dt`, `focus_lost` (si se pierde foco, se limpian `focus_key`,
  `accessibility_mode`, `active_key`, el modo menú por teclado, la selección pendiente y el
  candidato de tap de Alt).
- `alt_down`, `alt_pressed` y `alt_released` reflejan el estado de Alt (incluido el tap
  limpio que alterna el modo menú por teclado; Ctrl+Alt/AltGr no cuenta como tap).
- `UI_WantsKeyboard()` refleja solo el foco confirmado al inicio del frame (un `TextInput`
  enfocado), así que es determinista sin depender del orden de build. Los widgets que
  necesitan evitar doble consumo de un evento miran `event_eaten[]`.

### Occlusión: `UI_PointerOwnerResolve` (en `UI_Begin`)

Se recorre la lista de boxes del frame anterior en orden inverso de build (de arriba
hacia abajo en pintado) buscando el primero que contenga el puntero (clip-aware) y que
sea interactivo (`Clickable`/`CapturePointer`/`Focusable`) u **opaco** (fondo/imagen con
alpha > 0.01 y opacidad > 0.01). Ese es `pointer_owner`; su cadena de ancestros se marca
con `pointer_chain = true` y solo esos boxes pueden reportar `hovered` este frame.
Transparentes no interactivos no bloquean (el puntero sigue bajando); los disabled sí
ocluen pero su cadena no puede hover/activar. Tooltips y `PointerPassthrough` nunca
poseen el puntero. `pointer_captured` cachea si el owner o un ancestro es interactivo u
opaco: lo expone `UI_PointerCaptured()` para que el juego deje pasar clicks en HUD
transparente. `UI_WantsKeyboard()` indica si la UI ya consumió teclado o hay un
`TextInput` con foco.

### Hot / active / focus

- **Hot**: el último box clickeable construido que esté hovered y no bloqueado se guarda
  como `next_hot_key` en `UI_SignalFromBox`; en `UI_End` pasa a `hot_key`. Coincide con
  el orden de pintado (el de más arriba gana).
- **Active**: si hay `left_pressed` y `hot_key` no es cero, `active_key = hot_key` y se
  guarda `drag_start`; se limpia en `left_released`.
- **Focus**: `focus_key` es el foco confirmado de teclado/edición. `UI_FocusSet/Clear`
  hechos durante el build registran un pedido (`next_focus_key`) que se confirma en
  `UI_End`; los widgets del resto del frame siguen viendo el foco confirmado.
  `UI_FocusEffectiveKey/Match` permiten consultar el foco efectivo incluyendo el pedido
  para decisiones locales del mismo frame (p. ej. el rename inline de la app). Un click de
  mouse limpia el foco previo antes del build y solo lo asigna a widgets con
  `FocusOnClick` (text inputs, slider, color picker, canvas, tabla); botones, checkboxes y
  similares no retienen foco tras click. Tab/flechas recorren los boxes `Focusable` en
  orden de build (salvo que un widget haya comido teclas) y activan `accessibility_mode`
  para dibujar el anillo por teclado; Enter/space sobre un focusable no-TextInput emite
  `Pressed | Clicked` solo en ese modo. Los botones `-`/`+` del canvas devuelven el foco al
  viewport al activarse (por mouse o teclado).
- Con un popup/menú abierto (`open_popup_key != 0`) o en modo menú por teclado
  (`menu_kb_mode`), `UI_FocusUpdate` no navega foco a controles de fondo y el anillo de
  foco se suprime fuera de la capa de popups (salvo en los triggers del menu bar). Al
  cerrar un menú por teclado se restaura el foco al trigger y se mantiene
  `accessibility_mode`; al cerrar por click de mouse no se fuerza foco ni anillo.

### Señales (`UI_Signal`)

`UI_SignalFromBox(box)` devuelve flags:

`MouseOver`, `Hot`, `Active`, `Pressed`, `Released`, `Clicked`, `RightClicked`,
`MiddleClicked`, `Dragging`, `Focused`.

Macros de consulta: `UI_SigHot`, `UI_SigActive`, `UI_SigPressed`, `UI_SigReleased`,
`UI_SigClicked`, `UI_SigRightClicked`, `UI_SigMiddleClicked`, `UI_SigMouseOver`,
`UI_SigDragging`, `UI_SigFocused`. `sig.mouse` es la posición actual y `sig.drag_delta` el arrastre desde
`drag_start`.

Mientras hay un popup abierto (`open_popup_key != 0`), todo box fuera de él (salvo su
trigger) queda bloqueado; tras un click fuera, `suppress_input` traga el resto del click
hasta soltar el botón. Un click con press+release en el mismo frame también dispara
`Clicked` si el box es `Clickable`.

`UI_DropdownToggle` y `UI_Select` no escriben `open_popup_key` en medio del build:
registran un pedido con `UI_PopupRequestOpen/Close` y usan el estado efectivo para
construir o no el popup ese frame; el cambio se confirma en `UI_End`. `UI_MenuOpen/Close`
siguen siendo inmediatos para llamadas externas/pre-build (por ejemplo, acciones de la
app); desde el builder se usa `UI_PopupRequestClose`. El texto de `UI_TextInput` se copia
al `frame_arena` en cada build, por lo que `UI_Draw` no depende del buffer de edición vivo.

## 8. Scroll y scrollbars

- `UI_BoxFlag_ScrollX/Y` + `AllowOverflow` + `Clip` hacen scrollable un box. El offset se
  guarda en `view_off` y se mueve hacia `view_off_target` con suavizado exponencial
  (`f = 1 - exp(-18 * dt)`), clampeado a `[0, view_bounds - content_size]`. La rueda es
  inmediata (actualiza `view_off` y `view_off_target` a la vez); el suavizado queda para
  el salto de página al hacer clic en el track. `UI_Input.wheel` está en notches `F32`
  (los touchpads mandan fracciones menores a `WHEEL_DELTA`).
- La rueda va al scrollable **de más arriba** bajo el puntero que realmente pueda
  scrollear en algún eje y que no esté tapado por un `pointer_owner` pintado después y
  ajeno al box. Shift usa el eje X cuando hay ambos; un box solo-X usa la rueda siempre.
  Paso: 48 px por notch.
- Nested: si un scrollable interno no puede scrollear en ningún eje, la rueda pasa a su
  ancestro scrollable externo.
- `UI_Scrollbar(scroll_box, axis)` se llama **después** del contenido (último hijo). Crea
  un box flotante `ScrollbarX/Y`, dibuja el thumb con `UI_ScrollbarThumbDraw` y maneja
  drag/click en track en `UI_ScrollbarHandleInput`. Los estilos globales son
  `g_ui_scrollbar_*` (thickness/min-thumb/margin en em, colores track/thumb/hot/active).
- `UI_ScrollbarHandleInput` no escribe offsets durante el build: encola pedidos
  (`UI_ScrollRequestPush`: página solo ajusta el target; drag aplica target y `view_off`
  juntos) que `UI_ScrollUpdate` aplica al inicio de `UI_End`, en la misma fase que la
  rueda y antes del layout. `bar->scroll_drag` es estado local del widget.
- Los `TextInput` calculan su `text_scroll_x/y` en `UI_End` (`UI_TextBoxScrollUpdate`)
  después del layout; `UI_Draw` solo lee esos valores.
- Para que la barra no tape el contenido, el scroll box lleva
  `UI_BoxFlag_ScrollbarGutter`: al construirse (antes de sus hijos) reserva
  `thickness + margin + gutter_gap` en `padding.r` (eje Y) o `padding.b` (eje X) si el
  frame anterior desbordaba en ese eje (`g_ui_scrollbar_gutter_gap_em` separa la barra
  del contenido). La barra queda dentro de ese gutter y los hijos deben usar `UI_Fill`
  (no `UI_Pct`) para ajustarse al ancho/alto útil.
- `UI_SetNextViewSize(size)` (o `box->view_size`) sobrescribe `view_bounds` para listas
  virtualizadas: permite calcular la extensión total sin construir todas las filas.
- `UI_BoxFromKey(key)` devuelve el box cacheado con la geometría/scroll del frame
  anterior; se usa para calcular el rango visible antes de reconstruir (tablas, listas
  virtuales).
- El scroll de tablas sincroniza el header con `scroll_sync_x`.

## 9. Widgets y subsistemas

### Helpers comunes

| Función | Descripción |
| --- | --- |
| `UI_Button(label)` | Box clickeable con fondo/borde/hover; devuelve `UI_Signal` |
| `UI_Text(text)` | Label `DrawText` auto-dimensionado |
| `UI_Spacer(w, h)` | Espaciador fijo |
| `UI_ImageBox(texture, uv, fit)` | Box con imagen (`Stretch`/`Contain`/`Cover`/`Tile`/`NineSlice`) |
| `UI_Checkbox(&b32, label)` | Toggle clickeable con `CheckMark` |
| `UI_Slider(&f32, min, max, label)` | Slider con drag y teclado; pinta fill/thumb con `UI_BoxFlag_Slider` |

`UI_TextSize(px)` es la macro de estilo con scope para tamaño de fuente (no un widget).

### Edición de texto

- Estado en `UI_TextEdit` (buffer `text`, snapshot `original` para Esc, `cursor`/`mark`,
  `preferred_column`, blink, drag-select, arena dueña, generación). Inicializar con
  `UI_TextEditInit(arena, &edit, capacity, initial)`.
- `UI_TextInput(key, &edit, extra_flags, width, height)` construye el box `TextInput` y
  procesa edición (inserción, borrado, selección, portapapeles, undo de Esc, navegación
  con flechas/Home/End/PgUp/PgDn, click/drag/doble-click, multiline si
  `UI_BoxFlag_TextMultiline`).
- `UI_TextEditProcess` es el núcleo de eventos; `UI_TextSanitizePaste` limpia el
  portapapeles; `UI_TextIndexFromPos` y `UI_TextXFromIndex` mapean ratón↔offset;
  `UI_TextBoxDraw` pinta selección, texto y caret.

### Color picker

- Estado en `UI_ColorPickerState` (HSV, último color, editor hex).
- `UI_ColorPicker(key, &state, &color, with_alpha)` devuelve si cambió el color; incluye
  área SV, barras de hue/alpha, swatch y campo hex.
- Utilidades: `UI_ColorFromHSV`, `UI_ColorToHSV`, `UI_ColorToHex`,
  `UI_ColorFromHex`, `UI_ColorVecEqual`.

### Canvas

- Superficie interactiva con cámara propia: `UI_CanvasState` guarda `view_origin`,
  `zoom` y estado de gestos (click vs pan, drag de scrollbar).
- `UI_Canvas(key, &state, opt, draw_cb, user)` construye el box con `custom_draw`, maneja
  pan (drag con umbral), scrollbars y llama al callback de dibujo con `UI_CanvasView` y
  `clip`. Coordenadas de usuario en unidades de mundo; helpers
  `UI_CanvasWorldToScreen`, `UI_CanvasScreenToWorld`, `UI_CanvasWorldRectToScreen`,
  `UI_CanvasViewMake`.
- `UI_CanvasOpt`: `world_bounds`, `background` (`UI_Background` con color/imagen),
  `fit_on_init`, `zoom_enabled`. Si `zoom_enabled` está activo, el canvas habilita zoom
  con rueda, teclado (`-`/`+` y menos/más del teclado numérico) cuando tiene foco, y el
  overlay de controles `-`/`+`/porcentaje; si está apagado, todo eso queda deshabilitado
  (el canvas puede seguir usando el zoom fijo del fit y el pan). Los botones del overlay
  devuelven el foco al viewport al activarse.
- `UI_CanvasInput` informa `hovered`, `focused`, `clicked`, `panning`, mouse en pantalla.

### Popups y tooltips

- **Tooltip automático:** poner `UI_SetNextHoverText(text)` (o `hover_text`) en un box;
  si él o un hijo queda hovered `g_ui_tooltip_delay` segundos (0.5 por defecto,
  `UI_HoverTime(sig)` da el tiempo), `UI_End` construye el panel en `tooltip_root`
  (`UI_HoverTextFlush`). El tooltip nunca posee el puntero.
- **Tooltip manual:** `UI_TooltipBegin()` / `UI_TooltipEnd()` para contenido custom; se
  construye en `tooltip_root` en la posición del ratón (clamped).
- **Popup genérico:** `UI_PopupBegin(key, anchor)` / `UI_PopupEnd()` construyen un panel
  flotante en `popup_root` y lo dejan como padre activo. `UI_DropdownToggle(sig)` alterna
  `open_popup_key` usando la key del trigger y devuelve si está abierto.
- Ciclo de vida coordinado en `UI_End` (ver §2). Solo el popup abierto (y su trigger)
  consume input; Escape o click fuera lo cierran.

### Menús contextuales

- `UI_MenuOpen(key, at)` / `UI_MenuClose()` fijan/limpian el popup abierto y el ancla.
- `UI_MenuBegin(key)` devuelve `false` si ese menú no está abierto; si está, crea el panel
  en `popup_root`. `UI_MenuEnd()` lo cierra y resuelve el submenú pendiente.
- `UI_MenuItem(label, enabled, shortcut)` devuelve `true` si se clickeó (y cierra el
  menú); `UI_MenuSeparator()`; `UI_MenuSubmenuBegin(label)` / `UI_MenuSubmenuEnd()`
  (un nivel de submenú); `UI_MenuRightLabel(text)` pinta atajos/flechas a la derecha.

### Menu bar

- `UI_MenuBarItem(key, label, enabled, mnemonic, &anchor)` construye un trigger plano de
  barra de menús. `mnemonic` es una letra ASCII (p. ej. `'A'`, `'V'`, `'Y'`): se guarda el
  índice de la primera aparición en `label` y el trigger es `Focusable` (entra en el orden
  de Tab) cuando está habilitado. Click abre/cierra su dropdown; con un dropdown de menu
  bar abierto, hover/click sobre otro trigger cambia el menú abierto (estilo Windows).
  `anchor` recibe la posición debajo del trigger.
- La letra mnemónica se subraya (línea de 1 px bajo el glifo) solo mientras Alt está
  presionado, en modo menú por teclado (`menu_kb_mode`) o en `accessibility_mode`; con
  mouse normal no se dibuja. El trigger enfocado/abierto se resalta con un tinte de
  `Theme_Accent` (alfa 0.14); los ítems de menú usan fondo transparente por defecto y
  tinte de `Theme_Accent` al estar hover/seleccionados (alfa 0.14/0.24).
- `UI_MenuBarEnd()` se llama después de construir todos los triggers y antes de los
  dropdowns. Procesa los eventos del frame y el estado de teclado: Alt+mnemónico, tap
  limpio de Alt, `F10`, navegación de triggers con Izquierda/Derecha (wrap), Apertura con
  Abajo/Enter/Espacio, `Esc` para salir del modo y `Tab`/`Tab`+Shift para cerrar y devolver
  el foco al trigger. También resuelve la navegación del dropdown abierto (Arriba/Abajo,
  Home/End, Enter/Espacio, Izquierda/Derecha para submenús/menú anterior, `Esc` por
  niveles, Tab) usando el registro del frame anterior (`menu_entries_prev`), saltando
  separadores y ítems deshabilitados. Enter/Espacio activa el ítem seleccionado por el
  mismo camino que el click (`true` al caller, que encola la acción y pide cerrar); si el
  ítem tiene submenú, Enter/Espacio lo abre igual que Derecha y selecciona su primer ítem
  habilitado.
- `UI_MenuBeginAt(key, anchor)` es como `UI_MenuBegin(key)` pero contempla el
  popup pedido en el mismo frame (para abrir en el frame del click/hover/Alt+letra),
  posiciona el panel en `anchor` y usa una key de panel separada de la key del
  trigger. Se usa con `UI_MenuItem`/`UI_MenuSeparator`/submenús como cualquier
  menú contextual. `UI_MenuItem` y `UI_MenuSubmenuBegin` registran sus entradas solo
  cuando el dropdown pertenece al menu bar; el menú contextual del árbol conserva su
  comportamiento de mouse/Esc.
- Teclas del menu bar: `Alt+A`/`Alt+V`/`Alt+Y` abre/cierra o cambia de menú (sin Ctrl:
  Ctrl+Alt/AltGr no dispara nada); `tap Alt` o `F10` (sin Ctrl; `Ctrl+F10` es la captura
  de telemetría) entra/sale del modo menú; con un menú abierto el hover del mouse no pisa
  la selección de teclado y mover el mouse o hacer click sale del modo teclado. Los
  cambios de estado hechos en `UI_MenuBarEnd`/`UI_End` piden un frame extra (`request_extra_frame`)
  para que el loop event-driven repinte el subrayado, el foco y el cierre sin depender de
  otro input.
- Los triggers se construyen en la barra; los dropdowns se construyen **después**
  del árbol principal (igual que `UiTree_BuildContextMenu`), porque el
  `UI_PointerOwnerResolve` del frame siguiente usa el orden de build como orden
  de pintado y los popups deben quedar por encima de tabs/contenido.

### Tabla / data grid

- `UI_Table` describe columnas (`UI_TableColumn { label, width, sortable }`, máx.
  `UI_TABLE_MAX_COLUMNS = 8`), `row_count`, alturas de fila/header y estado de
  orden/payload.
- `UI_TableBegin(key, &table, height, &first_row, &last_row)` construye contenedor +
  header + body scrollable y devuelve el rango visible (con overscan) para construir solo
  esas filas (virtualización); retorna la columna clickeada para ordenar o -1.
  `UI_TableEnd()` cierra y agrega scrollbars. Por fila: `UI_TableRowBegin(table, index)`,
  `UI_TableCell(table, column, text)`, `UI_TableRowEnd()`.
  `UI_TableNav(&selected, row_count, page_size)` maneja flechas/PgUp/PgDn/Home/End
  cuando el body tiene foco y devuelve si cambió la selección.

### Otros

- `UI_DebugDump()` imprime el árbol de boxes (debug).
- `UI_PointerCaptured()` / `UI_WantsKeyboard()` para coordinar input con el juego.
- `UI_Shutdown()` libera las arenas y deja `g_ui` a cero; `UI_Begin` re-inicializa si
  hace falta.

## 10. Recetas

### Panel con fila de controles

```c
UI_SetNextFixedPos(V2(20.0f, 20.0f));
UI_SetNextWidth(UI_EmSize(18.0f, 1.0f));
UI_SetNextPad(UI_Em(0.8f));
UI_SetNextBorder(1.0f);
UI_SetNextGap(UI_Em(0.4f));
UI_SetNextBg(V4(0.07f, 0.08f, 0.10f, 0.96f));

// UI_BoxFlag_Clip sigue en ui_legacy.h hasta la API de overflow.
UI_Box *panel = UI_BoxMake(UI_BoxFlag_Floating | UI_BoxFlag_Clip,
                           S("###panel"));
UI_Parent(panel)
{
    UI_Text(S("Título"));

    UI_SetNextFlexDirection(UI_FlexDirection_Row);
    UI_SetNextGap(UI_Em(0.5f));
    UI_Box *row = UI_BoxMake(0, S("###row"));
    UI_Parent(row)
    {
        if(UI_SigClicked(UI_Button(S("Guardar")))) { /* ... */ }
        UI_Checkbox(&g_flag, S("Activo"));
    }
}
```

### Lista con scroll y virtualización básica

```c
UI_SetNextWidth(UI_Pct(1.0f, 1.0f));
UI_SetNextHeight(UI_Px(240.0f, 1.0f));
UI_SetNextViewSize(V2(0.0f, (F32)row_count * row_height));
UI_Box *list = UI_BoxMake(UI_BoxFlag_ScrollY | UI_BoxFlag_AllowOverflowY |
                          UI_BoxFlag_Clip | UI_BoxFlag_ScrollbarGutter,
                          S("###list")); // flags de scroll: ui_legacy.h por ahora
UI_Parent(list)
{
    // construir solo las filas visibles (UI_BoxFromKey(list_key) da el view_off
    // del frame anterior si se necesita antes de crear el box)
    for(U32 i = first; i < last; i += 1) { /* UI_Text(...) */ }
    UI_Scrollbar(list, Axis2_Y);
}
```

### Dropdown

```c
UI_Signal trigger = UI_Button(S("Opciones##dd"));
if(UI_DropdownToggle(trigger))
{
    UI_Box *popup = UI_PopupBegin(trigger.box->key, V2(trigger.box->rect.p0.x,
                                                       trigger.box->rect.p1.y));
    UI_Parent(popup)
    {
        if(UI_SigClicked(UI_Button(S("A")))) { /* ... */ }
    }
    UI_PopupEnd();
}
```

### Tooltip automático

```c
UI_SetNextHoverText(S("Ayuda del botón"));
UI_Signal sig = UI_Button(S("?"));
if(UI_SigClicked(sig)) { /* ... */ }
```

## 11. Errores comunes

- **Key duplicada en el mismo frame** → `Assertion` y contador `key_collisions`.
  Revisar labels repetidos en loops o widgets estándar con el mismo texto; usar
  `"Label##id"` o `S("###id")`.
- **Usar un `String8` de frame después de `UI_Begin`** (labels formateados con
  `String8_Format(g_ui.frame_arena, ...)`) → la arena de frame se resetea cada frame.
- **Esperar que el estado persista en variables locales del builder**: el builder se
  ejecuta cada frame y `UI_BoxReset` borra todo salvo lo listado en §3. El estado de la app
  va en globales/structs propios; el estado visual persistente es `hot_t`/`active_t`/
  `scroll` del box.
- **Condicionales que cambian el orden/identidad de boxes anónimos**: los keys
  sintéticos dependen del índice de hermano; si un spacer/contenedor anónimo aparece o
  desaparece condicionalmente, los siblings de abajo cambian de identidad ese frame.
- **Olvidar `UI_Scrollbar` como último hijo** de un scrollable: altera orden de
  hit-testing/pintado y las keys anónimas.
- **Olvidar `UI_Clip` + `AllowOverflow`** en un scrollable: el contenido se dibuja fuera
  y la rueda no scrollea.
- **Modificar el árbol o estado de cajas durante `UI_Draw`**: `UI_Draw` solo lee; cualquier
  cambio va en el builder (o en `UI_End` si es derivado del layout, como los offsets de
  texto/scroll). Los `custom_draw` deben leer estado que no cambie hasta después del draw.
- **Mutar estado autoritativo de la app durante el build**: el contrato es que el estado
  de la app/modelo queda inmutable entre `UI_Begin` y `UI_Draw`; las acciones de la app se
  encolan y se aplican al inicio del frame siguiente (antes del build). Solo es válido
  mutar estado local de UI (buffers de edición, flags de gesto, modal en edición, cachés
  derivadas como texturas).
- **Escribir `focus_key` u `open_popup_key` directo desde el builder o desde un módulo**:
  usar `UI_FocusSet/Clear` y `UI_PopupRequestOpen/Close` (se confirman en `UI_End`); si
  hace falta consultar el pedido en el mismo frame, usar `UI_FocusEffectiveKey/Match`.
- **Popup que se deja de construir**: se cierra automáticamente en `UI_End`. Si debe
  seguir abierto, construirlo cada frame.
- **Tamaño esperado vs. real con `UI_Pct` dentro de padre auto** (ver §5, pasada
  upwards): usar `Fill`/`ChildrenSum`/`Pixels`.

## 12. Mapa de `ui.h`

Secciones del archivo, en orden:

1. Keys — `UI_Key`, hashing de labels, `##`/`###`.
2. Sizes — `UI_SizeKind`, `UI_Size`, constructores.
3. Insets / alignment / layout modes — `UI_Insets`, `UI_Align`, `UI_LayoutKind`,
   `UI_AnchorPoint`, `UI_Attach`, `UI_Image`, `UI_Background`, `UI_Em*`.
4. Box flags — `UI_BoxFlags`.
5. Signals — `UI_Signal`, macros `UI_Sig*`.
6. Box — `UI_Box` (persistente, árbol, equipamiento por frame, calculados).
7. Style — `UI_Style`, `UI_StyleDefault`.
8. Next-box overrides — `UI_BoxOpt`, `UI_SetNext*`.
9. Input / cache / state — `UI_Event`, `UI_Input`, `UI_CacheEntry`, `UI_State`, `g_ui`.
10. State / cache — `UI_Init`, lookup/insert, `UI_BoxReset`, occlusión del puntero.
11. Stacks — parent/style.
12. Box construction — `UI_BoxMake*`, keys.
13. Interaction — `UI_SignalFromBox`.
14. Autolayout — resolución de tamaños, flex, constraints, posiciones.
15. Scroll / animation / prune.
16. Scrollbars.
17. Frame — `UI_MakeRoot`, `UI_Begin`, hover text, `UI_End`, `UI_Root`.
18. Draw — imágenes, `UI_DrawBox`, `UI_Draw`, `UI_Shutdown`.
19. Debug — `UI_DebugDump`.
20. Common case helpers — `UI_Button`, `UI_Text`, `UI_Spacer`, `UI_ImageBox`,
    `UI_Checkbox`, `UI_Slider`.
21. Text editing — `UI_TextEdit`, `UI_TextInput`.
22. Color picker.
23. Canvas.
24. Popups & tooltips.
25. Context menus.
26. Table / data grid.
27. Scoped style macros.

---

## 13. Refactor CSS-like: estado y pendientes

La API de layout/estilo se está acercando a las opciones principales de CSS mediante
propiedades nombradas y setters `UI_SetNext*`. Lo ya incorporado en `ui.h`:

- `UI_SetNextWidth` / `UI_SetNextHeight` (reemplazan `UI_SetNextPrefSize`).
- `UI_SetNextFlexDirection` (`Column`/`Row`) y `UI_SetNextOverlay()`.
- `UI_SetNextJustify` con `UI_Justify_Start/Center/End`.
- `UI_SetNextAlignItems` / `UI_SetNextAlignSelf`.
- `UI_SetNextBorder(width)` / `UI_SetNextBorders(insets)`: ancho por lado con color
  uniforme; el borde consume espacio interior como `padding`.
- Macros con scope nuevas: `UI_Width`, `UI_Height`, `UI_Border`, `UI_Borders`,
  `UI_FlexDirectionStyle`, `UI_JustifyStyle`.
- Los nombres anteriores y los flags de presentación/scroll están en `ui_legacy.h`.

### Margin: no se va a implementar

**No hay soporte de `margin` y no está en el plan implementarlo.** El modelo de layout es
flex-like sin márgenes externos: el espacio entre hermanos se maneja con `gap`, el aire
alrededor del contenido con `padding` del contenedor, y el posicionamiento fuera de flujo
con `Floating`/`FixedPos`/`attach`. Por lo tanto:

- No existen `UI_SetNextMargin` ni `UI_Margin`.
- `border_width` y `padding` sí participan del layout interior; no hay caja de margen
  exterior ni colapso de márgenes.
- Cualquier helper de la app que calculase espacio exterior a mano debe seguir usando
  `gap`/padding/posiciones fijas.

### Pendiente para iteraciones siguientes

- **`justify-content`:** faltan `SpaceBetween`, `SpaceAround` y `SpaceEvenly`. Hoy solo
  `Start`, `Center` y `End` (los que el motor ya resolvía como offset de grupo).
- **Bordes:** falta color por lado, radio por esquina y bordes redondeados con anchos
  distintos por lado (requiere extender `render2d.h`; mientras tanto esos casos se
  dibujan rectos).
- **`overflow`:** `Clip`, `ScrollX/Y`, `AllowOverflowX/Y` y `ScrollbarGutter` siguen como
  flags heredados en `ui_legacy.h`; su reemplazo por una API de `overflow` queda para
  después.
- **Flex avanzado:** `flex-grow`/`flex-shrink`/`flex-basis` reales y `flex-wrap` no están
  expuestos como propiedades CSS; hoy se sigue usando `UI_Fill`/`UI_Px`/etc. Tampoco hay
  `row-gap`/`column-gap` separados: `UI_SetNextGap` usa un único valor en el eje de layout.
- **Posicionamiento:** `Floating`/`FixedPos`/`attach` siguen siendo la API de posición;
  no hay `position`/`inset` CSS completos.
- **Migración:** la app y varios headers todavía usan `ui_legacy.h`; hay que migrarlos a
  la API canónica y luego retirar los aliases viejos.
- **Radios:** `corner_radius` sigue siendo un único radio uniforme.

## 14. Módulos de UI sobre `ui.h`

Headers incluidos desde `fw.h` después de `ui.h` (todos agnósticos de la app):

- `ui_legacy.h`: capa de compatibilidad con la API previa (`UI_SetNextPrefSize`,
  `UI_SetNextLayoutKind`, `UI_SetNextAlign`, macros `UI_PrefWidth`/`UI_ChildLayoutAxis`,
  flags `Draw*`/`Clip`/`Scroll*`). Se incluye después de `ui.h` mientras migramos la app
  y los headers de widgets; el código nuevo no debería depender de él.

Headers de widgets:

- `ui_theme.h`: paleta clara/oscura (`Theme_*`), radios (`Theme_Radius_Sm/Md/Lg`),
  `Theme_Alpha`, botones y botones chicos (`Theme_Button*`, `Ui_SmallButton*`, variantes
  `*Toggle`), `Ui_HeaderText`/`Ui_SectionLabel`, `Ui_HintText`, `Ui_WrappedText`,
  `Ui_AlertBox`, `UI_ImagePanel`, `Ui_ImageThumb` (miniatura enmarcada con fallback),
  `UI_KeyFromCString`.
- `ui_form.h`: `UI_FieldOpt`, `UI_LabeledTextInput` (label con marcador de obligatorio,
  borde de error y `UI_TextInput` asociado). El llamador posee el `UI_TextEdit`, la
  validación y el sync con el modelo.
- `ui_select.h`: `UI_SelectOption`, `UI_SelectOpt`, `UI_Select`/`UI_SelectResult`
  (trigger full-width + popup de opciones con valor seleccionado y cierre de popup). El
  trigger conserva foco y anillo (`FocusRingOnClick`) al clickearse o al elegir una
  opción, y `↑`/`↓` cambian la opción manteniendo el foco (sin moverlo a otro widget).
- `ui_tabs.h`: `UI_TabStripOpt`, `UI_TabStripState`, `UI_TabStripBegin`/`UI_TabStripEnd`,
  `UI_TabStripScrollBegin`/`UI_TabStripScrollEnd`, `UI_TabItem`/`UI_TabItemResult` y
  `UI_TabStripResult` (pestaña con label, estado activo, punto de estado y botón cerrar
  solo cuando `closable` está activo; el click medio también cierra si es cerrable). La
  app provee los datos, el orden y la pestaña activa; `UI_TabStripEnd` devuelve
  `activate_index` y `move_from`/`move_to` para reordenar arrastrando o con
  Ctrl+PageUp/PageDown (activar) y Ctrl+Shift+PageUp/PageDown (mover la activa). Los
  controles extra van al final del strip.
- `ui_view2d.h`: `UI_View2D` (cámara scale/offset + `ready`), fit con padding,
  transformaciones pantalla↔local, zoom anclado, `UI_RectContain` y bandas/etiquetas de
  overlay sobre imágenes (`UI_PushImageBand`, `UI_PushImageBandLabel`).
- `ui_modal.h`: `UI_ModalOpt`, `UI_ModalBegin`/`UI_ModalEnd` (scrim + panel centrado
  con ancho clamp), `UI_ConfirmDialog`, `UI_TextPromptDialog`, resultado
  `UI_ModalResult`. El contenido de modales de dominio queda en la app.
- `ui_image_crop.h`: `UI_ImageCropState` + `UI_ImageCropModal` (recorte rectangular de
  una imagen con arrastre, clamp/redondeo, imagen completa, aceptar/cancelar). El
  llamador posee bytes, textura de preview, validación y commit.
- `ui_toast.h`: `UI_ToastKind`, `UI_ToastQueue`, push/prune con duración por tipo y
  `UI_ToastQueue_Draw` (stack flotante abajo-centro, no captura puntero).
- `ui_tree.h`: `UI_TreeRow`, `UI_TreeRowDraw`, `UI_TreeAddRow`, `UI_TreeChildrenBegin`
  y `UI_TreeRename`/`UI_TreeRenameRow` para renombrado inline. El modelo, expansión,
  selección y menús contextuales quedan en la app.

`image.h` (junto a `base.h`) provee `Image_InfoFromMemory`, `Image_DecodeMemory`,
`Image_CropRGBA` y `Image_EncodePNG` sobre `stb_image`/`stb_image_write`; requiere que el
TU haya incluido stb antes. Las dimensiones de assets y el cálculo de UV de recortes y
miniaturas siguen en la app; el marco/placeholder de miniatura vive en `Ui_ImageThumb`.

Ver también: [`BASE.md`](BASE.md) (tipos, arenas, strings, errores) y
[`RENDERER.md`](RENDERER.md) (`R_DrawList`, primitivas y fuentes).
