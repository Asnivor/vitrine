# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# The version as the programs show it (docs/releases.md), written into OUT at every build, and only when it has changed:
#   0.1.0                       a release: the environment has VITRINE_RELEASE=1 (release.yml)
#   0.1.0-dev.2611+563e707dc    any other build: how many commits led to it, and the last of them
# Run as: cmake -DVERSION=0.1.0 -DSOURCE=<repository> -DOUT=<header> -P VitrineBuildVersion.cmake

set(full "${VERSION}")
if(NOT "$ENV{VITRINE_RELEASE}" STREQUAL "1")
  string(APPEND full "-dev")
  find_program(GIT NAMES git)
  if(GIT)
    execute_process(COMMAND "${GIT}" rev-list --count HEAD WORKING_DIRECTORY "${SOURCE}"
      OUTPUT_VARIABLE count RESULT_VARIABLE no_count OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND "${GIT}" rev-parse --short=9 HEAD WORKING_DIRECTORY "${SOURCE}"
      OUTPUT_VARIABLE commit RESULT_VARIABLE no_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(no_count EQUAL 0 AND no_commit EQUAL 0)
      string(APPEND full ".${count}+${commit}")
    endif()
  endif()
endif()
file(CONFIGURE OUTPUT "${OUT}" CONTENT "// Written at each build. Do not edit.\n#define VITRINE_FULL_VERSION \"@full@\"\n" @ONLY)
