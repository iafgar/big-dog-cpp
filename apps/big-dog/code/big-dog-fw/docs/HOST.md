# HOST — host del framework y contrato de la aplicación

El framework posee el bootstrap Win32/D3D11, el input, el loop de frames y todos los
módulos. La aplicación solo implementa hooks `App_*` en su archivo de entry e incluye
`big-dog-fw/fw_host.h`.

## 1. Archivos

- `fw.h`: umbrella del framework. Incluye las implementaciones de deps
  (`stb_image.h`, `stb_image_write.h`) y todos los módulos en orden de dependencia.
  FreeType se compila aparte como TU C propio (ver `BUILD.md`) y se linkea.
  No define el entry point; sirve para tests y herramientas que no necesitan ventana.
- `host.h`: contrato host/app (structs, hooks y control del loop). No depende de Win32
  ni de D3D.
- `fw_host.h`: implementación del host (`wWinMain`, ventana, D3D11, input, loop).
  Incluye `fw.h`. La aplicación lo incluye una vez desde su TU único.
- `config.h`: macros `APP_CONF_*_{MIN,MAX,DEFAULT,DEFAULT_CAP}` y enums de configuración.

## 2. Entry mínimo de la aplicación

```cpp
#include "big-dog-fw/fw_host.h"
#include "app/app.h"

function AppConfig App_Config(void);
function B8        App_Init(ErrorStatus *err);
function void      App_ProcessInput(const HostInput *input);
function void      App_Update(const HostFrame *frame);
function void      App_DrawFrame(R_DrawList *draw_list, const HostFrame *frame);
function B8        App_OnCloseRequest(void);
function U32       App_NextWakeMs(U64 now_ms);
function void      App_Shutdown(void);
```

Todos los hooks son símbolos directos que la app define. El framework les declara el
prototipo en `host.h` y los llama en el orden del ciclo de vida.

## 3. Ciclo de vida

1. `App_Config()` se llama antes de crear la ventana o el device. Devuelve un `AppConfig`
   por valor (normalmente zero-inicializado y con algunos campos seteados).
2. El host resuelve la configuración, crea la ventana y el device D3D11, inicializa
   fuente/iconos (con la lista de fuentes y tamaños de `AppConfig`), inicializa el
   audio (`Audio_Init`) y llama a `App_Init(&err)`. Si un fallo de audio impide
   inicializarlo, se registra un warning y se continúa con el audio deshabilitado
   (`Audio_IsAvailable() == false`); si `App_Init` devuelve `false`, el host reporta
   el error y sale.
3. Por frame:
   - el host arma el snapshot de input y llama a `App_ProcessInput(&input)`;
   - construye `UI_Input` y llama a `UI_Begin`;
   - llama a `App_Update(&frame)` dentro del frame de UI (`now_ms`, `dt`,
     `elapsed_seconds`, `focus_lost`);
   - llama a `Audio_Update()` para reciclar voces terminadas;
   - llama a `UI_End`, emite la UI y llama a `App_DrawFrame(&draw_list, &frame)`;
   - presenta el frame.
4. `App_OnCloseRequest()` puede vetar `WM_CLOSE` (por ejemplo para forzar guardado).
   Devuelve `true` para permitir el cierre.
5. En modo APP el host duerme hasta el próximo evento o `App_NextWakeMs(now_ms)`
   (`HOST_WAKE_NEVER_MS` si no hay timers pendientes).
6. `App_Shutdown()` se llama al salir; después el host apaga el audio
   (`Audio_Shutdown`) y libera los recursos del framework.

`Host_RequestFrame()`, `Host_RequestQuit()` y `Host_TakeQuitRequest()` controlan el loop.
El timestamp del loop está en `g_host_loop.now_ms`.

`App_ProcessInput` y `App_DrawFrame` están conectados como no-op en la app actual; el
refactor de input platform-independent los usará sin cambiar el contrato del host.

## 4. Configuración runtime (`AppConfig`)

Regla general: **cero significa default**. Un `AppConfig config = {};` es válido.

- Escalares: `0` toma `APP_CONF_*_DEFAULT`; los explícitos se validan contra
  `APP_CONF_*_MIN` / `APP_CONF_*_MAX` y se clampean con warning.
- Booleanos con default `true`: se usa un enum `HostToggle` (`Default = 0`, `On`, `Off`)
  para que el cero siga significando default.
- `mode` usa `HostMode` (`Default = 0`, `App`, `Game`).
- `theme` usa `ThemeMode` (`ThemeMode_Light = 0` default, `ThemeMode_Dark`).
- `audio` usa `HostToggle` (`Default = 0` = on) y `audio_voice_cap` es la capacidad
  del pool de voces (`0` = `APP_CONF_AUDIO_VOICES_DEFAULT_CAP`). Un fallo al abrir
  el dispositivo degrada con warning y deja el audio deshabilitado; ver `AUDIO.md`.
- `depth_stencil` usa `HostToggle` (`Default = 0` = off,
  `APP_CONF_DEPTH_STENCIL_DEFAULT=0`). Enciende el depth/stencil target D24S8 del
  renderer (mismo sample count que MSAA); ver `RENDERER.md`.
- Títulos y paths son `String8`; si están vacíos se usa el default.

### Fuentes y tamaños

`AppConfig` expone dos arrays con `pointer + count`:

- `fonts` (`AppFontOption`): se intentan en orden al inicializar el subsistema de
  fuentes. Si un archivo falta o no parsea, se registra un warning y se continúa con el
  siguiente (fallback). Si ninguno carga, la inicialización falla.
- `font_sizes` (`F32`): lista de tamaños lógicos que se validan/clampean a
  `APP_CONF_FONT_SIZE_MIN..MAX` y se precalientan al iniciar. `default_font_size = 0`
  usa el primer tamaño de la lista (o `APP_CONF_FONT_SIZE_DEFAULT`).

Topes por defecto: `APP_CONF_FONT_LIST_DEFAULT_CAP` (fuentes) y
`APP_CONF_FONT_SIZE_LIST_DEFAULT_CAP` (tamaños); las listas más largas se truncan con
warning.

## 5. Errores

- `App_Init` devuelve `B8` y recibe `ErrorStatus *err`, siguiendo la política de
  `DESIGN.md` (sin excepciones).
- El host reporta errores de inicialización con log + diálogo + exit code.
- `App_ProcessInput`, `App_Update`, `App_DrawFrame`, `App_OnCloseRequest`,
  `App_NextWakeMs` y `App_Shutdown` no pueden fallar por contrato.
