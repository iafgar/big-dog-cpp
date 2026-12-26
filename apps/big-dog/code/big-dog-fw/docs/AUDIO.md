# Audio (`audio.h` / `audio_xaudio2.h`)

Reproducción de clips PCM en Windows con XAudio2 y decodificación WAV sin
dispositivo. El audio es un sink de salida: la simulación no lee estado del
dispositivo ni relojes de audio, solo emite llamadas de reproducción.

## 1. Archivos

- `audio.h`: modelo `AudioClip`, `AudioPlayDesc`, decode WAV y MP3 (`Audio_WavDecode`,
  `Audio_Mp3Decode`, `Audio_LoadClip`) y declaración de la API de reproducción. No
  expone tipos de XAudio2 ni de Windows. Incluye `deps/dr_mp3/dr_mp3.h` con
  `DR_MP3_IMPLEMENTATION` en modo memoria (`DR_MP3_NO_STDIO`).
- `deps/dr_mp3/dr_mp3.h`: decoder MP3 single-header (dominio público / MIT-0).
- `audio_xaudio2.h`: backend XAudio2. Implementa `Audio_*`, posee el engine, la
  mastering voice y el pool de voces. Declara `xaudio2.lib` y `ole32.lib` con
  `#pragma comment(lib, ...)`.
- `config.h`: `APP_CONF_AUDIO_*` (toggle, capacidad de voces y rangos de volumen/pitch).
- `fw.h`: incluye `audio.h` y `audio_xaudio2.h` en orden de dependencia. El
  backend desactiva `CINTERFACE` solo mientras incluye `<xaudio2.h>` porque ese
  header no ofrece interfaz C; el resto del framework sigue con el modo C de D3D11.
- `tests/audio_test.cpp`: tests de decode y carga de archivos reales.
- `assets/audio/`: fixtures CC0 para tests (ver `assets/audio/README.md`).

## 2. Datos: `AudioClip`

```c
typedef struct AudioClip
{
    S16 *samples;      // PCM interleaved
    U32 frame_count;
    U32 sample_rate;
    U32 channels;      // 1 o 2
} AudioClip;
```

- Formato canónico **S16 interleaved**. Los decoders producen muestras listas
  para XAudio2, que hace el resampling y el mapeo de canales al mezclar.
- Es inmutable y no es propietario: vive en la arena que recibe el loader.
  `AudioClip clip = {};` es inválido; el loader lo deja en cero si falla.
- El clip debe seguir vivo mientras alguna voz lo esté reproduciendo: XAudio2
  referencia directamente `samples` (no copia el buffer). Usar la arena de assets
  o liberar/parar las voces antes de resetear la arena.

## 3. Decodificación

```c
B8 Audio_WavDecode(Arena *arena, const void *bytes, USize size, AudioClip *out, ErrorStatus *err);
B8 Audio_Mp3Decode(Arena *arena, const void *bytes, USize size, AudioClip *out, ErrorStatus *err);
B8 Audio_LoadClip(Arena *arena, String8 path, AudioClip *out, ErrorStatus *err);
```

- `Audio_WavDecode` y `Audio_Mp3Decode` trabajan sobre memoria (tests y
  herramientas, sin archivo ni dispositivo).
- `Audio_LoadClip` lee el archivo con `Platform_FileLoad`, detecta el formato por
  magic y decodifica; el archivo temporal vive en una arena temporal que se
  libera al volver. Despacha `RIFF/WAVE` a `Audio_WavDecode`, `ID3`/sync MPEG a
  `Audio_Mp3Decode` y `OggS` devuelve `ErrorCode_Audio_UnsupportedFormat`
  (OGG Vorbis es la fase 2).
- WAV soportado: PCM 8/16/24/32 bits y float 32, mono o estéreo, cualquier
  `sample_rate > 0`, chunks extra ignorados (`JUNK`, etc.) y
  `WAVE_FORMAT_EXTENSIBLE` con subformato PCM/float. Todo se convierte a S16.
  Formatos comprimidos, más de 2 canales o profundidades no soportadas devuelven
  `ErrorCode_Audio_UnsupportedFormat`.
- MP3: el stream se decodifica completo a S16 interleaved mono/estéreo con su
  sample rate original (XAudio2 hace el resampling y mapeo de canales). El clip
  ocupado en la arena es `frame_count * channels * sizeof(S16)` (~10 MB/min en
  estéreo 44.1 kHz); el decoder usa malloc temporalmente durante la carga y lo
  libera al terminar. Un MP3 malformado o sin frames devuelve
  `ErrorCode_Audio_Decode`; más de 2 canales devuelve `UnsupportedFormat`.
- Errores de estructura/truncado devuelven `ErrorCode_Audio_Decode` con mensaje;
  argumentos inválidos devuelven `ErrorCode_InvalidArgument`. El clip de salida
  queda en cero en cualquier fallo.

## 4. Reproducción

```c
B8 Audio_Init(Arena *arena, U32 voice_cap, ErrorStatus *err);
void Audio_Shutdown(void);
B8 Audio_IsAvailable(void);
void Audio_Update(void);

AudioHandle Audio_Play(const AudioClip *clip, AudioPlayDesc desc);
void Audio_Stop(AudioHandle handle);
void Audio_StopAll(void);
void Audio_SetVolumeDb(AudioHandle handle, F32 volume_db);
void Audio_SetPitchSemitones(AudioHandle handle, F32 semitones);
void Audio_SetMasterVolumeDb(F32 volume_db);
B8 Audio_IsPlaying(AudioHandle handle);
U64 Audio_GetPlaybackFrames(AudioHandle handle);
```

- `AudioPlayDesc` es zero-init válido: `volume_db = 0` es ganancia unidad,
  `pitch_semitones = 0` es pitch original, `loop = false`. Rangos efectivos:
  volumen `[-96, +6]` dB, pitch `[-24, +24]` semitonos (ratio 0.25..4).
- El pool de voces es un array contiguo fijo asignado en la arena de
  `Audio_Init` (`voice_cap`, default 32). Cada reproducción crea una
  `IXAudio2SourceVoice` para el formato del clip y la reproduce con un
  `XAUDIO2_BUFFER` (loop infinito del buffer completo si `desc.loop`).
- Los handles son `generation << 16 | (index + 1)`; `0` es inválido. Un handle
  de una voz ya detenida o reutilizada no afecta a la nueva voz (generation
  distinta). Las funciones de control con handle inválido son no-op.
- `Audio_Play` es fire-and-forget: si el audio está deshabilitado devuelve `0`
  sin warning; si el pool está lleno devuelve `0` y registra un warning (una vez
  hasta que vuelva a haber hueco). Un clip inválido es bug de contrato y dispara
  assertion.
- `Audio_Update` recicla las voces cuyo buffer terminó. Se llama una vez por
  frame desde el host; `Audio_Play` también recicla antes de buscar hueco.
- `Audio_IsAvailable()` devuelve si el dispositivo se inicializó. La app puede
  consultarlo en `App_Init` si el audio es requisito de su producto.
- `Audio_GetPlaybackFrames()` devuelve `SamplesPlayed` de la voz (frames de
  fuente desde el inicio). Es una consulta de presentación para sincronizar
  visualizadores; la simulación no debe usarla. En loops el valor sigue creciendo
  y el consumidor lo reduce módulo `frame_count`.
- Los cambios de volumen/pitch se aplican con `XAUDIO2_COMMIT_NOW`.

## 5. Integración con el host

- `Host_ResolveConfig` resuelve `AppConfig.audio` (`HostToggle`, default on) y
  `AppConfig.audio_voice_cap` (`0` = `APP_CONF_AUDIO_VOICES_DEFAULT_CAP`).
- En `wWinMain`, después de cargar assets y antes de `App_Init`, el host llama a
  `Audio_Init(&g_host.persist, voice_cap, &audio_err)`. Si falla, **degrada**:
  registra un warning con mensaje y código nativo y continúa con el audio
  deshabilitado. No muestra diálogo ni aborta.
- En cada frame, después de `App_Update`, el host llama a `Audio_Update()`.
- `Audio_Shutdown()` se llama en `Host_ShutdownResources` (también en caminos de
  error de arranque; el estado zero-initialized lo hace seguro). Detiene y
  destruye voces antes de soltar la mastering voice y el engine, y balancea
  `CoInitializeEx` si lo inicializó el módulo.
- Un `App_Shutdown` puede llamar a `Audio_StopAll`/`Audio_Stop`; el host apaga el
  audio después.

## 6. Errores

`ErrorFacility_Audio` con:

- `ErrorCode_Audio_Device`: fallo de `CoInitializeEx`, `XAudio2Create`,
  `CreateMasteringVoice` (incluye HRESULT nativo).
- `ErrorCode_Audio_Decode`: WAV/MP3 malformado, truncado o sin frames.
- `ErrorCode_Audio_UnsupportedFormat`: formato/canales/profundidad no soportados
  u OGG todavía no implementado.

## 7. Tests

- `tests/audio_test.cpp` (en `test.bat`): WAV sintéticos PCM 8/16/24/32 y float,
  extensible, chunks extra, errores de estructura, errores de MP3 (magic
  `ID3`/sync con payload inválido), carga de archivo y decode de los fixtures
  CC0 (WAV y MP3).
- Los tests no abren dispositivo de audio. La prueba de humo manual se hace con
  `build.bat run` y los botones `Play` / `Loop` / `Stop` del panel lateral del
  demo (tono generado en memoria), o con la pestaña **Visualizador MP3**:
  `Abrir MP3...` usa `Platform_DialogOpenFile` con `PlatformFileDialog_Audio`
  (`*.mp3;*.wav`), carga completa con `Audio_LoadClip` y dibuja espectro +
  waveform con el render 2D existente (ver `demos/demo_audio_viz.h`).

## 8. Límites y no objetivos (por ahora)

- OGG Vorbis (fase 2) y streaming de música larga. MP3 se decodifica completo a
  memoria (el visualizador usa una arena propia de 256 MB; ~10 MB/min estéreo).
- La decodificación carga el clip completo en memoria; suficiente para SFX y
  loops cortos.
- Sin captura/mezcla offline determinista, DSP, buses de efectos, 3D ni
  grabación. Se añaden solo si se piden y hay una necesidad medida.
