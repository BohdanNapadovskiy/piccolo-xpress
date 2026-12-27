find_package(GTest CONFIG REQUIRED)
add_executable(unit_tests
        unit/analyte_catalog_test.cpp
        unit/model_defaults_test.cpp
)
target_link_libraries(unit_tests PRIVATE piccolo_warnings)
target_link_libraries(unit_tests PRIVATE piccolo_core GTest::gtest_main)


include(GoogleTest)
gtest_discover_tests(unit_tests)