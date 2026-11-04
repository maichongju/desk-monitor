# Portable core logic. No LVGL, no platform headers except platform/hal.h.
add_library(telemetry STATIC system/telemetry.c)
target_include_directories(telemetry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  target_link_libraries(telemetry PUBLIC m)
endif()

add_library(dash_core STATIC base/rec.c base/store.c base/scheduler.c settings.c clockfmt.c home.c base/logger.c
            base/json.c system/pclink.c system/sysview.c weather/weather.c weather/openmeteo.c weather/weather_layout.c weather/weather_fetch.c place/ipgeo.c place/geocode.c place/place.c place/city_search.c stocks/stocks.c stocks/yahoo.c stocks/stocks_fetch.c stocks/stock_search.c wifi.c manual_clock.c)
target_include_directories(dash_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../platform)
target_link_libraries(dash_core PUBLIC telemetry)

# Unit tests (no LVGL, no SDL). Need enable_testing() in the top-level project and the
# dash_hal_sim target from platform/sim.
add_executable(test_telemetry tests/test_telemetry.c)
target_link_libraries(test_telemetry PRIVATE telemetry)
add_test(NAME telemetry COMMAND test_telemetry)

foreach(t test_rec test_store test_scheduler test_settings test_clockfmt test_logger
         test_json test_weather test_openmeteo test_weather_layout test_weather_fetch test_ipgeo test_geocode test_city_search
         test_pclink test_stocks test_yahoo test_stocks_fetch test_stock_search test_wifi test_home test_sysview test_manual_clock)
  add_executable(${t} tests/${t}.c)
  target_link_libraries(${t} PRIVATE dash_core dash_hal_sim)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

# The protocol samples are the shared test input of the firmware and the agent.
target_compile_definitions(test_pclink PRIVATE PROTOCOL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../protocol")
