# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Each component lives in src/<component>/ with headers next to their sources.
# Includes are rooted at src/, e.g. #include "common/rational.h".

add_subdirectory(common)
add_subdirectory(emu)
add_subdirectory(devices)
set(VITRINE_DEVICE_TESTS ${VITRINE_DEVICE_TESTS} PARENT_SCOPE)
add_subdirectory(media)
add_subdirectory(cores)
add_subdirectory(host)
add_subdirectory(jukebox)
add_subdirectory(automation)
add_subdirectory(cli)
if(VITRINE_BUILD_GUI)
  add_subdirectory(window)
  add_subdirectory(frontend)
  add_subdirectory(mediaapp)
endif()
