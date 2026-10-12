# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(unofficial-lua CONFIG REQUIRED)
find_package(sol2 CONFIG REQUIRED)
find_package(asio CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(vitrine_automation STATIC
  api.cpp
  api.h
  lua/lua_host.cpp
  lua/lua_host.h
  remote/dispatch.cpp
  remote/dispatch.h
  remote/server.cpp
  remote/server.h)
add_library(vitrine::automation ALIAS vitrine_automation)

target_link_libraries(vitrine_automation
  PUBLIC vitrine::host
  PRIVATE lua sol2::sol2 asio::asio nlohmann_json::nlohmann_json)
if(WIN32)
  target_compile_definitions(vitrine_automation PRIVATE _WIN32_WINNT=0x0A00)  # Asio: Windows 10
endif()

vitrine_target_defaults(vitrine_automation)
