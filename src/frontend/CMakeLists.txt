# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

include(VitrineShaders)

add_executable(vitrine
  $<$<PLATFORM_ID:Windows>:vitrine.rc>
  app.cpp
  app.h
  audio_output.cpp
  audio_output.h
  debug/debug_tools.cpp
  bezel.h
  drive_sounds.cpp
  emulation_thread.cpp
  drive_sounds.h
  debug/debug_tools.h
  file_dialogs.cpp
  file_dialogs.h
  cassette.h
  fit.h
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
  presenter.cpp
  presenter.h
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
  vitrine_rmlui_sdl_gpu
  SDL3::SDL3
  SDL3_image::SDL3_image
  imgui::imgui)
if(WIN32)
  target_link_libraries(vitrine PRIVATE dwmapi)  # the title bar's colours (window_chrome.cpp)
endif()

vitrine_add_shaders(vitrine
  shaders/quad.vert.hlsl
  shaders/sharp_bilinear.frag.hlsl
  shaders/blur.frag.hlsl
  shaders/crt.frag.hlsl
  shaders/bezel.frag.hlsl)

# Development builds read ui/ straight from the source tree (see find_ui_dir()).
target_compile_definitions(vitrine PRIVATE VITRINE_SOURCE_UI_DIR="${PROJECT_SOURCE_DIR}/ui"
                                           VITRINE_SOURCE_SOUNDS_DIR="${PROJECT_SOURCE_DIR}/sounds")

vitrine_target_defaults(vitrine)
