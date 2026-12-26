#pragma once

// Single-object FreeType implementation for the unity build. Include this once
// (main.cpp) after defining nothing special; font.h only needs the headers.
// Keeps the cl invocation unchanged (same TU, extern "C" linkage), like the
// STB_*_IMPLEMENTATION blocks.

#if defined(__cplusplus)
extern "C" {
#endif

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#ifdef interface
#undef interface
#endif

#include "ft2_single.c"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#if defined(__cplusplus)
}
#endif
