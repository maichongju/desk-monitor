# Portable core logic. No LVGL, no platform headers except platform/hal.h.

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/dash_version.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/sources.cmake)
add_library(telemetry STATIC system/telemetry.c)
target_include_directories(telemetry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  target_link_libraries(telemetry PUBLIC m)
endif()

add_library(dash_core STATIC ${DASH_CORE_SOURCES})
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

foreach(t test_rec test_store test_scheduler test_settings test_settings_view test_keys test_clockfmt test_logger test_logsave
         test_json test_weather test_weather_draw test_openmeteo test_weather_view test_weather_fetch test_ipgeo test_geocode test_city_search
         test_pclink test_stocks test_market_days test_yahoo test_stocks_fetch test_stock_search test_stock_view test_stock_edit test_wifi test_kv test_screen_power test_time_mark test_tz test_wifi_link test_url test_home_rows test_all_pages test_home_text test_bedside test_focus test_sysview test_usage test_manual_clock test_version test_webapi test_web_service test_ws_proto test_sha256 test_pairing test_settings_api test_flights test_adsbfi test_adsbdb test_flights_fetch test_flights_view test_printer test_printer_view test_hms test_bambu_report test_printer_creds test_printer_setup test_printer_setup_api test_plate_pic test_mqtt test_printer_link test_net_status test_page_pool test_top_bar test_reload)
  add_executable(${t} tests/${t}.c)
  target_link_libraries(${t} PRIVATE dash_core dash_hal_sim)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

if(DASH_DEV_BUILD)
  add_executable(test_devstats tests/test_devstats.c)
  target_link_libraries(test_devstats PRIVATE dash_core dash_hal_sim)
  add_test(NAME test_devstats COMMAND test_devstats)
endif()

# The protocol samples are the shared test input of the firmware and the agent.
target_compile_definitions(test_pclink PRIVATE PROTOCOL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../protocol")
