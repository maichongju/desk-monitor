cmake_minimum_required(VERSION 3.21)
project(dash_simulator C)

# C23 (gnu23), same dialect as the ESP-IDF 6.x default, so sim and firmware agree.
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # editor IntelliSense reads build/simulator/compile_commands.json

cmake_path(GET CMAKE_CURRENT_SOURCE_DIR PARENT_PATH REPO_ROOT)

# Pinned LVGL release (same version the firmware will use).
set(DASH_LVGL_TAG "v9.6.0" CACHE STRING "LVGL release tag")

# The simulator never ships, so it is always a developer build (performance statistics and the top bar readout).
# The firmware release build leaves this OFF; -DDASH_DEV_BUILD=OFF shows the release layout here.
option(DASH_DEV_BUILD "Developer build: performance statistics and the top bar readout" ON)

option(DASH_BUILD_SIM "Build the SDL simulator (OFF = only the unit tests, no SDL/LVGL)" ON)

if(NOT DASH_BUILD_SIM)
  enable_testing()
  add_subdirectory(${REPO_ROOT}/core core)
  add_subdirectory(${REPO_ROOT}/platform/sim platform_sim)
  return()
endif()

find_package(SDL2 REQUIRED)

include(FetchContent)
set(LV_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE STRING "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lvgl
  GIT_REPOSITORY https://github.com/lvgl/lvgl.git
  GIT_TAG        ${DASH_LVGL_TAG}
  GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(lvgl)

# LVGL SDL driver needs SDL2 headers and library.
target_link_libraries(lvgl PUBLIC SDL2::SDL2)

enable_testing()
add_subdirectory(${REPO_ROOT}/core core)
add_subdirectory(${REPO_ROOT}/platform/sim platform_sim)

# The mock PC agent stands in for the Windows agent behind hal_pclink_t.
add_library(sim_agent STATIC mock_agent.c)
target_include_directories(sim_agent PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sim_agent PUBLIC dash_core)

file(GLOB DASH_ASSET_SOURCES CONFIGURE_DEPENDS ${REPO_ROOT}/ui/assets/*.c)
add_library(dash_ui STATIC ${REPO_ROOT}/ui/shell.c ${REPO_ROOT}/ui/pages.c ${REPO_ROOT}/ui/title_bar.c ${REPO_ROOT}/ui/menu.c ${REPO_ROOT}/ui/cover.c ${REPO_ROOT}/ui/home_page.c ${REPO_ROOT}/ui/home_pc.c ${REPO_ROOT}/ui/home_lists.c ${REPO_ROOT}/ui/home_activity.c ${REPO_ROOT}/ui/weather_page.c ${REPO_ROOT}/ui/weather_chart.c ${REPO_ROOT}/ui/weather_side.c ${REPO_ROOT}/ui/stocks_page.c ${REPO_ROOT}/ui/stocks_detail.c ${REPO_ROOT}/ui/stocks_list.c ${REPO_ROOT}/ui/stock_line.c ${REPO_ROOT}/ui/stock_edit_screen.c ${REPO_ROOT}/ui/flights_page.c ${REPO_ROOT}/ui/flights_radar.c ${REPO_ROOT}/ui/flights_list.c ${REPO_ROOT}/ui/printer_page.c ${REPO_ROOT}/ui/printer_blocks.c ${REPO_ROOT}/ui/printer_picture.c ${REPO_ROOT}/ui/printer_print.c ${REPO_ROOT}/ui/printer_filament.c ${REPO_ROOT}/ui/printer_temperatures.c ${REPO_ROOT}/ui/printer_warnings.c ${REPO_ROOT}/ui/printer_setup_screen.c ${REPO_ROOT}/ui/settings_pc.c ${REPO_ROOT}/ui/settings_printer.c ${REPO_ROOT}/ui/settings_wifi.c ${REPO_ROOT}/ui/settings_panes.c ${REPO_ROOT}/ui/settings_pages.c ${REPO_ROOT}/ui/settings_city_screen.c ${REPO_ROOT}/ui/settings_wifi_screen.c ${REPO_ROOT}/ui/settings_range_screen.c ${REPO_ROOT}/ui/settings_time_screen.c ${REPO_ROOT}/ui/drum.c ${REPO_ROOT}/ui/text_field.c ${REPO_ROOT}/ui/code_steps.c ${REPO_ROOT}/ui/system_page.c ${REPO_ROOT}/ui/stock_add_screen.c ${REPO_ROOT}/ui/settings_page.c ${REPO_ROOT}/ui/keyboard.c
            ${REPO_ROOT}/ui/weather_picture.c ${REPO_ROOT}/ui/overlay.c ${REPO_ROOT}/ui/block.c ${REPO_ROOT}/ui/chart.c ${REPO_ROOT}/ui/ring.c
            ${REPO_ROOT}/ui/text.c ${REPO_ROOT}/ui/controls.c ${REPO_ROOT}/ui/state_view.c ${DASH_ASSET_SOURCES})
target_include_directories(dash_ui PUBLIC ${REPO_ROOT}/ui ${REPO_ROOT}/ui/assets)
target_link_libraries(dash_ui PUBLIC dash_core lvgl)

# The web page (web/index.html) is compiled into the simulator as bytes, so it runs from any folder.
# The board stores the same file gzipped in its flash data partition.
set(DASH_WEB_PAGE ${REPO_ROOT}/web/index.html)
file(READ ${DASH_WEB_PAGE} DASH_WEB_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," DASH_WEB_BYTES "${DASH_WEB_HEX}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/web_page.c.tmp
     "const unsigned char web_page[] = {${DASH_WEB_BYTES}0};
const unsigned long web_page_len = sizeof web_page - 1;
")
file(COPY_FILE ${CMAKE_CURRENT_BINARY_DIR}/web_page.c.tmp ${CMAKE_CURRENT_BINARY_DIR}/web_page.c ONLY_IF_DIFFERENT)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DASH_WEB_PAGE})

# The printer setup page (web/printer-setup.html): its own page, served only for the setup window.
set(DASH_PRINTER_PAGE ${REPO_ROOT}/web/printer-setup.html)
file(READ ${DASH_PRINTER_PAGE} DASH_PRINTER_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," DASH_PRINTER_BYTES "${DASH_PRINTER_HEX}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/printer_page.c.tmp
     "const unsigned char printer_setup_page[] = {${DASH_PRINTER_BYTES}0};
const unsigned long printer_setup_page_len = sizeof printer_setup_page - 1;
")
file(COPY_FILE ${CMAKE_CURRENT_BINARY_DIR}/printer_page.c.tmp ${CMAKE_CURRENT_BINARY_DIR}/printer_page.c ONLY_IF_DIFFERENT)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${DASH_PRINTER_PAGE})

add_executable(dash_sim main.c parts_screen.c sim_panel.c weather_presets.c stocks_presets.c flights_presets.c printer_presets.c ${CMAKE_CURRENT_BINARY_DIR}/web_page.c ${CMAKE_CURRENT_BINARY_DIR}/printer_page.c)
target_link_libraries(dash_sim PRIVATE dash_ui dash_hal_sim dash_hal_sim_http sim_agent)
target_compile_definitions(dash_sim PRIVATE SDL_MAIN_HANDLED)

if(WIN32)
  # Copy the DLLs next to the exe so it also starts from Explorer / PowerShell.
  get_filename_component(DASH_COMPILER_DIR ${CMAKE_C_COMPILER} DIRECTORY)
  target_link_options(dash_sim PRIVATE -static-libgcc)
  add_custom_command(TARGET dash_sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:dash_sim> -DDEST=$<TARGET_FILE_DIR:dash_sim>
            -DSEARCH=${DASH_COMPILER_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/copy_dlls.cmake)
endif()
