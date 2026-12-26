# BUILD — build del framework

El build es un script batch propio del framework; no usa make, CMake ni package
manager. Las dependencias viven vendorizadas dentro de `big-dog-fw/deps/` y se compilan
en el mismo translation unit (unity build).

## 1. Scripts

- `big-dog-fw/build.bat`: dueño de la detección de MSVC (`vswhere`/`vcvars64`), flags,
  defines, include dirs de deps, timer de build y output. Se ubica con `%~dp0`.
- `apps/big-dog/build.bat`: wrapper estable que solo define el source, output y
  directorio de build de la app y llama al script del framework.
- `apps/big-dog/test.bat`: wrapper que compila y corre los tests usando el mismo
  script del framework (mismos flags e includes).

Actualizar el framework = reemplazar `big-dog-fw/` (código, deps, docs y build). No hay
que tocar `build.bat`, `test.bat` ni `main.cpp` de la app salvo que cambie la app.

## 2. Variables del wrapper

`big-dog-fw/build.bat` lee del entorno:

- `APP_SOURCE`: archivo fuente (relativo al cwd de la app o absoluto).
- `APP_OUTPUT`: nombre del ejecutable dentro de `APP_BUILD_DIR`.
- `APP_BUILD_DIR`: directorio de salida (default `.\BUILD.out`).

Argumentos: `run`, `/silent`, `/no-time`, `/no-cls`.

## 3. Dependencias

- Compilación: las implementaciones de deps se incluyen desde `fw.h`
  (`ft_impl.h`, `STB_IMAGE_IMPLEMENTATION`, `STB_IMAGE_WRITE_IMPLEMENTATION`). Agregar
  una dep nueva es agregar su carpeta en `deps/`, incluir su implementación en `fw.h`
  y su header de módulo en el orden correcto.
- Include dirs: los `/I` de deps vendorizadas (hoy FreeType) viven en
  `big-dog-fw/build.bat`.
- Librerías del sistema: se declaran con `#pragma comment(lib, "...")` en el header que
  usa la API (por ejemplo `platform.h` declara `user32.lib`/`comdlg32.lib` y
  `render_d3d11.h` declara `d3d11.lib`/`dxgi.lib`/`d3dcompiler.lib`/`dxguid.lib`). Un
  módulo nuevo (audio) declara sus libs en su propio header; no hay lista de libs en el
  script de build.
- Configuración: los defaults/límites/capacidades viven en `config.h` con la convención
  `APP_CONF_*_{MIN,MAX,DEFAULT,DEFAULT_CAP}`. La configuración efectiva es runtime
  (`AppConfig`, ver `HOST.md`).

## 4. Audio

`audio.h` implementa el decode WAV en memoria e incluye `deps/dr_mp3/dr_mp3.h`
(single-header, `DR_MP3_IMPLEMENTATION` + `DR_MP3_NO_STDIO`) para MP3;
`audio_xaudio2.h` reproduce con XAudio2 (`xaudio2.lib` y `ole32.lib` declaradas en
el header). OGG Vorbis (fase 2) agregará `deps/stb/stb_vorbis.c`. Detalle en
`AUDIO.md`.

Pasos para integrar un backend/módulo nuevo:

1. Copiar la dependencia en `big-dog-fw/deps/` si hace falta.
2. Crear el header con sus `#pragma comment(lib, "...")` del sistema.
3. Incluir su implementación (si es deps) y el header en `fw.h` en orden de
   dependencias.
4. Si necesita headers con `/I`, agregar el include dir en `big-dog-fw/build.bat`.
5. Documentar en `docs/`.

No se modifica ningún archivo de la app.
