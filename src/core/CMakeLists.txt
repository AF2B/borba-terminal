file(GLOB BORBA_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
borba_feature_files(BORBA_FEATURE_CORE_FILES CORE)
list(APPEND BORBA_CORE_SOURCES ${BORBA_FEATURE_CORE_FILES})

add_library(borba_core STATIC ${BORBA_CORE_SOURCES})
target_include_directories(borba_core PUBLIC "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(borba_core PRIVATE borba_warnings PUBLIC borba_sanitizers)
