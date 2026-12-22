# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

include(VitrineShaders)

# The machine's picture on its monitor, drawn to a window or off the screen: the GUI's, and vitrine-cli's for filming a
# recording again (docs/re-shoot.md).
add_library(vitrine_picture STATIC
  bezel.h
  filmed_picture.cpp
  filmed_picture.h
  fit.h
  monitors.cpp
  monitors.h
  presenter.cpp
  presenter.h)
add_library(vitrine::picture ALIAS vitrine_picture)
target_link_libraries(vitrine_picture PUBLIC vitrine::host SDL3::SDL3 PRIVATE vitrine_rmlui_sdl_gpu)
vitrine_add_shaders(vitrine_picture
  shaders/quad.vert.hlsl
  shaders/sharp_bilinear.frag.hlsl
  shaders/blur.frag.hlsl
  shaders/beam.frag.hlsl
  shaders/crt.frag.hlsl
  shaders/bezel.frag.hlsl)
# Development builds read ui/ straight from the source tree (see find_ui_dir()).
target_compile_definitions(vitrine_picture PRIVATE VITRINE_SOURCE_UI_DIR="${PROJECT_SOURCE_DIR}/ui")
vitrine_target_defaults(vitrine_picture)

add_executable(vitrine
  $<$<PLATFORM_ID:Windows>:vitrine.rc>
  app.cpp
  app.h
  audio_output.cpp
  audio_output.h
  debug/debug_tools.cpp
  drive_sounds.cpp
  emulation_thread.cpp
  drive_sounds.h
  debug/debug_tools.h
  file_dialogs.cpp
  file_dialogs.h
  cassette.h
  host_input_sdl.cpp
  host_input_sdl.h
  hotkeys.cpp
  hotkeys.h
  key_presser.h
  main.cpp
  media_screen.cpp
  picture_viewer.cpp
  cartridge_panel.cpp
  cartridge_panel.h
  disk_panel.cpp
  disk_panel.h
  app_jukebox.cpp
  app_media_tool.cpp
  app_reshoot.cpp
  app_shelf.cpp
  app_timeline.cpp
  music_browser.cpp
  music_browser.h
  now_playing.cpp
  now_playing.h
  tape_disk_tool.cpp
  tape_disk_tool.h
  tape_panel.cpp
  tape_panel.h
  timeline_strip.cpp
  timeline_strip.h
  picture_viewer.h
  viewer_frame.cpp
  viewer_frame.h
  window_chrome.cpp
  window_chrome.h
  window_layout.cpp
  window_layout.h
  media_screen.h
  media_tool.cpp
  media_tool.h
  reshoot_tool.cpp
  reshoot_tool.h
  settings_screen.cpp
  settings_screen.h
  startup_screens.cpp
  startup_screens.h
  states_screen.cpp
  states_screen.h
  ui.cpp
  ui.h)

target_link_libraries(vitrine PRIVATE
  vitrine::automation
  vitrine::cores
  vitrine::jukebox
  vitrine::picture
  vitrine_rmlui_sdl_gpu
  SDL3::SDL3
  SDL3_image::SDL3_image
  imgui::imgui)
if(WIN32)
  target_link_libraries(vitrine PRIVATE dwmapi)  # the title bar's colours (window_chrome.cpp)
endif()

# Development builds read sounds/ straight from the source tree.
target_compile_definitions(vitrine PRIVATE VITRINE_SOURCE_SOUNDS_DIR="${PROJECT_SOURCE_DIR}/sounds")

vitrine_target_defaults(vitrine)
