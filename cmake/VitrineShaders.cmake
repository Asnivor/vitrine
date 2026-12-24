# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# vitrine_add_shaders(<target> <shader.stage.hlsl>...)
#
# Compiles each HLSL shader at build time with SDL_shadercross into the three formats SDL_GPU can
# load - SPIR-V (Vulkan), DXIL (Direct3D 12) and MSL (Metal) - and embeds them as byte arrays in
# generated headers: shaders/<name>.<stage>.h defining <name>_<stage>_{spirv,dxil,msl}[_size].
# The stage comes from the file name: foo.vert.hlsl or foo.frag.hlsl. Entry points are `main`.
# On macOS there is no shadercross (vcpkg's DXC is for Windows and Linux): the MSL comes from shaders/msl/, and the two
# formats Metal can't load are empty. After changing a shader, build the target `vitrine_msl` on Windows or Linux and commit
# what it writes there. Each file names the hash of its HLSL, checked here.
# vcpkg installs it as a host tool under <installed>/<host triplet>/tools/sdl3-shadercross.
if(NOT APPLE)
  file(GLOB _vitrine_shadercross_dirs "${VCPKG_INSTALLED_DIR}/*/tools/sdl3-shadercross")
  find_program(VITRINE_SHADERCROSS shadercross HINTS ${_vitrine_shadercross_dirs} REQUIRED)
endif()

function(vitrine_add_shaders target)
  set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
  set(headers)
  foreach(source IN LISTS ARGN)
    get_filename_component(file_name "${source}" NAME)
    string(REGEX MATCH "^([a-z0-9_]+)\.(vert|frag)\.hlsl$" matched "${file_name}")
    if(NOT matched)
      message(FATAL_ERROR "shader ${source}: name must be <name>.vert.hlsl or <name>.frag.hlsl")
    endif()
    set(name "${CMAKE_MATCH_1}")
    set(stage "${CMAKE_MATCH_2}")
    if(stage STREQUAL "vert")
      set(stage_arg vertex)
    else()
      set(stage_arg fragment)
    endif()
    set(input "${PROJECT_SOURCE_DIR}/${source}")
    set(stem "${out_dir}/shaders/${name}.${stage}")
    set(commands)
    set(outputs)
    set(kept "${PROJECT_SOURCE_DIR}/shaders/msl/${name}.${stage}.msl")
    file(READ "${input}" text)
    string(REPLACE "\r\n" "\n" text "${text}")
    string(SHA256 hash "${text}")
    set(kept_hash)
    set(kept_file)
    if(EXISTS "${kept}")
      set(kept_file "${kept}")
      file(STRINGS "${kept}" kept_hash REGEX "^// source sha256 " LIMIT_COUNT 1)
    endif()
    if(NOT kept_hash STREQUAL "// source sha256 ${hash}")
      if(APPLE)
        message(FATAL_ERROR "${kept} is older than ${file_name}: build the target vitrine_msl on Windows or Linux")
      endif()
      message(WARNING "${kept} is older than ${file_name}: build the target vitrine_msl and commit it")
    endif()
    list(APPEND msl_commands
      COMMAND "${CMAKE_COMMAND}" -DINPUT=${stem}.msl -DSOURCE=${input} -DOUTPUT=${kept}
              -P "${PROJECT_SOURCE_DIR}/cmake/KeepMsl.cmake")
    list(APPEND msl_files "${stem}.msl")
    foreach(format spirv dxil msl)
      if(APPLE)
        set(from "${stem}.empty")
        if(format STREQUAL "msl")
          set(from "${kept}")
        endif()
        list(APPEND commands
          COMMAND "${CMAKE_COMMAND}" -E touch "${stem}.empty"
          COMMAND "${CMAKE_COMMAND}" -DINPUT=${from} -DOUTPUT=${stem}.${format}.h
                  -DSYMBOL=${name}_${stage}_${format} -P "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake")
        list(APPEND outputs "${stem}.${format}.h")
        continue()
      endif()
      if(format STREQUAL "spirv")
        set(dest SPIRV)
      elseif(format STREQUAL "dxil")
        set(dest DXIL)
      else()
        set(dest MSL)
      endif()
      list(APPEND commands
        COMMAND "${VITRINE_SHADERCROSS}" "${input}" -s HLSL -d ${dest} -t ${stage_arg} -e main -o "${stem}.${format}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${stem}.${format} -DOUTPUT=${stem}.${format}.h
                -DSYMBOL=${name}_${stage}_${format} -P "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake")
      list(APPEND outputs "${stem}.${format}" "${stem}.${format}.h")
    endforeach()
    # One header including all three formats.
    set(header "${stem}.h")
    file(WRITE "${header}.in"
      "// Generated. Do not edit.\n#pragma once\n"
      "#include \"shaders/${name}.${stage}.spirv.h\"\n"
      "#include \"shaders/${name}.${stage}.dxil.h\"\n"
      "#include \"shaders/${name}.${stage}.msl.h\"\n")
    configure_file("${header}.in" "${header}" COPYONLY)
    add_custom_command(
      OUTPUT ${outputs}
      ${commands}
      DEPENDS "${input}" ${kept_file} "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
      COMMENT "Compiling shader ${file_name}"
      VERBATIM)
    list(APPEND headers ${outputs})
  endforeach()
  if(NOT APPLE AND NOT TARGET vitrine_msl)
    add_custom_target(vitrine_msl ${msl_commands} DEPENDS ${msl_files} VERBATIM)
  endif()
  target_sources(${target} PRIVATE ${headers})
  target_include_directories(${target} PRIVATE "${out_dir}")
endfunction()
