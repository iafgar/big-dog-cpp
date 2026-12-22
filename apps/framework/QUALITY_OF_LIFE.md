# QUALITY OF LIFE

Lista viva de mejoras de ergonomía, diagnóstico y robustez del framework. No son
bugs de producto: son cosas que hacen el desarrollo y la depuración más agradables
(y el modo agéntico más fiable). Marcar al implementar.

## Alertas de mal uso de la API (debug)

- [x] Assert si `UI_Init` se llama dos veces (fugaría ambas arenas).
- [x] `UI_Shutdown` idempotente y sin dejar `g_ui.arena` apuntando a memoria liberada.
- [ ] Assert de balance de la arena de frame al empezar cada frame (`pos == 0`).
- [ ] Sustituir el assert duro de key duplicada en `UI_BoxMakeFromKey` por log +
      key de respaldo: hoy no hay camino release y tumba la app.
- [ ] `R_DrawList`: crecer o avisar *antes* de desbordar `R_MAX_CMDS` (hoy los
      vértices extra se atribuyen al último comando).
- [x] Contador de overflow en telemetría en vez de escribir fuera de `stack[]`.
- [ ] Revisar todos los `Arena_SetPos`/`Arena_Pop` con asserts de rango.

## Memoria y diagnóstico

- [ ] Rellenar las allocations de arena con un patrón (0xCD) en debug para que el
      uso de memoria sin inicializar salte a la vista.
- [ ] Guard pages o canarios alrededor de las arenas en debug.
- [ ] Reporte de uso de arena al shutdown (pos, cap, pico por arena).
- [ ] Stack trace en las aserciones (no solo archivo/línea/función).
- [ ] Crash handler con minidump y log de contexto.

## Logs y overlay

- [ ] Timestamp y severidad en cada línea de log.
- [ ] Volcado de configuración al arrancar: driver D3D, feature level, resolución,
      rutas de assets, directorio de trabajo.
- [ ] Overlay de debug on-screen: fps, ms de frame, draw calls, cajas de UI vivas,
      KB de arena por lifetime.
- [ ] Presupuesto de frame: aviso en el log cuando un scope supere un umbral.

## Testing y modo agéntico

- [ ] Harness mínimo de tests para `base.h`: strings UTF-8, arrays, math, arenas.
- [ ] Tests de UTF-8: válidas, overlong, truncadas, surrogates, > 0x10FFFF.
- [ ] Input replay determinista: grabar eventos y reproducirlos.
- [ ] Captura de frame = PNG + CSV de telemetría + log de input.
- [ ] Comparación golden-image de screenshots.
- [ ] Salida machine-readable (exit codes estables, JSON opcional).

## Ergonomía de build

- [x] Timing de build con `/no-time` y `/silent`.
- [ ] Historial de tiempos de build (append a un log, no solo consola).
- [ ] Perfil `/release`.
- [ ] Comillas en las rutas del `.bat` (hoy `pushd %BUILD_DIR%` rompe con espacios).
