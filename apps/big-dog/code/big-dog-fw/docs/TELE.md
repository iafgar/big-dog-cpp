# Telemetría CPU (`telemetry.h`)

Sistema de medición ligero, single-thread y compile-time opcional para medir scopes de
ejecución, frames, fases de ciclo de vida (startup/shutdown) y capturas CSV agregadas.
Vive en `telemetry.h` y se integra en `fw_host.h`, `platform.h`, `render_d3d11.h` y `ui.h`.

## 1. Conceptos

- **Scope**: una región medida con push/pop explícitos. Registra ticks de QPC (ms) y TSC
  (proxy de ciclos), tiempo inclusivo y self.
- **Entry**: estadística acumulada por nombre de scope. Los nombres se internan una vez
  por call site mediante una `static S32`; por eso deben ser literales o `__FUNCTION__`
  (el puntero se guarda, no se copia el texto).
- **Fase**: bloque activo de medición. Solo hay una fase a la vez:
  - `Tele_Block_Startup`: todo lo previo al loop principal.
  - `Tele_Block_Frame`: un frame (`Tele_FrameBegin` … `Tele_FrameEnd`).
  - `Tele_Block_Shutdown`: limpieza posterior al loop.
- **Fuera de fase**: un push/pop fuera de una fase es un no-op balanceado
  (`outside_depth`); no contamina las estadísticas ni desbalancea la pila.
- **Single-thread**: solo el hilo que ejecuta `Tele_Init` registra scopes; pushes/pops en
  otros hilos son no-op simétricos (guard con `GetCurrentThreadId`).

## 2. Switches compile-time

Definidos con `#ifndef` en `telemetry.h`, sobreescribibles por línea de comandos (`/D`):

| Macro | Default | Efecto |
| --- | --- | --- |
| `TELE_ENABLE` | `1` | Si es `0`, toda la instrumentación compila a no-op y la API de consulta devuelve valores vacíos. |
| `TELE_TRACE_PLATFORM` | `0` | Si es `1` (y `TELE_ENABLE=1`), instrumenta las funciones pesadas de `platform.h`. |
| `TELE_FRAME_HISTORY_ENABLE` | `0` | Si es `1`, graba la historia de frames con árbol de nodos (`Tele_FrameRecord`). Apagada ahorra ~3 MB y escritura de nodos por frame. |

Ejemplos:

```bat
cl ... /DTELE_TRACE_PLATFORM=1 main.cpp
cl ... /DTELE_FRAME_HISTORY_ENABLE=1 main.cpp
cl ... /DTELE_ENABLE=0 main.cpp
```

## 3. API de scopes

Uso en funciones con salida única (push al inicio, pop antes del único `return`; los
early returns se aplanan a condicionales):

```c
function B8
Platform_FileLoad(Arena *arena, String8 path, File *file, ErrorStatus *err)
{
    PLATFORM_TELE_PUSH("Platform_FileLoad");
    B8 ok = false;

    // ... flujo con condiciones nombradas ...

    PLATFORM_TELE_POP();
    return ok;
}
```

Macros públicas en código de framework/app:

```c
Tele_PushFunc();      // nombre = __FUNCTION__, kind = func
Tele_PopFunc();

Tele_PushScope("App.UI");  // nombre explícito, kind = scope
Tele_PopScope();
```

Requisitos:

- El push/pop debe estar balanceado en todos los caminos de salida.
- El nombre debe tener lifetime estático (literal).
- No usar el mismo call site para nombres dinámicos distintos: el ID estático cachea el
  primer nombre.

## 4. Fases y ciclo de vida

`fw_host.h` llama a:

1. `Tele_Init()` al principio absoluto de `wWinMain` (antes de resolver el directorio,
   DPI, config, consola, etc.).
2. `Tele_StartupBegin()` a continuación; `Tele_StartupEnd()` justo antes del loop
   principal (incluye `ShowWindow`). Al terminar imprime `[startup] total …` y una fila
   por entry con `incl`, `self`, `calls` y `cycles`.
3. Loop principal: `Tele_FrameBegin()` / `Tele_FrameEnd()` por frame.
4. Tras salir del loop (o ante un error de inicialización), `Tele_ShutdownBegin()` /
   `Tele_ShutdownEnd()`; imprime `[shutdown] …` con el mismo formato.

`fw_host.h` agrega scopes de alto nivel para inicio y limpieza:
`Window.RegisterClass`, `Window.Create`, `D3D.Init`, `Host.LoadAssets`, `Audio.Init`,
`App.Init`, `Window.Show`, `Shutdown.App`, `Shutdown.Host`, `Shutdown.Platform`,
`Window.Destroy`; `Host_ShutdownResources` añade `Audio.Shutdown`,
`D3D.FontShutdown`, `D3D.Shutdown`, `UI.Shutdown`, `Arena.Shutdown`.

Las fases se asertan balanceadas al entrar y salir. Solaparlas o dejar scopes abiertos
imprime diagnóstico y dispara `Assertion`.

## 5. Instrumentación de `Platform_*`

Con `TELE_TRACE_PLATFORM=1`, `platform.h` envuelve con `PLATFORM_TELE_PUSH/POP` solo las
funciones pesadas:

- `Platform_FileLoad`, `Platform_TextFileLoad`
- `Platform_FileGetInfo`, `Platform_FileDelete`
- `Platform_FileOpenAppend`, `Platform_FileWrite`, `Platform_FileFlush`,
  `Platform_FileTruncate`, `Platform_FileWriteAtomic`
- `Platform_DialogOpenFile`, `Platform_DialogSaveFile`
- `Platform_ClipboardGetText`, `Platform_ClipboardSetText`
- `Platform_PumpMessages`, `Platform_WaitForFrameSlot`, `Platform_WaitForGameFrame`

Quedan excluidas las primitivas calientes/triviales: `Platform_Mem*`, `Time_*`,
`Platform_Path`, DPI, `Platform_LogWrite`, etc.

Nota: `PumpMessages`/`WaitFor*` se llaman normalmente fuera de la fase de frame (en el
loop antes de `Tele_FrameBegin`); con la instrumentación activa son no-ops balanceados
hasta que se llamen dentro de una fase.

## 6. Estadísticas de frame

`Tele_FrameEnd()` actualiza:

- Ventana de `TELE_FRAME_RING` (1000) tiempos de frame en `Tele_FrameStats`: `avg_ms`,
  `median_ms`, `p99_ms`, `low1_ms`, `max_ms`, `avg_fps`, `low1_fps`, `ema_ms`,
  `sample_count`, `stutters` (frames > 2× mediana).
- `last_frame_ms`, `last_cpu_ms` (excluye `Present.Wait` y `D3D.Present`),
  `last_wait_ms`, `last_present_ms`, `last_instrumented_ms`, `last_other_ms`.
- EMA por entry (`ema_incl_ms`, `ema_self_ms`, ciclos) con constante
  `TELE_EMA_TAU_SECONDS` (0.5 s).
- Contadores opcionales de render por frame (`Tele_FrameSetCounters`) si la historia de
  frames está habilitada.

Consulta:

```c
const Tele_FrameStats *stats = Tele_GetFrameStats();
F64 fps = Tele_GetAvgFps();
F64 app_ui_ms = Tele_GetLastInclusiveMs("App.UI");
```

## 7. Historia de frames (opcional)

Con `TELE_FRAME_HISTORY_ENABLE=1` se graba un ring de `TELE_FRAME_HISTORY` (300)
`Tele_FrameRecord`, cada uno con hasta `TELE_FRAME_NODES` (256) nodos del árbol de
scopes (`name`, `parent`, `kind`, `depth`, `start_ms`, `dur_ms`), más contadores de
render. Consulta:

```c
U32 count = Tele_GetFrameRecordCount();
const Tele_FrameRecord *rec = Tele_GetFrameRecord(age);       // age 0 = último
const Tele_FrameRecord *by_index = Tele_GetFrameRecordByIndex(index);
```

`Tele_FrameSetCounters(draw_calls, commands, vertices)` guarda contadores en el frame
actual. `Tele_SetFrameHistoryPaused(paused)` pausa la grabación (el ring no avanza).
Con la macro en `0`, las consultas devuelven `0`/`null` y no se paga memoria ni escritura.
El flag `record->truncated` indica que el frame superó `TELE_FRAME_NODES`; en ese caso
los nodos hijos heredan el último ancestro grabado en lugar de quedar huérfanos.

## 8. Captura CSV

```c
Tele_CaptureRequest(frames);          // 0 o > TELE_CAPTURE_MAX_FRAMES se clamp a 300
B8 busy = Tele_IsCaptureBusy();       // pending o active
B8 active = Tele_IsCapturing();
U32 left = Tele_GetCaptureFramesLeft();
const char *path = Tele_GetLastCapturePath();
```

- Durante `frames` frames consecutivos acumula `cap_*` por entry y los tiempos de frame.
  En la app, la captura se dispara con `Ctrl+F10` (en `fw_host.h`; `F10` queda libre para
  el modo menú de la barra).
- Al completarse escribe `<directorio_del_ejecutable>\telemetry\capture_YYYYMMDD_HHMMSS_mmm.csv`
  (se crea el directorio `telemetry` si no existe).
- Cabecera con resumen (`frames`, `avg_ms`, `median_ms`, `p99_ms`, `low1_ms`,
  `low1_fps`, `max_ms`, `stutters`) y columnas por entry:
  `kind,name,calls,calls_per_frame,self_ms_total,self_ms_per_frame,self_pct_frame,incl_ms_total,incl_ms_per_frame,incl_pct_frame,self_cycles_total,self_cycles_per_frame,max_ms`.
- La captura se escribe sincrónicamente al final del frame objetivo.

`Tele_Reset()` pide limpiar estadísticas de frames/captura en el próximo
`Tele_FrameBegin` (no borra nombres internados ni diagnósticos).

## 9. Límites fijos y diagnóstico

Todos los buffers son estáticos y con tamaño fijo; no hay asignación dinámica:

| Límite | Valor | Comportamiento al llenarse |
| --- | --- | --- |
| `TELE_MAX_ENTRIES` | 512 (511 usables + bucket 0) | Los nombres nuevos van al bucket `telemetry.overflow`; sube `dropped_entries`. |
| `TELE_MAX_DEPTH` | 64 | El scope no se graba pero el pop se balancea; sube `stack_overflows`. |
| `TELE_FRAME_NODES` | 256 por frame | Se descartan nodos del frame; `truncated=true` y sube `frame_nodes_dropped`. |
| `TELE_FRAME_HISTORY` | 300 frames | Ring: sobreescribe el frame más viejo. |
| `TELE_FRAME_RING` | 1000 muestras | Ring de tiempos de frame. |
| `TELE_CAPTURE_MAX_FRAMES` | 300 | `Tele_CaptureRequest` clampa el pedido. |
| `last_capture_path` | 260 bytes | Copia truncada de forma segura a 259 + `\0`. |

Diagnóstico:

```c
const Tele_Diagnostics *diag = Tele_GetDiagnostics();
// diag->dropped_entries, stack_overflows, frame_nodes_dropped,
// frames_truncated, outside_scopes
```

`Tele_StartupEnd` / `Tele_ShutdownEnd` imprimen una línea `diagnostics:` si hay
`dropped_entries`, `stack_overflows`, `frame_nodes_dropped` o `frames_truncated`
distintos de cero. `outside_scopes` cuenta pushes fuera de fase (informativo; no se
imprime en el reporte).

## 10. Limitaciones conocidas

- Sin soporte multihilo real ni GPU timing; es instrumentación CPU del hilo principal.
- Sin buffers dinámicos: los límites de la tabla son fijos en compilación.
- `Tele_FrameEnd` ordena la ventana de 1000 muestras en cada frame y recorre todas las
  entries; pensado para bajo volumen de scopes.
- La salida de fases usa `printf`/`stdout` (con consola desactivada, el host lo
  redirige a `app_log.txt`).
- No hay exportación de la timeline de `Tele_FrameRecord`; el CSV de captura es agregado
  por entry.
