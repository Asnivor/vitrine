# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(nlohmann_json CONFIG REQUIRED)

add_library(vitrine_emu STATIC
  controller.cpp
  controller.h
  core.h
  midi_module.cpp
  midi_module.h
  services.h
  settings.cpp
  settings.h
  state_archive.cpp
  state_archive.h
  types.h)
add_library(vitrine::emu ALIAS vitrine_emu)

target_link_libraries(vitrine_emu
  PUBLIC vitrine::common
  PRIVATE nlohmann_json::nlohmann_json)

vitrine_target_defaults(vitrine_emu)
