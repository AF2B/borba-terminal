# A feature keeps everything about one capability in one folder: src/features/<name>/.
# Each feature lists, in its own CMakeLists.txt, which files belong to which layer, so the
# libraries stay separate (core never links sources, tui or app) and the compiler still enforces
# the dependency rule.
#
#   borba_feature(
#       CORE          pure types and rules, no I/O
#       SOURCES       reads the machine
#       TUI           screen and keys
#       APP           ties the feature into the program
#       TESTS_CORE    tests of the CORE files (and likewise TESTS_SOURCES, TESTS_TUI, TESTS_APP))
function(borba_feature)
    cmake_parse_arguments(FEATURE ""
        ""
        "CORE;SOURCES;TUI;APP;TESTS_CORE;TESTS_SOURCES;TESTS_TUI;TESTS_APP"
        ${ARGN})
    foreach(group CORE SOURCES TUI APP TESTS_CORE TESTS_SOURCES TESTS_TUI TESTS_APP)
        foreach(file IN LISTS FEATURE_${group})
            set_property(GLOBAL APPEND PROPERTY BORBA_FEATURE_${group}
                "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
        endforeach()
    endforeach()
endfunction()

# The files that features contribute to a layer ("CORE", "SOURCES", "TUI" or "APP").
function(borba_feature_files out layer)
    get_property(files GLOBAL PROPERTY BORBA_FEATURE_${layer})
    set(${out} ${files} PARENT_SCOPE)
endfunction()
