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
endif()
install(DIRECTORY "${PROJECT_SOURCE_DIR}/firmware/" DESTINATION "${VITRINE_INSTALL_DATA}/firmware")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD-PARTY-NOTICES.md"
        DESTINATION "${VITRINE_INSTALL_DOC}")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses/" DESTINATION "${VITRINE_INSTALL_DOC}/licenses")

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
