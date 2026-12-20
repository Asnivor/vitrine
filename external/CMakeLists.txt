# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Vendored third-party code. Never apply vitrine_target_defaults() here.

if(VITRINE_BUILD_GUI)
  find_package(SDL3 CONFIG REQUIRED)
  find_package(SDL3_image CONFIG REQUIRED)
  find_package(RmlUi CONFIG REQUIRED)

  # RmlUi's SDL3 platform layer and SDL_GPU renderer (MIT, RmlUi 6.3 Backends/).
  add_library(vitrine_rmlui_sdl_gpu STATIC
    rmlui_sdl_gpu/RmlUi_Platform_SDL.cpp
    rmlui_sdl_gpu/RmlUi_Platform_SDL.h
    rmlui_sdl_gpu/RmlUi_Renderer_SDL_GPU.cpp
    rmlui_sdl_gpu/RmlUi_Renderer_SDL_GPU.h)
  # SYSTEM: third-party headers must not trip Vitrine's own warning flags.
  target_include_directories(vitrine_rmlui_sdl_gpu SYSTEM PUBLIC rmlui_sdl_gpu)
  target_compile_definitions(vitrine_rmlui_sdl_gpu PUBLIC RMLUI_SDL_VERSION_MAJOR=3)
  target_link_libraries(vitrine_rmlui_sdl_gpu PUBLIC RmlUi::RmlUi SDL3::SDL3 PRIVATE SDL3_image::SDL3_image)
endif()

# Aaron Giles' OPN family, built with upstream sources unchanged.
add_library(ymfm STATIC ymfm/ymfm_opn.cpp ymfm/ymfm_adpcm.cpp ymfm/ymfm_ssg.cpp)
target_include_directories(ymfm SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/ymfm")

# Simon Howard's lhasa 0.4.0 LHA/LZH decompressor (lib/ only), built with upstream sources unchanged. The Amiga core
# unpacks WHDLoad packs with it, in memory.
file(GLOB VITRINE_LHASA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lhasa/*.c")
# These are #included by other sources, not compiled on their own.
list(FILTER VITRINE_LHASA_SOURCES EXCLUDE REGEX "/(bit_stream_reader|lh_new_decoder|pma_common|tree_decode)\\.c$")
add_library(lhasa STATIC ${VITRINE_LHASA_SOURCES})
target_include_directories(lhasa SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/lhasa/public")
if(MSVC)
  target_compile_options(lhasa PRIVATE /w)
  target_compile_definitions(lhasa PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(lhasa PRIVATE -w)
endif()
