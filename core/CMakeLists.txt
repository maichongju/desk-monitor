# Portable core logic. No LVGL, no platform headers except platform/hal.h.

# One version number for every build, read from the VERSION file at the project root (MAJOR.MINOR.PATCH).
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION DASH_VERSION)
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
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION)
configure_file(version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)
add_library(telemetry STATIC system/telemetry.c)
target_include_directories(telemetry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  target_link_libraries(telemetry PUBLIC m)
endif()

add_library(dash_core STATIC base/rec.c base/store.c base/net_status.c base/scheduler.c settings.c clockfmt.c home_rows.c home_text.c bedside.c focus.c base/logger.c
            base/json.c base/sha256.c system/pairing.c system/pclink.c system/sysview.c weather/weather.c weather/weather_draw.c weather/openmeteo.c weather/weather_view.c weather/weather_fetch.c place/ipgeo.c place/geocode.c place/place.c place/city_search.c stocks/stocks.c stocks/yahoo.c stocks/stocks_fetch.c stocks/stock_search.c stocks/stock_view.c stocks/stock_edit.c flights/flights.c flights/adsblol.c flights/adsbdb.c flights/flights_fetch.c flights/flights_map.c flights/png_tile.c printer/printer.c printer/hms.c printer/hms_table.c printer/bambu_report.c printer/printer_creds.c printer/printer_setup.c printer/printer_setup_api.c printer/plate_pic.c printer/mqtt.c printer/printer_link.c wifi.c manual_clock.c settings_api.c webapi.c)
target_include_directories(dash_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../platform
                           ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(dash_core PUBLIC telemetry)
# A new net status must be handled wherever the status is switched on: no default branches there.
if(NOT MSVC)
  set_source_files_properties(base/net_status.c base/scheduler.c PROPERTIES COMPILE_OPTIONS "-Wswitch-enum")
endif()

# Developer build: adds the top bar readout, its statistics and their store slot. A release build has none of it.
# Turn it on with -DDASH_DEV_BUILD=ON; the define reaches every target that links dash_core.
option(DASH_DEV_BUILD "Developer build: performance statistics and the top bar readout" OFF)
if(DASH_DEV_BUILD)
  target_sources(dash_core PRIVATE system/devstats.c)
  target_compile_definitions(dash_core PUBLIC DASH_DEV_BUILD=1)
endif()

# Unit tests (no LVGL, no SDL). Need enable_testing() in the top-level project and the
# dash_hal_sim target from platform/sim.
add_executable(test_telemetry tests/test_telemetry.c)
target_link_libraries(test_telemetry PRIVATE telemetry)
add_test(NAME telemetry COMMAND test_telemetry)

foreach(t test_rec test_store test_scheduler test_settings test_clockfmt test_logger
         test_json test_weather test_weather_draw test_openmeteo test_weather_view test_weather_fetch test_ipgeo test_geocode test_city_search
         test_pclink test_stocks test_yahoo test_stocks_fetch test_stock_search test_stock_view test_stock_edit test_wifi test_home_rows test_home_text test_bedside test_focus test_sysview test_manual_clock test_version test_webapi test_ws_proto test_sha256 test_pairing test_settings_api test_flights test_adsblol test_adsbdb test_flights_fetch test_flights_map test_png_tile test_printer test_hms test_bambu_report test_printer_creds test_printer_setup test_printer_setup_api test_plate_pic test_mqtt test_printer_link test_net_status)
  add_executable(${t} tests/${t}.c)
  target_link_libraries(${t} PRIVATE dash_core dash_hal_sim)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

# The tile reader on real PNG files, inflated by zlib where it is installed (the simulator's way).
find_package(ZLIB QUIET)
if(ZLIB_FOUND)
  add_executable(test_png_tile_zlib tests/test_png_tile_zlib.c)
  target_link_libraries(test_png_tile_zlib PRIVATE dash_core ZLIB::ZLIB)
  add_test(NAME test_png_tile_zlib COMMAND test_png_tile_zlib)
endif()

if(DASH_DEV_BUILD)
  add_executable(test_devstats tests/test_devstats.c)
  target_link_libraries(test_devstats PRIVATE dash_core dash_hal_sim)
  add_test(NAME test_devstats COMMAND test_devstats)
endif()

# The protocol samples are the shared test input of the firmware and the agent.
target_compile_definitions(test_pclink PRIVATE PROTOCOL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../protocol")
