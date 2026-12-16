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
