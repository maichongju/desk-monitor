cmake_minimum_required(VERSION 3.22)

file(READ ${CMAKE_CURRENT_LIST_DIR}/../VERSION PROJECT_VER)
string(STRIP "${PROJECT_VER}" PROJECT_VER)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
# File names in the program start at the repository, so a published build does not show where it was built.
get_filename_component(REPO_ROOT ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
idf_build_set_property(COMPILE_OPTIONS "-fmacro-prefix-map=${REPO_ROOT}/=" APPEND)
project(smart_dashboard)
