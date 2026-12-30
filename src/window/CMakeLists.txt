# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# What the windows of Vitrine and vitrine-media share: finding the programs' files, the UI's fonts, the title bar, the
# system's file dialogs, and the media tool's window (docs/media-library.md) over host::MediaDesk.
find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)

add_library(vitrine_window STATIC
  about_window.cpp
  about_window.h
  desk_dialogs.cpp
  desk_dialogs.h
  file_dialogs.cpp
  file_dialogs.h
  key_names.cpp
  key_names.h
  media_tool.cpp
  media_tool.h
  program_files.cpp
  program_files.h
  sound_player.cpp
  sound_player.h
  ui_fonts.cpp
  ui_fonts.h
  window_chrome.cpp
  window_chrome.h)
add_library(vitrine::window ALIAS vitrine_window)
target_link_libraries(vitrine_window PUBLIC vitrine::host SDL3::SDL3
  PRIVATE vitrine_rmlui_sdl_gpu SDL3_image::SDL3_image)
if(WIN32)
  target_link_libraries(vitrine_window PRIVATE dwmapi)  # the title bar's colours (window_chrome.cpp)
endif()
# Development builds read ui/ straight from the source tree (see find_ui_dir()).
target_compile_definitions(vitrine_window PRIVATE VITRINE_SOURCE_UI_DIR="${PROJECT_SOURCE_DIR}/ui")
vitrine_target_defaults(vitrine_window)
