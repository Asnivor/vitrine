# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(nlohmann_json CONFIG REQUIRED)
find_package(zstd CONFIG REQUIRED)
find_package(miniz CONFIG REQUIRED)
find_package(CURL CONFIG REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(MT32Emu CONFIG REQUIRED)

add_library(vitrine_host STATIC
  artwork/artwork_service.cpp
  artwork/artwork_service.h
  audio_rate_controller.cpp
  audio_rate_controller.h
  avdump/av_dump.cpp
  avdump/av_dump.h
  avdump/avi_codec.h
  avdump/dump_settings.cpp
  avdump/dump_settings.h
  avdump/ffmpeg_tool.cpp
  avdump/ffmpeg_tool.h
  avdump/gif_writer.cpp
  avdump/image_writers.cpp
  avdump/jmd_writer.cpp
  avdump/movie_video.cpp
  avdump/movie_video.h
  avdump/nut_muxer.cpp
  avdump/nut_muxer.h
  avdump/nut_writer.cpp
  avdump/wav_file.cpp
  avdump/wav_file.h
  avdump/writers.h
  catalogue/catalogue.cpp
  catalogue/catalogue.h
  config.cpp
  config.h
  core_settings.cpp
  core_settings.h
  firmware/firmware_manager.cpp
  screen_artwork/artwork_files.cpp
  screen_artwork/artwork_files.h
  screen_artwork/artwork_pack.cpp
  screen_artwork/artwork_pack.h
  firmware/firmware_manager.h
  firmware/known_sums.cpp
  firmware/known_sums.h
  frame_digest.cpp
  frame_digest.h
  input/binding.cpp
  input/binding.h
  input/analogue.cpp
  input/analogue.h
  input/default_bindings.cpp
  input/default_bindings.h
  input/input_chain.cpp
  input/input_chain.h
  midi/roland_module.cpp
  midi/roland_module.h
  movie/input_log.cpp
  movie/input_log.h
  movie/chapters.cpp
  movie/chapters.h
  movie/movie.cpp
  movie/movie.h
  movie/movie_session.cpp
  movie/movie_session.h
  media/desk/byte_page.cpp
  media/desk/byte_page.h
  media/desk/media_desk.cpp
  media/desk/media_desk.h
  media/desk/media_desk_jobs.cpp
  media/desk/media_desk_look.cpp
  media/desk/media_desk_view.cpp
  media/desk/file_view.cpp
  media/desk/file_view.h
  media/desk/media_desk_show.cpp
  media/desk/media_desk_sound.cpp
  media/desk/open_medium.cpp
  media/desk/open_medium.h
  media/drives.cpp
  media/drives.h
  media/file_sums.cpp
  media/file_sums.h
  media/folder_job.cpp
  media/folder_job.h
  media/image_changes.cpp
  media/image_changes.h
  media/image_tool.cpp
  media/image_tool.h
  media/media_files.cpp
  media/media_files.h
  media/media_set.cpp
  media/media_set.h
  media/recent_media.cpp
  media/recent_media.h
  media/sparse_file.cpp
  media/sparse_file.h
  midi/midi_file.cpp
  midi/midi_file.h
  printer/dot_printout.cpp
  printer/dot_printout.h
  input_generator.cpp
  input_generator.h
  runner.cpp
  testrom/test_rom.cpp
  testrom/test_rom.h
  startup_screen.cpp
  startup_screen.h
  runner.h
  rewind/rewinder.cpp
  rewind/rewinder.h
  timeline/timeline.cpp
  timeline/timeline.h
  debug/debugger.cpp
  debug/debugger.h
  debug/ram_search.cpp
  debug/ram_search.h
  debug/ram_watch.cpp
  debug/ram_watch.h
  session.cpp
  session.h
  state/codec.cpp
  state/codec.h
  state/save_ram_file.cpp
  state/save_ram_file.h
  state/savestate_file.cpp
  state/savestate_file.h
  trace/trace_logger.cpp
  trace/trace_logger.h
  program/file_associations.cpp
  program/file_associations.h
  program/single_instance.cpp
  program/single_instance.h
  shelf/game_shelf.cpp
  shelf/game_shelf.h
  shelf/last_played.cpp
  shelf/last_played.h
  shelf/recognise.cpp
  shelf/recognise.h
  shelf/start_game.cpp
  shelf/start_game.h
  shelf/vic20_memory.cpp
  shelf/vic20_memory.h
  typing/ace_tapes.cpp
  typing/ace_tapes.h
  typing/apple2_tapes.cpp
  typing/apple2_tapes.h
  typing/loading.cpp
  typing/risc_os_desktop.cpp
  typing/risc_os_desktop.h
  typing/st_desktop.cpp
  typing/loading.h
  typing/typist.cpp
  typing/typist.h
  video/beam.cpp
  video/beam.h
  video/film_look.cpp
  video/film_look.h
  video/picture_crop.cpp
  video/picture_crop.h)
add_library(vitrine::host ALIAS vitrine_host)

target_link_libraries(vitrine_host
  PUBLIC vitrine::emu vitrine::media
  PRIVATE CURL::libcurl MT32Emu::mt32emu nlohmann_json::nlohmann_json $<IF:$<TARGET_EXISTS:zstd::libzstd_shared>,zstd::libzstd_shared,zstd::libzstd_static> miniz::miniz
    $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>)
if(WIN32)
  target_sources(vitrine_host PRIVATE avdump/avi_writer.cpp)
  target_link_libraries(vitrine_host PRIVATE vfw32)
endif()

# Development builds find the bundled firmware/ in the source tree (see default_bundled_firmware_dir()).
target_compile_definitions(vitrine_host PRIVATE VITRINE_SOURCE_FIRMWARE_DIR="${PROJECT_SOURCE_DIR}/firmware")

vitrine_target_defaults(vitrine_host)
