file(GLOB BORBA_SOURCES_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_library(borba_sources STATIC ${BORBA_SOURCES_SOURCES})
target_include_directories(borba_sources PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(borba_sources PRIVATE borba_warnings PUBLIC borba_core)
