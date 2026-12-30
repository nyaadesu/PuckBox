cmake_minimum_required(VERSION 3.20)

set(ENV{IDF_COMPONENT_MANAGER} "0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/_deps/tinyusb/src/tusb.c")
  message(FATAL_ERROR "Run ./setup.sh first.")
endif()

set(COMPONENTS main)
project(puckbox)
