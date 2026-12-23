# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# The media tool's window (docs/media-library.md), over host::MediaDesk: Vitrine's and vitrine-media's.
find_package(SDL3 CONFIG REQUIRED)

add_library(vitrine_mediaui STATIC
  desk_dialogs.cpp
  desk_dialogs.h
  file_dialogs.cpp
  file_dialogs.h
  key_names.cpp
  key_names.h
  media_tool.cpp
  media_tool.h)
add_library(vitrine::mediaui ALIAS vitrine_mediaui)
target_link_libraries(vitrine_mediaui PUBLIC vitrine::host SDL3::SDL3 PRIVATE vitrine_rmlui_sdl_gpu)
vitrine_target_defaults(vitrine_mediaui)
