# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(nlohmann_json CONFIG REQUIRED)
add_executable(vitrine_cli main.cpp media_command.cpp media_command.h media_edit_command.cpp
  media_edit_command.h media_job_command.cpp media_job_command.h media_look_command.cpp media_look_command.h
  $<$<PLATFORM_ID:Windows>:vitrine.rc>)
set_target_properties(vitrine_cli PROPERTIES OUTPUT_NAME vitrine-cli)
target_link_libraries(vitrine_cli PRIVATE vitrine::automation vitrine::cores vitrine::jukebox vitrine::media
  nlohmann_json::nlohmann_json)
if(VITRINE_BUILD_GUI)
  target_link_libraries(vitrine_cli PRIVATE vitrine::picture)  # --film
  target_compile_definitions(vitrine_cli PRIVATE VITRINE_CLI_FILM=1)
endif()
vitrine_target_defaults(vitrine_cli)
