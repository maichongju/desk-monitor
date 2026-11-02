add_library(dash_hal_sim STATIC hal_sim.c log_sim.c clock_sim.c)
target_include_directories(dash_hal_sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
