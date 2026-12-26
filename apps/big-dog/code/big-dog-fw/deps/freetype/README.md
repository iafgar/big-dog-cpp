# FreeType (vendored, trimmed)

FreeType 2.13.3, vendored so the project keeps its unity build: there is no
external dependency and no build system beyond `build.bat` (`cl` directly on
`main.cpp`).

## What is included

- `include/` — public + internal headers (`include/ft2build.h`,
  `include/freetype/**`), with `config/ftoption.h` and `config/ftmodule.h`
  trimmed in place.
- `src/` — only the modules enabled in `config/ftmodule.h`: `base`, `autofit`,
  `cff`, `psaux`, `psnames`, `pshinter`, `sfnt`, `smooth`, `truetype`.
- `ft2_single.c` — single-object entry point: defines `FT2_BUILD_LIBRARY` and
  `FT_MAKE_OPTION_SINGLE_OBJECT` and includes the module entry files.

`main.cpp` compiles `ft2_single.c` inside the same translation unit (C++
compiler, wrapped in `extern "C"` and warning suppression), the same way the
`stb_*_IMPLEMENTATION` blocks work. `build.bat` only adds the FreeType include
directory (`/I`) to the existing `cl` invocation.

## Configuration changes vs upstream

- Disabled: zlib, LZW, bzip2, png, harfbuzz, brotli, SVG, incremental
  interface, legacy Mac fonts, embedded rfork guessing, environment
  properties. Fonts are loaded from memory (`FT_New_Memory_Face`), no
  compressed/streaming font formats are needed.
- Enabled: `TT_CONFIG_OPTION_GPOS_KERNING` so `FT_Get_Kerning` also reads
  basic `GPOS` kerning pairs for TrueType fonts (in addition to legacy `kern`).
- License: see `LICENSE.TXT` (FreeType License / FTL, BSD-style).
