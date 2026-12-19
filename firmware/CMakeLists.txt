cmake_minimum_required(VERSION 3.18)
set(KUBIK_CHARACTER "TESS" CACHE STRING "Standalone firmware character")
set_property(CACHE KUBIK_CHARACTER PROPERTY STRINGS TESS)
if(NOT KUBIK_CHARACTER STREQUAL "TESS")
    message(FATAL_ERROR "Standalone MCP supports only TESS")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(kubik)

# `idf.py flash` builds only the flash target's own dependencies: make it repack the assets too.
add_dependencies(flash assets_image)
