cmake_minimum_required(VERSION 3.28)

project(borba-terminal
    VERSION 7.0.0
    DESCRIPTION "Native Linux terminal toolbox for Arch: processes, services, packages, containers"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(CTest)
include(warnings)
include(sanitizers)
include(dependencies)
include(features)

add_subdirectory(src/features)
add_subdirectory(src/core)
add_subdirectory(src/sources)
add_subdirectory(src/tui)
add_subdirectory(src/app)

if(BUILD_TESTING)
    add_subdirectory(tests)
    add_subdirectory(bench)
endif()

install(TARGETS borbaterminal RUNTIME DESTINATION bin)
