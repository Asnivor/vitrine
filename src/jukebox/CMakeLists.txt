# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# The jukebox (docs/jukebox.md): music files and the tracks in them, playing and rendering them, and
# ripping music from machines' media. No UI: the frontend and the CLI drive it.
add_library(vitrine_jukebox STATIC
  player.cpp
  player.h
  playlist.cpp
  playlist.h
  rip/ay_ripper.cpp
  rip/ay_ripper.h
  rip/rip.cpp
  rip/rip.h
  rip/sid_ripper.cpp
  rip/sid_ripper.h
  rip/vgm_recorder.cpp
  rip/vgm_recorder.h
  song_lengths.cpp
  song_lengths.h
  track.cpp
  track.h)
add_library(vitrine::jukebox ALIAS vitrine_jukebox)
target_link_libraries(vitrine_jukebox PUBLIC vitrine::host vitrine::emu PRIVATE vitrine::cores)
vitrine_target_defaults(vitrine_jukebox)
