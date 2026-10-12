# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

add_library(vitrine_testcore STATIC
  testcore/testcore.cpp
  testcore/testcore.h)
target_link_libraries(vitrine_testcore PUBLIC vitrine::emu)
vitrine_target_defaults(vitrine_testcore)

# All compiled-in cores, behind one registry.
add_library(vitrine_cores STATIC
  registry.cpp
  registry.h)
add_library(vitrine::cores ALIAS vitrine_cores)
target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_testcore)
vitrine_target_defaults(vitrine_cores)
