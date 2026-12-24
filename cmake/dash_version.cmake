# One version number for every build, read from the VERSION file at the project root (MAJOR.MINOR.PATCH). Including this
# sets DASH_VERSION and writes generated/version.h into the current binary directory.
set(DASH_VERSION_FILE ${CMAKE_CURRENT_LIST_DIR}/../VERSION)
file(READ ${DASH_VERSION_FILE} DASH_VERSION)
string(STRIP "${DASH_VERSION}" DASH_VERSION)
if(NOT DASH_VERSION MATCHES "^([0-9]+)\.([0-9]+)\.([0-9]+)$")
  message(FATAL_ERROR "VERSION must read MAJOR.MINOR.PATCH, found '${DASH_VERSION}'")
endif()
set(DASH_VERSION_MAJOR ${CMAKE_MATCH_1})
set(DASH_VERSION_MINOR ${CMAKE_MATCH_2})
set(DASH_VERSION_PATCH ${CMAKE_MATCH_3})
# Optional text for a dev or hotfix build, for example -DDASH_VERSION_SUFFIX=-dev. Empty for a normal build.
set(DASH_VERSION_SUFFIX "" CACHE STRING "Text appended to the version, for example -dev or -fix1")
if(NOT DASH_VERSION_SUFFIX MATCHES "^([-+][0-9A-Za-z.]+)?$")
  message(FATAL_ERROR "DASH_VERSION_SUFFIX must start with - or + and use letters, digits and dots, found '${DASH_VERSION_SUFFIX}'")
endif()
set(DASH_VERSION "${DASH_VERSION}${DASH_VERSION_SUFFIX}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DASH_VERSION_FILE})
configure_file(${CMAKE_CURRENT_LIST_DIR}/../core/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)
