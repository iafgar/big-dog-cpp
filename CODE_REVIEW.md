# CODE REVIEW

Guía para revisar código de este proyecto (revisor humano o agente). Aplica a la
base actual (`references/game`) y al framework que se construirá a partir de ella.

## Contexto

El código es la base de un framework que abstrae SO, gráficos, ventanas y UI, con
modo agéntico. Se escribe en estilo Carmack: directo, inlined, data-oriented, en un
único TU. Ver `DESIGN.md`.

## Severidades

| Nivel | Criterio | Ejemplos |
|---|---|---|
| **P0** | Crash, corrupción de memoria, no compila, rompe el determinismo básico | escritura OOB, use-after-free, stack imbalance que aborta el frame |
| **P1** | Bug funcional, fuga de recursos, edge case alcanzable | HRESULT ignorado, arena desbalanceada, input que se dispara donde no debe |
| **P2** | Caso límite, inconsistencia de API, validación ausente | índice sin comprobar, truncado de rutas, macro rota no usada |
| **P3** | Documentación, estilo, rendimiento no medido | comentario engañoso, constante mágica, código muerto |

## Qué NO reportar

Estas cosas son **intencionales** y no son hallazgos:

- Funciones de más de 1 kloc o líneas de más de 200 caracteres.
- Código inline repetido en lugar de una abstracción.
- Falta de capas, interfaces o patrones.
- Micro-optimizaciones sin una medición que las justifique.
- Nombres en español/inglés o comentarios informales (salvo que causen confusión real
  dentro del mismo archivo).

## Checklist

### 1. Memoria y límites
- [ ] Índices a arrays validados (`< 0`, `>= MAX`, y `>= count`).
- [ ] Push/pop de arena balanceados en todos los caminos, incluidos errores.
- [ ] `size`/`alignment` coherentes entre push y pop.
- [ ] Desbordes de buffers y de arrays dinámicos.
- [ ] Lecturas más allá de un `String8_View` (sin terminador).

### 2. Recursos
- [ ] Objetos COM liberados exactamente una vez.
- [ ] `HRESULT` comprobado; `Map` desmapeado.
- [ ] Handles de archivo/ventana cerrados en todos los caminos.
- [ ] Recursos parciales liberados si falla un paso intermedio.

### 3. Telemetría
- [ ] Cada `Tele_PushFunc`/`PushScope` tiene su pop en todos los retornos.
- [ ] Profundidad acotada a `TELE_MAX_DEPTH`.

### 4. Texto y UTF-8
- [ ] Decodificación acotada por longitud disponible.
- [ ] Secuencias inválidas, overlong, surrogates y > 0x10FFFF rechazadas.
- [ ] Cortes de texto siempre en frontera de codepoint.

### 5. Input y foco
- [ ] Hotkeys del juego no se disparan con foco en un widget de texto.
- [ ] Una misma tecla no dispara dos acciones (p. ej. espacio = pausa y botón).
- [ ] Flechas/Tab no mueven foco y cámara a la vez.
- [ ] Captura de ratón liberada al perder foco.

### 6. Determinismo
- [ ] La simulación no lee reloj, input crudo ni RNG global.
- [ ] Timestep fijo; el backlog no altera el resultado.
- [ ] Replay reproducible: misma entrada → mismo estado.

### 7. Datos
- [ ] Array de structs + sort antes que estructura compleja.
- [ ] Sin overflow en índices/capacidades (`U16`/`U32`).
- [ ] Estructuras grandes: tamaño y uso de `push_value` correctos.

### 8. Build y plataforma
- [ ] Compila con `/W4` sin warnings nuevos.
- [ ] Flags y config definidos antes de su primer uso.
- [ ] Rutas relativas y directorio de trabajo documentados.
- [ ] Código específico de plataforma confinado a `platform`/`gfx`.

### 9. Rendimiento (solo si hay medición)
- [ ] Coste por frame medido con la telemetría antes de proponer un cambio.
- [ ] Reasignaciones, recorridos completos del grid y búsquedas lineales justificados.

## Cómo reportar

Formato por hallazgo:

```
file.h:123 - [P1] Título corto
Qué pasa:   descripción concreta.
Impacto:    cuándo y cómo se manifiesta.
Repro:      pasos o condición (si aplica).
Fix mínimo: el cambio más pequeño que lo corrige.
```

Reglas de reporte:

- Referenciar `archivo:línea` exactos.
- Explicar el impacto, no solo la existencia del patrón.
- Proponer el fix mínimo; **no reescribir estilo** ni introducir abstracciones.
- Si un hallazgo es incierto, marcarlo como "a confirmar" con la comprobación propuesta.
- Agrupar los P3 y no inundar el reporte con ellos.
- Nunca reportar como bug lo que está en "Qué NO reportar".

## Verificación

Antes de cerrar una review:

1. `build.bat` compila (y `build.bat /no-time` no muestra el timer).
2. `run.bat` arranca la app.
3. Telemetría: `F10` captura sin aserciones de scopes desbalanceados.
4. Replay: la secuencia de input produce la misma captura.
5. Screenshot (`F12`) comparado o revisado visualmente.

## Principios al proponer fixes

- Mantener la filosofía: sin abstracciones prematuras, código directo.
- Preservar determinismo (clave para replay y captura).
- Un fix pequeño y verificable antes que un refactor.
- Si el fix necesita una estructura nueva, justificar por qué `struct + sort` no basta.
