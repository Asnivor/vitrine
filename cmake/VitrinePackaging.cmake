# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Install rules and CPack packages (plan phase 9).
#
#   Windows: a portable folder - the programs with ui/, firmware/ and the licences beside them.
#            Packaged as a ZIP.
#   Linux:   bin/ and share/vitrine/{ui,firmware}, licences in share/doc/vitrine. Packaged as a
#            .tar.gz; the same tree is an AppDir's usr/.
#
# The programs find ui/ and firmware/ beside themselves first, then in ../share/vitrine.
#
#   cmake --build --preset win-msvc-release && cpack --config build/win-msvc-release/CPackConfig.cmake
# or scripts/package.ps1 / scripts/package.sh.

include(GNUInstallDirs)

# "./ui" on Windows becomes "ui": what we want, and it quietens CMake 3.31+.
if(POLICY CMP0177)
  cmake_policy(SET CMP0177 NEW)
endif()

if(WIN32)
  set(VITRINE_INSTALL_BIN ".")
  set(VITRINE_INSTALL_DATA ".")
  set(VITRINE_INSTALL_DOC ".")
else()
  set(VITRINE_INSTALL_BIN "${CMAKE_INSTALL_BINDIR}")
  set(VITRINE_INSTALL_DATA "${CMAKE_INSTALL_DATADIR}/vitrine")
  set(VITRINE_INSTALL_DOC "${CMAKE_INSTALL_DOCDIR}")
endif()

install(TARGETS vitrine_cli RUNTIME DESTINATION "${VITRINE_INSTALL_BIN}")
if(TARGET vitrine)
  install(TARGETS vitrine RUNTIME DESTINATION "${VITRINE_INSTALL_BIN}")
  install(DIRECTORY "${PROJECT_SOURCE_DIR}/ui/" DESTINATION "${VITRINE_INSTALL_DATA}/ui")
  install(DIRECTORY "${PROJECT_SOURCE_DIR}/sounds/" DESTINATION "${VITRINE_INSTALL_DATA}/sounds")
  if(NOT WIN32)
    # the desktop's menu entry and its icon (Windows has its icon in the executable: vitrine.rc)
    install(FILES "${PROJECT_SOURCE_DIR}/branding/vitrine.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES "${PROJECT_SOURCE_DIR}/ui/vitrine-icon.png" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
            RENAME vitrine.png)
    install(FILES "${PROJECT_SOURCE_DIR}/branding/vitrine-icon.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/1024x1024/apps" RENAME vitrine.png)
  endif()
endif()
install(DIRECTORY "${PROJECT_SOURCE_DIR}/firmware/" DESTINATION "${VITRINE_INSTALL_DATA}/firmware")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD-PARTY-NOTICES.md"
        DESTINATION "${VITRINE_INSTALL_DOC}")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses/" DESTINATION "${VITRINE_INSTALL_DOC}/licenses")

# The MSVC C++ runtime (msvcp140, vcruntime140...) goes beside the programs, so the folder runs on a
# machine without the Visual C++ Redistributable. Microsoft permits this app-local copy; the UCRT
# itself is part of Windows 10 and later.
if(MSVC)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${VITRINE_INSTALL_BIN}")
  set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
  include(InstallRequiredSystemLibraries)
endif()

set(CPACK_PACKAGE_NAME "vitrine")
set(CPACK_PACKAGE_VENDOR "Vitrine contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_DIRECTORY "${PROJECT_BINARY_DIR}/packages")
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" VITRINE_PLATFORM)
set(CPACK_PACKAGE_FILE_NAME "vitrine-${PROJECT_VERSION}-${VITRINE_PLATFORM}")
set(CPACK_STRIP_FILES ON)
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
else()
  set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
