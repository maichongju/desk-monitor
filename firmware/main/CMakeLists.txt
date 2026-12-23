if(NOT CMAKE_SCRIPT_MODE_FILE)
  include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/web_assets.cmake)
endif()

# The sample data is the simulator's: the canned records and the mock PC agent.
set(SIM ${CMAKE_CURRENT_LIST_DIR}/../../simulator)
if(CONFIG_DASH_BENCH)
    set(DASH_BENCH_SOURCES bench.c)
endif()
idf_component_register(SRCS app.c sample_data.c time_keeper.c ${DASH_BENCH_SOURCES} ${SIM}/weather_presets.c ${SIM}/stocks_presets.c ${SIM}/flights_presets.c
                            ${SIM}/printer_presets.c ${SIM}/mock_agent.c ${DASH_WEB_SOURCES}
                       INCLUDE_DIRS . ${SIM}
                       LDFRAGMENTS linker.lf
                       PRIV_REQUIRES dash_core dash_ui board)

# The simulator builds these with fewer warnings than ESP-IDF turns on: short initialisers leave fields
# zero on purpose, and uint32_t is a long here.
set_source_files_properties(${SIM}/weather_presets.c ${SIM}/flights_presets.c ${SIM}/mock_agent.c
                            PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers;-Wno-format")

if(CONFIG_DASH_BENCH)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE DASH_BENCH)
endif()
