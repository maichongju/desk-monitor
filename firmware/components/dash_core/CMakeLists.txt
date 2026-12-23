# core/ as an ESP-IDF component: the same files the simulator and the tests compile.
set(REPO ${CMAKE_CURRENT_LIST_DIR}/../../..)
include(${REPO}/core/sources.cmake)
if(NOT CMAKE_SCRIPT_MODE_FILE)
  include(${REPO}/cmake/dash_version.cmake)   # writes generated/version.h
endif()
idf_component_register(SRCS ${DASH_CORE_SOURCES} ${REPO}/core/system/telemetry.c
                       INCLUDE_DIRS ${REPO}/core ${REPO}/platform ${CMAKE_CURRENT_BINARY_DIR}/generated)
if(NOT CMAKE_SCRIPT_MODE_FILE)
  # A new net status must be handled wherever the status is switched on: no default branches there.
  set_source_files_properties(${REPO}/core/base/net_status.c ${REPO}/core/base/scheduler.c PROPERTIES COMPILE_OPTIONS "-Wswitch-enum")
endif()
# Text that does not fit its buffer is cut on purpose.
if(NOT CMAKE_SCRIPT_MODE_FILE)
  target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
endif()
