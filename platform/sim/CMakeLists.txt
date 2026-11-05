add_library(dash_hal_sim STATIC hal_sim.c log_sim.c clock_sim.c wifi_sim.c ws_proto.c)
target_include_directories(dash_hal_sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)

# HTTP over libcurl. Separate from dash_hal_sim so the unit tests do not need libcurl.
if(DASH_BUILD_SIM)
  find_package(CURL REQUIRED)
  add_library(dash_hal_sim_http STATIC http_sim.c websrv_sim.c)
  target_include_directories(dash_hal_sim_http PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_link_libraries(dash_hal_sim_http PUBLIC CURL::libcurl dash_hal_sim)
  if(WIN32)
    target_link_libraries(dash_hal_sim_http PUBLIC ws2_32)
  endif()
endif()
