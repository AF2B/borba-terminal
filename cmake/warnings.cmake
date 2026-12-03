# Every target built from this repository links `borba_warnings`: a warning breaks the build.
add_library(borba_warnings INTERFACE)

target_compile_options(borba_warnings INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wsign-conversion
    -Wshadow
    -Wswitch-enum
    -Wold-style-cast
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wnull-dereference
    -Wdouble-promotion
    -Wformat=2
    -Werror)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(borba_warnings INTERFACE -Wuseless-cast)
endif()

# Bounds and precondition checks in the standard library, on in every build type.
target_compile_definitions(borba_warnings INTERFACE _GLIBCXX_ASSERTIONS)
