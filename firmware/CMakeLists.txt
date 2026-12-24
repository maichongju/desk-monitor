cmake_minimum_required(VERSION 3.22)

file(READ ${CMAKE_CURRENT_LIST_DIR}/../VERSION PROJECT_VER)
string(STRIP "${PROJECT_VER}" PROJECT_VER)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(smart_dashboard)
