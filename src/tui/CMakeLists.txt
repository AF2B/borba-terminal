file(GLOB BORBA_TUI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
borba_feature_files(BORBA_FEATURE_TUI_FILES TUI)
list(APPEND BORBA_TUI_SOURCES ${BORBA_FEATURE_TUI_FILES})

add_library(borba_tui STATIC ${BORBA_TUI_SOURCES})
target_include_directories(borba_tui PUBLIC "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(borba_tui PRIVATE borba_warnings PUBLIC borba_core ftxui::screen ftxui::dom ftxui::component)
target_compile_definitions(borba_tui PRIVATE BORBA_TERMINAL_VERSION="${PROJECT_VERSION}")
