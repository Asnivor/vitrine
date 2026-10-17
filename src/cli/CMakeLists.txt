# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

add_executable(vitrine_cli main.cpp $<$<PLATFORM_ID:Windows>:vitrine.rc>)
set_target_properties(vitrine_cli PROPERTIES OUTPUT_NAME vitrine-cli)
target_link_libraries(vitrine_cli PRIVATE vitrine::automation vitrine::cores vitrine::jukebox)
vitrine_target_defaults(vitrine_cli)
