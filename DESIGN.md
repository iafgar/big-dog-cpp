# DESIGN

Documento vivo de diseño del framework. La base actual de código es `references/game`
(Dungeon Keeper MVP en un único translation unit).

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
- **Casey Muratori** — Handmade Hero, "Simple Code, High Performance", demos IMGUI.

Criterio: si el problema se resuelve con `struct` + `qsort` + un `for`, esa es la
respuesta.

## 4. Build

- `build.bat` compila el TU único con MSVC (`/std:c++17 /W4 /utf-8 /EHsc`).
- **Timing de build**: activado por defecto; se desactiva con `/silent` o `/no-time`.
  Ejemplos: `build.bat`, `build.bat run`, `build.bat /no-time`, `build.bat run /silent`.
- Debug primero (`/Od /Zi`). Perfil release cuando exista una razón medida.

## 5. Capas

```
app / game
    ui
    render2d
gfx        (backend gráfico)
platform   (os, ventana, input, tiempo, archivos, clipboard)
base       (tipos, math, arena, strings, arrays)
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
- Texto con atlas de fuente + fila blanca para geometría sólida.

## 10. Errores y logging

- Assertions con comportamiento definido por modo: diálogo, consola o log.
- Telemetría por scopes (inclusivo/auto, QPC + TSC, EMA, percentiles).
- Log a archivo cuando no hay consola.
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
- Audio (mientras no se pida).

## 13. Decisiones abiertas

- ¿C o C++ como lenguaje final del framework? (La base es C++17.)
- Backend gráfico alternativo y cuándo.
- Modelo de threading (hoy: single-threaded).
- Formato de replay y de captura de frames (versión, compresión).
- DPI awareness y manejo de resize.
- Empaquetado de assets.
