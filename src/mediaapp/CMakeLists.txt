# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# vitrine-media: the media tool as a program of its own (docs/vitrine-media.md), without the emulator.
find_package(SDL3 CONFIG REQUIRED)

add_executable(vitrine_media_app
  $<$<PLATFORM_ID:Windows>:vitrine_media.rc>
  main.cpp
  media_app.cpp
  media_app.h)
set_target_properties(vitrine_media_app PROPERTIES OUTPUT_NAME vitrine-media WIN32_EXECUTABLE ON)
target_link_libraries(vitrine_media_app PRIVATE vitrine::window vitrine_rmlui_sdl_gpu SDL3::SDL3)
vitrine_target_defaults(vitrine_media_app)
