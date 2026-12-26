#pragma once

// Framework umbrella: dependency implementations + all framework modules in
// dependency order. The host entry point lives in fw_host.h.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef D3D11_NO_HELPERS
#define D3D11_NO_HELPERS
#endif

#include "base.h"
#include "platform.h"
#include "telemetry.h"

// FreeType, single-object implementation inside this translation unit.
#include "deps/freetype/ft_impl.h"

#define STB_IMAGE_IMPLEMENTATION
#include "deps/stb/stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "deps/stb/stb_image_write.h"
#undef STB_IMAGE_WRITE_IMPLEMENTATION

#include "image.h"
#include "audio.h"
#include "font.h"
#include "render2d.h"
#include "ui.h"
#include "ui_legacy.h"
#include "icons.h"
#include "render_d3d11.h"
#include "audio_xaudio2.h"
#include "ui_theme.h"
#include "ui_form.h"
#include "ui_select.h"
#include "ui_tabs.h"
#include "ui_view2d.h"
#include "ui_toast.h"
#include "ui_modal.h"
#include "ui_image_crop.h"
#include "ui_tree.h"
#include "host.h"
