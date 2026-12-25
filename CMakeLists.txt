cmake_minimum_required(VERSION 3.22)

set(IDF_TARGET esp32s31)
set(PROJECT_VER "0.11.13-stune4-fc9-viewe-full")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(cubean_viewe_full)
