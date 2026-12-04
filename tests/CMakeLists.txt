include(Catch)

function(borba_test_suite name library)
    file(GLOB suite_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp")
    string(TOUPPER ${name} layer)
    borba_feature_files(feature_tests TESTS_${layer})
    add_executable(borba_${name}_tests ${suite_sources} ${feature_tests})
    target_include_directories(borba_${name}_tests PRIVATE "${CMAKE_SOURCE_DIR}/tests")
    target_link_libraries(borba_${name}_tests
        PRIVATE ${library} borba_warnings Catch2::Catch2WithMain)
    catch_discover_tests(borba_${name}_tests TEST_PREFIX "${name}.")
endfunction()

borba_test_suite(core borba_core)
borba_test_suite(sources borba_sources)
borba_test_suite(tui borba_tui)
borba_test_suite(app borba_app)
target_compile_definitions(borba_app_tests PRIVATE BORBA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
