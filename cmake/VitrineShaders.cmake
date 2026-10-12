# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# vitrine_add_shaders(<target> <shader.stage.hlsl>...)
#
# Compiles each HLSL shader at build time with SDL_shadercross into the three formats SDL_GPU can
# load - SPIR-V (Vulkan), DXIL (Direct3D 12) and MSL (Metal) - and embeds them as byte arrays in
# generated headers: shaders/<name>.<stage>.h defining <name>_<stage>_{spirv,dxil,msl}[_size].
# The stage comes from the file name: foo.vert.hlsl or foo.frag.hlsl. Entry points are `main`.
# vcpkg installs it as a host tool under <installed>/<host triplet>/tools/sdl3-shadercross.
file(GLOB _vitrine_shadercross_dirs "${VCPKG_INSTALLED_DIR}/*/tools/sdl3-shadercross")
find_program(VITRINE_SHADERCROSS shadercross HINTS ${_vitrine_shadercross_dirs} REQUIRED)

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
    foreach(format spirv dxil msl)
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
      DEPENDS "${input}" "${PROJECT_SOURCE_DIR}/cmake/EmbedBinary.cmake"
      COMMENT "Compiling shader ${file_name}"
      VERBATIM)
    list(APPEND headers ${outputs})
  endforeach()
  target_sources(${target} PRIVATE ${headers})
  target_include_directories(${target} PRIVATE "${out_dir}")
endfunction()
