# DESIGN

## 1. Objetivo

Framework en C/C++ (MSVC primero) que abstrae:

- **Sistema operativo**: ventanas, input, tiempo, archivos, clipboard, proceso.
- **APIs gráficas**: backend intercambiable (D3D11 primero).
- **Ventanas**: creación, resize, DPI, foco, captura de ratón.
- **UI**: immediate-mode, layout propio, widgets.

Debe servir tanto a aplicaciones interactivas como a **agentes** que programan y
verifican el framework por sí mismos.

## 2. Filosofía de código

- **Estilo Carmack**: código directo, inlined, data-oriented. Medir antes de optimizar.
- **Funciones grandes y código ancho están bien**: una función de más de 1 kloc o una
  línea de más de 200 caracteres no es un defecto. Se prefiere a una abstracción
  prematura que limite después.
- **Sin capas de indirección sin necesidad concreta**. Si una interfaz no resuelve un
  problema real del momento, no existe.
- **Unity build**: un solo translation unit. Los headers son módulos con `#pragma once`;
  el orden de includes importa y la configuración va antes que `base.h`.
- **El código es el diseño**: los comentarios explican el porqué, no repiten el qué.

## 3. Estructuras de datos

Regla por defecto:

> **Array contiguo de structs "gordos" + sorting/búsqueda lineal.**

- Preferir `Array_Foo` (header con `count`/`cap` + puntero) antes que listas enlazadas,
  árboles o grafos.
- Preferir ordenar una vez y recorrer secuencialmente antes que mantener índices
  auxiliares.
- Evitar: hash maps, ECS genérico, pools con free-list, árboles balanceados, grafos
  dinámicos. Solo si el perfilado demuestra que hacen falta.
- Excepciones ya justificadas en la base: tabla key→box de la UI (cache de widgets),
  heap binario de A*, ring buffers de telemetría.

Referencias cuando haya dudas:

- **Ryan Fleury** — serie de artículos de UI de Digital Grove, interning, tablas hash
  simples ("A Simple Hash Table"), arenas.
- **Casey Muratori** — Handmade Hero, "Semantic Compression", "Designing and evaluating
  reusable components", "Simple Code, High Performance", demos IMGUI.

Criterio: si el problema se resuelve con `struct` + `qsort` + un `for`, esa es la
respuesta.

### 3.1 Zero-initialization

El valor cero tiene semántica propia y sensible en todo el framework: un struct
zero-inicializado (`Struct s = {};`) es el estado default válido.

- `Arena_Alloc(0, 0)` crea una arena con capacidad y alineación por defecto
  (`ARENA_DEFAULT_CAP` de 64 MiB y `ARENA_DEFAULT_ALIGNMENT` de 8 bytes).
- En configuración, un campo en cero toma su default (`APP_CONF_*_DEFAULT`), las
  capacidades en cero toman `APP_CONF_*_DEFAULT_CAP`, y los valores explícitos se
  validan/clampean con `APP_CONF_*_MIN` y `APP_CONF_*_MAX`.
- Los macros de configuración solo expresan defaults, mínimos, máximos y capacidades
  por defecto; la configuración efectiva vive en structs runtime.
- Regla de diseño: si un campo necesita distinguir "sin especificar" de un valor válido
  distinto de cero, se codifica con un enum (por ejemplo `HostToggle_Default = 0`,
  `HostToggle_On`, `HostToggle_Off`) o se invierte el nombre (opt-out) para que el cero
  siga siendo el estado default.
- Todo struct nuevo debe poder usarse con `= {}` sin inicialización adicional; no se
  usa el cero como "inválido" salvo que ese sea explícitamente el contrato.

## 4. Build

- `build.bat` compila el TU único con MSVC (`/std:c++17 /W4 /utf-8 /EHsc`).
- **Timing de build**: activado por defecto; se desactiva con `/silent` o `/no-time`.
  Ejemplos: `build.bat`, `build.bat run`, `build.bat /no-time`, `build.bat run /silent`.
- **Tests de base**: `test.bat` compila `tests/base_test.cpp` (consola, sin D3D) y
  corre checks de strings, codecs, buffer y formato.
- Debug primero (`/Od /Zi`). Perfil release cuando exista una razón medida.

## 5. Capas

```
app / game
    ui          -> apps/big-dog/code/big-dog-fw/docs/UI.md
    render2d    -> apps/big-dog/code/big-dog-fw/docs/RENDERER.md
    audio       -> apps/big-dog/code/big-dog-fw/docs/AUDIO.md
gfx        (backend gráfico)
platform   (os, ventana, input, tiempo, archivos, clipboard)
base       (tipos, math, arena, strings, arrays) -> apps/big-dog/code/big-dog-fw/docs/BASE.md
```

Reglas:

- La API de plataforma es **estrecha y está en el borde**. Todo lo específico de
  Windows/D3D vive ahí y no se filtra hacia arriba.
- Los tipos del backend no aparecen en la UI (`R_Texture` es opaco: `void *srv`).
- Las dependencias apuntan hacia abajo, nunca al revés.
- La lógica de juego no debería conocer globals de UI/fuente (la base actual sí lo
  hace; es deuda a corregir al extraer el framework).

## 6. Memoria

- **Arenas** por lifetime: `persist`, `frame`, `scratch`, `assets`.
- La arena de frame se resetea una vez por frame; nada del loop debe hacer `malloc`.
- Asignación vía `VirtualAlloc`; alineación explícita en los pushes.
- Todo push tiene su pop/end en el mismo camino, incluidos los caminos de error.

## 7. Determinismo y replay

Es requisito del modo agéntico, no un extra.

- Timestep fijo con acumulador.
- La simulación no lee reloj, input del OS ni RNG global: recibe input y estado.
- RNG sembrado y explícito (`GameRng`).
- Input como datos: grabar/rebobinar eventos de teclado, texto y ratón.
- El audio es solo un sink de salida: la simulación emite reproducciones y no
  lee estado del dispositivo ni relojes de audio.
- Toda salida no determinista (tiempos, telemetría) vive fuera de la simulación.

## 8. Modo agéntico

El framework debe poder ejecutarse y verificarse sin un humano delante:

- **Timeouts** para build y ejecución.
- **Input replay**: reproducir una secuencia grabada y comparar estado/salida.
- **Frame capturing**: screenshot PNG + telemetría CSV + log de input.
- **Salida legible por máquina**: exit codes, logs, archivos de captura.
- Flags de build silenciosos (`/silent`, `/no-time`).

## 9. UI

- Immediate mode con cache de cajas por key.
- La interacción usa la geometría del frame anterior; el dibujo usa la actual.
- Layout propio (column/row/overlay, tamaños pixel/texto/porcentaje/fill).
- Texto con caché dinámica de glifos FreeType sobre una página R8 (tamaños `F32`,
  subpixel horizontal, fallback de caras y composición en lineal).

## 10. Errores y logging

- Las operaciones que pueden fallar devuelven `B8` (true = éxito) y reciben un
  `ErrorStatus *err` que se completa solo en el camino de fallo. Los predicados
  (`Contains`, `IsValid`, etc.) siguen devolviendo `B8` sin `ErrorStatus`.
- `ErrorStatus_IsNone(err)` es el check de éxito (`err.code == 0`).
- `ErrorStatus` contiene un `ErrorCode` por facility + código, el código nativo
  preservado (HRESULT / Win32), y un mensaje descriptivo acotado. La primera causa
  raíz es sticky; las capas superiores agregan contexto sin pisarla.
- No se usan excepciones ni `std::expected` (C++17). El estilo sigue siendo C directo.
- Política:
  - Bug de contrato → assertion.
  - Fallo esperado o de usuario (archivo, encoding, clipboard) → `ErrorStatus`
    propagado o mostrado.
  - Fallo de inicialización → log + reporte + exit code, con mensaje visible.
  - Capacidad opcional que falla (por ejemplo, frame latency waitable) → warning
    explícito con el código nativo; nunca se ignora en silencio.
  - Device lost/reset se clasifica aparte de un fallo de creación.
- Assertions con comportamiento definido por modo: diálogo, consola o log.
- Telemetría por scopes (inclusivo/auto, QPC + TSC, EMA, percentiles).
  **Nota:** `telemetry.h` es una implementación temporal (scopes `Tele_*`, métricas de
  frame, captura CSV) y en breve se va a reemplazar; no es una API estable.
- Log a archivo cuando no hay consola; salida UTF-8 y diálogo wide en el borde.
- Un fallo de recurso (HRESULT, Map, CreateTexture) se propaga o se registra; nunca
  se ignora en silencio.

## 11. Plataformas

- Windows + D3D11 primero.
- La estructura de backend permite otros (Vulkan/GL/Metal) sin reescribir la UI, pero
  no se implementan hasta que hagan falta.

## 12. No objetivos

- Motor de juego completo.
- ECS genérico o framework de entidades.
- Editor visual.
- Multiplataforma inmediata.
- Audio avanzado (OGG/streaming/captura/DSP) mientras no se pida; ver `AUDIO.md`.

## 13. Decisiones abiertas

- Modelo de threading (hoy: single-threaded).
- Formato de replay y de captura de frames (versión, compresión).
- DPI awareness y manejo de resize.
- Empaquetado de assets.

## 14. Convenciones de nombres

- Structs y tipos: `PascalCase` sin guiones bajos internos (`String8`, `String16`,
  `String8Buffer`, `String8Iter`, `ErrorStatus`, `TextFile`).
- Funciones de `base.h`: `StructName_Operation()` (`String8_Skip`,
  `String8Buffer_PushV`, `Arena_PushCopy`, `ErrorStatus_AddContext`). Un solo `_`
  separa el scope de la operación; la operación va en `PascalCase` sin más guiones
  (`PushF32`, no `Push_F32`).
- Otros headers pueden namespearar sus structs y operaciones:
  `Namespace_Struct_Operation()` (`UI_TextEdit`, `UI_TextEdit_Init`, `UI_Button`).
- Variables, parámetros y campos: `snake_case`. Globales: `g_snake_case`.
- Constantes: `SCREAMING_SNAKE_CASE`. Valores de enum: `Prefijo_Valor`.
- Macros de literal de string: `S("...")` para UTF-8 y `SW(L"...")` para UTF-16.
- No usar abreviaturas improvisadas (`Str8` no existe como tipo).

## 15. Strings, buffers y formato

- `String8` es un slice UTF-8 length-based, no propietario e inmutable. No garantiza
  terminador `\0`; `S()` sí termina porque viene de una literal, pero eso no forma
  parte del contrato del tipo.
- `String16` es un slice length-based de code units UTF-16 (`U16`); `wchar_t` se
  castea solo en el borde Windows.
- `String8Buffer` es mutable, con invariante `cap >= len + 1` y `data[len] == 0`
  después de toda mutación. Default 256 bytes. El crecimiento se hace en arena
  duplicando capacidad (el bloque anterior queda abandonado hasta el reset del
  arena); existe una variante de capacidad fija para buffers de UI.
- `String8Iter { next, cp }` permite iterar codepoints UTF-8; la zero-initialization
  es estado inicial válido. `String8_NextCodepoint` devuelve `false` al terminar.
- Las conversiones UTF-8 ↔ UTF-16 son estrictas. El decoder de iteración/UI
  reemplaza secuencias inválidas por `U+FFFD`; los archivos se validan estrictamente.
- El formato de strings se construye con pushes (`String8Buffer_PushU32`,
  `PushF32`, `PushF64`, `PushBytes`, `PushString`, `PushCodepoint`, etc.). `PushV` es
  variádico estilo `printf`, implementado con parser propio y pushes internos.
  No se usa `vsnprintf`/`snprintf` de la libc.
- Los buffers fijos fallan de forma atómica si no alcanza la capacidad. Los `String8`
  devueltos por `String8Buffer_View` quedan inválidos si el buffer crece.

## 16. Archivos de texto

- `Platform_TextFileLoad` devuelve siempre UTF-8 canónico sin BOM, con
  `TextEncoding_Auto` o explícito (`Utf8`, `Utf16LE`, `Utf16BE`).
- La detección automática es estricta: BOM primero, luego validación UTF-8 y
  heurística UTF-16; encoding ambiguo o inválido es error con offset.
- Se preservan line endings y bytes ajenos a encoding/BOM; no se normaliza CRLF.
- UTF-16 existe como interfaz legacy (conversión al borde Windows y consumers que
  la necesiten), no como encoding interno alternativo.

## 17. Funciones largas, recursos y goto

- Las funciones largas y lineales están permitidas. El problema no es el tamaño
  sino la cantidad de puntos de fallo y limpieza.
- Cuando una función maneja múltiples recursos o fallos:
  - usar un único camino de salida por scope de recursos con `goto cleanup` o
    `goto fail`;
  - liberar recursos en orden inverso al de creación;
  - dejar las salidas a cero/null cuando falla;
  - chequear toda llamada fallible y propagar `ErrorStatus` con contexto y código
    nativo.
- `goto` no se usa para flujo normal ni para saltos hacia atrás.
- En D3D11, los setups con varios HRESULT (swap chain, targets, pipelines de
  shaders, render states) se benefician de este patrón; los sub-pipelines pueden
  extraerse a helpers cohesivos con su propio cleanup.

## 18. Documentación

Documentación detallada de los módulos del framework (en `apps/big-dog/code/big-dog-fw/docs/`):

- [`apps/big-dog/code/big-dog-fw/docs/UI.md`](apps/big-dog/code/big-dog-fw/docs/UI.md) — sistema de UI immediate-mode:
  ciclo de frame, cache por key, layout, interacción, scroll, dibujo y widgets.
- [`apps/big-dog/code/big-dog-fw/docs/BASE.md`](apps/big-dog/code/big-dog-fw/docs/BASE.md) — capa base: tipos,
  matemáticas, hashing, memoria/arenas, strings, errores/logging, archivos y arrays.
- [`apps/big-dog/code/big-dog-fw/docs/RENDERER.md`](apps/big-dog/code/big-dog-fw/docs/RENDERER.md) — renderer 2D batched
  (`R_DrawList`), primitivas, fuentes/atlas y backend D3D11.
- [`apps/big-dog/code/big-dog-fw/docs/RENDER3D.md`](apps/big-dog/code/big-dog-fw/docs/RENDER3D.md) — renderer 3D mínimo:
  math/cámara, geometría procedural, pipeline depth/cull y demo 3D.
- [`apps/big-dog/code/big-dog-fw/docs/GLTF.md`](apps/big-dog/code/big-dog-fw/docs/GLTF.md) — loader GLB/glTF
  estático (`cgltf`): mallas CPU, colores lineales y límites.
- [`apps/big-dog/code/big-dog-fw/docs/SCENE3D.md`](apps/big-dog/code/big-dog-fw/docs/SCENE3D.md) — scene graph mínimo:
  nodos con jerarquía/TRS, visibilidad, draw list y raycast CPU.
- [`apps/big-dog/code/big-dog-fw/docs/ROADMAP.md`](apps/big-dog/code/big-dog-fw/docs/ROADMAP.md) — roadmap de paridad
  funcional con three.js: faltantes, evaluación, prioridades y features a evitar.
- [`apps/big-dog/code/big-dog-fw/docs/HOST.md`](apps/big-dog/code/big-dog-fw/docs/HOST.md) — host del framework,
  hooks `App_*`, ciclo de vida y configuración runtime.
- [`apps/big-dog/code/big-dog-fw/docs/AUDIO.md`](apps/big-dog/code/big-dog-fw/docs/AUDIO.md) — audio: clips PCM,
  decode WAV, reproducción XAudio2, voces y configuración.
- [`apps/big-dog/code/big-dog-fw/docs/BUILD.md`](apps/big-dog/code/big-dog-fw/docs/BUILD.md) — build propio del framework,
  dependencias vendorizadas y agregado de módulos.

`telemetry.h` es temporal y se reemplazará en breve (ver §10).
