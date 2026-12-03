# System packages are used when installed; otherwise each dependency is fetched at a pinned tag.
include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

function(borba_require name package tag url)
    find_package(${package} QUIET)
    if(NOT ${package}_FOUND)
        message(STATUS "${name}: not installed, fetching ${tag}")
        FetchContent_Declare(${name} GIT_REPOSITORY ${url} GIT_TAG ${tag} GIT_SHALLOW ON SYSTEM)
        FetchContent_MakeAvailable(${name})
    endif()
endfunction()

set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

borba_require(ftxui ftxui v7.0.3 https://github.com/ArthurSonzogni/FTXUI.git)
borba_require(CLI11 CLI11 v2.7.2 https://github.com/CLIUtils/CLI11.git)
borba_require(tomlplusplus tomlplusplus v3.4.0 https://github.com/marzer/tomlplusplus.git)

if(BUILD_TESTING)
    borba_require(Catch2 Catch2 v3.16.1 https://github.com/catchorg/Catch2.git)
    if(Catch2_SOURCE_DIR)
        list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
    endif()
endif()
