file(GLOB BORBA_APP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
borba_feature_files(BORBA_FEATURE_APP_FILES APP)
list(APPEND BORBA_APP_SOURCES ${BORBA_FEATURE_APP_FILES})
list(REMOVE_ITEM BORBA_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")

add_library(borba_app STATIC ${BORBA_APP_SOURCES})
target_include_directories(borba_app PUBLIC "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(borba_app PRIVATE TOML_EXCEPTIONS=0 BORBA_TERMINAL_VERSION="${PROJECT_VERSION}")
target_link_libraries(borba_app
    PRIVATE borba_warnings tomlplusplus::tomlplusplus CLI11::CLI11
    PUBLIC borba_core borba_sources borba_tui)

add_executable(borbaterminal main.cpp)
target_link_libraries(borbaterminal PRIVATE borba_app borba_warnings)
