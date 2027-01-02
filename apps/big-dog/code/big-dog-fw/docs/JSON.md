# JSON (`deps/json.h`)

Librería header-only estilo stb: parser, DOM y writer. No depende de `base.h`,
Win32, `stdio` ni STL en su interfaz; compila como C99 y C++17.

## Uso

En un único translation unit (en el framework se activa en `fw.h`):

```cpp
#define JSON_IMPLEMENTATION
#include "deps/json.h"
```

Macros opcionales:

- `JSON_STATIC`: símbolos `static` por TU (por defecto `extern`).
- `JSON_MAX_DEPTH`: profundidad máxima (default 64).
- `JSON_NO_DEFAULT_ALLOCATOR`: exige un `json_allocator` propio y quita
  `malloc`/`free`.

## Allocator

```cpp
json_allocator alloc = { user, alloc_fn, free_fn };
json_document doc = {};
json_error err = {};
if(json_document_init(&doc, &alloc, JSON_FLAG_ISO_STRICT) &&
   json_parse(&doc, bytes, size, &err)) { ... }
json_document_destroy(&doc);
```

`json_document_init` recibe los flags de parseo (modo estricto =
`JSON_FLAG_ISO_STRICT`, que equivale a `0`); `json_parse` usa la configuración
del documento, por lo que debe llamarse después de `json_document_init`. Si
`json_parse` falla, destruye el documento.

Todo el DOM (valores, strings, arrays, miembros) se asigna en bloques con ese
allocator; `json_document_destroy` libera todos los bloques con el mismo
`(user, ptr, size)`. `free` puede ser NULL para allocators tipo arena. Los
strings se copian al documento; el buffer de entrada solo debe vivir durante
`json_parse`.

## Parser

Por defecto es RFC 8259 / ISO/IEC 21778:2017 estricto: sin comentarios, sin
trailing commas, sin `NaN`/`Infinity`, sin claves duplicadas, sin datos extra,
UTF-8 válido y BOM UTF-8 inicial opcional.

Extensiones opcionales (flags pasados a `json_document_init`):

- `JSON_FLAG_ALLOW_COMMENTS`: comentarios `// línea` y `/* bloque */`.
- `JSON_FLAG_ALLOW_TRAILING_COMMAS`: `[1,]` y `{"a": 1,}`.
- `JSON_FLAG_ALLOW_NAN_INFINITY`: literales `NaN`/`Infinity` con signo opcional
  y sin distinguir mayúsculas/minúsculas (`+Infinity`, `-infinity`, `nan`, ...),
  además de aceptar números que desbordan a `±Infinity` (por ejemplo `1e999`).
  Se conserva el literal original al escribir.
- `JSON_FLAG_DUPLICATE_KEYS_FIRST` / `JSON_FLAG_DUPLICATE_KEYS_LAST`: permiten
  claves duplicadas recordando el primer o el último valor (son excluyentes;
  sin ninguna de las dos, una clave duplicada es error). El orden de las claves
  se mantiene. Con `FIRST`, el valor duplicado se valida igualmente pero se
  descartan sus nodos para no retener memoria.
- `JSON_FLAG_IGNORE_TRAILING_DATA`: ignora lo que haya después del valor raíz.

Los escapes `\uXXXX` se decodifican (incluidos pares surrogados) y los strings
pueden contener `\0` (se manejan por longitud). Los números conservan su literal
original para reescribirlo tal cual y exponen getters enteros exactos que fallan
si hay overflow.

Los errores traen código, offset, línea y columna (`json_error`).

## DOM y writer

- Acceso: `json_value_type`, `json_object_get`, `json_object_get_index`,
  `json_array_get`, `json_get_bool/string/i64/u64/double`.
- Construcción/mutación: `json_new_*`, `json_array_push`, `json_object_set`
  (reemplaza en el mismo lugar o agrega al final).
- Escritura: `json_write(value, callback, user, indent, flags)` con callback de
  salida; `indent == 0` compacto, `indent > 0` pretty-print. Preserva el orden de
  las claves y los literales numéricos originales. Con
  `JSON_WRITE_FLAG_ISO_STRICT` la escritura falla si encuentra literales
  `NaN`/`Infinity` (los números como `1e999` se reescriben tal cual porque son
  literales JSON válidos).
