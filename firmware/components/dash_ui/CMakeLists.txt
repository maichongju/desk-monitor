# ui/ and its assets as an ESP-IDF component: the same files the simulator compiles.
set(REPO ${CMAKE_CURRENT_LIST_DIR}/../../..)
include(${REPO}/ui/sources.cmake)
idf_component_register(SRCS ${DASH_UI_SOURCES} INCLUDE_DIRS ${REPO}/ui ${REPO}/ui/assets REQUIRES dash_core lvgl
                       LDFRAGMENTS linker.lf
                       PRIV_REQUIRES esp_driver_ppa esp_mm)   # LVGL's private header, which some parts include, pulls in the driver's
# Text that does not fit its buffer is cut on purpose.
if(NOT CMAKE_SCRIPT_MODE_FILE)
  target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
endif()
