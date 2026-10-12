# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(nlohmann_json CONFIG REQUIRED)

add_library(vitrine_host STATIC
  audio_rate_controller.cpp
  audio_rate_controller.h
  config.cpp
  config.h
  frame_digest.cpp
  frame_digest.h
  input/binding.cpp
  input/binding.h
  input/input_chain.cpp
  input/input_chain.h
  input_generator.cpp
  input_generator.h
  runner.cpp
  runner.h
  session.cpp
  session.h)
add_library(vitrine::host ALIAS vitrine_host)

target_link_libraries(vitrine_host
  PUBLIC vitrine::emu
  PRIVATE nlohmann_json::nlohmann_json)

vitrine_target_defaults(vitrine_host)
