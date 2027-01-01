// Standalone FreeType translation unit. build.bat compiles this file as C
// alongside the app TU (/MP) and links the result; it is not part of the unity
// build. FT_MAKE_OPTION_SINGLE_OBJECT merges the enabled modules into one
// object.

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define FT2_BUILD_LIBRARY
#define FT_MAKE_OPTION_SINGLE_OBJECT
#include "src/base/ftsystem.c"
#include "src/base/ftinit.c"
#include "src/base/ftdebug.c"
#include "src/base/ftbase.c"
#include "src/base/ftbbox.c"
#include "src/base/ftbitmap.c"
#include "src/base/ftfstype.c"
#include "src/base/ftgasp.c"
#include "src/base/ftglyph.c"
#include "src/base/ftmm.c"
#include "src/base/ftstroke.c"
#include "src/base/ftsynth.c"
#include "src/autofit/autofit.c"
#include "src/truetype/truetype.c"
#include "src/cff/cff.c"
#include "src/sfnt/sfnt.c"
#include "src/psaux/psaux.c"
#include "src/psnames/psnames.c"
#include "src/pshinter/pshinter.c"
#include "src/smooth/smooth.c"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
