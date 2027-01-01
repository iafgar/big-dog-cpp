# FreeType (vendored, trimmed)

FreeType 2.13.3, vendored so there is no external dependency and no build
system beyond `build.bat` (`cl` directly on the sources).

## What is included

- `include/` — public + internal headers (`include/ft2build.h`,
  `include/freetype/**`), with `config/ftoption.h` and `config/ftmodule.h`
  trimmed in place.
- `src/` — only the modules enabled in `config/ftmodule.h`: `base`, `autofit`,
  `cff`, `psaux`, `psnames`, `pshinter`, `sfnt`, `smooth`, `truetype`.
- `ft2_single.c` — single-object entry point: defines `FT2_BUILD_LIBRARY` and
  `FT_MAKE_OPTION_SINGLE_OBJECT`, includes the module entry files and wraps
  them in warning suppression (the build uses `/W4`).

`build.bat` compiles `ft2_single.c` as its own C translation unit in the same
`cl` invocation as the app TU (`/MP` builds both in parallel) and links the
resulting object into the executable. It is the one vendored dependency
outside the unity build because it is the most expensive one to compile.
`font.h` includes `FT_FREETYPE_H`, `FT_MODULE_H` and `FT_ADVANCES_H` (the
latter two are not pulled in by `FT_FREETYPE_H` but declare `FT_New_Library`
and `FT_Get_Advance`). Sources that do not use `font.h` can set
`APP_FREETYPE=no` to skip this TU (see `test.bat`).

## Configuration changes vs upstream

- Disabled: zlib, LZW, bzip2, png, harfbuzz, brotli, SVG, incremental
  interface, legacy Mac fonts, embedded rfork guessing, environment
  properties. Fonts are loaded from memory (`FT_New_Memory_Face`), no
  compressed/streaming font formats are needed.
- Enabled: `TT_CONFIG_OPTION_GPOS_KERNING` so `FT_Get_Kerning` also reads
  basic `GPOS` kerning pairs for TrueType fonts (in addition to legacy `kern`).
- License: see `LICENSE.TXT` (FreeType License / FTL, BSD-style).
