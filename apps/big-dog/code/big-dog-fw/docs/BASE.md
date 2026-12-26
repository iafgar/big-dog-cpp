# Capa base (`base.h`)

Documenta la API de `apps/big-dog/code/big-dog-fw/base.h`: tipos, matemáticas, hashing,
memoria/arenas, strings, errores/logging, archivos y estructuras de datos. Es la capa más
baja del framework; no depende de UI, render ni D3D (solo usa `windows.h` para
VirtualAlloc, `math.h`, `stdarg.h` y `type_traits`).

> **Nota sobre telemetry:** `telemetry.h` (scopes `Tele_*`, métricas de frame, captura
> CSV) es una solución **temporal** y en breve se va a reemplazar. No forma parte de
> `base.h` ni debe considerarse una API estable.

## 1. Convenciones y macros

| Macro | Significado |
| --- | --- |
| `function` | `static` (funciones internas del TU único) |
| `global_var` / `persist_var` | `static` (estado global del módulo) |
| `null` | `nullptr` |
| `ArrayCount(a)` | Elementos de un array estático |
| `IsBetween(lo, x, hi)` | `lo <= x <= hi` |
| `IndexOf(type, mtype, member)` | Índice de un miembro |
| `S("...")` / `SW(L"...")` | Literal a `String8` / `String16` (sin `\0` en `len`) |
| `DeferLoop(start, end)` | Ejecuta `start`, y `end` al salir del scope (también con `break`) |
| `Bit(n)`, `Bit64(n)`, `HasBit(n, pos)` | Manipulación de bits |
| `FlagSet`, `FlagClear`, `FlagToggle`, `FlagExists`, `FlagEquals`, `FlagIntersects` | Helpers de flags |

`DeferLoop` es la base de las macros de estilo con scope de la UI (`UI_Bg`, `UI_Parent`,
etc.).

### Assertions

`Assertion(expr)` y `Assertion_Msg(expr, ...)`:

- Con `g_assert_console` a 1: imprimen `archivo:funcion:linea [ASSERTION FAILED]` y hacen
  `__debugbreak()`.
- Con `g_assert_console` a 0: muestran un diálogo modal de Windows (`Assertion_ShowDialog*`),
  copian el texto al log/stderr y hacen `__debugbreak()`.

`g_assert_console` se inicializa con `APP_CONF_CONSOLE_DEFAULT` y el host lo ajusta
según `AppConfig.console`; no es una configuración de compilación.

## 2. Tipos básicos y magnitudes

- Enteros: `S8/S16/S32/S64`, `U8/U16/U32/U64`, `USize`/`UIntPtr` (tamaño de puntero).
- Booleanos: `B8` (1 byte) y `B32` (4 bytes).
- Reales: `F32` (float) y `F64` (double).
- `Codepoint` / `UTF8Decoded` (`U32`).
- Límites: `U8_Max`, `U16_Max`, `U32_Max`, `U64_Max`, `S8_Min/Max`, `S16_Min/Max`,
  `S32_Min/Max`, `S64_Min/Max`, `USize_Max`.
- Magnitudes: `Kibibyte/Mebibyte/Gibibyte/Tebibyte`, `Thousands/Millions/Billions/Trillions`,
  conversiones de tiempo `MilliFromSeconds`, `MicroFromMilliseconds`,
  `MicroFromSeconds`, `MilliFromMicroseconds`, `SecFromMicroseconds`, y `ToKibibytes/...`,
  `ToThousands/...`.

## 3. Matemáticas

- `Axis2` (`Axis2_X`, `Axis2_Y`, `Axis2_COUNT`).
- Vectores: `Vec2F32 {x,y}` (union con `v[Axis2]`), `Vec2S32`, `Vec4F32 {r,g,b,a}`.
- Rectángulos: `Rng2F32 { p0, p1 }`; **invariante: `p0` es la esquina mínima y `p1` la
  máxima**. Construir con `Rng2F32_Make(p0, p1)` o `Rng2F32_FromXYWH(x, y, w, h)`.
- Helpers: `Min`, `Max`, `MinS32`, `MaxS32`, `Clamp(lo, v, hi)`, `Abs`, `Floor`, `V2`,
  `V2S32`, `V4`, `Vec2F32_Add/Sub/Scale`, `Vec4F32_Lerp/Scale`, `Rng2F32_Width/Height`,
  `Rng2F32_Center`, `Rng2F32_Contains` (p0 inclusivo, p1 exclusivo), `Rng2F32_IsEmpty`,
  `Rng2F32_Intersect`.

## 4. Hashing

- `Hash` es `USize`; `Hash_Mem` es alias de `Hash_FNV1A`.
- `Hash_FNV1A(data, size, seed)` (FNV-1a 64; seed 0 usa el offset basis),
  `Hash_DJB2(data, size, seed)`.
- `Hash_SplitMix64(x)` y `Hash_Murmur3Fmix64(x)`: mezcladores de 64 bits.
- `String8_Hash(str)` hashea el contenido de un `String8`.

## 5. Memoria

- `Platform_MemAlloc(size)` / `Platform_MemFree(mem)`: reservan/liberan con
  `VirtualAlloc`/`VirtualFree`; asertan fallo y uso de null.
- `Platform_MemZero`, `Platform_MemCopy`, `Platform_MemCopyBack` (copia hacia atrás,
  para solapamientos tipo memmove), `Platform_MemMove`, `Platform_MemSet`.
- `Platform_MemAlignForward(size, alignment)`: alinea hacia arriba; `alignment` debe ser
  potencia de dos.

## 6. Arenas

Asignador lineal por lifetime: `Arena { void *base; USize pos, cap, alignment; }`.

| Operación | Descripción |
| --- | --- |
| `Arena_Alloc(cap, alignment)` | Crea el arena; `cap == 0` → 64 MiB, align 0 → 8 |
| `Arena_Release(&arena)` | Libera la memoria y deja el arena a cero |
| `Arena_GetPos(&arena)` | Puntero en `base + pos` (para guardar un checkpoint) |
| `Arena_SetPos(&arena, pos)` | Restaura la posición; aserta `pos <= cap` y que `pos` quede alineado |
| `Arena_Push(arena, size, alignment)` | Reserva `size` alineado; aserta que entra (overflow-safe) |
| `Arena_PushZero(...)` | Como Push + `MemZero` |
| `Arena_PushCopy(arena, src, size, align)` | Como Push + copia de `src` |
| `Arena_Pop(arena, size, alignment)` | Deshace la última reserva (mismo tamaño alineado) |

Macros cómodas (todo en la arena, alineación por defecto):

- `PushStruct(arena, type)`, `PushStructZero`, `PushStructCopy`
- `PushArray(arena, type, count)`, `PushArrayZero`, `PushArrayCopy`
- `PushStructFromPtrType(arena, ptr)`, `PushStructZeroFromPtrType`

`ArenaTemp_Begin(&arena)` guarda `pos` y `alignment`; `ArenaTemp_End(&temp)` restaura
ambos (patrón scratch). Las arenas no liberan elementos individuales: se libera todo de
golpe (`Arena_Release`) o se rebobina la posición. Las funciones de push toman la
dirección del arena (`&arena`), pero `Arena_Alloc` devuelve el struct por valor.

## 7. Strings

### `String8` / `String16`

- `String8 { U8 *data; USize len; }`: slice UTF-8 **no propietario e inmutable**, basado
  en longitud; `len` son bytes, no codepoints. No garantiza `\0` final (aunque las
  literales de `S(...)` lo tienen).
- `String16 { U16 *data; USize len; }`: slice UTF-16 por code units.
- `String8_FromCString(str)`, `String8_Alloc(arena, src, len)`, `String8_Clone(arena, str)`,
  `String8_CloneZ(arena, str)` (garantiza terminador `\0`), `String8_Equal`,
  `String8_Hash`, `String8_Skip(str, n)`, `String8_Prefix(str, n)`,
  `String8_Find(str, needle, start)` (devuelve `str.len` si no encuentra).

### Iteración UTF-8

- `String8_DecodeAtEx(str, at, &cp, &size)`: decoder estricto; devuelve `false` en
  secuencias inválidas (el output queda en `U+FFFD`/size 1). `String8_DecodeAt`: tolerante,
  reemplaza invalid por `U+FFFD`.
- `String8Iter { USize next; Codepoint cp; }` + `String8_NextCodepoint(str, &it)`:
  iteración forward; el struct a cero es estado inicial válido y devuelve `false` al
  terminar.
- `String8_NextOffset` / `String8_PrevOffset`: avanzar/retroceder un codepoint.
- Navegación: `String8_CpIsSpace`, `String8_CpIsWord`, `String8_NextWord`, `PrevWord`,
  `LineStart`, `LineEnd`, `NextLine`, `PrevLine`, `ColumnFromOffset`, `OffsetFromColumn`.
- `String8_EncodeCodepoint(cp, out)` escribe UTF-8 y devuelve bytes (0 si inválido).

### Conversión UTF-8 ↔ UTF-16

- `String16_FromUTF8(arena, str8, &out16)` — devuelve `B8`, error de conversión si hay
  secuencias inválidas.
- `String8_FromUTF16(arena, str16, &out8)` y `String8_FromUTF16Into(str16, dst, cap, &len)`
  (buffer fijo, falla atómicamente si no alcanza).
- `String8_ValidateUTF8(str, &bad_offset)` / `String16_Validate(str16)`: validación
  estricta con offset del fallo. Se usan en carga de archivos.

### `String8Buffer` (mutable, `\0` siempre)

Invariante: `cap >= len + 1` y `data[len] == 0` tras cada mutación.

| Operación | Descripción |
| --- | --- |
| `String8Buffer_Alloc(arena, cap)` | Buffer dinámico en arena; `cap == 0` → 256 |
| `String8Buffer_Fixed(mem, cap)` | Buffer sobre memoria externa, sin crecimiento |
| `String8Buffer_Reserve(arena, &buf, needed)` | Asegura capacidad; duplica usando arena (el bloque viejo queda abandonado). Sin arena falla si no entra |
| `String8Buffer_View(&buf)` | Devuelve `String8` apuntando al buffer (válido hasta que crezca) |
| `String8Buffer_Set`, `Copy`, `Insert`, `Remove`, `Clear` | Edición por bytes |
| `PushBytes`, `PushString`, `PushCString`, `PushCodepoint` | Append (los Push* reciben arena) |
| `PushU64/U32/U16/U8/S64/S32/S16/S8/B8` | Append numérico decimal |
| `PushU64Padded` / `PushS64Padded` / `PushF64Padded` | Numéricos con ancho/padding/precisión |
| `PushF32`, `PushF64` | Float con formato por defecto |
| `PushV(arena, &buf, fmt, ...)` / `PushVList` | Formato `printf`-style propio |

- **No usa `vsnprintf`/`snprintf`.** Specifiers soportados: `%% %c %s %.*s %d %i %u %x %X`
  (con width, zero pad, `-`, `ll`, `z`) y `%f`/`%F` (precisión y width). Specifiers
  desconocidos se emiten literalmente.
- Los `Push*` son atómicos: si falla (buffer fijo sin espacio o sin arena), revierten
  `len` al valor previo y devuelven `false`.
- `String8_Format(arena, fmt, ...)` / `String8_FormatV(arena, fmt, va_list)` crean un
  buffer nuevo en la arena y devuelven su `String8` (típicamente en `frame_arena` / arena
  temporal).
- `String8_U64ToChars`, `String8_BuildFloat`: conversión primitiva sin asignar.

## 8. Errores y logging

### `ErrorStatus`

```c
typedef struct ErrorStatus {
    ErrorCode code;              // 0 == ok
    U32 native_code;             // HRESULT / Win32 DWORD
    ErrorNativeKind native_kind; // None / Win32 / HRESULT
    USize message_len;
    char message[1024];
} ErrorStatus;
```

- Códigos compuestos con `ErrorCode_Make(facility, index)` (`facility << 16 | index`).
  Facilities: `Base`, `Platform`, `Text`, `D3D11`, `UI`. Constantes predefinidas:
  `ErrorCode_InvalidArgument`, `OutOfMemory`, `ConversionFailed`,
  `Platform_FileNotFound/FileOpen/FileRead/FileWrite/Clipboard/AssetLoad/AssetDecode/Window`,
  `Text_InvalidUtf8/InvalidUtf16/UnknownEncoding/AmbiguousEncoding`,
  `D3D11_CreateDevice/CreateSwapChain/CreateDisplayTarget/CreateInternalTarget/CompileShader/CreatePipeline/CreateResource/Map/Resize/DeviceLost/Present`.
- `ErrorStatus_IsNone(err)` es el check de éxito (también acepta `null`).
  `ErrorStatus_Clear`, `ErrorStatus_Message` (vista del mensaje).
- Escritura: `ErrorStatus_Set(err, code, fmt, ...)`, `ErrorStatus_SetWin32(...,
  win32_error, fmt, ...)`, `ErrorStatus_SetHRESULT(..., hr, fmt, ...)`,
  `ErrorStatus_SetNativeV`.
- **La causa raíz es sticky:** si `err->code != 0`, `Set*` no sobreescribe. Las capas
  superiores agregan contexto con `ErrorStatus_AddContext(err, fmt, ...)` (añade
  `" -> ..."`), sin pisar código ni mensaje original. El mensaje se trunca a 1024 bytes
  con `...`.
- `ErrorStatus_Report(err)`: escribe el error a log con código/mensaje y, si hay código
  nativo Win32/HRESULT, añade el texto del sistema (`FormatMessageW` convertido a UTF-8).

### Logging

- `LogLevel_Info/Warn/Error`.
- `Log_Write(level, String8)` y `Log_WriteF(level, fmt, ...)` (formatea en arena temporal
  y llama a `Log_Write`).
- `Platform_LogWrite` y `Platform_ErrorDialog` **los implementa la capa de plataforma**
  (`fw_host.h`); `base.h` solo declara.
- Política (ver `DESIGN.md §10`): bug de contrato → assertion; fallo esperado/de usuario →
  `ErrorStatus`; fallo de inicialización → log + reporte + exit; capacidad opcional que
  falla → warning explícito.

## 9. Archivos y archivos de texto

### Binario

- `File { size, content }`; `Platform_FileLoad(arena, filepath, &file, &err)`:
  - convierte la ruta UTF-8 a UTF-16 para `CreateFileW`,
  - reserva `size + 1` en el arena y lee en chunks (con `ReadFile` en bucle por short
    reads),
  - garantiza `\0` final; si falla a mitad de lectura hace `Arena_Pop` y deja `file` a
    cero,
  - errores: `Platform_FileNotFound`/`FileOpen`/`FileRead` con `native_code` Win32.
- `File_AsString8(file)`: vista `String8` de `content` sin terminador garantizado más allá
  del byte extra.

### `Platform_TextFileLoad`

- `TextEncoding`: `Auto`, `Utf8`, `Utf16LE`, `Utf16BE`.
- `TextFile { String8 text; TextEncoding source; B8 had_bom; }`.
- Devuelve siempre **UTF-8 canónico sin BOM**, preserva line endings (no normaliza CRLF)
  y bytes ajenos a encoding/BOM. Detección `Auto` estricta: BOM primero (un BOM que
  contradice el `hint` explícito es `Text_UnknownEncoding`), luego heurística UTF-16 si
  hay bytes NUL y la longitud es par, y si no validación UTF-8; un encoding inválido es
  error (`Text_UnknownEncoding`, `Text_AmbiguousEncoding`, `Text_InvalidUtf8/Utf16`) con
  offset.
- `Platform_TextFileLoad` está implementada en `base.h` sobre `Platform_FileLoad`; los
  validadores (`String8_ValidateUTF8`, `String16_Validate`) también viven en `base.h`.

### Portapapeles (declarado en base.h, implementado en platform.h)

- `Platform_ClipboardGetText(arena, &err)` → `String8` (vacío/null en error).
- `Platform_ClipboardSetText(arena, text, &err)` → `B8`.

## 10. Estructuras de datos

### Intrusivas (macros sobre campos `next`/`prev` del propio nodo)

- Stack: `Stack_PushN(first, node, next)` / `Stack_PopN(first, next)`.
- Queue: `Queue_PushN(first, last, node, next)` / `Queue_PopN(first, last, next)` y
  variantes sin sufijo que usan el campo `next`.
- Lista doblemente enlazada: `DLL_PushBack`, `DLL_PushFront`, `DLL_InsertAfter`,
  `DLL_InsertBefore`, `DLL_Remove` (con campos `next`/`prev`), `DLL_RemoveFirstNP`,
  `DLL_RemoveLastNP`, `DLL_RemoveNP` y las variantes `*NP` que reciben nombres de campo
  (`DLL_PushBackNP(first, last, node, next, prev)`). Se usan, por ejemplo, para el árbol
  de boxes de la UI.

### Arrays con header (`Array_Declare`)

```c
Array_Declare(F32, Array_F32); // struct { USize count, cap; F32 *v; }
Array_F32 a = {};
Array_Reserve(&arena, a, 128);
Array_Push(&arena, a, 3.6f);
```

- El header (`count`, `cap`) vive inmediatamente antes del puntero `v` en el struct
  (`_ArrayHeader_`). `Array_ItemSize(a)` = `sizeof(*a.v)`.
- Crecimiento con `Array_Grow`: duplica capacidad (`1, 2, 4, ...`) reservando un bloque
  nuevo en el arena y copiando el anterior; el bloque viejo queda abandonado hasta el
  reset/liberación del arena. No hay free individual.
- Operaciones: `Array_Push`, `Array_Add` (agrega `n` sin inicializar y devuelve puntero al
  primero nuevo), `Array_AddClear` (variante que pone a cero), `Array_Reserve`,
  `Array_Insert(arena, a, i, value)`, `Array_Remove(a, i, n)` (compacta con memmove),
  `Array_Clear(a)` (zero a los elementos actuales sin tocar `count`), `Array_Clone(arena,
  a, result)`, `ArrayHeader_Copy`.
- Las macros requieren una variable de nombre `v` en el scope para el truco de
  `Array_PushV`/`Array_ReserveV` (por eso existen las variantes `*V`).
- Advertencia: si el array crece, los punteros a `a.v` obtenidos antes quedan inválidos
  (el bloque viejo se abandona, pero `a.v` cambia).

## 11. Relación con el resto del framework

- El unity build del framework se arma desde `fw.h` (implementaciones de deps y módulos
  en orden de dependencia) y `fw_host.h` (host Win32/D3D11/input/loop). El entry de la
  aplicación solo define los hooks `App_*` (ver `HOST.md`).
- `base.h` incluye `config.h`, que define los macros `APP_CONF_*_{MIN,MAX,DEFAULT,DEFAULT_CAP}`
  usados como defaults/límites runtime.
- `font.h`, `render2d.h` y `ui.h` incluyen `base.h`; nunca al revés.
- `platform.h` implementa las funciones de plataforma declaradas en `base.h`
  (`Platform_LogWrite`, `Platform_ErrorDialog`, `Platform_ClipboardGetText/SetText`) y las
  de `telemetry.h`. `Platform_FileLoad` y `Platform_TextFileLoad` están implementadas
  en `base.h` (usan Win32 directamente).
- Nada de `base.h` toca D3D ni el estado de UI.

## 12. Errores comunes

- **`Arena_SetPos` con posición no alineada** → assertion. Guardar/restaurar con
  `ArenaTemp_Begin/End` en vez de números mágicos.
- **`String8` que apunta a arena de frame o temporal y se usa después del reset** →
  datos basura. Clonar con `String8_Clone`/`CloneZ` en un arena del lifetime correcto.
- **Esperar que `String8_Alloc`/`Clone` terminen en `\0`** → usar `String8_CloneZ` para
  APIs C.
- **`String8Buffer` fijo sin capacidad** → los `Push*` devuelven `false` y revierten
  atómicamente; chequear el `B8` o usar `String8Buffer_Alloc` con arena.
- **Formato `printf` no soportado** (p. ej. `%p`, `%zu` se soporta solo como `z`+`u`,
  `%g`, `%e`, flags `+`/espacio ignorados) → se emite literal o sin el flag. Usar los
  `Push*` tipados para floats/enteros cuando importe el formato exacto.
- **Usar `err` sin chequear `ErrorStatus_IsNone`** o esperar que `Set*` pise un error
  previo: la causa raíz es sticky a propósito; usar `AddContext`.
- **`Platform_FileLoad`/`TextFileLoad` sin arena**: ambos asignan el contenido en el arena
  pasado; su lifetime es el del arena.
- **`Array_Push` sin inicializar el struct array** → `count`/`cap`/`v` basura; declararlo
  con `= {}`.
